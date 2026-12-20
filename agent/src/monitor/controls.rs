use super::*;
use std::process::Command;
fn field(v: &Value) -> Option<bool> {
    match v.as_str() {
        Some("0") => Some(false),
        Some("1") => Some(true),
        _ if v == 0 => Some(false),
        _ if v == 1 => Some(true),
        _ => None,
    }
}
fn mobile() -> Option<Value> {
    ubus::call("zwrt_data", "get_wwaniface", Some(r#"{"cid":1}"#))
        .ok()
        .filter(|v| v["cid"] == 1)
}
fn nfc() -> Option<Value> {
    ubus::call("zwrt_nfc", "zwrt_nfc_wifi_get", Some("{}")).ok()
}
fn power() -> Option<bool> {
    field(&ubus::call("zwrt_bsp.powerbank", "get", Some(r#"{"property":"state"}"#)).ok()?["state"])
}
fn wifi() -> Option<bool> {
    field(&Value::String(
        ubus::uci_get("wireless.zte_mbb.wifi_onoff").ok()?,
    ))
}
pub(super) fn read() -> Value {
    let status = mobile().unwrap_or_default();
    json!({"mobile":field(&status["enable"]),"connected":status["connect_status"],"wifi":wifi(),"nfc":nfc().and_then(|v|field(&v["switch"])),"power":power()})
}
pub(super) fn switch(app: &AppState, target: &str, on: bool) -> bool {
    let en = u8::from(on);
    match target {
        "wifi" if wifi().is_some() => {
            crate::wifi::wifi_set(
                app,
                json!({"wifi_onoff":en.to_string()}).to_string().as_bytes(),
            )
            .0 == 200
                && wifi() == Some(on)
        }
        "mobile" if mobile().and_then(|v| field(&v["enable"])).is_some() => {
            let args = json!({"cid":1,"enable":en}).to_string();
            ubus::call("zwrt_data", "set_wwaniface", Some(&args)).is_ok()
                && mobile().and_then(|v| field(&v["enable"])) == Some(on)
        }
        "nfc" => {
            let Some(info) = nfc() else { return false };
            let Ok(flag) = info["flag"].to_string().trim_matches('"').parse::<u8>() else {
                return false;
            };
            let args = json!({"switch":en,"flag":flag}).to_string();
            ubus::call("zwrt_nfc", "zwrt_nfc_wifi_set_for_web", Some(&args)).is_ok()
                && nfc().and_then(|v| field(&v["switch"])) == Some(on)
        }
        "power" if power().is_some() => {
            crate::usb::usb_powerbank_set(app, json!({"state":en}).to_string().as_bytes()).0 == 200
                && power() == Some(on)
        }
        _ => false,
    }
}
fn neighbors() -> Response {
    if ubus::call("zte_nwinfo_api", "nwinfo_scan_nbr", Some("{}")).is_err() {
        return fail(503, "Scan unavailable");
    }
    let mut cells = json!({});
    for _ in 0..5 {
        thread::sleep(Duration::from_millis(650));
        for (rat, name) in [("LTE", "lte"), ("NR", "nr5g")] {
            if let Ok(v) = ubus::call(
                "zte_nwinfo_api",
                &format!("nwinfo_get_{name}_nbr_contents"),
                Some("{}"),
            ) {
                cells[rat] = v[format!("{name}_nbr_contents")].clone();
            }
        }
        if ["LTE", "NR"]
            .iter()
            .all(|&k| cells[k].as_str().is_some_and(|s| !s.is_empty()))
        {
            break;
        }
    }
    (200, json!({"ok":true,"data":{"neighbors":cells}}))
}
pub fn run_speed() -> Result<(f64, f64), String> {
    let mut cmd = Command::new("curl");
    cmd.args([
        "-q",
        "-fsS",
        "--max-time",
        "7",
        "--max-filesize",
        "5000000",
        "--cacert",
        "/etc/ssl/certs/ca-certificates.crt",
        "-o",
        "/dev/null",
        "-w",
        "%{size_download} %{speed_download} %{time_starttransfer}",
        "https://speed.cloudflare.com/__down?bytes=5000000",
    ]);
    if let Ok(out) = process_runner::output(&mut cmd, None, Duration::from_secs(9), 8192) {
        let s = String::from_utf8_lossy(&out.stdout);
        let nums: Vec<_> = s
            .split_whitespace()
            .filter_map(|n| n.parse::<f64>().ok())
            .collect();
        if out.status.success() && nums.len() == 3 && nums[0] == 5_000_000.0 && nums[1] > 0. {
            return Ok((nums[1] * 8e-6, nums[2] * 1e3));
        }
    }
    Err("5 MB test unavailable or timed out".into())
}
fn speed() -> Response {
    match run_speed() {
        Ok((mbps, ttfb)) => (200, json!({"ok":true,"data":{"mbps":mbps,"ttfb":ttfb}})),
        Err(e) => fail(503, &e),
    }
}
pub fn switch_hardware(app: &AppState, target: &str, on: bool) -> bool {
    let _g = EDIT.lock().unwrap();
    let ok = switch(app, target, on);
    if ok {
        let h = read();
        state().lock().unwrap().stats.hardware = h;
    }
    ok
}
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct Action {
    target: String,
    on: bool,
}
pub fn action(app: &AppState, body: &[u8]) -> Response {
    static ACTIVE: Mutex<()> = Mutex::new(());
    let Ok(_active) = ACTIVE.try_lock() else {
        return fail(409, "Action already running");
    };
    let Ok(a) = serde_json::from_slice::<Action>(body) else {
        return fail(400, "Invalid request");
    };
    match a.target.as_str() {
        "scan" => return neighbors(),
        "speed" => return speed(),
        "reconnect" => {
            if app.speed.active().source != 'c'
                || !mobile().is_some_and(|v| {
                    field(&v["enable"]) == Some(true) && v["connect_status"] == "disconnected"
                })
            {
                return fail(409, "Requires disconnected cellular mode");
            }
            if ubus::call("network.interface.zte_wan", "up", Some("{}")).is_err() {
                return fail(503, "Cannot request WAN up");
            }
        }
        "wifi" | "nfc" | "mobile" | "power" => {
            let _g = EDIT.lock().unwrap();
            if !switch(app, &a.target, a.on) {
                return fail(503, "Change not confirmed by firmware");
            }
        }
        _ => return fail(400, "Unknown action"),
    }
    let h = read();
    state().lock().unwrap().stats.hardware = h;
    get()
}
