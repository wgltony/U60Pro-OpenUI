//! Poll WMS capacity, never message content. Bark is opt-in and count-only.
use serde::Deserialize;
use serde_json::{json, Value};
use std::{
    fs,
    path::Path,
    process::Command,
    sync::{Mutex, OnceLock},
    thread,
    time::{Duration, Instant},
};
const FILE: &str = "/data/local/tmp/openui-sms-alert.json";
#[derive(Default)]
struct Monitor {
    count: Option<u32>,
    at: Option<Instant>,
    key: String,
    result: Option<bool>,
}
fn monitor() -> &'static Mutex<Monitor> {
    static STATE: OnceLock<Mutex<Monitor>> = OnceLock::new();
    STATE.get_or_init(|| {
        Mutex::new(Monitor {
            key: fs::read_to_string(FILE)
                .ok()
                .and_then(|s| serde_json::from_str::<String>(&s).ok())
                .filter(|s| valid(s))
                .unwrap_or_default(),
            ..Monitor::default()
        })
    })
}
fn valid(key: &str) -> bool {
    (8..=128).contains(&key.len())
        && key
            .bytes()
            .all(|b| b.is_ascii_alphanumeric() || b == b'_' || b == b'-')
}
fn notify(key: &str, body: &str) -> bool {
    let data =
        json!({"device_key":key,"title":"U60 Pro","body":body,"group":"U60 Pro"}).to_string();
    let mut cmd = Command::new("curl");
    cmd.args([
        "-q",
        "-fsS",
        "--max-time",
        "7",
        "--cacert",
        "/etc/ssl/certs/ca-certificates.crt",
        "-H",
        "Content-Type: application/json",
        "--data-binary",
        "@-",
        "https://api.day.app/push",
    ]);
    process_runner::output(
        &mut cmd,
        Some(data.as_bytes()),
        Duration::from_secs(9),
        16384,
    )
    .ok()
    .filter(|o| o.status.success())
    .and_then(|o| serde_json::from_slice::<Value>(&o.stdout).ok())
    .is_some_and(|v| v["code"] == 200)
}
fn fresh(m: &Monitor) -> Option<u32> {
    m.at.filter(|t| t.elapsed() < Duration::from_secs(55))
        .and(m.count)
}
pub fn unread() -> Option<u32> {
    fresh(&monitor().lock().unwrap())
}
pub fn status() -> (u16, Value) {
    let m = monitor().lock().unwrap();
    (
        200,
        json!({"ok":true,"data":{"unread":fresh(&m),"enabled":!m.key.is_empty(),"last_ok":m.result}}),
    )
}
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct Setting {
    key: String,
}
pub fn update(body: &[u8]) -> (u16, Value) {
    let Ok(s) = serde_json::from_slice::<Setting>(body) else {
        return (400, json!({"ok":false,"error":"Invalid setting"}));
    };
    if !s.key.is_empty() && !valid(&s.key) {
        return (400, json!({"ok":false,"error":"Invalid Bark key"}));
    }
    let mut m = monitor().lock().unwrap();
    if crate::storage::atomic_write(Path::new(FILE), json!(&s.key).to_string().as_bytes()).is_err()
    {
        return (500, json!({"ok":false,"error":"Cannot save settings"}));
    }
    m.key = s.key;
    m.result = None;
    drop(m);
    status()
}
pub fn test() -> (u16, Value) {
    let key = monitor().lock().unwrap().key.clone();
    if key.is_empty() || !notify(&key, "U60 Pro · Test / 测试通知") {
        return (503, json!({"ok":false,"error":"Bark delivery failed"}));
    }
    status()
}
pub fn start() {
    thread::spawn(|| loop {
        if let Some(count) = crate::sms::unread_count() {
            let mut m = monitor().lock().unwrap();
            let send = m.count.is_some_and(|old| count > old) && !m.key.is_empty();
            m.count = Some(count);
            m.at = Some(Instant::now());
            if send {
                let key = m.key.clone();
                drop(m);
                let ok = notify(&key, &format!("SMS · {count} unread / {count} 条未读短信"));
                let mut m = monitor().lock().unwrap();
                if key == m.key {
                    m.result = Some(ok);
                }
            }
        }
        thread::sleep(Duration::from_secs(15));
    });
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn key_and_expiry() {
        assert!(!valid("https://example.com"));
        assert!(valid("demo_12345"));
        let mut m = Monitor {
            count: Some(0),
            ..Monitor::default()
        };
        assert_eq!(fresh(&m), None);
        m.at = Some(Instant::now());
        assert_eq!(fresh(&m), Some(0));
    }
}
