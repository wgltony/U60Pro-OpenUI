//! Civil time follows the physical uplink, not the administrator's browser,
//! selected VPN exit, SIM home country, or the firmware's static timezone index.
//! Only a region/offset is persisted. Location hints never set CLOCK_REALTIME.
use super::{boot_seconds, utc};
use crate::{storage, ubus, wifi_uplink};
use jiff::{tz::TimeZone, Timestamp};
use serde::{Deserialize, Serialize};
use serde_json::{json, Value};
use std::{
    fs,
    path::Path,
    process::Command,
    sync::{Mutex, OnceLock},
    thread,
    time::Duration,
};

const FILE: &str = "/data/local/tmp/openui-zone.json";
const REFRESH: u64 = 6 * 3600;

pub fn valid_zone(name: &str) -> bool {
    (name == "UTC" || name.contains('/'))
        && name.len() <= 64
        && name
            .bytes()
            .all(|c| c.is_ascii_alphanumeric() || b"_/-+".contains(&c))
        && TimeZone::get(name).is_ok()
}
pub fn offset(name: &str, utc: u64) -> Option<i16> {
    let instant = Timestamp::from_second(i64::try_from(utc).ok()?).ok()?;
    Some((TimeZone::get(name).ok()?.to_offset(instant).seconds() / 60) as i16)
}

#[derive(Clone, Copy, Debug, Default, PartialEq, Eq, Deserialize, Serialize)]
#[serde(rename_all = "snake_case")]
enum Mode {
    #[default]
    Auto,
    Region,
    Fixed,
}
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq, Deserialize, Serialize)]
#[serde(rename_all = "snake_case")]
enum Source {
    #[default]
    Unknown,
    Network,
    Carrier,
    Ip,
    Manual,
    Legacy,
}
#[derive(Clone, Debug, Default, PartialEq, Eq, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
pub(super) struct Settings {
    revision: u32,
    mode: Mode,
    zone: Option<String>,
    offset: i16,
    source: Source,
}
impl Settings {
    fn legacy(shift: i16) -> Self {
        if shift == 0 {
            return Self::default();
        }
        Self {
            mode: Mode::Fixed,
            source: Source::Legacy,
            offset: shift,
            ..Self::default()
        }
    }
    fn valid(&self) -> bool {
        (-840..=840).contains(&self.offset)
            && self.zone.as_deref().is_none_or(valid_zone)
            && match self.mode {
                Mode::Auto => true,
                Mode::Region => self.zone.is_some(),
                Mode::Fixed => self.zone.is_none(),
            }
    }
    pub(super) fn minutes(&self, utc: u64) -> Option<i16> {
        if self.source == Source::Unknown {
            return None;
        }
        match &self.zone {
            Some(z) => offset(z, utc),
            None => Some(self.offset),
        }
    }
    fn save(&self) -> bool {
        storage::atomic_write(Path::new(FILE), &serde_json::to_vec(self).unwrap()).is_ok()
    }
}
#[derive(Default, Clone, Serialize)]
struct Diagnosis {
    uplink: Option<&'static str>,
    carrier: Option<i16>,
    ip_zone: Option<String>,
    conflict: bool,
    pending: bool,
    checking: bool,
    save_failed: bool,
}
#[derive(Default)]
struct State {
    settings: Settings,
    info: Diagnosis,
}
fn state() -> &'static Mutex<State> {
    static S: OnceLock<Mutex<State>> = OnceLock::new();
    S.get_or_init(|| {
        let settings = fs::read(FILE)
            .ok()
            .and_then(|b| serde_json::from_slice(&b).ok())
            .filter(Settings::valid)
            .unwrap_or_else(|| Settings::legacy(crate::orbit::current().clock_shift_minutes));
        Mutex::new(State {
            settings,
            ..State::default()
        })
    })
}
pub(super) fn snapshot() -> (Settings, Value) {
    let s = state().lock().unwrap();
    (s.settings.clone(), json!(s.info))
}
/// Only suggest this city for *new* schedules. Their saved region never follows roaming.
pub fn region() -> Option<String> {
    state().lock().unwrap().settings.zone.clone()
}
pub fn local_epoch(utc: u64) -> Option<u64> {
    if !super::plausible(utc) {
        return None;
    }
    let shift = state().lock().unwrap().settings.minutes(utc)?;
    utc.checked_add_signed(i64::from(shift) * 60)
}
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct Edit {
    revision: u32,
    mode: Mode,
    zone: Option<String>,
    #[serde(default)]
    offset: i16,
}
fn change(old: &Settings, edit: Edit) -> Result<Settings, u16> {
    if old.revision != edit.revision {
        return Err(409);
    }
    let mut next = if edit.mode == Mode::Auto {
        // Hold the last working value through a tunnel, captive login or outage.
        Settings {
            mode: Mode::Auto,
            ..old.clone()
        }
    } else {
        Settings {
            revision: old.revision,
            mode: edit.mode,
            zone: edit.zone,
            offset: edit.offset,
            source: Source::Manual,
        }
    };
    if !next.valid() {
        return Err(400);
    }
    next.revision = old.revision.wrapping_add(1);
    Ok(next)
}
pub fn configure(body: &[u8]) -> (u16, Value) {
    let mut s = state().lock().unwrap();
    let next = serde_json::from_slice(body)
        .map_err(|_| 400u16)
        .and_then(|e| change(&s.settings, e));
    let next = match next {
        Ok(n) => n,
        Err(409) => {
            return (
                409,
                json!({"ok":false,"error":"Settings changed; refresh first"}),
            )
        }
        Err(_) => return (400, json!({"ok":false,"error":"Invalid time zone"})),
    };
    if !next.save() {
        return (500, json!({"ok":false,"error":"Save failed"}));
    }
    s.settings = next;
    s.info = Diagnosis::default();
    drop(s);
    super::status()
}

// B31 reports e.g. '-5.' over nwinfo and '-5.00' over zwrt_sntp. Reject
// ambiguous strings instead of parsing only the hour in half/quarter regions.
fn parse_nitz(text: &str) -> Option<i16> {
    let s = text.trim();
    let raw = s.strip_prefix(['-', '+']).unwrap_or(s);
    let (hours, frac) = raw.split_once(['.', ':']).unwrap_or((raw, ""));
    if hours.len() > 2 || !hours.bytes().all(|b| b.is_ascii_digit()) {
        return None;
    }
    let m = match frac {
        "" | "0" | "00" => 0,
        "15" | "25" => 15,
        "30" | "5" | "50" => 30,
        "45" | "75" => 45,
        _ => return None,
    };
    let min = hours.parse::<i16>().ok()? * 60 + m;
    let min = if s.starts_with('-') { -min } else { min };
    (-720..=840).contains(&min).then_some(min)
}
fn carrier(v: &Value) -> Option<i16> {
    if !matches!(
        v["service"].as_str(),
        Some("online" | "offline" | "disabled")
    ) || v["sim_status"] != "ready"
        || !(v["nitz_sync_flag"] == 1 || v["nitz_sync_flag"] == "1")
    {
        return None;
    }
    parse_nitz(v["nitz_timezone"].as_str()?)
}
#[derive(Clone, Copy, Default, PartialEq, Eq)]
struct Radio {
    online: bool,
    hint: Option<i16>,
    serving: (u64, u64),
}
static SIGNAL: Mutex<Option<(u64, Radio)>> = Mutex::new(None);
// Reuse the existing 15 s reads; never poll SIM identifiers for a time zone.
pub fn observe(v: &Value) {
    let r = Radio {
        online: v["service"] == "online",
        hint: carrier(v),
        serving: (
            v["rmcc"].as_u64().unwrap_or(0),
            v["rmnc"].as_u64().unwrap_or(0),
        ),
    };
    *SIGNAL.lock().unwrap() = Some((boot_seconds(), r));
}
#[derive(Clone, Copy, PartialEq, Eq)]
struct Network {
    iface: &'static str,
    session: u64,
    radio: Radio,
}
fn network() -> Option<Network> {
    let now = boot_seconds();
    let radio = SIGNAL
        .lock()
        .unwrap()
        .filter(|(at, _)| now.saturating_sub(*at) < 50)
        .map(|(_, r)| r)?;
    if let Some((iface, session)) = wifi_uplink::clock_link() {
        return Some(Network {
            iface,
            session,
            radio,
        });
    }
    if !radio.online {
        return None;
    }
    // Detect even a short reconnect between polls; use netifd uptime, not a
    // stored IP. The address, SSID and SIM details never reach a location API.
    let w = ubus::call("network.interface.zte_wan", "status", None).ok()?;
    if w["up"] != true || w["l3_device"] != "rmnet_data0" {
        return None;
    }
    let session = w["uptime"]
        .as_u64()
        .map_or(0, |n| boot_seconds().saturating_sub(n));
    Some(Network {
        iface: "rmnet_data0",
        session,
        radio,
    })
}
impl Network {
    fn same(self, other: Self) -> bool {
        self.iface == other.iface
            && self.session.abs_diff(other.session) <= 3
            && self.radio == other.radio
    }
}

// Restrict responses to a single time-zone name. 'if!' fails closed if the
// physical device disappeared. No redirects, no ambient curlrc or proxy.
fn ip_zone(iface: &str, url: &str) -> Option<String> {
    let out = process_runner::output(
        Command::new("/usr/bin/curl").args([
            "-q",
            "-fsS",
            "--noproxy",
            "*",
            "--interface",
            &format!("if!{iface}"),
            "--cacert",
            "/etc/ssl/certs/ca-certificates.crt",
            "--connect-timeout",
            "3",
            "--max-time",
            "5",
            "--max-filesize",
            "2048",
            url,
        ]),
        None,
        Duration::from_secs(6),
        2048,
    )
    .ok()?;
    if !out.status.success() {
        return None;
    }
    let name = std::str::from_utf8(&out.stdout).ok()?.trim();
    let s = if name.starts_with('{') {
        let v: Value = serde_json::from_str(name).ok()?;
        if v["success"] != true {
            return None;
        }
        v["timezone"]["id"].as_str()?.to_owned()
    } else {
        name.to_owned()
    };
    (s.contains('/') && valid_zone(&s)).then_some(s)
}
const SITES: [&str; 3] = [
    "https://ipapi.co/timezone/",
    "https://ipinfo.io/timezone",
    "https://ipwho.is/?fields=success,timezone.id",
];
fn locate(net: Network, at: u64) -> Vec<String> {
    let mut votes = vec![];
    for url in SITES {
        if let Some(name) = ip_zone(net.iface, url) {
            let found = net
                .radio
                .hint
                .map_or_else(|| votes.contains(&name), |h| offset(&name, at) == Some(h));
            votes.push(name);
            if found {
                break;
            }
        }
    }
    votes
}

#[derive(Clone, Default)]
struct Watch {
    pending: Option<(Option<String>, i16, u64)>,
}
impl Watch {
    fn choose(
        &mut self,
        old: &Settings,
        info: &mut Diagnosis,
        votes: &[String],
        at: u64,
        boot: u64,
    ) -> Settings {
        let mut next = old.clone();
        let hint = info.carrier;
        let chosen = votes.iter().find(|z| match hint {
            Some(h) => offset(z, at) == Some(h),
            None => votes.iter().filter(|n| *n == *z).count() >= 2,
        });
        info.ip_zone = chosen.or_else(|| votes.first()).cloned();
        info.conflict =
            chosen.is_none() && !votes.is_empty() && (hint.is_some() || votes.len() > 1);
        info.pending = false;
        if let Some(name) = chosen {
            next.zone = Some(name.clone());
            next.offset = 0;
            next.source = if hint.is_some() {
                Source::Network
            } else {
                Source::Ip
            };
        } else if let Some(h) = hint.filter(|&h| {
            old.minutes(at).is_none() || (!info.conflict && old.minutes(at) != Some(h))
        }) {
            next.zone = None;
            next.offset = h;
            next.source = Source::Carrier;
        } else {
            // A wrong IP, a partial response or a slow portal must not erase
            // a confirmed zone or replace its DST rules with a bare offset.
            self.pending = None;
            return old.clone();
        }
        // No SIM on a hotel network, or carrier-only after a handover: confirm
        // the change a second time after a minute before moving a known clock.
        if next.source != Source::Network
            && old.minutes(at).is_some()
            && old.minutes(at) != next.minutes(at)
        {
            let first = self
                .pending
                .get_or_insert_with(|| (next.zone.clone(), next.offset, boot));
            if first.0 != next.zone || first.1 != next.offset {
                *first = (next.zone.clone(), next.offset, boot);
            }
            if boot.saturating_sub(first.2) < 60 {
                info.pending = true;
                return old.clone();
            }
        }
        self.pending = None;
        next
    }
}

#[cfg(test)]
mod tests;

pub(super) fn start() {
    thread::spawn(|| {
        let mut last: Option<Network> = None;
        let mut watch = Watch::default();
        let mut next = 0;
        let mut earliest = 0;
        let mut rev = None;
        loop {
            thread::sleep(Duration::from_secs(10));
            let old = state().lock().unwrap().settings.clone();
            if rev != Some(old.revision) {
                rev = Some(old.revision);
                last = None;
                watch = Watch::default();
            }
            if old.mode != Mode::Auto {
                continue;
            }
            let Some(at) = utc() else {
                continue;
            };
            let Some(net) = network() else {
                last = None;
                watch = Watch::default();
                state().lock().unwrap().info = Diagnosis::default();
                continue;
            };
            let boot = boot_seconds();
            if last.is_some_and(|l| l.same(net)) && boot < next {
                continue;
            }
            if boot < earliest {
                continue;
            }
            if last.is_none_or(|l| !l.same(net)) {
                watch = Watch::default();
            }
            earliest = boot + 60;
            let mut info = Diagnosis {
                carrier: net.radio.hint,
                uplink: Some(if net.iface == "rmnet_data0" {
                    "mobile"
                } else {
                    "relay"
                }),
                ..Diagnosis::default()
            };
            state().lock().unwrap().info = Diagnosis {
                checking: true,
                ..info.clone()
            };
            let votes = locate(net, at);
            // Discard a late answer if the uplink or the owner's choice changed.
            let same = network().is_some_and(|n| n.same(net));
            let mut s = state().lock().unwrap();
            s.info.checking = false;
            if !same || s.settings != old {
                last = None;
                continue;
            }
            let selected = watch.choose(&old, &mut info, &votes, at, boot);
            if old != selected {
                if selected.save() {
                    s.settings = selected;
                } else {
                    info.save_failed = true;
                }
            }
            last = Some(net);
            next = boot
                + if info.pending {
                    60
                } else if info.save_failed || votes.is_empty() {
                    300
                } else if info.conflict || (votes.len() < 2 && info.carrier.is_none()) {
                    900
                } else {
                    REFRESH
                };
            s.info = info;
        }
    });
}
