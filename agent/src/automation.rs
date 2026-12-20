//! Smart device automation: OTG powerbank floor, weak-net stall watchdog,
//! relay zero-mobile-leak guard, zero-client Wi-Fi power save, scene profiles,
//! and device event push triggers.
use crate::{
    alerts, cell,
    charge_policy::ChargeUpdate,
    clash, device_ext,
    handlers::{self, AppState},
    network_ext, orbit, screen_settings, storage, ubus, usb, wifi, wifi_uplink,
};
use serde::{Deserialize, Serialize};
use serde_json::{json, Value};
use std::{
    collections::HashSet,
    fs,
    net::{SocketAddr, TcpStream},
    path::Path,
    sync::{Arc, Mutex, OnceLock},
    thread,
    time::{Duration, Instant, SystemTime, UNIX_EPOCH},
};

const FILE: &str = "/data/local/tmp/openui-automation.json";
const KNOWN_CLIENTS_FILE: &str = "/data/local/tmp/openui-known-clients.json";

fn default_fail_threshold() -> u8 {
    3
}
fn default_cooldown_mins() -> u16 {
    10
}

#[derive(Clone, Debug, Serialize, Deserialize, PartialEq)]
pub struct AutomationConfig {
    /// 0 = disabled, otherwise 15..=80 (%). Stops OTG powerbank output at or below this floor.
    #[serde(default)]
    pub otg_floor_pct: u8,
    /// Enable cellular stall watchdog (lightweight TCP connect probe when rx is idle).
    #[serde(default)]
    pub watchdog_enabled: bool,
    #[serde(default = "default_fail_threshold")]
    pub watchdog_fail_threshold: u8,
    #[serde(default = "default_cooldown_mins")]
    pub watchdog_cooldown_mins: u16,
    /// Pause cellular data while Wi-Fi relay is enabled but offline (prevents mobile leak).
    #[serde(default)]
    pub relay_no_leak: bool,
    /// 0 = disabled, otherwise 5..=240 minutes with 0 clients before dropping Wi-Fi TX to 25%.
    #[serde(default)]
    pub idle_save_mins: u16,
    /// Last applied scene profile name ("commute" | "hotel" | "eco" | "desk"), if any.
    #[serde(default)]
    pub active_profile: Option<String>,
}

impl Default for AutomationConfig {
    fn default() -> Self {
        Self {
            otg_floor_pct: 0,
            watchdog_enabled: false,
            watchdog_fail_threshold: 3,
            watchdog_cooldown_mins: 10,
            relay_no_leak: false,
            idle_save_mins: 0,
            active_profile: None,
        }
    }
}

impl AutomationConfig {
    fn valid(&self) -> bool {
        (self.otg_floor_pct == 0 || (15..=80).contains(&self.otg_floor_pct))
            && (2..=10).contains(&self.watchdog_fail_threshold)
            && (2..=120).contains(&self.watchdog_cooldown_mins)
            && (self.idle_save_mins == 0 || (5..=240).contains(&self.idle_save_mins))
            && self
                .active_profile
                .as_deref()
                .is_none_or(|p| matches!(p, "commute" | "hotel" | "eco" | "desk"))
    }
}

#[derive(Default)]
struct Runtime {
    cfg: AutomationConfig,
    watchdog_fails: u8,
    watchdog_triggers: u32,
    watchdog_last_ts: u64,
    watchdog_last_instant: Option<Instant>,
    rx_idle_since: Option<Instant>,
    relay_mobile_paused: bool,
    relay_was_online: bool,
    idle_zero_since: Option<Instant>,
    idle_power_saving: bool,
    saved_tx_2g: Option<String>,
    saved_tx_5g: Option<String>,
    otg_cutoffs: u32,
    low_batt_notified: bool,
    quota_notified_level: u8, // 0, 80, 95
    known_macs: HashSet<String>,
    known_seeded: bool,
}

fn state() -> &'static Mutex<Runtime> {
    static STATE: OnceLock<Mutex<Runtime>> = OnceLock::new();
    STATE.get_or_init(|| {
        let cfg = fs::read(FILE)
            .ok()
            .and_then(|b| serde_json::from_slice::<AutomationConfig>(&b).ok())
            .filter(AutomationConfig::valid)
            .unwrap_or_default();
        let known_macs = fs::read(KNOWN_CLIENTS_FILE)
            .ok()
            .and_then(|b| serde_json::from_slice::<HashSet<String>>(&b).ok())
            .unwrap_or_default();
        let known_seeded = !known_macs.is_empty();
        Mutex::new(Runtime {
            cfg,
            known_macs,
            known_seeded,
            ..Runtime::default()
        })
    })
}

fn save_cfg(cfg: &AutomationConfig) -> std::io::Result<()> {
    storage::atomic_write(Path::new(FILE), &serde_json::to_vec(cfg)?)
}

fn epoch_now() -> u64 {
    SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .unwrap_or_default()
        .as_secs()
}

pub fn current_config() -> AutomationConfig {
    state().lock().unwrap().cfg.clone()
}

pub fn panel_flags() -> (u8, String) {
    let rt = state().lock().unwrap();
    let flags = u8::from(rt.cfg.otg_floor_pct > 0)
        | (u8::from(rt.cfg.watchdog_enabled) << 1)
        | (u8::from(rt.cfg.relay_no_leak) << 2)
        | (u8::from(rt.cfg.idle_save_mins > 0) << 3)
        | (u8::from(rt.relay_mobile_paused) << 4)
        | (u8::from(rt.idle_power_saving) << 5);
    let profile = rt.cfg.active_profile.clone().unwrap_or_else(|| "-".into());
    (flags, profile)
}

pub fn get() -> (u16, Value) {
    let rt = state().lock().unwrap();
    (
        200,
        json!({
            "ok": true,
            "data": {
                "config": rt.cfg,
                "status": {
                    "watchdog_fails": rt.watchdog_fails,
                    "watchdog_triggers": rt.watchdog_triggers,
                    "watchdog_last_ts": rt.watchdog_last_ts,
                    "relay_mobile_paused": rt.relay_mobile_paused,
                    "idle_power_saving": rt.idle_power_saving,
                    "idle_zero_secs": rt.idle_zero_since.map(|t| t.elapsed().as_secs()).unwrap_or(0),
                    "otg_cutoffs": rt.otg_cutoffs,
                }
            }
        }),
    )
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct UpdateBody {
    otg_floor_pct: Option<u8>,
    watchdog_enabled: Option<bool>,
    watchdog_fail_threshold: Option<u8>,
    watchdog_cooldown_mins: Option<u16>,
    relay_no_leak: Option<bool>,
    idle_save_mins: Option<u16>,
}

pub fn update(app: &AppState, body: &[u8]) -> (u16, Value) {
    let Ok(u) = serde_json::from_slice::<UpdateBody>(body) else {
        return (
            400,
            json!({"ok":false,"error":"Invalid automation settings"}),
        );
    };
    let (restore_mobile, restore_tx) = {
        let mut rt = state().lock().unwrap();
        let mut next = rt.cfg.clone();
        if let Some(v) = u.otg_floor_pct {
            next.otg_floor_pct = v;
        }
        if let Some(v) = u.watchdog_enabled {
            next.watchdog_enabled = v;
        }
        if let Some(v) = u.watchdog_fail_threshold {
            next.watchdog_fail_threshold = v;
        }
        if let Some(v) = u.watchdog_cooldown_mins {
            next.watchdog_cooldown_mins = v;
        }
        if let Some(v) = u.relay_no_leak {
            next.relay_no_leak = v;
        }
        if let Some(v) = u.idle_save_mins {
            next.idle_save_mins = v;
        }
        if !next.valid() {
            return (
                400,
                json!({"ok":false,"error":"Automation setting out of range"}),
            );
        }
        if save_cfg(&next).is_err() {
            return (
                500,
                json!({"ok":false,"error":"Failed to save automation settings"}),
            );
        }
        let need_restore_mobile = !next.relay_no_leak && rt.relay_mobile_paused;
        let need_restore_tx = if next.idle_save_mins == 0 && rt.idle_power_saving {
            rt.idle_power_saving = false;
            Some((
                rt.saved_tx_2g.take().unwrap_or_else(|| "100".into()),
                rt.saved_tx_5g.take().unwrap_or_else(|| "100".into()),
            ))
        } else {
            None
        };
        if !next.watchdog_enabled {
            rt.watchdog_fails = 0;
        }
        if need_restore_mobile {
            rt.relay_mobile_paused = false;
        }
        rt.cfg = next;
        (need_restore_mobile, need_restore_tx)
    };
    if restore_mobile {
        let _ = set_mobile_data(true);
    }
    if let Some((p2, p5)) = restore_tx {
        let _ = wifi::wifi_set(
            app,
            json!({"txpower_2g": p2, "txpower_5g": p5})
                .to_string()
                .as_bytes(),
        );
    }
    get()
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct ProfileBody {
    profile: String,
}

pub fn apply_profile_named(app: &AppState, profile: &str) -> Result<Vec<String>, String> {
    if !matches!(profile, "commute" | "hotel" | "eco" | "desk") {
        return Err("Unknown profile".into());
    }
    let mut applied = Vec::new();
    match profile {
        "commute" => {
            if cell::modem_network_mode_set(app, br#"{"net_select":"WL_AND_5G"}"#).0 == 200 {
                applied.push("net_mode:5G_auto".into());
            }
            if app
                .charge_limit
                .update(ChargeUpdate {
                    charge_limit_enabled: Some(true),
                    charge_limit: Some(80),
                    thermal_protect: Some(true),
                    ..Default::default()
                })
                .is_ok()
            {
                applied.push("charge:80%+thermal".into());
            }
            let _ = wifi::wifi_set(app, br#"{"txpower_2g":"100","txpower_5g":"100"}"#);
            applied.push("wifi_tx:100%".into());
            if clash::get().1["data"]["running"] == true {
                let rev = clash::get().1["data"]["revision"].as_u64().unwrap_or(0);
                let _ = clash::update(
                    json!({"expected_revision": rev, "mode": "rule"})
                        .to_string()
                        .as_bytes(),
                );
                applied.push("clash:rule".into());
            }
            let _ = set_profile_automation(app, Some("commute"), Some(false), Some(0));
        }
        "hotel" => {
            if app
                .charge_limit
                .update(ChargeUpdate {
                    charge_limit_enabled: Some(true),
                    charge_limit: Some(80),
                    thermal_protect: Some(true),
                    ..Default::default()
                })
                .is_ok()
            {
                applied.push("charge:80%+thermal".into());
            }
            let _ = wifi::wifi_set(app, br#"{"txpower_2g":"50","txpower_5g":"50"}"#);
            applied.push("wifi_tx:50%".into());
            let _ = set_profile_automation(app, Some("hotel"), Some(true), Some(0));
            applied.push("relay_no_leak:on".into());
        }
        "eco" => {
            if cell::modem_network_mode_set(app, br#"{"net_select":"Only_LTE"}"#).0 == 200 {
                applied.push("net_mode:4G".into());
            }
            let _ = wifi::wifi_set(app, br#"{"txpower_2g":"25","txpower_5g":"25"}"#);
            applied.push("wifi_tx:25%".into());
            let rev = screen_settings::current().revision;
            let _ = screen_settings::panel_brightness(&format!("{rev} 102"));
            applied.push("brightness:40%".into());
            let _ = set_profile_automation(app, Some("eco"), None, Some(15));
            applied.push("idle_save:15m".into());
        }
        "desk" => {
            if cell::modem_network_mode_set(app, br#"{"net_select":"WL_AND_5G"}"#).0 == 200 {
                applied.push("net_mode:5G_auto".into());
            }
            if app
                .charge_limit
                .update(ChargeUpdate {
                    charge_limit_enabled: Some(true),
                    charge_limit: Some(80),
                    thermal_protect: Some(true),
                    ..Default::default()
                })
                .is_ok()
            {
                applied.push("charge:80%+thermal".into());
            }
            let _ = wifi::wifi_set(app, br#"{"txpower_2g":"100","txpower_5g":"100"}"#);
            let _ = handlers::system_kill_bloat(app, br#"{"all":true}"#);
            let _ = handlers::system_drop_caches();
            let _ = set_profile_automation(app, Some("desk"), Some(false), Some(0));
            applied.push("booster:cleaned".into());
        }
        _ => {}
    }
    Ok(applied)
}

fn set_profile_automation(
    app: &AppState,
    profile: Option<&str>,
    relay_no_leak: Option<bool>,
    idle_save_mins: Option<u16>,
) -> std::io::Result<()> {
    let restore_mobile = {
        let mut rt = state().lock().unwrap();
        rt.cfg.active_profile = profile.map(str::to_string);
        if let Some(v) = relay_no_leak {
            rt.cfg.relay_no_leak = v;
        }
        if let Some(v) = idle_save_mins {
            rt.cfg.idle_save_mins = v;
        }
        let restore = !rt.cfg.relay_no_leak && rt.relay_mobile_paused;
        if restore {
            rt.relay_mobile_paused = false;
        }
        if rt.cfg.idle_save_mins == 0 {
            rt.idle_power_saving = false;
        }
        save_cfg(&rt.cfg)?;
        restore
    };
    if restore_mobile {
        let _ = set_mobile_data(true);
    }
    let _ = app;
    Ok(())
}

pub fn apply_profile(app: &AppState, body: &[u8]) -> (u16, Value) {
    let Ok(req) = serde_json::from_slice::<ProfileBody>(body) else {
        return (400, json!({"ok":false,"error":"Invalid profile request"}));
    };
    match apply_profile_named(app, req.profile.trim()) {
        Ok(applied) => (
            200,
            json!({
                "ok": true,
                "data": {
                    "profile": req.profile,
                    "applied": applied,
                    "config": current_config(),
                }
            }),
        ),
        Err(e) => (400, json!({"ok":false,"error":e})),
    }
}

fn read_batt_capacity() -> Option<u8> {
    fs::read_to_string("/sys/class/power_supply/battery/capacity")
        .ok()?
        .trim()
        .parse::<u8>()
        .ok()
        .filter(|&v| v <= 100)
}

fn read_batt_temp_c() -> Option<i16> {
    fs::read_to_string("/sys/class/power_supply/battery/temp")
        .ok()?
        .trim()
        .parse::<i32>()
        .ok()
        .filter(|v| (-400..=1200).contains(v))
        .map(|v| (v / 10) as i16)
}

fn read_powerbank_on() -> Option<bool> {
    let v = ubus::call("zwrt_bsp.powerbank", "get", Some(r#"{"property":"state"}"#)).ok()?;
    match v["state"].as_str() {
        Some("1") => Some(true),
        Some("0") => Some(false),
        _ if v["state"] == 1 => Some(true),
        _ if v["state"] == 0 => Some(false),
        _ => None,
    }
}

fn read_mobile_enabled() -> Option<bool> {
    let v = ubus::call("zwrt_data", "get_wwaniface", Some(r#"{"cid":1}"#)).ok()?;
    if v["cid"] != 1 {
        return None;
    }
    match v["enable"].as_str() {
        Some("1") => Some(true),
        Some("0") => Some(false),
        _ if v["enable"] == 1 => Some(true),
        _ if v["enable"] == 0 => Some(false),
        _ => None,
    }
}

fn set_mobile_data(on: bool) -> bool {
    let args = json!({"cid": 1, "enable": u8::from(on)}).to_string();
    ubus::call("zwrt_data", "set_wwaniface", Some(&args)).is_ok()
}

/// Lightweight connectivity probe (~0 bytes data, pure TCP SYN/ACK with 2.5s timeout).
fn probe_internet() -> bool {
    for addr in ["223.5.5.5:53", "1.1.1.1:53"] {
        if let Ok(sock) = addr.parse::<SocketAddr>() {
            if TcpStream::connect_timeout(&sock, Duration::from_millis(2500)).is_ok() {
                return true;
            }
        }
    }
    false
}

/// Force a cellular reconnect cycle (used by watchdog and on-device reconnect button).
pub fn force_cellular_reconnect() -> bool {
    if read_mobile_enabled() != Some(true)
        || !ubus::call("zwrt_zte_mdm.api", "get_sim_info", Some("{}")).is_ok_and(|v| {
            v["sim_states"] == "sim ready" && v["modem_main_state"] == "modem_init_complete"
        })
    {
        return false;
    }
    let _ = set_mobile_data(false);
    thread::sleep(Duration::from_secs(2));
    let ok = set_mobile_data(true);
    let _ = ubus::call("network.interface.zte_wan", "up", Some("{}"));
    ok
}

fn tick(app: &AppState) {
    let cfg = current_config();

    // 1. OTG powerbank battery floor
    let cap = read_batt_capacity();
    if cfg.otg_floor_pct >= 15 {
        if let (Some(pct), Some(true)) = (cap, read_powerbank_on()) {
            if pct <= cfg.otg_floor_pct && usb::usb_powerbank_set(app, br#"{"state":0}"#).0 == 200 {
                state().lock().unwrap().otg_cutoffs += 1;
                eprintln!(
                    "[automation] OTG powerbank shut off at battery {pct}% (floor {}%)",
                    cfg.otg_floor_pct
                );
                alerts::emit(
                    "otg_cutoff",
                    "U60 Pro · OTG 反向充电已保护关闭",
                    &format!(
                        "电池电量降至 {pct}%（底线 {}%），已自动关闭 USB 反向供电以防断网。",
                        cfg.otg_floor_pct
                    ),
                    300,
                );
            }
        }
    }

    // 2. Low battery & overheat alerts
    if let Some(pct) = cap {
        let mut rt = state().lock().unwrap();
        if pct <= 20 && !rt.low_batt_notified {
            rt.low_batt_notified = true;
            drop(rt);
            alerts::emit(
                "battery_low",
                "U60 Pro · 低电量提醒",
                &format!("当前电量仅剩 {pct}%，请及时充电。"),
                1800,
            );
        } else if pct >= 30 {
            rt.low_batt_notified = false;
        }
    }
    if let Some(bt) = read_batt_temp_c() {
        if bt >= 45 {
            alerts::emit(
                "overheat",
                "U60 Pro · 电池温度偏高",
                &format!("电池当前温度 {bt}°C，请注意散热。"),
                900,
            );
        }
    }
    let thermal_all = device_ext::device_thermal_all(app).1;
    if let Some(cpu_t) = thermal_all["data"]["cpu_0"].as_f64() {
        if cpu_t >= 82.0 {
            alerts::emit(
                "overheat",
                "U60 Pro · CPU 高温提醒",
                &format!("CPU 温度达到 {:.1}°C。", cpu_t),
                900,
            );
        }
    }

    // 3. Quota alerts (80% / 95%)
    let budget = orbit::current().budget_gb;
    if budget > 0 {
        if let Some(used) = app.speed.active().cycle_bytes {
            let pct = (used as f64 / (budget as f64 * 1e9) * 100.0) as u64;
            let mut rt = state().lock().unwrap();
            if pct >= 95 && rt.quota_notified_level < 95 {
                rt.quota_notified_level = 95;
                drop(rt);
                alerts::emit(
                    "quota",
                    "U60 Pro · 流量套餐预警 (95%)",
                    &format!("本期蜂窝流量已达 {budget} GB 套餐的 {pct}%。"),
                    3600,
                );
            } else if pct >= 80 && rt.quota_notified_level < 80 {
                rt.quota_notified_level = 80;
                drop(rt);
                alerts::emit(
                    "quota",
                    "U60 Pro · 流量套餐提醒 (80%)",
                    &format!("本期蜂窝流量已达 {budget} GB 套餐的 {pct}%。"),
                    3600,
                );
            } else if pct < 75 {
                rt.quota_notified_level = 0;
            }
        }
    }

    // 4. Relay zero-mobile-leak guard & fallback alert
    let uplink = wifi_uplink::get().1;
    let relay_enabled = uplink["data"]["enabled"] == true;
    let relay_state = uplink["data"]["state"].as_str().unwrap_or("off");
    let relay_online = relay_enabled && relay_state == "online";
    let login_active = uplink["data"]["login_active"] == true;
    {
        let mut rt = state().lock().unwrap();
        let dropped = rt.relay_was_online && relay_enabled && !relay_online && !login_active;
        rt.relay_was_online = relay_online;
        let mut action: Option<bool> = None; // Some(false)=pause mobile, Some(true)=restore mobile
        if cfg.relay_no_leak && relay_enabled && !relay_online && !login_active {
            if !rt.relay_mobile_paused {
                rt.relay_mobile_paused = true;
                action = Some(false);
            }
        } else if rt.relay_mobile_paused {
            rt.relay_mobile_paused = false;
            action = Some(true);
        }
        drop(rt);
        if dropped {
            alerts::emit(
                "relay_fallback",
                "U60 Pro · 无线中继已断开",
                if cfg.relay_no_leak {
                    "上游 Wi-Fi 已离线，已自动暂停蜂窝数据防止偷跑流量。"
                } else {
                    "上游 Wi-Fi 已离线，设备可能已回退使用蜂窝流量。"
                },
                300,
            );
        }
        if let Some(enable_mobile) = action {
            if enable_mobile || read_mobile_enabled() == Some(true) {
                let _ = set_mobile_data(enable_mobile);
            }
        }
    }

    // 5. Client count -> Zero-client idle power-save & new client alert
    let stations = network_ext::stations();
    let active_macs: Vec<String> = stations.iter().map(|s| s.0.to_lowercase()).collect();
    let client_count = active_macs.len();
    {
        let mut rt = state().lock().unwrap();
        if !rt.known_seeded {
            for m in &active_macs {
                rt.known_macs.insert(m.clone());
            }
            rt.known_seeded = true;
            if !rt.known_macs.is_empty() {
                let _ = storage::atomic_write(
                    Path::new(KNOWN_CLIENTS_FILE),
                    &serde_json::to_vec(&rt.known_macs).unwrap_or_default(),
                );
            }
        } else {
            let mut newly_seen = Vec::new();
            for m in &active_macs {
                if rt.known_macs.insert(m.clone()) {
                    newly_seen.push(m.clone());
                }
            }
            if !newly_seen.is_empty() {
                let _ = storage::atomic_write(
                    Path::new(KNOWN_CLIENTS_FILE),
                    &serde_json::to_vec(&rt.known_macs).unwrap_or_default(),
                );
                let joined = newly_seen.join(", ");
                drop(rt);
                alerts::emit(
                    "new_client",
                    "U60 Pro · 新设备连入热点",
                    &format!("检测到首次连接设备：{joined}"),
                    30,
                );
            }
        }
    }

    if cfg.idle_save_mins > 0 {
        let mut set_tx: Option<(String, String)> = None;
        {
            let mut rt = state().lock().unwrap();
            if client_count == 0 {
                let since = *rt.idle_zero_since.get_or_insert_with(Instant::now);
                if !rt.idle_power_saving
                    && since.elapsed() >= Duration::from_secs(u64::from(cfg.idle_save_mins) * 60)
                {
                    let w = wifi::wifi_status(app).1;
                    rt.saved_tx_2g = w["data"]["txpower_2g"]
                        .as_str()
                        .filter(|s| !s.is_empty())
                        .map(str::to_string);
                    rt.saved_tx_5g = w["data"]["txpower_5g"]
                        .as_str()
                        .filter(|s| !s.is_empty())
                        .map(str::to_string);
                    rt.idle_power_saving = true;
                    set_tx = Some(("25".into(), "25".into()));
                }
            } else {
                rt.idle_zero_since = None;
                if rt.idle_power_saving {
                    rt.idle_power_saving = false;
                    set_tx = Some((
                        rt.saved_tx_2g.take().unwrap_or_else(|| "100".into()),
                        rt.saved_tx_5g.take().unwrap_or_else(|| "100".into()),
                    ));
                }
            }
        }
        if let Some((p2, p5)) = set_tx {
            let _ = wifi::wifi_set(
                app,
                json!({"txpower_2g": p2, "txpower_5g": p5})
                    .to_string()
                    .as_bytes(),
            );
        }
    }

    // 6. Cellular weak-net / stall watchdog
    if cfg.watchdog_enabled {
        let live = app.speed.active();
        let on_cellular = live.source == 'c';
        let paused = state().lock().unwrap().relay_mobile_paused;
        if on_cellular && !paused && read_mobile_enabled() == Some(true) {
            let rx_idle = live.down_kbps.unwrap_or(0) < 5;
            let should_probe = {
                let mut rt = state().lock().unwrap();
                if rx_idle {
                    let since = *rt.rx_idle_since.get_or_insert_with(Instant::now);
                    since.elapsed() >= Duration::from_secs(30)
                } else {
                    rt.rx_idle_since = None;
                    rt.watchdog_fails = 0;
                    false
                }
            };
            if should_probe {
                let ok = probe_internet();
                let trigger = {
                    let mut rt = state().lock().unwrap();
                    if ok {
                        rt.watchdog_fails = 0;
                        false
                    } else {
                        rt.watchdog_fails = rt.watchdog_fails.saturating_add(1);
                        let cooled = rt.watchdog_last_instant.is_none_or(|t| {
                            t.elapsed()
                                >= Duration::from_secs(u64::from(cfg.watchdog_cooldown_mins) * 60)
                        });
                        if rt.watchdog_fails >= cfg.watchdog_fail_threshold && cooled {
                            rt.watchdog_fails = 0;
                            rt.watchdog_triggers = rt.watchdog_triggers.saturating_add(1);
                            rt.watchdog_last_ts = epoch_now();
                            rt.watchdog_last_instant = Some(Instant::now());
                            true
                        } else {
                            false
                        }
                    }
                };
                if trigger {
                    eprintln!("[automation] watchdog triggered cellular reconnect");
                    let _ = force_cellular_reconnect();
                    alerts::emit(
                        "watchdog",
                        "U60 Pro · 断流守护已触发重连",
                        "检测到蜂窝数据疑似假死，已自动重拨蜂窝网络。",
                        120,
                    );
                }
            }
        } else {
            let mut rt = state().lock().unwrap();
            rt.watchdog_fails = 0;
            rt.rx_idle_since = None;
        }
    }
}

pub fn start(app: Arc<AppState>) {
    thread::spawn(move || {
        // Wait briefly after boot before evaluating probes / idle rules.
        thread::sleep(Duration::from_secs(15));
        loop {
            tick(&app);
            thread::sleep(Duration::from_secs(15));
        }
    });
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn config_bounds_validate_cleanly() {
        assert!(AutomationConfig::default().valid());
        let ok = AutomationConfig {
            otg_floor_pct: 30,
            watchdog_enabled: true,
            watchdog_fail_threshold: 3,
            watchdog_cooldown_mins: 10,
            relay_no_leak: true,
            idle_save_mins: 20,
            active_profile: Some("commute".into()),
        };
        assert!(ok.valid());
        assert!(!AutomationConfig {
            otg_floor_pct: 10,
            ..ok.clone()
        }
        .valid());
        assert!(!AutomationConfig {
            otg_floor_pct: 90,
            ..ok.clone()
        }
        .valid());
        assert!(!AutomationConfig {
            watchdog_fail_threshold: 1,
            ..ok.clone()
        }
        .valid());
        assert!(!AutomationConfig {
            idle_save_mins: 2,
            ..ok.clone()
        }
        .valid());
        assert!(!AutomationConfig {
            active_profile: Some("bad".into()),
            ..ok
        }
        .valid());
    }
}
