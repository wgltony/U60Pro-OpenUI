//! Date is only a UTC estimate (one-second resolution). Two independent HTTPS
//! origins must agree after accounting for time between requests. Never follow
//! redirects, reuse cached responses, or set the clock from unauthenticated input.
use super::{boot_seconds, plausible, wall, Sample};
use std::{
    process::Command,
    time::{Duration, UNIX_EPOCH},
};

const CA: &str = "/etc/ssl/certs/ca-certificates.crt";
// Separate operators. The first also works when the resolver is not ready yet.
const SITES: [(&str, &str); 4] = [
    ("1.1.1.1", "/"),
    ("www.gstatic.com", "/generate_204"),
    ("www.baidu.com", "/"),
    ("www.qq.com", "/"),
];

pub(super) fn http_date(text: &str) -> Option<u64> {
    let t = httpdate::parse_http_date(text.trim()).ok()?;
    Some(t.duration_since(UNIX_EPOCH).ok()?.as_secs())
}

fn headers(bytes: &[u8]) -> Option<u64> {
    let text = std::str::from_utf8(bytes).ok()?;
    // Ignore interim responses, but never treat a body as another header.
    for block in text.split("\r\n\r\n").take_while(|b| !b.is_empty()) {
        let mut lines = block.lines();
        let mut status = lines.next()?.split_whitespace();
        if !status.next()?.starts_with("HTTP/") {
            return None;
        }
        match status.next()?.parse::<u16>().ok()? {
            100..=199 => continue,
            200..=399 => (),
            _ => return None,
        }
        let mut date = None;
        for line in lines {
            let (k, v) = line.split_once(':')?;
            if k.eq_ignore_ascii_case("age") && v.trim() != "0" {
                return None;
            }
            if k.eq_ignore_ascii_case("date") {
                if date.is_some() {
                    return None;
                }
                date = Some(http_date(v)?);
            }
        }
        return date.filter(|&t| plausible(t));
    }
    None
}

fn curl(host: &str, path: &str, tls: bool) -> Result<Option<Sample>, ()> {
    let scheme = if tls { "https" } else { "http" };
    let start = boot_seconds();
    let url = format!("{scheme}://{host}{path}?time={start}");
    let out = process_runner::output(
        Command::new("/usr/bin/curl").args([
            "-q",
            "-sI",
            "--http1.1",
            "--noproxy",
            "*",
            "--cacert",
            CA,
            "--connect-timeout",
            "2",
            "--max-time",
            "4",
            "-H",
            "Cache-Control: no-cache",
            &url,
        ]),
        None,
        Duration::from_secs(5),
        32 * 1024,
    )
    .ok();
    // A certificate-date failure can mean the modem booted into the past.
    if out.as_ref().and_then(|v| v.status.code()) == Some(60) {
        return Err(());
    }
    Ok(out
        .filter(|o| o.status.success())
        .and_then(|o| timed(start, &o.stdout)))
}

fn timed(start: u64, stdout: &[u8]) -> Option<Sample> {
    let end = boot_seconds();
    if end.checked_sub(start)? > 4 {
        return None;
    }
    Some(Sample {
        utc: headers(stdout)?,
        boot: end,
    })
}

// On a cold boot, a plain Date may suggest *when to validate certificates*,
// never a value to write to CLOCK_REALTIME. B31 includes OpenSSL 3. Do not
// turn off hostname, chain or validity checks, even temporarily. Servers which
// close without a TLS close_notify must still deliver the complete HEAD block.
fn bootstrap(host: &str, path: &str, hint: u64) -> Option<Sample> {
    let start = boot_seconds();
    let check = if host.parse::<std::net::IpAddr>().is_ok() {
        "-verify_ip"
    } else {
        "-verify_hostname"
    };
    let request = format!("HEAD {path}?time={start} HTTP/1.1\r\nConnection: close\r\nHost: {host}\r\nCache-Control: no-cache\r\n\r\n");
    let out = process_runner::output(
        Command::new("/usr/bin/openssl").args([
            "s_client",
            "-quiet",
            "-ignore_unexpected_eof",
            "-verify_return_error",
            "-attime",
            &hint.to_string(),
            "-CAfile",
            CA,
            check,
            host,
            "-servername",
            host,
            "-connect",
            &format!("{host}:443"),
        ]),
        Some(request.as_bytes()),
        Duration::from_secs(4),
        32 * 1024,
    )
    .ok()?;
    if !out.status.success() || !out.stdout.windows(4).any(|s| s == b"\r\n\r\n") {
        return None;
    }
    timed(start, &out.stdout).filter(|s| s.utc.abs_diff(hint) <= 10)
}

fn agree(seen: &mut Vec<Sample>, sample: Sample) -> Option<Sample> {
    for s in seen.iter() {
        let prev = s.at(sample.boot)?;
        if prev.abs_diff(sample.utc) <= 3 {
            return Some(Sample {
                utc: (prev + sample.utc) / 2,
                ..sample
            });
        }
    }
    seen.push(sample);
    None
}

fn cold_start() -> Option<Sample> {
    // A captive portal's hint cannot authenticate either HTTPS endpoint.
    let hint = SITES
        .iter()
        .find_map(|&(h, p)| curl(h, p, false).ok().flatten())?;
    let mut seen = vec![];
    for (host, path) in SITES {
        if let Some(s) = bootstrap(host, path, hint.at(boot_seconds())?) {
            if let Some(pair) = agree(&mut seen, s) {
                return Some(pair);
            }
        }
    }
    None
}

pub(super) fn measure() -> Option<Sample> {
    let mut seen = vec![];
    let mut cert_error = !plausible(wall());
    for (host, path) in SITES {
        match curl(host, path, true) {
            Ok(Some(s)) => {
                if let Some(pair) = agree(&mut seen, s) {
                    return Some(pair);
                }
            }
            Err(()) => cert_error = true,
            _ => (),
        }
    }
    if cert_error {
        cold_start()
    } else {
        None
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn reject_cache_interception_and_ambiguous_dates() {
        let good = "Date: Wed, 16 Dec 2026 02:51:09 GMT";
        let parse =
            |code, h: &str| headers(format!("HTTP/1.1 {code} OK\r\n{h}\r\n\r\n").as_bytes());
        assert!(parse(204, good).is_some());
        assert!(parse(301, &format!("{good}\r\nAge: 0")).is_some());
        for h in [
            format!("{good}\r\nAGE: 77"),
            format!("{good}\r\n{good}"),
            "Date: Fri, 30 Feb 2029 16:02:02 GMT".into(),
            "Date: Thu, 01 Jan 1970 00:00:00 GMT".into(),
        ] {
            assert!(parse(200, &h).is_none());
        }
        assert!(parse(500, good).is_none());
        assert!(parse(200, "Location: /login").is_none());
    }
    #[test]
    fn one_bad_source_is_not_a_clock() {
        let mut seen = vec![];
        let mut add = |utc, boot| agree(&mut seen, Sample { utc, boot });
        assert!(add(1_793_000_000, 1).is_none());
        assert!(add(1_793_018_000, 4).is_none());
        assert_eq!(add(1_793_018_006, 10).unwrap().utc, 1_793_018_006);
    }
    #[test]
    #[ignore = "read-only HTTPS and B31 boot-time TLS probes on real hardware"]
    fn device_sources() {
        let a = measure().expect("two live TLS sources");
        let b = cold_start().expect("TLS bootstrap with alternate validation time");
        assert!(a.at(b.boot).unwrap().abs_diff(b.utc) <= 4);
        assert!(b.utc.abs_diff(wall()) < 5);
    }
}
