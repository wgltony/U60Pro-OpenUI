//! B31 can boot into 2025, or step REALTIME by a local UTC offset after an
//! otherwise successful sync. Keep UTC, elapsed time and civil time separate.
//! Never change /etc/TZ or depend on the presence of a SIM or a Web client.
mod source;
mod zone;
use crate::storage;
use serde::{Deserialize, Serialize};
use serde_json::{json, Value};
use std::{
    fs,
    path::Path,
    sync::{mpsc, Mutex},
    thread,
    time::{Duration, SystemTime, UNIX_EPOCH},
};
pub use zone::{configure, local_epoch, observe, offset, region, valid_zone};

const FILE: &str = "/data/local/tmp/openui-clock-anchor.json";
const PERIOD: u64 = 3600;
const MAX_SKEW: u64 = 3;
const CHECKPOINT: u64 = 6 * PERIOD;
const MAX_HOLD: u64 = 7 * 86400;
fn plausible(utc: u64) -> bool {
    (1_780_000_000..4_102_444_800).contains(&utc)
}
fn wall() -> u64 {
    SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .unwrap_or_default()
        .as_secs()
}

/// Seconds since this kernel boot, including suspend. Unlike REALTIME this is
/// unaffected by carrier time, SNTP, and our own corrections.
pub(crate) fn boot_seconds() -> u64 {
    let mut t = libc::timespec {
        tv_sec: 0,
        tv_nsec: 0,
    };
    // SAFETY: t is a writable timespec. CLOCK_BOOTTIME is present on B31 Linux.
    if unsafe { libc::clock_gettime(libc::CLOCK_BOOTTIME, &mut t) } == 0 {
        return t.tv_sec.max(0) as u64;
    }
    static START: std::sync::OnceLock<std::time::Instant> = std::sync::OnceLock::new();
    START
        .get_or_init(std::time::Instant::now)
        .elapsed()
        .as_secs()
}

#[derive(Clone, Copy, Debug, Serialize, Deserialize)]
struct Sample {
    utc: u64,
    boot: u64,
}
impl Sample {
    fn at(self, boot: u64) -> Option<u64> {
        let elapsed = boot.checked_sub(self.boot)?;
        let utc = self.utc.checked_add(elapsed)?;
        (elapsed <= MAX_HOLD && plausible(self.utc) && plausible(utc)).then_some(utc)
    }
}

#[derive(Serialize, Deserialize)]
struct Checkpoint {
    boot_id: String,
    sample: Sample,
}
impl Checkpoint {
    fn restore(self, id: &str, boot: u64) -> Option<Sample> {
        if id.is_empty() || self.boot_id != id {
            return None;
        }
        self.sample.at(boot)?;
        Some(self.sample)
    }
}

#[derive(Default)]
struct State {
    anchor: Option<Sample>,
    busy: bool,
    failures: u32,
    next: u64,
    last_write: Option<u64>,
    corrections: u32,
    last_delta: Option<i64>,
    write_failed: bool,
}
static CLOCK: Mutex<Option<State>> = Mutex::new(None);
impl State {
    fn reference(&self, boot: u64) -> Option<u64> {
        self.anchor?.at(boot)
    }
    fn result(&mut self, sample: Option<Sample>, boot: u64) {
        self.busy = false;
        if let Some(s) = sample.filter(|s| s.at(boot).is_some() && boot - s.boot <= 60) {
            self.anchor = Some(s);
            self.failures = 0;
            self.next = boot + PERIOD;
        } else {
            self.failures = self.failures.saturating_add(1);
            self.next = boot + (10u64 << (self.failures - 1).min(5)).min(300);
        }
    }
    // One writer. A time step is repaired from the last verified UTC even with
    // no uplink. Bound the write and recheck rates if another daemon fights us.
    fn repair(&mut self, boot: u64, raw: u64, set: impl FnOnce(u64) -> bool) {
        let Some(utc) = self.reference(boot) else {
            return;
        };
        if raw.abs_diff(utc) <= MAX_SKEW {
            self.write_failed = false;
            return;
        }
        if self.last_write.is_some_and(|t| boot.saturating_sub(t) < 30) {
            return;
        }
        self.last_write = Some(boot);
        if self
            .anchor
            .is_some_and(|s| boot.saturating_sub(s.boot) >= 60)
            && self.failures == 0
        {
            self.next = boot;
        }
        let delta = utc as i64 - raw as i64;
        self.write_failed = !set(utc);
        if self.write_failed {
            eprintln!("[clock] could not verify UTC correction ({delta:+}s)");
        } else {
            self.corrections = self.corrections.saturating_add(1);
            self.last_delta = Some(delta);
            eprintln!("[clock] corrected system UTC {delta:+}s from verified reference");
        }
    }
}

/// Only UTC verified this boot. Do not present 2025 or run switches while
/// waiting for network time; existing screen clients already render '-' safely.
pub fn utc() -> Option<u64> {
    CLOCK.lock().unwrap().as_ref()?.reference(boot_seconds())
}
pub fn skew() -> Option<i64> {
    utc().map(|u| wall() as i64 - u as i64)
}
pub fn status() -> (u16, Value) {
    let (settings, location) = zone::snapshot();
    let clock = CLOCK.lock().unwrap();
    let s = clock.as_ref();
    let boot = boot_seconds();
    let now = s.and_then(|s| s.reference(boot));
    let last = s.and_then(|s| s.anchor);
    let raw = wall();
    let age = last.and_then(|r| boot.checked_sub(r.boot));
    let mode = if now.is_none() {
        "waiting"
    } else if s.is_some_and(|s| s.write_failed) || now.is_some_and(|u| u.abs_diff(raw) > MAX_SKEW) {
        "skew"
    } else if s.is_some_and(|s| s.failures > 0) || age.is_some_and(|a| a > PERIOD + 60) {
        "holdover"
    } else {
        "verified"
    };
    (
        200,
        json!({"ok": true, "data": {
            "config": settings, "location": location, "state": mode, "checking": s.is_some_and(|s| s.busy),
            "utc": now, "system_utc": raw, "offset": now.and_then(|u| settings.minutes(u)),
            "age": age, "skew": now.map(|u| raw as i64-u as i64),
            "corrections": s.map_or(0,|s| s.corrections), "last_delta": s.and_then(|s| s.last_delta),
            "retry_in": s.map(|s| s.next.saturating_sub(boot))
        }}),
    )
}

fn set_clock(utc: u64) -> bool {
    let tv = libc::timeval {
        tv_sec: utc as _,
        tv_usec: 0,
    };
    // SAFETY: tv outlives the call. A null second argument leaves the zone alone.
    (unsafe { libc::settimeofday(&tv, std::ptr::null()) } == 0) && wall().abs_diff(utc) <= 1
}

pub fn start() {
    let id = fs::read_to_string("/proc/sys/kernel/random/boot_id")
        .unwrap_or_default()
        .trim()
        .to_owned();
    let anchor = fs::read(FILE)
        .ok()
        .and_then(|b| serde_json::from_slice::<Checkpoint>(&b).ok())
        .and_then(|c| c.restore(&id, boot_seconds()));
    *CLOCK.lock().unwrap() = Some(State {
        anchor,
        ..State::default()
    });
    zone::start();
    thread::spawn(move || {
        let mut saved = anchor.map(|s| s.boot);
        let (tx, rx) = mpsc::channel::<Option<Sample>>();
        loop {
            let mut checkpoint = None;
            let mut clock = CLOCK.lock().unwrap();
            let state = clock.as_mut().unwrap();
            let boot = boot_seconds();
            if let Ok(sample) = rx.try_recv() {
                state.result(sample, boot);
                if state.failures == 0 {
                    if saved.is_none_or(|v| boot.saturating_sub(v) >= CHECKPOINT) {
                        checkpoint = state.anchor;
                    }
                } else if state.failures == 1 {
                    eprintln!("[clock] no HTTPS consensus; retrying with backoff");
                }
            }
            state.repair(boot, wall(), set_clock);
            // Do not block the local clock guard (or any API) on DNS or TLS.
            let probe = !state.busy && boot >= state.next;
            if probe {
                state.busy = true;
            }
            drop(clock);
            if probe {
                let send = tx.clone();
                thread::spawn(move || {
                    let _ = send.send(source::measure());
                });
            }
            if let Some(sample) = checkpoint.filter(|_| !id.is_empty()) {
                let data = Checkpoint {
                    boot_id: id.clone(),
                    sample,
                };
                if storage::atomic_write(Path::new(FILE), &serde_json::to_vec(&data).unwrap())
                    .is_ok()
                {
                    saved = Some(sample.boot);
                }
            }
            thread::sleep(Duration::from_secs(2));
        }
    });
}

#[cfg(test)]
mod tests;
