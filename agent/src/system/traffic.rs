//! Actual uplink display. Never add relay bytes to the carrier's usage counters.
use super::{SpeedHistory, WwanLive};
use crate::wifi_uplink::State;
use serde::Serialize;
use std::time::Instant;

type Pair = (u64, u64);

#[derive(Default)]
pub(super) struct Traffic {
    last: Option<(Instant, char, Option<Pair>)>,
    fallback: Option<(Instant, Option<Pair>)>,
    history: SpeedHistory,
    rates: Option<(f64, f64)>,
    today: Option<u64>,
    cycle: Option<u64>,
    extra: Option<u64>,
}

#[derive(Serialize)]
pub struct ActiveTraffic {
    pub source: char,
    pub down_kbps: Option<u32>,
    pub up_kbps: Option<u32>,
    pub today_bytes: Option<u64>,
    pub cycle_bytes: Option<u64>,
    pub fallback_secs: Option<u64>,
    pub fallback_bytes: Option<u64>,
    pub history: Vec<(u32, u32)>,
}

fn delta(now: Pair, base: Pair) -> Option<Pair> {
    Some((now.0.checked_sub(base.0)?, now.1.checked_sub(base.1)?))
}

impl Traffic {
    pub(super) fn sample(&mut self, modem: Option<&WwanLive>, estimated: Option<(f64, f64)>) {
        let (state, relay) = crate::wifi_uplink::traffic_sample();
        self.record(Instant::now(), state, relay, modem, estimated);
    }

    fn record(
        &mut self,
        now: Instant,
        state: State,
        relay: Option<Pair>,
        modem: Option<&WwanLive>,
        estimated: Option<(f64, f64)>,
    ) {
        let source = match state {
            State::Online => 'r',
            State::LoggingIn => 'g',
            _ => 'c',
        };
        let last = self.last.replace((now, source, relay));
        let same = last.filter(|(at, prev, _)| {
            *prev == source && now.duration_since(*at).as_secs_f64() <= 4.0
        });
        self.today = modem.and_then(|w| w.today);
        self.cycle = modem.and_then(|w| w.cycle);
        let mobile = modem.map(|w| (w.rx_bytes, w.tx_bytes));
        // An explicit off, first boot or an expired login is not a relay failure.
        if source != 'c' || state == State::Off {
            self.fallback = None;
        } else if matches!(last, Some((_, 'r', _))) {
            self.fallback = Some((now, mobile));
        }
        self.extra = None;
        if let Some((_, base)) = self.fallback.as_mut() {
            if let (Some(pair), Some(initial)) = (mobile, *base) {
                self.extra = delta(pair, initial).and_then(|(rx, tx)| rx.checked_add(tx));
                // Once the modem has reset, no later counter can restore the missing interval.
                if self.extra.is_none() {
                    *base = None;
                }
            }
        }
        self.rates = if source == 'c' {
            modem.map(|w| (w.rx_speed, w.tx_speed)).or(estimated)
        } else {
            same.and_then(|(at, _, previous)| {
                let elapsed = now.duration_since(at).as_secs_f64();
                let (rx, tx) = delta(relay?, previous?)?;
                (elapsed >= 0.1).then(|| (rx as f64 / elapsed, tx as f64 / elapsed))
            })
        };
        if same.is_none() || self.rates.is_none() {
            self.history = SpeedHistory::default();
        }
        if let Some((rx, tx)) = self.rates {
            self.history.push(rx, tx);
        }
    }

    pub(super) fn view(&self, now: Instant) -> ActiveTraffic {
        let fresh = self
            .last
            .filter(|(at, _, _)| now.duration_since(*at).as_secs() < 5);
        let rates = fresh.and(self.rates);
        let kbps = |v: f64| (v * 0.008).round() as u32;
        ActiveTraffic {
            source: fresh.map_or('-', |(_, s, _)| s),
            down_kbps: rates.map(|r| kbps(r.0)),
            up_kbps: rates.map(|r| kbps(r.1)),
            today_bytes: fresh.and(self.today),
            cycle_bytes: fresh.and(self.cycle),
            fallback_secs: fresh
                .and(self.fallback)
                .map(|(start, _)| now.duration_since(start).as_secs()),
            fallback_bytes: fresh.and(self.extra),
            history: if fresh.is_some() {
                self.history.points.iter().copied().collect()
            } else {
                vec![]
            },
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::time::Duration;
    #[test]
    fn never_mix_interfaces_or_bridge_resets_and_gaps() {
        let mut t = Traffic::default();
        let start = Instant::now();
        let mut read = |s, state, rx: Option<u64>, wwan| {
            let now = start + Duration::from_secs(s);
            let w = WwanLive {
                rx_bytes: wwan,
                tx_bytes: 5,
                rx_speed: 125000.0,
                tx_speed: 0.0,
                today: Some(4321),
                cycle: None,
            };
            t.record(now, state, rx.map(|r| (r, 0)), Some(&w), None);
            t.view(now)
        };
        assert_eq!(read(0, State::Off, None, 100).down_kbps, Some(1000));
        assert_eq!(read(1, State::LoggingIn, Some(200), 100).down_kbps, None);
        assert_eq!(read(2, State::Online, Some(300), 100).down_kbps, None);
        assert_eq!(read(4, State::Online, Some(20300), 100).down_kbps, Some(80));
        let wifi = read(6, State::Online, Some(40300), 100);
        assert_eq!(wifi.history, vec![(80, 0)]);
        assert_eq!(wifi.today_bytes, Some(4321));
        assert_eq!(read(7, State::Online, Some(3), 100).down_kbps, None);
        assert_eq!(read(8, State::Online, None, 100).down_kbps, None);
        assert!(read(9, State::NoInternet, None, 120).history.is_empty());
        assert_eq!(
            read(10, State::Checking, None, 130).fallback_bytes,
            Some(10)
        );
        assert_eq!(read(11, State::Checking, None, 1).fallback_bytes, None);
        assert_eq!(read(12, State::Checking, None, 500).fallback_bytes, None);
        assert_eq!(read(13, State::Off, None, 505).fallback_secs, None);
        assert_eq!(t.view(start + Duration::from_secs(22)).source, '-');
    }
}
