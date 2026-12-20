//! Opt-in B31 integration test. Two private network namespaces, a disposable
//! veth pair, offline DNS stub and the installed Mihomo core with NO subscription.
use super::{healthy, nft, run};
use std::os::unix::process::CommandExt;
use std::{
    fs,
    process::{Child, Command, Stdio},
    sync::mpsc,
    thread,
    time::Duration,
};
struct TempChild(Child);
impl Drop for TempChild {
    fn drop(&mut self) {
        unsafe {
            libc::kill(-(self.0.id() as i32), libc::SIGKILL);
        }
        let _ = self.0.wait();
    }
}
fn private_net() {
    assert_eq!(
        unsafe { libc::unshare(libc::CLONE_NEWNET) },
        0,
        "network namespaces required"
    );
    assert_ne!(
        fs::read_link("/proc/thread-self/ns/net").unwrap(),
        fs::read_link("/proc/1/ns/net").unwrap()
    );
    ip("link set lo up");
}
fn ip(args: &str) {
    assert!(
        Command::new("ip")
            .args(args.split_ascii_whitespace())
            .status()
            .unwrap()
            .success(),
        "ip {args}"
    );
}
fn dig(at: &str, proto: &str, name: &str) -> String {
    let o = Command::new("dig")
        .args([
            at, proto, "+noedns", "+short", "+time=2", "+tries=1", name, "A",
        ])
        .output()
        .unwrap();
    String::from_utf8_lossy(&o.stdout).trim().to_string() + &String::from_utf8_lossy(&o.stderr)
}
#[test]
#[ignore = "B31 only; run in a dedicated test process with an empty SHIELD_LAB directory"]
fn namespaces() {
    let dir = std::env::var("SHIELD_LAB").unwrap();
    assert_eq!(fs::read_dir(&dir).unwrap().count(), 0);
    private_net();
    let (tx, rx) = mpsc::channel();
    let (go, ready) = mpsc::channel();
    let client = thread::spawn(move || {
        private_net();
        tx.send(unsafe { libc::gettid() }).unwrap();
        ready.recv().unwrap();
        ip("addr add 192.0.2.2/24 dev handset");
        ip("link set handset up");
        ip("route add default via 192.0.2.1");
        for (at, answer) in [("@192.0.2.1", "192.0.2.42"), ("@198.19.0.53", "198.18.")] {
            for proto in ["+notcp", "+tcp"] {
                let good = dig(at, proto, "safe.example.org");
                assert!(good.starts_with(answer), "{at} {proto}: {good}");
                let bad = dig(at, proto, "ad.doubleclick.net");
                assert!(
                    !bad.starts_with(answer) && !bad.contains("timed out"),
                    "{at} {proto}: {bad}"
                );
                println!("{at} {proto} pass + reject: {bad}");
            }
        }
        super::state().until = Some(std::time::Instant::now() + Duration::from_secs(60));
        assert_eq!(
            dig("@192.0.2.1", "+notcp", "ad.doubleclick.net"),
            "192.0.2.42"
        );
        super::state().until = None;
        super::state()
            .config
            .allow
            .insert("ad.doubleclick.net".into());
        assert!(dig("@198.19.0.53", "+notcp", "ad.doubleclick.net").starts_with("198.18."));
        super::state().config.allow.clear();
        super::state().config.enabled = false;
        ready.recv().unwrap();
        assert_eq!(
            dig("@192.0.2.1", "+notcp", "ad.doubleclick.net"),
            "192.0.2.42"
        );
    });
    let tid = rx.recv().unwrap();
    ip("link add br-lan type veth peer name handset");
    ip(&format!("link set handset netns {tid}"));
    ip("addr add 192.0.2.1/24 dev br-lan");
    ip("link set br-lan up");
    fs::write("/proc/sys/net/ipv4/ip_forward", "1").unwrap();
    // Avoid vendor dnsmasq overrides and any shared files in /tmp.
    let udp = std::net::UdpSocket::bind("192.0.2.1:53").unwrap();
    let tcp = std::net::TcpListener::bind("192.0.2.1:53").unwrap();
    fn reply(query: &[u8]) -> Vec<u8> {
        let mut r = query.to_vec();
        r[2..4].copy_from_slice(&[0x81, 0x80]);
        r[7] = 1;
        r.extend([0xc0, 12, 0, 1, 0, 1, 0, 0, 0, 60, 0, 4, 192, 0, 2, 42]);
        r
    }
    thread::spawn(move || loop {
        let mut b = [0; 512];
        let (n, src) = udp.recv_from(&mut b).unwrap();
        udp.send_to(&reply(&b[..n]), src).unwrap();
    });
    thread::spawn(move || {
        use std::io::{Read, Write};
        for mut conn in tcp.incoming().flatten() {
            thread::spawn(move || {
                let mut len = [0; 2];
                if conn.read_exact(&mut len).is_err() {
                    return;
                }
                let mut q = vec![0; u16::from_be_bytes(len) as usize];
                if conn.read_exact(&mut q).is_ok() {
                    let r = reply(&q);
                    conn.write_all(&(r.len() as u16).to_be_bytes()).unwrap();
                    conn.write_all(&r).unwrap();
                }
            });
        }
    });
    fs::write(format!("{dir}/config.yaml"),"mode: global\ndns:\n  enable: true\n  enhanced-mode: fake-ip\n  fake-ip-range: 198.18.0.1/16\n  nameserver: [127.0.0.1]\ntun:\n  enable: true\n  stack: system\n  device: ou-lab\n  auto-route: false\n  dns-hijack: ['any:53', 'tcp://any:53']\n").unwrap();
    let _core = TempChild(
        Command::new(crate::clash::MIHOMO)
            .args(["-d", &dir])
            .stdout(Stdio::inherit())
            .process_group(0)
            .spawn()
            .unwrap(),
    );
    for _ in 0..60 {
        if Command::new("ip")
            .args(["link", "show", "dev", "ou-lab"])
            .output()
            .unwrap()
            .status
            .success()
        {
            break;
        }
        thread::sleep(Duration::from_millis(100));
    }
    ip("route add 198.19.0.53/32 dev ou-lab");
    nft("add table inet test_marks\nadd chain inet test_marks pre { type filter hook prerouting priority -150; policy accept; }\nadd rule inet test_marks pre ip daddr 198.19.0.53 meta mark set 0x20000000\n").unwrap();
    super::state().config.enabled = true;
    // Spawn after unshare, so both worker and commands use the lab namespace.
    let worker = thread::spawn(run);
    for _ in 0..100 {
        if super::state().running || worker.is_finished() {
            break;
        }
        thread::sleep(Duration::from_millis(20));
    }
    if worker.is_finished() {
        worker.join().unwrap().unwrap();
        panic!("worker stopped");
    }
    assert!(healthy());
    go.send(()).unwrap();
    while !client.is_finished() && !worker.is_finished() {
        thread::sleep(Duration::from_millis(50));
    }
    super::state().config.enabled = false;
    worker.join().unwrap().unwrap();
    let _ = go.send(());
    client.join().unwrap();
    let s = super::state();
    for path in [0, 1] {
        assert_eq!(s.stats.paths[path].blocked, 2);
    }
}
