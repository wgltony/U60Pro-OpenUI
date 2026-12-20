//! B31 bridges wlan1/3 into br-lan. inet iifname alone cannot identify a
//! guest. Use the original bridge port for isolation and current station
//! addresses for best-effort shared policing on the routed path.
use super::*;
use std::collections::BTreeSet;
use std::net::IpAddr;

fn run(program: &str, args: &[&str], input: &str) -> bool {
    process_runner::output(
        Command::new(program).args(args),
        Some(input.as_bytes()),
        Duration::from_secs(3),
        8192,
    )
    .is_ok_and(|o| o.status.success())
}

fn isolation(v6: bool, enabled: bool, existing: &str) -> String {
    let mut s = String::from("*filter\n");
    for (hook, chain) in [("INPUT", "OU_GUEST_IN"), ("FORWARD", "OU_GUEST_FWD")] {
        let exists = existing
            .lines()
            .any(|line| line.starts_with(&format!(":{chain} ")));
        if !enabled && !exists {
            continue;
        }
        if !exists {
            s.push_str(&format!("-N {chain}\n"));
        }
        s.push_str(&format!("-F {chain}\n"));
        let jump = format!("{hook} -j {chain}");
        for _ in existing.lines().filter(|l| *l == format!("-A {jump}")) {
            s.push_str(&format!("-D {jump}\n"));
        }
        if !enabled {
            s.push_str(&format!("-X {chain}\n"));
            continue;
        }
        s.push_str(&format!("-I {hook} 1 -j {chain}\n"));
        for port in ["wlan1", "wlan3"] {
            let prefix = format!("-A {chain} -m physdev --physdev-in {port}");
            if hook == "INPUT" {
                for service in [
                    "udp --dport 53",
                    "tcp --dport 53",
                    if v6 {
                        "udp --dport 547"
                    } else {
                        "udp --dport 67"
                    },
                ] {
                    s.push_str(&format!("{prefix} -p {service} -j RETURN\n"));
                }
                if v6 {
                    for ty in [133, 135, 136] {
                        s.push_str(&format!(
                            "{prefix} -p ipv6-icmp --icmpv6-type {ty} -j RETURN\n"
                        ));
                    }
                }
                s.push_str(&format!("{prefix} -j DROP\n"));
            } else {
                s.push_str(&format!(
                    "{prefix} --physdev-is-bridged -j DROP\n{prefix} -o br-lan -j DROP\n"
                ));
                let nets: &[&str] = if v6 {
                    &["fc00::/7", "fe80::/10"]
                } else {
                    &[
                        "10.0.0.0/8",
                        "172.16.0.0/12",
                        "192.168.0.0/16",
                        "169.254.0.0/16",
                    ]
                };
                for dst in nets {
                    s.push_str(&format!("{prefix} -d {dst} -j DROP\n"));
                }
            }
        }
    }
    s.push_str("COMMIT\n");
    s
}

pub(super) fn protect(enabled: bool) -> bool {
    for (v6, family, save, restore) in [
        (false, "iptables", "iptables-save", "iptables-restore"),
        (true, "ip6tables", "ip6tables-save", "ip6tables-restore"),
    ] {
        if enabled
            && !fs::read_to_string(format!("/proc/sys/net/bridge/bridge-nf-call-{family}"))
                .is_ok_and(|s| s.trim() == "1")
        {
            return false;
        }
        let Ok(out) = Command::new(save).args(["-t", "filter"]).bounded_output() else {
            return false;
        };
        if !out.status.success() {
            return false;
        }
        let rules = isolation(v6, enabled, &String::from_utf8_lossy(&out.stdout));
        if rules != "*filter\nCOMMIT\n"
            && (!run(restore, &["--noflush", "--test"], &rules)
                || !run(restore, &["--noflush"], &rules))
        {
            return false;
        }
    }
    true
}

fn limits(mbps: u16, macs: &BTreeSet<String>, neighbors: &str) -> String {
    let mut s =
        String::from("add table inet openui_guest_net\ndelete table inet openui_guest_net\n");
    if mbps == 0 || macs.is_empty() {
        return s;
    }
    let rate = u32::from(mbps) * 125_000;
    s.push_str("add table inet openui_guest_net\nadd chain inet openui_guest_net guest_fwd { type filter hook forward priority -6; policy accept; }\n");
    let mut rule = |selector: &str, values: &BTreeSet<String>| {
        if !values.is_empty() {
            s.push_str(&format!("add rule inet openui_guest_net guest_fwd {selector} {{ {} }} limit rate over {rate} bytes/second burst 64000 bytes counter drop\n",values.iter().cloned().collect::<Vec<_>>().join(", ")));
        }
    };
    rule("iifname \"br-lan\" ether saddr", macs);
    let mut v4 = BTreeSet::new();
    let mut v6 = BTreeSet::new();
    for row in neighbors.lines() {
        let words: Vec<_> = row.split_whitespace().collect();
        if words.contains(&"FAILED")
            || !words
                .windows(2)
                .any(|w| w[0] == "lladdr" && macs.contains(w[1]))
        {
            continue;
        }
        if let Some(ip) = words.first().and_then(|s| s.parse::<IpAddr>().ok()) {
            if ip.is_ipv4() {
                v4.insert(ip.to_string());
            } else {
                v6.insert(ip.to_string());
            }
        }
    }
    rule("oifname \"br-lan\" ip daddr", &v4);
    rule("oifname \"br-lan\" ip6 daddr", &v6);
    s
}

pub(super) fn police(mbps: u16) -> bool {
    let mut macs = BTreeSet::new();
    let mut neighbors = String::new();
    if mbps != 0 {
        for port in ["wlan1", "wlan3"] {
            if !Path::new("/sys/class/net/br-lan/brif").join(port).exists() {
                continue;
            }
            let Ok(out) = Command::new("iw")
                .args([port, "station", "dump"])
                .bounded_output()
            else {
                return false;
            };
            if !out.status.success() {
                return false;
            }
            for line in String::from_utf8_lossy(&out.stdout).lines() {
                if let Some(mac) = line
                    .trim()
                    .strip_prefix("Station ")
                    .and_then(|s| s.split_whitespace().next())
                    .map(str::to_ascii_lowercase)
                {
                    if crate::wifi::valid_mac(&mac) {
                        macs.insert(mac);
                    }
                }
            }
        }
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
    run("nft", &["-f", "-"], &limits(mbps, &macs, &neighbors))
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn isolates_original_ports_only() {
        for v6 in [false, true] {
            let rules = isolation(v6, true, ":OU_GUEST_IN - [0:0]\n-A INPUT -j OU_GUEST_IN\n");
            assert!(
                rules.contains("--physdev-in wlan1")
                    && rules.contains("--physdev-in wlan3")
                    && rules.contains("--physdev-is-bridged")
            );
            assert!(
                !rules.contains("wlan0")
                    && !rules.contains("-F INPUT")
                    && !rules.contains("-F FORWARD")
            );
            assert!(
                rules.contains("-D INPUT -j OU_GUEST_IN") && rules.contains("--dport 53 -j RETURN")
            );
            assert!(rules.contains(if v6 { "fc00::/7" } else { "192.168.0.0/16" }));
        }
    }
    #[test]
    fn only_guest_addresses_are_limited() {
        let macs = BTreeSet::from(["02:00:00:00:00:05".into()]);
        let s=limits(20,&macs,"192.0.2.5 lladdr 02:00:00:00:00:05 REACHABLE\n192.0.2.6 lladdr 02:00:00:00:00:06 STALE\n2001:db8::5 lladdr 02:00:00:00:00:05 STALE");
        assert!(
            s.contains("2500000 bytes/second")
                && s.contains("192.0.2.5")
                && s.contains("2001:db8::5")
                && !s.contains("192.0.2.6")
        );
        assert!(!limits(0, &macs, "").contains("guest_fwd"));
    }
}
