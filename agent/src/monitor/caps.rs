//! Policing is confined to our own forward chain. No INPUT rules or qdisc changes.
use crate::process::BoundedCommand;
use std::{
    collections::{BTreeMap, BTreeSet},
    net::IpAddr,
    process::Command,
    time::Duration,
};
pub(super) fn mac_ok(key: &str) -> bool {
    key.len() == 17
        && key != "00:00:00:00:00:00"
        && key.split(':').count() == 6
        && key.split(':').all(|s| {
            s.len() == 2
                && s.bytes()
                    .all(|b| b.is_ascii_digit() || matches!(b, b'a'..=b'f'))
        })
        && u8::from_str_radix(&key[..2], 16).is_ok_and(|v| v & 1 == 0)
}
fn rules(caps: &BTreeMap<String, u16>, neighbors: &str) -> Option<String> {
    let mut rules = String::from("add table inet openui_guest\ndelete table inet openui_guest\n");
    if caps.is_empty() {
        return Some(rules);
    }
    rules.push_str("add table inet openui_guest\nadd chain inet openui_guest guests { type filter hook forward priority -8; policy accept; }\n");
    for (mac, mbps) in caps {
        if !mac_ok(mac) || !(1..=500).contains(mbps) {
            return None;
        }
        let rate = u32::from(*mbps) * 125000;
        let add = |selector: &str| {
            format!("add rule inet openui_guest guests {selector} limit rate over {rate} bytes/second burst 64000 bytes counter drop\n")
        };
        rules.push_str(&add(&format!("iifname \"br-lan\" ether saddr {mac}")));
        let mut v4 = BTreeSet::new();
        let mut v6 = BTreeSet::new();
        for line in neighbors.lines() {
            let fields: Vec<_> = line.split_whitespace().collect();
            if fields.contains(&"FAILED")
                || !fields.windows(2).any(|w| w == ["lladdr", mac.as_str()])
            {
                continue;
            }
            if let Some(ip) = fields.first().and_then(|s| s.parse::<IpAddr>().ok()) {
                if ip.is_ipv4() {
                    v4.insert(ip.to_string());
                } else {
                    v6.insert(ip.to_string());
                }
            }
        }
        for (family, ips) in [("ip", v4), ("ip6", v6)] {
            if !ips.is_empty() {
                rules.push_str(&add(&format!(
                    "oifname \"br-lan\" {family} daddr {{ {} }}",
                    ips.into_iter().collect::<Vec<_>>().join(", ")
                )));
            }
        }
    }
    Some(rules)
}
pub(super) fn apply(caps: &BTreeMap<String, u16>) -> bool {
    let mut neighbors = String::new();
    if !caps.is_empty() {
        for family in ["-4", "-6"] {
            let Ok(out) = Command::new("ip")
                .args([family, "neigh", "show", "dev", "br-lan"])
                .bounded_output()
            else {
                return false;
            };
            if !out.status.success() {
                return false;
            }
            neighbors.push_str(&String::from_utf8_lossy(&out.stdout));
            neighbors.push('\n');
        }
    }
    let Some(input) = rules(caps, &neighbors) else {
        return false;
    };
    process_runner::output(
        Command::new("nft").args(["-f", "-"]),
        Some(input.as_bytes()),
        Duration::from_secs(3),
        8192,
    )
    .is_ok_and(|o| o.status.success())
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn scoped_rules() {
        let key = "02:00:00:00:00:05";
        let rows=format!("192.0.2.5 lladdr {key} REACHABLE\n192.0.2.4 lladdr {key} FAILED\n2001:db8::5 lladdr {key} STALE");
        let mut c = BTreeMap::from([(key.to_string(), 2)]);
        let r = rules(&c, &rows).unwrap();
        assert!(
            r.contains("250000 bytes/second")
                && r.contains("192.0.2.5")
                && !r.contains("192.0.2.4")
                && r.contains("2001:db8::5")
        );
        c.insert("; drop".into(), 10);
        assert!(rules(&c, "").is_none());
        assert!(!mac_ok("01:00:00:00:00:05"));
    }
}
