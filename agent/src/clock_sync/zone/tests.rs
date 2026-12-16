use super::*;
const NOW: u64 = 1_797_389_389;
fn choose(
    w: &mut Watch,
    old: &Settings,
    hint: Option<i16>,
    votes: &[&str],
    boot: u64,
) -> (Settings, Diagnosis) {
    let mut d = Diagnosis {
        carrier: hint,
        ..Diagnosis::default()
    };
    let picked = w.choose(
        old,
        &mut d,
        &votes.iter().map(|s| s.to_string()).collect::<Vec<_>>(),
        NOW,
        boot,
    );
    (picked, d)
}
#[test]
fn travel_portal_and_vpn_conflicts() {
    let mut w = Watch::default();
    let (mi, _) = choose(
        &mut w,
        &Settings::default(),
        Some(-300),
        &["America/Detroit"],
        0,
    );
    assert_eq!(mi.zone.as_deref(), Some("America/Detroit"));
    let (vpn, d) = choose(
        &mut w,
        &mi,
        Some(-300),
        &["Europe/London", "Europe/London"],
        60,
    );
    assert!(d.conflict);
    assert_eq!(vpn, mi);
    assert_eq!(choose(&mut w, &mi, None, &[], 120).0, mi);
    let (ca, d) = choose(
        &mut w,
        &mi,
        Some(-480),
        &["America/Detroit", "America/Los_Angeles"],
        180,
    );
    assert!(!d.conflict);
    assert_eq!(ca.minutes(NOW), Some(-480));
    assert_eq!(choose(&mut w, &ca, None, &["Asia/Shanghai"], 240).0, ca);
    let (hold, d) = choose(&mut w, &ca, None, &["Asia/Shanghai", "Asia/Shanghai"], 300);
    assert!(d.pending);
    assert_eq!(hold, ca);
    let (cn, d) = choose(&mut w, &ca, None, &["Asia/Shanghai", "Asia/Shanghai"], 360);
    assert!(!d.pending);
    assert_eq!(cn.minutes(NOW), Some(480));
    let (hold, d) = choose(&mut w, &cn, Some(345), &[], 420);
    assert!(d.pending);
    assert_eq!(hold, cn);
    assert_eq!(
        choose(&mut w, &cn, Some(345), &[], 480).0.minutes(NOW),
        Some(345)
    );
}
#[test]
fn manual_and_migration() {
    assert_eq!(Settings::legacy(0).mode, Mode::Auto);
    let old = Settings::legacy(-210);
    assert_eq!(old.mode, Mode::Fixed);
    assert_eq!(old.minutes(NOW), Some(-210));
    let edit = |name: &str, revision| {
        change(
            &old,
            Edit {
                revision,
                mode: Mode::Region,
                zone: Some(name.into()),
                offset: 0,
            },
        )
    };
    assert_eq!(edit("America/Detroit", 1), Err(409));
    assert_eq!(edit("America/Invalid", 0), Err(400));
    let city = edit("Asia/Tokyo", 0).unwrap();
    assert_eq!(city.minutes(NOW), Some(540));
    let auto = change(
        &city,
        Edit {
            revision: 1,
            mode: Mode::Auto,
            zone: None,
            offset: 0,
        },
    )
    .unwrap();
    assert_eq!(auto.minutes(NOW), Some(540));
    assert!(change(
        &auto,
        Edit {
            revision: 2,
            mode: Mode::Fixed,
            zone: None,
            offset: 999
        }
    )
    .is_err());
}
#[test]
fn nitz_only_when_registered_and_synced() {
    let mut v =
        json!({"service":"online","sim_status":"ready","nitz_sync_flag":1,"nitz_timezone":"-5."});
    assert_eq!(carrier(&v), Some(-300));
    v["service"] = json!("limited");
    assert_eq!(carrier(&v), None);
    v["service"] = json!("offline");
    v["nitz_sync_flag"] = json!(0);
    assert_eq!(carrier(&v), None);
    for (s, m) in [
        ("+5.75", 345),
        ("-3.30", -210),
        ("+5:45", 345),
        ("0", 0),
        ("-05.00", -300),
    ] {
        assert_eq!(parse_nitz(s), Some(m));
    }
    for s in ["", "n/a", "-", "15", "14.5", "-98.5", "5.17"] {
        assert_eq!(parse_nitz(s), None);
    }
}
#[test]
#[ignore = "real B31 cellular HTTPS lookup only"]
fn device_ip() {
    let choices: Vec<_> = SITES
        .iter()
        .filter_map(|url| ip_zone("rmnet_data0", url))
        .collect();
    assert!(
        choices.len() >= 2
            && choices
                .iter()
                .any(|z| choices.iter().filter(|x| *x == z).count() >= 2)
    );
}
