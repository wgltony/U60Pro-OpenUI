//! Independent Guest Wi-Fi (`guest_2g`/`wlan1` & `guest_5g`/`wlan3`) with
//! LAN/router isolation via dedicated nftables table, unified bandwidth limit,
//! and automatic disable timer.
use crate::{
    process::BoundedCommand,
    storage, ubus,
    uci_transaction::{self, Change},
};
use serde::{Deserialize, Serialize};
use serde_json::{json, Value};
use std::{
    fs,
    path::Path,
    process::Command,
    sync::{Mutex, OnceLock},
    thread,
    time::{Duration, SystemTime, UNIX_EPOCH},
};

const FILE: &str = "/data/local/tmp/openui-guest-wifi.json";

#[derive(Clone, Debug, Default, Serialize, Deserialize)]
struct GuestPolicy {
    #[serde(default)]
    isolate_lan: bool,
    #[serde(default)]
    limit_mbps: u16, // 0 = unlimited, 1..=500
    #[serde(default)]
    duration_mins: u16, // 0 = no timer, 15..=1440
    #[serde(default)]
    expires_at: u64, // unix epoch seconds; 0 = none
}

fn state() -> &'static Mutex<GuestPolicy> {
    static STATE: OnceLock<Mutex<GuestPolicy>> = OnceLock::new();
    STATE.get_or_init(|| {
        Mutex::new(
            fs::read(FILE)
                .ok()
                .and_then(|b| serde_json::from_slice::<GuestPolicy>(&b).ok())
                .unwrap_or_default(),
        )
    })
}

fn save_policy(p: &GuestPolicy) -> std::io::Result<()> {
    storage::atomic_write(Path::new(FILE), &serde_json::to_vec(p)?)
}

fn now_epoch() -> u64 {
    SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .unwrap_or_default()
        .as_secs()
}

fn station_count(iface: &str) -> u64 {
    let Ok(out) = Command::new("iw")
        .args([iface, "station", "dump"])
        .bounded_output()
    else {
        return 0;
    };
    String::from_utf8_lossy(&out.stdout)
        .lines()
        .filter(|l| l.trim_start().starts_with("Station "))
        .count() as u64
}

mod filter;

fn secured(cfg: &std::collections::HashMap<String, String>, band: &str) -> bool {
    let key = cfg
        .get(&format!("guest_{band}.key"))
        .map(String::as_str)
        .unwrap_or_default();
    cfg.get(&format!("guest_{band}.encryption"))
        .is_some_and(|e| {
            matches!(
                e.split('+').next(),
                Some("psk2" | "sae-mixed" | "psk3-mixed" | "sae" | "psk3")
            )
        })
        && (8..=63).contains(&key.len())
}
pub fn panel_summary() -> (bool, u32, String) {
    let cfg = ubus::uci_show("wireless");
    let on_2g = cfg.get("guest_2g.disabled").is_some_and(|v| v == "0");
    let on_5g = cfg.get("guest_5g.disabled").is_some_and(|v| v == "0");
    let enabled = on_2g || on_5g;
    let ssid = cfg
        .get("guest_2g.ssid")
        .or_else(|| cfg.get("guest_5g.ssid"))
        .cloned()
        .unwrap_or_default();
    let p = state().lock().unwrap().clone();
    let rem = if enabled && p.expires_at > 0 {
        p.expires_at.saturating_sub(now_epoch()) as u32
    } else {
        0
    };
    (enabled, rem, ssid)
}

pub fn get() -> (u16, Value) {
    let cfg = ubus::uci_show("wireless");
    let supported = cfg.contains_key("guest_2g.ssid") || cfg.contains_key("guest_5g.ssid");
    let band_2g = cfg.get("guest_2g.disabled").is_some_and(|v| v == "0");
    let band_5g = cfg.get("guest_5g.disabled").is_some_and(|v| v == "0");
    let enabled = band_2g || band_5g;
    let ssid = cfg
        .get("guest_2g.ssid")
        .filter(|s| !s.is_empty())
        .or_else(|| cfg.get("guest_5g.ssid"))
        .cloned()
        .unwrap_or_default();
    let encryption = cfg
        .get("guest_2g.encryption")
        .or_else(|| cfg.get("guest_5g.encryption"))
        .cloned()
        .unwrap_or_else(|| "none".into());
    let has_password = secured(&cfg, "2g") && secured(&cfg, "5g");
    let isolate_uci = cfg.get("guest_2g.isolate").is_some_and(|v| v == "1");
    let p = state().lock().unwrap().clone();
    let remaining_secs = if enabled && p.expires_at > 0 {
        p.expires_at.saturating_sub(now_epoch())
    } else {
        0
    };
    let clients = if enabled {
        station_count("wlan1") + station_count("wlan3")
    } else {
        0
    };
    (
        200,
        json!({
            "ok": true,
            "data": {
                "supported": supported,
                "enabled": enabled,
                "band_2g": band_2g,
                "band_5g": band_5g,
                "ssid": ssid,
                "security": encryption,
                "has_password": has_password,
                "broadcasting": (band_2g && crate::wifi::ap_up("wlan1")) || (band_5g && crate::wifi::ap_up("wlan3")),
                "isolate": p.isolate_lan || isolate_uci,
                "limit_mbps": p.limit_mbps,
                "duration_mins": p.duration_mins,
                "remaining_secs": remaining_secs,
                "clients": clients,
            }
        }),
    )
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct GuestUpdate {
    enabled: Option<bool>,
    ssid: Option<String>,
    /// Omit to reuse a stored protected network. Never silently start an open AP.
    password: Option<String>,
    band_2g: Option<bool>,
    band_5g: Option<bool>,
    isolate: Option<bool>,
    limit_mbps: Option<u16>,
    duration_mins: Option<u16>,
}

fn uci_change(
    cur: &std::collections::HashMap<String, String>,
    section_opt: &str,
    after: &str,
) -> Change {
    Change {
        key: format!("wireless.{section_opt}"),
        before: cur.get(section_opt).cloned().unwrap_or_default(),
        after: after.to_string(),
    }
}

fn disable_guest_radios() -> Result<(), String> {
    let cur = ubus::uci_show("wireless");
    let changes = vec![
        uci_change(&cur, "guest_2g.disabled", "1"),
        uci_change(&cur, "guest_5g.disabled", "1"),
    ];
    uci_transaction::apply(&changes)?;
    filter::protect(false);
    filter::police(0);
    Ok(())
}

pub fn update(body: &[u8]) -> (u16, Value) {
    let Ok(u) = serde_json::from_slice::<GuestUpdate>(body) else {
        return (
            400,
            json!({"ok":false,"error":"Invalid guest Wi-Fi settings"}),
        );
    };
    if let Some(ref s) = u.ssid {
        if s.is_empty() || s.len() > 32 || s.chars().any(char::is_control) {
            return (
                400,
                json!({"ok":false,"error":"Guest SSID must be 1–32 printable characters"}),
            );
        }
    }
    if let Some(ref p) = u.password {
        if !(8..=63).contains(&p.len()) || !p.bytes().all(|b| (32..=126).contains(&b)) {
            return (
                400,
                json!({"ok":false,"error":"Guest password must be 8–63 printable ASCII characters"}),
            );
        }
    }
    if let Some(l) = u.limit_mbps {
        if l > 500 {
            return (
                400,
                json!({"ok":false,"error":"Guest bandwidth limit must be 0–500 Mbps"}),
            );
        }
    }
    if let Some(d) = u.duration_mins {
        if d != 0 && !(15..=1440).contains(&d) {
            return (
                400,
                json!({"ok":false,"error":"Duration must be 0 (unlimited) or 15–1440 minutes"}),
            );
        }
    }

    let _guard = uci_transaction::WIFI_CHANGE.lock().unwrap();
    let cur_uci = ubus::uci_show("wireless");
    if !cur_uci.contains_key("guest_2g.ssid") && !cur_uci.contains_key("guest_5g.ssid") {
        return (
            503,
            json!({"ok":false,"error":"Guest Wi-Fi is not supported on this firmware"}),
        );
    }

    let cur_2g = cur_uci.get("guest_2g.disabled").is_some_and(|v| v == "0");
    let cur_5g = cur_uci.get("guest_5g.disabled").is_some_and(|v| v == "0");
    let radio5_off = cur_uci.get("wifi1.disabled").is_some_and(|v| v == "1");

    let (want_enabled, want_2g, want_5g) = match u.enabled {
        Some(false) => (false, false, false),
        Some(true) => {
            let b2 = u.band_2g.unwrap_or(true);
            let b5 = u.band_5g.unwrap_or(!radio5_off);
            if !b2 && !b5 {
                return (400, json!({"ok":false,"error":"Select a guest band"}));
            }
            (true, b2, b5)
        }
        None => {
            let b2 = u.band_2g.unwrap_or(cur_2g);
            let b5 = u.band_5g.unwrap_or(cur_5g);
            (b2 || b5, b2, b5)
        }
    };

    if want_enabled
        && u.password.is_none()
        && ((want_2g && !secured(&cur_uci, "2g")) || (want_5g && !secured(&cur_uci, "5g")))
    {
        return (
            400,
            json!({"ok":false,"error":"Set a guest password before enabling Wi-Fi"}),
        );
    }
    if want_enabled
        && ((!cur_2g && want_2g && !crate::wifi::ap_up("wlan0"))
            || (!cur_5g && want_5g && !crate::wifi::ap_up("wlan2")))
    {
        return (
            409,
            json!({"ok":false,"error":"Selected band is not broadcasting"}),
        );
    }
    let old = state().lock().unwrap().clone();
    let mut policy = old.clone();
    if let Some(iso) = u.isolate {
        policy.isolate_lan = iso;
    } else if want_enabled && !cur_2g && !cur_5g {
        // Default to isolated when turning guest Wi-Fi on for the first time.
        policy.isolate_lan = true;
    }
    if let Some(lim) = u.limit_mbps {
        policy.limit_mbps = lim;
    }
    if let Some(dur) = u.duration_mins {
        policy.duration_mins = dur;
    }
    policy.expires_at = if want_enabled && policy.duration_mins > 0 {
        now_epoch() + u64::from(policy.duration_mins) * 60
    } else {
        0
    };

    let mut changes = vec![
        uci_change(
            &cur_uci,
            "guest_2g.disabled",
            if want_2g { "0" } else { "1" },
        ),
        uci_change(
            &cur_uci,
            "guest_5g.disabled",
            if want_5g { "0" } else { "1" },
        ),
        uci_change(
            &cur_uci,
            "guest_2g.isolate",
            if policy.isolate_lan { "1" } else { "0" },
        ),
        uci_change(
            &cur_uci,
            "guest_5g.isolate",
            if policy.isolate_lan { "1" } else { "0" },
        ),
    ];
    if let Some(ref ssid) = u.ssid {
        changes.push(uci_change(&cur_uci, "guest_2g.ssid", ssid));
        changes.push(uci_change(&cur_uci, "guest_5g.ssid", ssid));
    }
    if let Some(ref pw) = u.password {
        for band in ["2g", "5g"] {
            changes.push(uci_change(
                &cur_uci,
                &format!("guest_{band}.encryption"),
                "psk2",
            ));
            changes.push(uci_change(&cur_uci, &format!("guest_{band}.key"), pw));
        }
    }
    changes.retain(|c| c.after != c.before);
    let restore = || {
        filter::protect((cur_2g || cur_5g) && old.isolate_lan);
        filter::police(if cur_2g || cur_5g { old.limit_mbps } else { 0 });
    };
    // Install protections before the first beacon. Keep old rules through shutdown.
    if want_enabled && (!filter::protect(policy.isolate_lan) || !filter::police(policy.limit_mbps))
    {
        restore();
        return (
            503,
            json!({"ok":false,"error":"Cannot apply guest protection"}),
        );
    }
    if save_policy(&policy).is_err() {
        restore();
        return (503, json!({"ok":false,"error":"Cannot save guest policy"}));
    }
    if let Err(e) = uci_transaction::apply(&changes) {
        let _ = save_policy(&old);
        restore();
        return (
            503,
            json!({"ok":false,"error":format!("Guest Wi-Fi update failed: {e}")}),
        );
    }
    *state().lock().unwrap() = policy;
    if !want_enabled {
        filter::protect(false);
        filter::police(0);
    }
    get()
}

pub fn toggle_panel(enable: bool) -> Result<(), String> {
    let mut body = json!({
        "enabled": enable,
        "isolate": true,
        "duration_mins": if enable { 120 } else { 0 }
    });
    if enable {
        let cfg = ubus::uci_show("wireless");
        body["band_2g"] = json!(crate::wifi::ap_up("wlan0"));
        body["band_5g"] = json!(crate::wifi::ap_up("wlan2"));
        if !secured(&cfg, "2g") || !secured(&cfg, "5g") {
            use std::io::Read;
            let mut secret = [0u8; 12];
            fs::File::open("/dev/urandom")
                .and_then(|mut f| f.read_exact(&mut secret))
                .map_err(|_| "Guest key unavailable")?;
            body["password"] = json!(secret
                .iter()
                .map(|v| format!("{v:02x}"))
                .collect::<String>());
        }
    }
    let (code, val) = update(body.to_string().as_bytes());
    if code == 200 {
        Ok(())
    } else {
        Err(val["error"].as_str().unwrap_or("Guest Wi-Fi failed").into())
    }
}

pub fn start() {
    thread::spawn(|| {
        let mut last_guard = None;
        loop {
            let mut delay = 15;
            {
                let _guard = uci_transaction::WIFI_CHANGE.lock().unwrap();
                let (enabled, _, _) = panel_summary();
                let p = state().lock().unwrap().clone();
                if enabled {
                    let expired = p.expires_at != 0 && now_epoch() >= p.expires_at;
                    let refresh =
                        last_guard.is_none_or(|t: std::time::Instant| t.elapsed().as_secs() >= 30);
                    let failed = !expired
                        && ((refresh && p.isolate_lan && !filter::protect(true))
                            || (p.limit_mbps > 0 && !filter::police(p.limit_mbps)));
                    if expired || failed {
                        if disable_guest_radios().is_ok() {
                            let mut policy = state().lock().unwrap();
                            policy.expires_at = 0;
                            let _ = save_policy(&policy);
                        }
                        last_guard = None;
                    } else {
                        if refresh {
                            last_guard = Some(std::time::Instant::now());
                        }
                        if p.limit_mbps > 0 {
                            delay = 5;
                        }
                    }
                } else {
                    last_guard = None;
                }
            }
            thread::sleep(Duration::from_secs(delay));
        }
    });
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn open_with_stale_key_is_not_protected() {
        let mut cfg = std::collections::HashMap::from([
            ("guest_2g.key".into(), "test-only-key".into()),
            ("guest_2g.encryption".into(), "none".into()),
        ]);
        assert!(!secured(&cfg, "2g"));
        cfg.insert("guest_2g.encryption".into(), "psk2".into());
        assert!(secured(&cfg, "2g"));
        assert_eq!(update(br#"{"password":""}"#).0, 400);
    }
}
