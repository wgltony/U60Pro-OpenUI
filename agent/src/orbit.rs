//! Keep dashboard preferences separate: older firmware rejects unknown settings keys.
pub mod lock;
use serde::{Deserialize, Serialize};
use serde_json::{json, Value};
use std::{
    fs,
    os::unix::fs::PermissionsExt,
    path::Path,
    sync::{Mutex, OnceLock},
};

const FILE: &str = "/data/local/tmp/openui-devui/earth.json";
#[derive(Clone, Copy, Default, Serialize, Deserialize, PartialEq, Debug)]
#[serde(deny_unknown_fields)]
pub struct Preferences {
    pub revision: u32,
    pub budget_gb: u32,
    pub midnight: bool,
    #[serde(default)]
    pub byte_rates: bool,
    #[serde(default)]
    pub reduce_motion: bool,
    pub system_card: bool,
    pub hide_names: bool,
    pub skip_glance: bool,
    pub classic: bool,
    #[serde(default)]
    pub sms_preview: bool,
    pub clock_shift_minutes: i16,
}
impl Preferences {
    fn valid(self) -> bool {
        self.budget_gb <= 100_000 && (-840..=840).contains(&self.clock_shift_minutes)
    }
    pub fn flags(&self) -> u8 {
        u8::from(self.midnight)
            | (u8::from(self.system_card) << 1)
            | (u8::from(self.hide_names) << 2)
            | (u8::from(self.skip_glance) << 3)
            | (u8::from(self.classic) << 4)
            | (u8::from(self.byte_rates) << 5)
            | (u8::from(self.reduce_motion) << 6)
            | (u8::from(self.sms_preview) << 7)
    }
}
fn state() -> &'static Mutex<Preferences> {
    static STATE: OnceLock<Mutex<Preferences>> = OnceLock::new();
    STATE.get_or_init(|| {
        Mutex::new(
            fs::read(FILE)
                .ok()
                .and_then(|b| serde_json::from_slice::<Preferences>(&b).ok())
                .filter(|p| p.valid())
                .unwrap_or_default(),
        )
    })
}
pub fn current() -> Preferences {
    *state().lock().unwrap()
}
fn prepare(old: Preferences, body: &[u8]) -> Result<Preferences, u16> {
    let mut next: Preferences = serde_json::from_slice(body).map_err(|_| 400u16)?;
    if !next.valid() {
        return Err(400);
    }
    if next.revision != old.revision {
        return Err(409);
    }
    if next != old {
        next.revision = old.revision.checked_add(1).ok_or(409u16)?;
    }
    Ok(next)
}
fn save(p: Preferences) -> std::io::Result<()> {
    let path = Path::new(FILE);
    let dir = path.parent().unwrap();
    fs::create_dir_all(dir)?;
    fs::set_permissions(dir, fs::Permissions::from_mode(0o700))?;
    crate::storage::atomic_write(path, &serde_json::to_vec(&p)?)
}
pub fn update(body: &[u8]) -> (u16, Value) {
    let mut old = state().lock().unwrap();
    let next = match prepare(*old, body) {
        Ok(p) => p,
        Err(409) => {
            return (
                409,
                json!({"ok":false,"error":"Earth settings have changed. Reload and try again."}),
            )
        }
        Err(_) => return (400, json!({"ok":false,"error":"Invalid Earth settings"})),
    };
    if *old != next && save(next).is_err() {
        return (
            500,
            json!({"ok":false,"error":"Cannot save DevUI settings"}),
        );
    }
    *old = next;
    (200, json!({"ok":true,"data":next}))
}
// A panel may only toggle these five presentation options, never the PIN,
// privacy policy, budget, clock, or startup menu. Compare revisions with Web.
fn flip(mut p: Preferences, arg: &str) -> Option<Preferences> {
    let (rev, option) = arg.split_once(' ')?;
    if rev.parse::<u32>().ok()? != p.revision {
        return None;
    }
    let field = match option {
        "night" => &mut p.midnight,
        "cpu" => &mut p.system_card,
        "wake" => &mut p.skip_glance,
        "units" => &mut p.byte_rates,
        "motion" => &mut p.reduce_motion,
        _ => return None,
    };
    *field = !*field;
    Some(p)
}
pub fn panel_change(arg: &str) -> String {
    let Some(next) = flip(current(), arg) else {
        return "ERR changed\n".into();
    };
    let (code, _) = update(&serde_json::to_vec(&next).unwrap());
    if code != 200 {
        return "ERR save\n".into();
    }
    let saved = current();
    format!("SAVED {} {}\n", saved.revision, saved.flags())
}
/// Reports whether custom/preset RGB565 frames are active vs built-in Earth glow.
pub fn wall_status() -> (u16, Value) {
    let dir = Path::new(FILE).parent().unwrap();
    let active = |name: &str| {
        fs::metadata(dir.join(name)).is_ok_and(|m| m.is_file() && m.len() == (320 * 480 * 2) as u64)
    };
    (
        200,
        json!({"ok":true,"data":{"home":active("home.rgb565"),"wake":active("wake.rgb565")}}),
    )
}
/// A single reset byte or exactly one little-endian RGB565 frame. Fixed destinations only.
pub fn wall(wake: bool, body: &[u8]) -> (u16, Value) {
    if body != [0] && body.len() != 320 * 480 * 2 {
        return (400, json!({"ok":false,"error":"Invalid wallpaper size"}));
    }
    let name = if wake { "wake.rgb565" } else { "home.rgb565" };
    let dir = Path::new(FILE).parent().unwrap();
    if fs::create_dir_all(dir)
        .and_then(|_| fs::set_permissions(dir, fs::Permissions::from_mode(0o700)))
        .and_then(|_| crate::storage::atomic_write(&dir.join(name), body))
        .is_err()
    {
        return (500, json!({"ok":false,"error":"Wallpaper failed"}));
    }
    (200, json!({"ok":true,"data":{}}))
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn bounds_stale_and_unknown_fields() {
        assert_eq!(wall(true, &[1]).0, 400);
        assert_eq!(wall(false, &[0; 1024]).0, 400);
        let old = Preferences::default();
        assert_eq!(flip(old, "0 motion").unwrap().flags(), 64);
        assert!(flip(old, "0 privacy").is_none() && flip(old, "1 units").is_none());
        let mut body = json!(old);
        assert_eq!(prepare(old, body.to_string().as_bytes()), Ok(old));
        body["hide_names"] = json!(true);
        body["budget_gb"] = json!(99);
        let p = prepare(old, body.to_string().as_bytes()).unwrap();
        assert_eq!((p.flags(), p.revision), (4, 1));
        assert_eq!(prepare(p, body.to_string().as_bytes()), Err(409));
        for (key, v) in [
            ("budget_gb", 100001),
            ("budget_gb", -1),
            ("clock_shift_minutes", 841),
            ("extra", 1),
        ] {
            let mut bad = body.clone();
            bad[key] = json!(v);
            assert_eq!(prepare(old, bad.to_string().as_bytes()), Err(400));
        }
    }
}
