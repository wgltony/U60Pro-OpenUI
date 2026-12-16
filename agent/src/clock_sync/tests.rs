use super::*;
const NOW: u64 = 1_797_389_389;

#[test]
fn boot_rollback_and_carrier_steps_repaired_while_offline() {
    let mut s = State::default();
    s.repair(2, 1_735_948_800, |_| panic!("no reference yet"));
    s.result(Some(Sample { utc: NOW, boot: 3 }), 5);
    let mut calls = vec![];
    for (boot, delta) in [(5, -61_424_109i64), (600, -18001), (900, 28800)] {
        let expected = NOW + boot - 3;
        s.repair(boot, expected.checked_add_signed(delta).unwrap(), |u| {
            calls.push(u);
            u == expected
        });
        assert_eq!(s.last_delta, Some(-delta));
        s.repair(boot + 1, expected + 99999, |_| panic!("rate limit"));
        s.repair(boot + 31, expected + 29, |_| panic!("small skew"));
    }
    assert_eq!(calls, [NOW + 2, NOW + 597, NOW + 897]);
    assert_eq!(s.corrections, 3);
    s.result(None, 902);
    assert_eq!(s.reference(903), Some(NOW + 900));
    assert_eq!(s.next, 912);
    for _ in 0..20 {
        s.result(None, 1000);
    }
    assert_eq!(s.next, 1300);
    s.repair(1010, NOW, |_| false);
    assert!(s.write_failed);
    assert_eq!(s.reference(1040), Some(NOW + 1037));
    assert_eq!(s.reference(4 + MAX_HOLD), None);
}
#[test]
fn never_restore_other_boot_or_stale_sample() {
    let checkpoint = || Checkpoint {
        boot_id: "a".to_owned(),
        sample: Sample {
            utc: NOW,
            boot: 300,
        },
    };
    assert!(checkpoint().restore("a", 299).is_none());
    assert!(checkpoint().restore("b", 305).is_none());
    assert!(checkpoint().restore("", 305).is_none());
    assert_eq!(
        checkpoint().restore("a", 360).unwrap().at(360),
        Some(NOW + 60)
    );
    assert!(checkpoint().restore("a", 301 + MAX_HOLD).is_none());
    let mut s = State::default();
    s.result(Some(checkpoint().sample), 400);
    assert_eq!(s.reference(400), None);
    s.result(Some(checkpoint().sample), 200);
    assert_eq!(s.reference(200), None);
}
#[test]
fn zone_rules_cross_midnight_and_dst() {
    let seconds = |s: &str| s.parse::<jiff::Timestamp>().unwrap().as_second() as u64;
    for (ts, m) in [
        ("2026-03-08T06:59:59Z", -300),
        ("2026-03-08T07:00:00Z", -240),
        ("2026-11-01T05:59:59Z", -240),
        ("2026-11-01T06:00:00Z", -300),
    ] {
        assert_eq!(offset("America/Detroit", seconds(ts)), Some(m));
    }
    assert_eq!(offset("Asia/Kathmandu", NOW), Some(345));
    assert_eq!(offset("Australia/Adelaide", NOW), Some(630));
    assert_eq!(offset("UTC", NOW), Some(0));
    let t = seconds("2026-12-16T02:49:49Z");
    let local = t
        .checked_add_signed(i64::from(offset("America/Detroit", t).unwrap()) * 60)
        .unwrap();
    assert_eq!(local, seconds("2026-12-15T21:49:49Z"));
    assert!(!valid_zone("/etc/passwd") && !valid_zone("EST") && !valid_zone("Asia/Nowhere"));
}
