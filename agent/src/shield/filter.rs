//! B31 redirects repeater, Clash and WireGuard DNS in PREROUTING. Inspect
//! after that decision, but before local delivery or forwarding to the TUN.
//! No resolver changes, no local listening port and no fallback to a WAN DNS.
use super::{packet, state};
use nfq::{Queue, Verdict};
use std::{
    io,
    os::fd::AsRawFd,
    process::Command,
    time::{Duration, Instant},
};

const QUEUE: u16 = 5531;
const DENY: u32 = 0x0ad053ab;
const CLEAN: &str = "add table inet openui_shield\ndelete table inet openui_shield\n";
fn rules() -> String {
    let mut out = format!("{CLEAN}add table inet openui_shield\n");
    for hook in ["input", "forward"] {
        // Only the rejected packet gets a temporary mark, never the connection.
        // NF_ACCEPT resumes at the next base chain, not the next rule in this one.
        out.push_str(&format!("add chain inet openui_shield {hook}_dns {{ type filter hook {hook} priority -21; policy accept; }}
add chain inet openui_shield {hook}_deny {{ type filter hook {hook} priority -20; policy accept; }}
add rule inet openui_shield {hook}_dns iifname \"br-lan\" meta l4proto {{ udp, tcp }} th dport 53 queue num {QUEUE} bypass
add rule inet openui_shield {hook}_deny iifname \"br-lan\" meta mark {DENY:#x} udp dport 53 counter reject with icmpx type port-unreachable
add rule inet openui_shield {hook}_deny iifname \"br-lan\" meta mark {DENY:#x} tcp dport 53 counter reject with tcp reset\n"));
    }
    out
}
fn nft(script: &str) -> io::Result<()> {
    let ok = process_runner::output(
        Command::new("nft").args(["-f", "-"]),
        Some(script.as_bytes()),
        Duration::from_secs(3),
        4096,
    )
    .is_ok_and(|o| o.status.success());
    if ok {
        Ok(())
    } else {
        Err(io::Error::other("DNS firewall unavailable"))
    }
}
fn healthy() -> bool {
    process_runner::output(
        Command::new("nft").args(["list", "table", "inet", "openui_shield"]),
        None,
        Duration::from_secs(3),
        8192,
    )
    .is_ok_and(|o| {
        let s = String::from_utf8_lossy(&o.stdout);
        o.status.success() && s.matches("queue").count() == 2 && s.matches("reject").count() == 4
    })
}
fn bind() -> io::Result<Queue> {
    let mut q = Queue::open()?;
    // Subprocesses must not hold the queue open when the agent exits.
    if unsafe { libc::fcntl(q.as_raw_fd(), libc::F_SETFD, libc::FD_CLOEXEC) } == -1 {
        return Err(io::Error::last_os_error());
    }
    q.bind(QUEUE)?;
    q.set_fail_open(QUEUE, true)?;
    q.set_queue_max_len(QUEUE, 512)?;
    q.set_nonblocking(true);
    Ok(q)
}
fn receive(q: &mut Queue, mut decide: impl FnMut(&str, u32) -> bool) -> io::Result<()> {
    let mut fd = libc::pollfd {
        fd: q.as_raw_fd(),
        events: libc::POLLIN,
        revents: 0,
    };
    match unsafe { libc::poll(&mut fd, 1, 1000) } {
        -1 => return Err(io::Error::last_os_error()),
        0 => return Ok(()),
        _ => (),
    }
    for _ in 0..512 {
        let mut msg = match q.recv() {
            Ok(m) => m,
            Err(e) if e.kind() == io::ErrorKind::WouldBlock => break,
            Err(e) => return Err(e),
        };
        let mark = msg.get_nfmark();
        if packet::blocked(msg.get_payload(), |n| decide(n, mark)) {
            msg.set_nfmark(DENY);
        }
        msg.set_verdict(Verdict::Accept);
        q.verdict(msg)?;
    }
    Ok(())
}
fn run() -> io::Result<()> {
    let mut q = bind()?;
    nft(&rules())?;
    {
        let mut s = state();
        s.running = true;
        s.failed = false;
    }
    let mut last = Instant::now();
    while state().config.enabled {
        receive(&mut q, |n, m| state().inspect(n, m))?;
        if last.elapsed() >= Duration::from_secs(60) {
            if !healthy() {
                nft(&rules())?;
            }
            last = Instant::now();
        }
    }
    Ok(())
}
pub(super) fn supervise() {
    loop {
        // Remove stale hooks before configuring a new queue (e.g. after SIGKILL).
        let _ = nft(CLEAN);
        if !state().config.enabled {
            std::thread::park();
            continue;
        }
        let error = run().is_err();
        {
            let mut s = state();
            s.running = false;
            s.failed = error && s.config.enabled;
        }
        if error {
            std::thread::park_timeout(Duration::from_secs(15));
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn scoped_and_fail_open() {
        let s = rules();
        assert_eq!(s.matches("queue num 5531 bypass").count(), 2);
        assert_eq!(s.matches("iifname \"br-lan\"").count(), 6);
        assert!(!s.contains("output") && !s.contains("dnat"));
    }
}

#[cfg(test)]
#[path = "lab.rs"]
mod lab;
