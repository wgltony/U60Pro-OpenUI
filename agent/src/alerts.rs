//! Multi-channel device event notification center (Bark / self-hosted Bark / Webhook /
//! Telegram / Feishu / WeCom / ntfy). Keeps backwards compatibility with `/api/sms/alerts*`.
use serde::{Deserialize, Serialize};
use serde_json::{json, Value};
use std::{
    collections::HashMap,
    fs,
    os::unix::fs::PermissionsExt,
    path::Path,
    process::Command,
    sync::{Mutex, OnceLock},
    thread,
    time::{Duration, Instant},
};

const LEGACY_FILE: &str = "/data/local/tmp/openui-sms-alert.json";
const CONFIG_FILE: &str = "/data/local/tmp/openui-alerts.json";
const DEFAULT_BARK_URL: &str = "https://api.day.app";

fn default_bark_url() -> String {
    DEFAULT_BARK_URL.to_string()
}
fn default_true() -> bool {
    true
}

#[derive(Clone, Debug, Serialize, Deserialize)]
pub struct AlertConfig {
    #[serde(default = "default_bark_url")]
    pub bark_url: String,
    #[serde(default)]
    pub bark_key: String,
    /// "" | "json" | "feishu" | "wecom" | "telegram" | "ntfy"
    #[serde(default)]
    pub webhook_kind: String,
    #[serde(default)]
    pub webhook_url: String,
    #[serde(default)]
    pub tg_token: String,
    #[serde(default)]
    pub tg_chat_id: String,
    #[serde(default = "default_true")]
    pub ev_sms: bool,
    #[serde(default)]
    pub ev_sms_preview: bool,
    #[serde(default = "default_true")]
    pub ev_quota: bool,
    #[serde(default = "default_true")]
    pub ev_battery_low: bool,
    #[serde(default = "default_true")]
    pub ev_overheat: bool,
    #[serde(default = "default_true")]
    pub ev_relay_fallback: bool,
    #[serde(default)]
    pub ev_new_client: bool,
    #[serde(default = "default_true")]
    pub ev_watchdog: bool,
    #[serde(default = "default_true")]
    pub ev_otg_cutoff: bool,
}

impl Default for AlertConfig {
    fn default() -> Self {
        Self {
            bark_url: DEFAULT_BARK_URL.to_string(),
            bark_key: String::new(),
            webhook_kind: String::new(),
            webhook_url: String::new(),
            tg_token: String::new(),
            tg_chat_id: String::new(),
            ev_sms: true,
            ev_sms_preview: false,
            ev_quota: true,
            ev_battery_low: true,
            ev_overheat: true,
            ev_relay_fallback: true,
            ev_new_client: false,
            ev_watchdog: true,
            ev_otg_cutoff: true,
        }
    }
}

impl AlertConfig {
    pub fn any_channel(&self) -> bool {
        !self.bark_key.is_empty()
            || match self.webhook_kind.as_str() {
                "json" | "feishu" | "wecom" | "ntfy" => !self.webhook_url.is_empty(),
                "telegram" => !self.tg_token.is_empty() && !self.tg_chat_id.is_empty(),
                _ => false,
            }
    }

    pub fn event_enabled(&self, event: &str) -> bool {
        match event {
            "sms" => self.ev_sms,
            "quota" => self.ev_quota,
            "battery_low" => self.ev_battery_low,
            "overheat" => self.ev_overheat,
            "relay_fallback" => self.ev_relay_fallback,
            "new_client" => self.ev_new_client,
            "watchdog" => self.ev_watchdog,
            "otg_cutoff" => self.ev_otg_cutoff,
            "test" => true,
            _ => false,
        }
    }
}

#[derive(Default)]
struct Monitor {
    count: Option<u32>,
    at: Option<Instant>,
    cfg: AlertConfig,
    result: Option<bool>,
    last_event: Option<String>,
    cooldowns: HashMap<String, Instant>,
}

fn load_config() -> AlertConfig {
    if let Ok(bytes) = fs::read(CONFIG_FILE) {
        if let Ok(mut cfg) = serde_json::from_slice::<AlertConfig>(&bytes) {
            if cfg.bark_url.trim().is_empty() {
                cfg.bark_url = DEFAULT_BARK_URL.to_string();
            }
            return cfg;
        }
    }
    let mut cfg = AlertConfig::default();
    if let Ok(legacy) = fs::read_to_string(LEGACY_FILE) {
        if let Ok(key) = serde_json::from_str::<String>(&legacy) {
            if valid_bark_key(&key) {
                cfg.bark_key = key;
            }
        }
    }
    cfg
}

fn save_config(cfg: &AlertConfig) -> std::io::Result<()> {
    let bytes = serde_json::to_vec(cfg)?;
    crate::storage::atomic_write(Path::new(CONFIG_FILE), &bytes)?;
    let _ = fs::set_permissions(CONFIG_FILE, fs::Permissions::from_mode(0o600));
    let _ = crate::storage::atomic_write(
        Path::new(LEGACY_FILE),
        json!(&cfg.bark_key).to_string().as_bytes(),
    );
    Ok(())
}

fn monitor() -> &'static Mutex<Monitor> {
    static STATE: OnceLock<Mutex<Monitor>> = OnceLock::new();
    STATE.get_or_init(|| {
        Mutex::new(Monitor {
            cfg: load_config(),
            ..Monitor::default()
        })
    })
}

fn valid_bark_key(key: &str) -> bool {
    (8..=128).contains(&key.len())
        && key
            .bytes()
            .all(|b| b.is_ascii_alphanumeric() || b == b'_' || b == b'-')
}

fn valid_url(url: &str) -> bool {
    let s = url.trim();
    if s.len() < 10 || s.len() > 512 || s.chars().any(|c| c.is_control() || c.is_whitespace()) {
        return false;
    }
    s.starts_with("https://") || s.starts_with("http://")
}

fn valid_tg_token(tok: &str) -> bool {
    (16..=128).contains(&tok.len())
        && tok.contains(':')
        && tok
            .bytes()
            .all(|b| b.is_ascii_alphanumeric() || matches!(b, b':' | b'_' | b'-'))
}

fn valid_tg_chat(chat: &str) -> bool {
    (1..=64).contains(&chat.len())
        && chat
            .bytes()
            .all(|b| b.is_ascii_alphanumeric() || matches!(b, b'-' | b'_' | b'@'))
}

fn http_post(
    url: &str,
    content_type: &str,
    payload: &[u8],
    extra_headers: &[(&str, &str)],
) -> bool {
    let mut cmd = Command::new("curl");
    cmd.args([
        "-q",
        "-fsS",
        "--max-time",
        "7",
        "--cacert",
        "/etc/ssl/certs/ca-certificates.crt",
        "-H",
        &format!("Content-Type: {content_type}"),
    ]);
    for (k, v) in extra_headers {
        cmd.args(["-H", &format!("{k}: {v}")]);
    }
    cmd.args(["--data-binary", "@-", url]);
    process_runner::output(&mut cmd, Some(payload), Duration::from_secs(9), 16384)
        .ok()
        .is_some_and(|o| o.status.success())
}

fn send_bark(base_url: &str, key: &str, title: &str, body: &str) -> bool {
    let url = format!("{}/push", base_url.trim_end_matches('/'));
    let data = json!({
        "device_key": key,
        "title": title,
        "body": body,
        "group": "U60 Pro"
    })
    .to_string();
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
        &url,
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

fn dispatch(cfg: &AlertConfig, event: &str, title: &str, body: &str) -> bool {
    let mut attempted = false;
    let mut any_ok = false;

    if !cfg.bark_key.is_empty() {
        attempted = true;
        let base = if cfg.bark_url.trim().is_empty() {
            DEFAULT_BARK_URL
        } else {
            cfg.bark_url.as_str()
        };
        if send_bark(base, &cfg.bark_key, title, body) {
            any_ok = true;
        }
    }

    match cfg.webhook_kind.as_str() {
        "json" if !cfg.webhook_url.is_empty() => {
            attempted = true;
            let payload = json!({
                "device": "U60 Pro",
                "event": event,
                "title": title,
                "body": body,
                "ts": crate::clock_sync::utc().unwrap_or(0),
            })
            .to_string();
            if http_post(
                &cfg.webhook_url,
                "application/json",
                payload.as_bytes(),
                &[],
            ) {
                any_ok = true;
            }
        }
        "feishu" if !cfg.webhook_url.is_empty() => {
            attempted = true;
            let payload = json!({
                "msg_type": "text",
                "content": { "text": format!("{title}\n{body}") }
            })
            .to_string();
            if http_post(
                &cfg.webhook_url,
                "application/json",
                payload.as_bytes(),
                &[],
            ) {
                any_ok = true;
            }
        }
        "wecom" if !cfg.webhook_url.is_empty() => {
            attempted = true;
            let payload = json!({
                "msgtype": "text",
                "text": { "content": format!("{title}\n{body}") }
            })
            .to_string();
            if http_post(
                &cfg.webhook_url,
                "application/json",
                payload.as_bytes(),
                &[],
            ) {
                any_ok = true;
            }
        }
        "ntfy" if !cfg.webhook_url.is_empty() => {
            attempted = true;
            let clean_title: String = title
                .chars()
                .filter(|c| c.is_ascii() && !c.is_control())
                .take(80)
                .collect();
            let hdr_title = if clean_title.is_empty() {
                "U60 Pro"
            } else {
                clean_title.as_str()
            };
            if http_post(
                &cfg.webhook_url,
                "text/plain; charset=utf-8",
                body.as_bytes(),
                &[("Title", hdr_title)],
            ) {
                any_ok = true;
            }
        }
        "telegram" if !cfg.tg_token.is_empty() && !cfg.tg_chat_id.is_empty() => {
            attempted = true;
            let base = if cfg.webhook_url.trim().is_empty() {
                "https://api.telegram.org"
            } else {
                cfg.webhook_url.trim_end_matches('/')
            };
            let url = format!("{base}/bot{}/sendMessage", cfg.tg_token);
            let payload = json!({
                "chat_id": cfg.tg_chat_id,
                "text": format!("{title}\n{body}"),
            })
            .to_string();
            if http_post(&url, "application/json", payload.as_bytes(), &[]) {
                any_ok = true;
            }
        }
        _ => {}
    }

    attempted && any_ok
}

/// Emit a device event to configured push channels (async, non-blocking, with cooldown).
pub fn emit(event: &str, title: &str, body: &str, cooldown_secs: u64) {
    let cfg = {
        let mut m = monitor().lock().unwrap();
        if !m.cfg.any_channel() || !m.cfg.event_enabled(event) {
            return;
        }
        if cooldown_secs > 0
            && m.cooldowns
                .get(event)
                .is_some_and(|t| t.elapsed() < Duration::from_secs(cooldown_secs))
        {
            return;
        }
        m.cooldowns.insert(event.to_string(), Instant::now());
        m.cfg.clone()
    };
    let ev = event.to_string();
    let t = title.to_string();
    let b = body.to_string();
    thread::spawn(move || {
        let ok = dispatch(&cfg, &ev, &t, &b);
        let mut m = monitor().lock().unwrap();
        m.result = Some(ok);
        m.last_event = Some(ev);
    });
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
        json!({
            "ok": true,
            "data": {
                "unread": fresh(&m),
                "enabled": m.cfg.any_channel(),
                "last_ok": m.result,
                "last_event": m.last_event,
            }
        }),
    )
}

pub fn config_get() -> (u16, Value) {
    let m = monitor().lock().unwrap();
    let c = &m.cfg;
    (
        200,
        json!({
            "ok": true,
            "data": {
                "enabled": c.any_channel(),
                "last_ok": m.result,
                "last_event": m.last_event,
                "bark_url": c.bark_url,
                "has_bark_key": !c.bark_key.is_empty(),
                "webhook_kind": c.webhook_kind,
                "has_webhook_url": !c.webhook_url.is_empty(),
                "has_tg_token": !c.tg_token.is_empty(),
                "tg_chat_id": c.tg_chat_id,
                "events": {
                    "sms": c.ev_sms,
                    "sms_preview": c.ev_sms_preview,
                    "quota": c.ev_quota,
                    "battery_low": c.ev_battery_low,
                    "overheat": c.ev_overheat,
                    "relay_fallback": c.ev_relay_fallback,
                    "new_client": c.ev_new_client,
                    "watchdog": c.ev_watchdog,
                    "otg_cutoff": c.ev_otg_cutoff,
                }
            }
        }),
    )
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct LegacySetting {
    key: String,
}

/// Legacy `PUT /api/sms/alerts` (Bark key only).
pub fn update(body: &[u8]) -> (u16, Value) {
    let Ok(s) = serde_json::from_slice::<LegacySetting>(body) else {
        return (400, json!({"ok":false,"error":"Invalid setting"}));
    };
    if !s.key.is_empty() && !valid_bark_key(&s.key) {
        return (400, json!({"ok":false,"error":"Invalid Bark key"}));
    }
    let mut m = monitor().lock().unwrap();
    let mut next = m.cfg.clone();
    next.bark_key = s.key;
    if save_config(&next).is_err() {
        return (500, json!({"ok":false,"error":"Cannot save settings"}));
    }
    m.cfg = next;
    m.result = None;
    drop(m);
    status()
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct EventUpdate {
    sms: Option<bool>,
    sms_preview: Option<bool>,
    quota: Option<bool>,
    battery_low: Option<bool>,
    overheat: Option<bool>,
    relay_fallback: Option<bool>,
    new_client: Option<bool>,
    watchdog: Option<bool>,
    otg_cutoff: Option<bool>,
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct ConfigUpdate {
    bark_url: Option<String>,
    bark_key: Option<String>,
    webhook_kind: Option<String>,
    webhook_url: Option<String>,
    tg_token: Option<String>,
    tg_chat_id: Option<String>,
    events: Option<EventUpdate>,
}

/// `PUT /api/alerts/config` — omitted secret fields preserve existing secrets; empty string clears.
pub fn config_update(body: &[u8]) -> (u16, Value) {
    let Ok(u) = serde_json::from_slice::<ConfigUpdate>(body) else {
        return (
            400,
            json!({"ok":false,"error":"Invalid alert configuration"}),
        );
    };
    let mut m = monitor().lock().unwrap();
    let mut next = m.cfg.clone();

    if let Some(url) = u.bark_url {
        let trimmed = url.trim().to_string();
        if trimmed.is_empty() {
            next.bark_url = DEFAULT_BARK_URL.to_string();
        } else if valid_url(&trimmed) {
            next.bark_url = trimmed;
        } else {
            return (400, json!({"ok":false,"error":"Invalid Bark server URL"}));
        }
    }
    if let Some(key) = u.bark_key {
        let trimmed = key.trim().to_string();
        if !trimmed.is_empty() && !valid_bark_key(&trimmed) {
            return (400, json!({"ok":false,"error":"Invalid Bark key"}));
        }
        next.bark_key = trimmed;
    }
    if let Some(kind) = u.webhook_kind {
        let k = kind.trim().to_ascii_lowercase();
        if !matches!(
            k.as_str(),
            "" | "json" | "feishu" | "wecom" | "telegram" | "ntfy"
        ) {
            return (
                400,
                json!({"ok":false,"error":"Unsupported webhook channel"}),
            );
        }
        next.webhook_kind = k;
    }
    if let Some(url) = u.webhook_url {
        let trimmed = url.trim().to_string();
        if !trimmed.is_empty() && !valid_url(&trimmed) {
            return (400, json!({"ok":false,"error":"Invalid webhook URL"}));
        }
        next.webhook_url = trimmed;
    }
    if let Some(tok) = u.tg_token {
        let trimmed = tok.trim().to_string();
        if !trimmed.is_empty() && !valid_tg_token(&trimmed) {
            return (
                400,
                json!({"ok":false,"error":"Invalid Telegram bot token"}),
            );
        }
        next.tg_token = trimmed;
    }
    if let Some(chat) = u.tg_chat_id {
        let trimmed = chat.trim().to_string();
        if !trimmed.is_empty() && !valid_tg_chat(&trimmed) {
            return (400, json!({"ok":false,"error":"Invalid Telegram chat ID"}));
        }
        next.tg_chat_id = trimmed;
    }
    if let Some(ev) = u.events {
        if let Some(v) = ev.sms {
            next.ev_sms = v;
        }
        if let Some(v) = ev.sms_preview {
            next.ev_sms_preview = v;
        }
        if let Some(v) = ev.quota {
            next.ev_quota = v;
        }
        if let Some(v) = ev.battery_low {
            next.ev_battery_low = v;
        }
        if let Some(v) = ev.overheat {
            next.ev_overheat = v;
        }
        if let Some(v) = ev.relay_fallback {
            next.ev_relay_fallback = v;
        }
        if let Some(v) = ev.new_client {
            next.ev_new_client = v;
        }
        if let Some(v) = ev.watchdog {
            next.ev_watchdog = v;
        }
        if let Some(v) = ev.otg_cutoff {
            next.ev_otg_cutoff = v;
        }
    }

    if save_config(&next).is_err() {
        return (
            500,
            json!({"ok":false,"error":"Cannot save alert settings"}),
        );
    }
    m.cfg = next;
    m.result = None;
    drop(m);
    config_get()
}

pub fn test() -> (u16, Value) {
    let cfg = monitor().lock().unwrap().cfg.clone();
    if !cfg.any_channel() || !dispatch(&cfg, "test", "U60 Pro", "Test notification / 测试推送通知")
    {
        let mut m = monitor().lock().unwrap();
        m.result = Some(false);
        return (
            503,
            json!({"ok":false,"error":"Notification delivery failed"}),
        );
    }
    {
        let mut m = monitor().lock().unwrap();
        m.result = Some(true);
        m.last_event = Some("test".into());
    }
    config_get()
}

pub fn start() {
    thread::spawn(|| loop {
        if let Some(count) = crate::sms::unread_count() {
            let mut m = monitor().lock().unwrap();
            let send =
                m.count.is_some_and(|old| count > old) && m.cfg.any_channel() && m.cfg.ev_sms;
            m.count = Some(count);
            m.at = Some(Instant::now());
            if send {
                let cfg = m.cfg.clone();
                drop(m);
                let mut body = format!("SMS · {count} unread / {count} 条未读短信");
                if cfg.ev_sms_preview {
                    if let Ok(list) = crate::sms::recent_inbox(1) {
                        if let Some(latest) = list.first() {
                            if let Some(otp) = &latest.otp {
                                body = format!("验证码 {otp} ({})", latest.number);
                            } else {
                                let snippet: String = latest.content.chars().take(60).collect();
                                body = format!("{}: {snippet}", latest.number);
                            }
                        }
                    }
                }
                let ok = dispatch(&cfg, "sms", "U60 Pro · SMS", &body);
                let mut m = monitor().lock().unwrap();
                m.result = Some(ok);
                m.last_event = Some("sms".into());
            }
        }
        thread::sleep(Duration::from_secs(15));
    });
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn key_url_and_expiry() {
        assert!(!valid_bark_key("https://example.com"));
        assert!(valid_bark_key("demo_12345"));
        assert!(valid_url("https://hooks.example.com/abc"));
        assert!(!valid_url("ftp://example.com/abc"));
        assert!(!valid_url("https://example.com/a b"));
        assert!(valid_tg_token("123456789:ABCDEF_ghijk-0123456"));
        assert!(!valid_tg_token("not_a_token"));
        assert!(valid_tg_chat("-100123456789"));
        let mut m = Monitor {
            count: Some(0),
            ..Monitor::default()
        };
        assert_eq!(fresh(&m), None);
        m.at = Some(Instant::now());
        assert_eq!(fresh(&m), Some(0));
    }
}
