//! A separate local screen PIN. Never issues an API session. The authenticated
//! dashboard can reset it; this cannot lock the factory UI or physical recovery.
use super::*;
use std::io::Read;
use std::time::{Duration, Instant};
const LOCK: &str = "/data/local/tmp/openui-devui/panel.lock";
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct Change {
    pin: String,
}
fn valid(pin: &str) -> bool {
    pin.len() == 6 && pin.bytes().all(|b| b.is_ascii_digit())
}
fn matches(record: &[u8], pin: &str) -> bool {
    if !valid(pin) || record.len() != 96 {
        return false;
    }
    let hash = crate::auth::iterated_hash(&record[..32], pin);
    hash.bytes()
        .zip(&record[32..])
        .fold(0u8, |n, (a, b)| n | (a ^ b))
        == 0
}
#[derive(Default)]
struct Attempts {
    count: u8,
    until: Option<Instant>,
}
impl Attempts {
    fn check(&mut self, now: Instant, verify: impl FnOnce() -> bool) -> String {
        if let Some(end) = self.until.filter(|&end| now < end) {
            let secs = end.saturating_duration_since(now).as_secs().clamp(1, 30);
            return format!("WAIT {secs}\n");
        }
        if verify() {
            *self = Self::default();
            return "OPEN\n".into();
        }
        self.count += 1;
        if self.count == 5 {
            self.count = 0;
            self.until = Some(now + Duration::from_secs(30));
            return "WAIT 30\n".into();
        }
        "DENIED\n".into()
    }
}
static ATTEMPTS: Mutex<Attempts> = Mutex::new(Attempts {
    count: 0,
    until: None,
});
pub fn unlock(pin: &str) -> String {
    ATTEMPTS.lock().unwrap().check(Instant::now(), || {
        fs::read(LOCK).is_ok_and(|v| matches(&v, pin))
    })
}
pub fn status() -> (u16, Value) {
    let enabled = match fs::metadata(LOCK) {
        Ok(m) => m.len() != 0,
        Err(e) => e.kind() != std::io::ErrorKind::NotFound,
    };
    (200, json!({"ok":true,"data":{"enabled":enabled}}))
}
pub fn update(body: &[u8]) -> (u16, Value) {
    let invalid = || (400, json!({"ok":false,"error":"Use six digits"}));
    let Ok(Change { pin }) = serde_json::from_slice(body) else {
        return invalid();
    };
    let mut record = Vec::new();
    if !pin.is_empty() {
        if !valid(&pin) {
            return invalid();
        }
        record.resize(32, 0);
        if fs::File::open("/dev/urandom")
            .and_then(|mut f| f.read_exact(&mut record))
            .is_err()
        {
            return (500, json!({"ok":false,"error":"Unavailable"}));
        }
        let hash = crate::auth::iterated_hash(&record, &pin);
        record.extend_from_slice(hash.as_bytes());
    }
    let mut attempts = ATTEMPTS.lock().unwrap();
    let dir = Path::new(LOCK).parent().unwrap();
    if fs::create_dir_all(dir)
        .and_then(|_| fs::set_permissions(dir, fs::Permissions::from_mode(0o700)))
        .and_then(|_| crate::storage::atomic_write(Path::new(LOCK), &record))
        .is_err()
    {
        return (500, json!({"ok":false,"error":"Save failed"}));
    }
    *attempts = Attempts::default();
    status()
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn local_gate() {
        let mut a = Attempts::default();
        let now = Instant::now();
        let mut v = vec![7; 32];
        let h = crate::auth::iterated_hash(&v, "012345");
        v.extend_from_slice(h.as_bytes());
        assert!(!matches(&v, "12345") && !matches(&v, "012346") && !matches(&v[..94], "012345"));
        for _ in 0..4 {
            assert_eq!(a.check(now, || false), "DENIED\n");
        }
        assert_eq!(a.check(now, || false), "WAIT 30\n");
        assert_eq!(
            a.check(now + Duration::from_secs(5), || panic!()),
            "WAIT 25\n"
        );
        assert_eq!(
            a.check(now + Duration::from_secs(31), || matches(&v, "012345")),
            "OPEN\n"
        );
    }
}
