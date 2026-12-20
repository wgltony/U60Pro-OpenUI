//! Local observations only. No active probes, shaping or radio changes by default.
use crate::{
    handlers::{read_radio, AppState},
    network_ext, storage, ubus,
};
use serde::{Deserialize, Serialize};
use serde_json::{json, Value};
use std::{
    collections::{BTreeMap, VecDeque},
    fs,
    path::Path,
    sync::{Arc, Mutex, OnceLock},
    thread,
    time::{Duration, Instant},
};
mod caps;
mod controls;
pub use controls::{action, run_speed, switch_hardware};
pub fn hardware_flags() -> (Option<bool>, Option<bool>) {
    let m = state().lock().unwrap();
    let h = &m.stats.hardware;
    (h["power"].as_bool(), h["nfc"].as_bool())
}
const FILE: &str = "/data/local/tmp/openui-monitor.json";
const HISTORY: &str = "/data/local/tmp/openui-days.json";
type Response = (u16, Value);
#[derive(Clone, Copy, Serialize, Deserialize, PartialEq, Debug)]
#[serde(deny_unknown_fields)]
struct Timer {
    off: u16,
    on: u16,
}
impl Timer {
    fn valid(self) -> bool {
        self.off < 1440
            && self.on < 1440
            && (5..=1435).contains(&((self.on + 1440 - self.off) % 1440))
    }
    fn event(self, minute: u16) -> Option<bool> {
        if self.off == minute {
            Some(false)
        } else if self.on == minute {
            Some(true)
        } else {
            None
        }
    }
}
#[derive(Clone, Serialize, Deserialize, Default)]
#[serde(deny_unknown_fields)]
struct Config {
    revision: u32,
    offset: i16,
    // Existing schedules retain the offset the owner saved. New schedules can
    // follow DST in a named region, never a transient IP or roaming change.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    zone: Option<String>,
    wifi: Option<Timer>,
    mobile: Option<Timer>,
    caps: BTreeMap<String, u16>,
}
impl Config {
    fn civil_minute(&self, ts: u64) -> Option<u64> {
        if ts == 0 {
            return None;
        }
        let offset = match &self.zone {
            Some(z) => crate::clock_sync::offset(z, ts)?,
            None => self.offset,
        };
        (ts / 60).checked_add_signed(i64::from(offset))
    }
    fn valid(&self) -> bool {
        (-840..=840).contains(&self.offset)
            && self
                .zone
                .as_deref()
                .is_none_or(crate::clock_sync::valid_zone)
            && self.wifi.is_none_or(Timer::valid)
            && self.mobile.is_none_or(Timer::valid)
            && self.caps.len() <= 32
            && self
                .caps
                .iter()
                .all(|(k, v)| caps::mac_ok(k) && (1..=500).contains(v))
    }
}
#[derive(Default, Serialize)]
struct Client {
    band: String,
    online: bool,
    down: u64,
    up: u64,
    kbps: Option<[u64; 2]>,
    #[serde(skip)]
    base: Option<(u64, u64)>,
    last: u64,
}
impl Client {
    fn sample(&mut self, at: u64, band: String, pair: Option<(u64, u64)>, elapsed: u64) {
        self.kbps = None;
        if let (Some((a, b)), Some((c, d))) = (self.base, pair) {
            if self.online
                && self.band == band
                && c >= a
                && d >= b
                && (1..=30000).contains(&elapsed)
            {
                self.down = self.down.saturating_add(c - a);
                self.up = self.up.saturating_add(d - b);
                self.kbps = Some([
                    (c - a).saturating_mul(8) / elapsed,
                    (d - b).saturating_mul(8) / elapsed,
                ]);
            }
        }
        self.base = pair;
        self.last = at;
        self.online = true;
        self.band = band;
    }
}
#[derive(Default)]
struct Stats {
    clients: BTreeMap<String, Client>,
    signal: VecDeque<Value>,
    days: BTreeMap<u64, u64>,
    hardware: Value,
    events: VecDeque<Value>,
    last_sample: Option<Instant>,
    caps_ok: Option<bool>,
    neighbors: Value,
    thermal: [Option<u64>; 4],
}
#[derive(Default)]
struct Monitor {
    config: Config,
    stats: Stats,
}
fn state() -> &'static Mutex<Monitor> {
    static S: OnceLock<Mutex<Monitor>> = OnceLock::new();
    S.get_or_init(|| {
        let m = Monitor {
            config: fs::read(FILE)
                .ok()
                .and_then(|v| serde_json::from_slice(&v).ok())
                .filter(Config::valid)
                .unwrap_or_default(),
            stats: Stats {
                days: fs::read(HISTORY)
                    .ok()
                    .and_then(|v| serde_json::from_slice(&v).ok())
                    .unwrap_or_default(),
                ..Stats::default()
            },
        };
        Mutex::new(m)
    })
}
fn now() -> u64 {
    crate::clock_sync::utc().unwrap_or(0)
}

// Keep the high-water mark of each switch edge over agent restarts and the
// repeated hour at DST fall-back. Never replay missed events on startup.
const EDGES: &str = "/data/local/tmp/openui-timer-edges.json";
#[derive(Clone, Default, Serialize, Deserialize)]
struct Edges([[u64; 2]; 2]);
impl Edges {
    fn take(&mut self, slot: usize, on: bool, local: u64) -> bool {
        let seen = &mut self.0[slot][usize::from(on)];
        if *seen >= local {
            return false;
        }
        *seen = local;
        true
    }
    fn reserve(&mut self, slot: usize, on: bool, local: u64) -> bool {
        if !self.take(slot, on, local) {
            return false;
        }
        // Do not risk a duplicate shutdown if the partition is full. Still
        // allow a scheduled recovery to turn connectivity back on.
        storage::atomic_write(Path::new(EDGES), &serde_json::to_vec(self).unwrap()).is_ok() || on
    }
}
fn fail(code: u16, s: &str) -> Response {
    (code, json!({"ok":false,"error":s}))
}
pub fn rates(mac: &str) -> Option<[u64; 2]> {
    let m = state().lock().unwrap();
    if m.stats.last_sample?.elapsed().as_secs() > 15 {
        return None;
    }
    m.stats.clients.get(mac)?.kbps
}
pub fn get() -> Response {
    let ts = now();
    let region = crate::clock_sync::region();
    let m = state().lock().unwrap();
    let s = &m.stats;
    (
        200,
        json!({"ok":true,"data":{
            "config":m.config, "now":ts, "device_zone":region,
            "schedule_minute":m.config.civil_minute(ts).map(|m|m%1440),
            "clients":s.clients, "signal":s.signal, "days":s.days,
            "hardware":s.hardware, "events":s.events, "caps_ok":s.caps_ok,
            "neighbors":s.neighbors, "thermal":s.thermal,
            "stale":s.last_sample.is_none_or(|t|t.elapsed().as_secs()>25)
        }}),
    )
}
static EDIT: Mutex<()> = Mutex::new(());
pub fn update(body: &[u8]) -> Response {
    let Ok(mut next) = serde_json::from_slice::<Config>(body) else {
        return fail(400, "Invalid schedule or limit");
    };
    if !next.valid() {
        return fail(400, "Out of range");
    }
    let _guard = EDIT.lock().unwrap();
    let old = {
        let m = state().lock().unwrap();
        if next.revision != m.config.revision {
            return fail(409, "Settings changed; refresh first");
        }
        if next.caps.keys().any(|k| {
            !m.config.caps.contains_key(k) && !m.stats.clients.get(k).is_some_and(|c| c.online)
        }) {
            return fail(409, "Client is no longer connected");
        }
        m.config.clone()
    };
    next.revision = old.revision.wrapping_add(1);
    let changed = next.caps != old.caps;
    if changed && !caps::apply(&next.caps) {
        return fail(503, "Could not apply forwarding limits");
    }
    if storage::atomic_write(Path::new(FILE), &serde_json::to_vec(&next).unwrap()).is_err() {
        if changed {
            caps::apply(&old.caps);
        }
        return fail(500, "Save failed");
    }
    {
        let mut m = state().lock().unwrap();
        m.config = next;
        if changed {
            m.stats.caps_ok = Some(true);
        }
    }
    get()
}
fn signal(v: &Value, ts: u64) -> Value {
    if matches!(
        v["service"].as_str(),
        Some("pin" | "puk" | "limited" | "search" | "absent")
    ) {
        return json!([ts, null, null]);
    }
    let number = |field: &str| {
        v[field]
            .as_f64()
            .or_else(|| v[field].as_str()?.trim().parse::<f64>().ok())
            .filter(|x| x.is_finite())
    };
    for (rat, rsrp, sinr, band, pci) in [
        (
            "NR",
            "nr5g_rsrp",
            "nr5g_snr",
            "nr5g_action_band",
            "nr5g_pci",
        ),
        ("LTE", "lte_rsrp", "lte_snr", "wan_active_band", "lte_pci"),
    ] {
        if let Some(db) =
            number(rsrp).filter(|x| (-160.0..=-20.0).contains(x) && v["sim_absent"] != true)
        {
            return json!([
                ts,
                db,
                number(sinr).filter(|x| (-40.0..=80.0).contains(x)),
                rat,
                v[band],
                v[pci]
            ]);
        }
    }
    json!([ts, null, null])
}
// CPU, cellular modem, board (warmest valid probe in each group), battery.
// Discover by name; sensor numbering differs across firmware revisions.
fn thermal() -> [Option<u64>; 4] {
    static ZONES: OnceLock<Vec<(usize, std::path::PathBuf)>> = OnceLock::new();
    let zones = ZONES.get_or_init(|| {
        fs::read_dir("/sys/class/thermal")
            .into_iter()
            .flatten()
            .flatten()
            .filter_map(|entry| {
                if !entry.file_name().to_str()?.starts_with("thermal_zone") {
                    return None;
                }
                let name = fs::read_to_string(entry.path().join("type")).ok()?;
                let i = ["cpuss-", "mdmss-", "sys-therm-", "battery"]
                    .iter()
                    .position(|prefix| name.trim().starts_with(prefix))?;
                Some((i, entry.path().join("temp")))
            })
            .collect()
    });
    let mut values = [None; 4];
    for (i, path) in zones {
        if let Some(mc) = fs::read_to_string(path)
            .ok()
            .and_then(|v| v.trim().parse::<u64>().ok())
            .filter(|&v| v > 0 && v <= 130000)
        {
            values[*i] = values[*i].max(Some((mc + 50) / 100));
        }
    }
    values
}
pub fn panel(epoch: u64) -> String {
    let m = state().lock().unwrap();
    let s = &m.stats;
    let fresh = s.last_sample.is_some_and(|t| t.elapsed().as_secs() < 30);
    let days = (0..7)
        .rev()
        .map(|i| s.days.get(&(epoch / 86400).saturating_sub(i)).copied());
    let scheduled = m.config.wifi.is_some() || m.config.mobile.is_some();
    let push = crate::alerts::status().1["data"]["enabled"] == true;
    s.thermal
        .into_iter()
        .map(|t| t.filter(|_| fresh))
        .chain(days)
        .chain([Some(u64::from(scheduled)), Some(u64::from(push))])
        .map(|v| v.map_or_else(|| "-".to_owned(), |n| n.to_string()))
        .collect::<Vec<_>>()
        .join("\t")
}
fn sample(app: &AppState, tick: u64) {
    let ts = now();
    let rows = network_ext::stations();
    let radio = tick.is_multiple_of(3).then(|| read_radio(&app.radio));
    let daily = app.speed.active().today_bytes;
    let hardware = tick.is_multiple_of(6).then(controls::read);
    let temperatures = tick.is_multiple_of(3).then(thermal);
    let mut m = state().lock().unwrap();
    let s = &mut m.stats;
    let elapsed = s
        .last_sample
        .replace(Instant::now())
        .map_or(0, |t| t.elapsed().as_millis() as u64);
    for (mac, c) in &mut s.clients {
        if !rows.iter().any(|r| &r.0 == mac) {
            c.online = false;
            c.base = None;
            c.kbps = None;
        }
    }
    for (mac, band, pair) in rows {
        if caps::mac_ok(&mac) {
            s.clients
                .entry(mac)
                .or_default()
                .sample(ts, band, pair, elapsed);
        }
    }
    while s.clients.len() > 128 {
        let Some(key) = s
            .clients
            .iter()
            .filter(|(_, c)| !c.online)
            .min_by_key(|(_, c)| c.last)
            .map(|(k, _)| k.clone())
        else {
            break;
        };
        s.clients.remove(&key);
    }
    if let Some(r) = radio {
        let v = r
            .value
            .filter(|_| !r.freshness.stale)
            .unwrap_or(Value::Null);
        if !v.is_null() {
            crate::clock_sync::observe(&v);
        }
        if ts != 0 {
            s.signal.push_back(signal(&v, ts));
            if s.signal.len() > 240 {
                s.signal.pop_front();
            }
        }
        s.neighbors = json!({"LTE":v["lte_neighbor_cell"],"NR":v["nr_neighbor_cell"]});
    }
    if let Some(t) = temperatures {
        s.thermal = t;
    }
    if let Some(h) = hardware {
        s.hardware = h;
    }
    if let Some(bytes) = daily.filter(|_| ts >= 1700000000) {
        let day = ts / 86400;
        let new_day = !s.days.contains_key(&day);
        s.days.insert(day, bytes);
        s.days.retain(|&d, _| d <= day && day - d < 7);
        if new_day || tick.is_multiple_of(180) {
            let b = serde_json::to_vec(&s.days).unwrap();
            drop(m);
            let _ = storage::atomic_write(Path::new(HISTORY), &b);
        }
    }
}
pub fn start(app: Arc<AppState>) {
    thread::spawn(move || {
        let mut last = None;
        let mut edges = fs::read(EDGES)
            .ok()
            .and_then(|b| serde_json::from_slice::<Edges>(&b).ok())
            .unwrap_or_default();
        let mut tick = 0u64;
        loop {
            sample(&app, tick);
            {
                let _guard = EDIT.lock().unwrap();
                let cfg = state().lock().unwrap().config.clone();
                if !cfg.caps.is_empty() && tick.is_multiple_of(3) {
                    let ok = caps::apply(&cfg.caps);
                    state().lock().unwrap().stats.caps_ok = Some(ok);
                }
                let ts = now();
                let minute = ts / 60;
                if let Some(civil) = cfg.civil_minute(ts).filter(|_| last != Some(minute)) {
                    let local = (civil % 1440) as u16;
                    for (slot, (target, timer)) in [("wifi", cfg.wifi), ("mobile", cfg.mobile)]
                        .into_iter()
                        .enumerate()
                    {
                        if let Some(on) = timer.and_then(|t| t.event(local)) {
                            if !edges.reserve(slot, on, civil) {
                                continue;
                            }
                            let ok = controls::switch(&app, target, on);
                            let mut m = state().lock().unwrap();
                            let offset = civil as i64 - minute as i64;
                            m.stats
                                .events
                                .push_front(json!([ts, target, on, ok, offset]));
                            m.stats.events.truncate(12);
                        }
                    }
                    last = Some(minute);
                }
            }
            tick += 1;
            thread::sleep(Duration::from_secs(5));
        }
    });
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn schedules_are_pinned_and_never_replay_the_repeated_hour() {
        let legacy: Config = serde_json::from_value(
            json!({"revision":3,"offset":-300,"wifi":null,"mobile":null,"caps":{}}),
        )
        .unwrap();
        assert_eq!(legacy.civil_minute(0), None);
        let zone = Config {
            zone: Some("America/Detroit".into()),
            ..legacy.clone()
        };
        let utc = |s: &str| s.parse::<jiff::Timestamp>().unwrap().as_second() as u64;
        let civil = |s: &str| zone.civil_minute(utc(s)).unwrap();
        assert_eq!(civil("2026-03-08T06:59:00Z") % 1440, 119);
        assert_eq!(civil("2026-03-08T07:00:00Z") % 1440, 180);
        assert_eq!(
            legacy.civil_minute(utc("2026-03-08T07:00:00Z")).unwrap() % 1440,
            120
        );
        let mut e = Edges::default();
        assert!(e.take(0, false, civil("2026-11-01T05:30:00Z")));
        let mut restored: Edges = serde_json::from_slice(&serde_json::to_vec(&e).unwrap()).unwrap();
        let again = civil("2026-11-01T06:30:00Z");
        assert!(!restored.take(0, false, again));
        assert!(restored.take(0, true, again));
        assert!(restored.take(1, false, again));
        assert!(restored.take(0, false, again + 1440));
    }
    #[test]
    fn wrap_timer_and_counters() {
        let t = Timer { off: 1380, on: 420 };
        assert!(t.valid());
        assert_eq!(t.event(420), Some(true));
        assert_eq!(t.event(0), None);
        assert!(!Timer { off: 1439, on: 1 }.valid());
        let mut c = Client::default();
        for (v, b) in [(100, "5"), (1100, "5"), (10, "5"), (100, "2.4")] {
            c.sample(1, b.into(), Some((v, 5)), 1000);
        }
        assert_eq!(c.down, 1000);
        assert!(c.kbps.is_none());
        assert_eq!(
            signal(&json!({"nr5g_rsrp":"0","lte_rsrp":-90}), 1)[3],
            "LTE"
        );
    }
}
