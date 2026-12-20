//! On-demand private panel requests only. Never put Wi-Fi credentials, codes or
//! management tokens in the periodic status, a URL, or a diagnostic log.
use crate::{orbit, screen_settings, ubus};
use qrcodegen::{QrCode, QrCodeEcc};
use std::net::Ipv4Addr;

fn escape(s: &str) -> String {
    let mut out = String::new();
    for c in s.chars() {
        if matches!(c, '\\' | ';' | ',' | ':' | '"') {
            out.push('\\');
        }
        out.push(c);
    }
    out
}
fn join(ssid: &str, key: &str, security: &str, hidden: bool) -> Option<String> {
    let auth = match security.split('+').next()? {
        "psk" | "psk2" | "psk-mixed" | "mixed-psk" | "sae-mixed" | "psk3-mixed" => "WPA",
        "sae" | "psk3" => "SAE",
        "none" | "open" => "nopass",
        _ => return None,
    };
    if ssid.is_empty() || ssid.len() > 32 || ssid.chars().any(char::is_control) {
        return None;
    }
    let mut code = format!("WIFI:T:{auth};S:{};", escape(ssid));
    if auth != "nopass" {
        if key.is_empty() || key.len() > 64 || key.chars().any(char::is_control) {
            return None;
        }
        code.push_str(&format!("P:{};", escape(key)));
    }
    if hidden {
        code.push_str("H:true;");
    }
    code.push(';');
    Some(code)
}
fn payload(kind: &str) -> Option<String> {
    if let "sms" | "plus" | "apn" | "shield" = kind {
        let ip = ubus::uci_get("zwrt_router.network.lan_ipaddr")
            .ok()?
            .parse::<Ipv4Addr>()
            .ok()?;
        return ip.is_private().then(|| format!("http://{ip}:8080/#{kind}"));
    }
    if !matches!(kind, "2g" | "5g" | "guest")
        || orbit::current().hide_names
        || !screen_settings::current()
            .menu_items
            .iter()
            .any(|m| m == "wifi")
    {
        return None;
    }
    let cfg = ubus::uci_show("wireless");
    if kind == "guest" {
        return guest_code(&cfg);
    }
    let iface = if kind == "2g" { "wlan0" } else { "wlan2" };
    if !crate::wifi::ap_up(iface) {
        return None;
    }
    let read = |field: &str| {
        cfg.get(&format!("main_{kind}.{field}"))
            .map(String::as_str)
            .unwrap_or_default()
    };
    if read("disabled") == "1"
        || cfg
            .get(&format!("{}.disabled", read("device")))
            .is_some_and(|s| s == "1")
        || cfg.get("zte_mbb.wifi_onoff").is_some_and(|s| s == "0")
    {
        return None;
    }
    join(
        read("ssid"),
        read("key"),
        read("encryption"),
        read("hidden") == "1",
    )
}
fn guest_code(cfg: &std::collections::HashMap<String, String>) -> Option<String> {
    for (section, iface) in [("guest_2g", "wlan1"), ("guest_5g", "wlan3")] {
        let read = |field: &str| {
            cfg.get(&format!("{section}.{field}"))
                .map(String::as_str)
                .unwrap_or_default()
        };
        if read("disabled") == "0" && crate::wifi::ap_up(iface) {
            return join(
                read("ssid"),
                read("key"),
                read("encryption"),
                read("hidden") == "1",
            );
        }
    }
    None
}
// Authenticated, explicit reveal only; never return keys from the polling API.
pub fn guest_qr() -> (u16, serde_json::Value) {
    match guest_code(&ubus::uci_show("wireless")) {
        Some(code) => (200, serde_json::json!({"ok":true,"data":{"code":code}})),
        None => (
            409,
            serde_json::json!({"ok":false,"error":"Guest Wi-Fi is not broadcasting"}),
        ),
    }
}
fn encode(text: &str) -> Option<String> {
    let qr = QrCode::encode_text(text, QrCodeEcc::Medium).ok()?;
    let n = qr.size();
    if n > 77 {
        return None;
    }
    let mut s = format!("Q {n} ");
    for y in 0..n {
        for x in 0..n {
            s.push(if qr.get_module(x, y) { '1' } else { '0' });
        }
    }
    s.push('\n');
    Some(s)
}
pub fn reply(kind: &str) -> String {
    payload(kind)
        .and_then(|s| encode(&s))
        .unwrap_or_else(|| "ERR Unavailable\n".into())
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn wifi_payloads() {
        let code = join("a;中,:", "abc\\d\"ef", "sae-mixed", true).unwrap();
        assert_eq!(code, r#"WIFI:T:WPA;S:a\;中\,\:;P:abc\\d\"ef;H:true;;"#);
        assert!(join("ssid", "", "psk2", false).is_none());
        assert!(join("ssid", "test", "unknown", false).is_none());
        assert_eq!(
            join("open", "secret", "none", false).unwrap(),
            "WIFI:T:nopass;S:open;;"
        );
        assert_eq!(
            join("U60Pro", "pass1234", "psk3-mixed", false).unwrap(),
            "WIFI:T:WPA;S:U60Pro;P:pass1234;;"
        );
        assert_eq!(
            join("U60Pro", "pass1234", "psk3", false).unwrap(),
            "WIFI:T:SAE;S:U60Pro;P:pass1234;;"
        );
        assert!(encode(&code).unwrap().starts_with("Q "));
        assert!(encode(&join(&";".repeat(32), &":".repeat(64), "psk2", true).unwrap()).is_some());
        assert!(payload("../../").is_none());
    }
}
