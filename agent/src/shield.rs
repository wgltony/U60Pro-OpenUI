//! Local, opt-in protection. Never store DNS query names or client identifiers.
//! Recent matches contain only rule suffixes, and live solely in RAM.
mod filter;
mod packet;
use crate::storage;
use serde::{Deserialize, Serialize};
use serde_json::{json, Value};
use std::{
    collections::{BTreeSet, HashSet, VecDeque},
    fs,
    path::Path,
    sync::{LazyLock, Mutex, MutexGuard, OnceLock},
    thread,
    time::{Duration, Instant},
};

const CONFIG: &str = "/data/local/tmp/openui-shield.json";
// Keep the original path: an existing Light installation needs no migration.
// Derive the tier from the file, so it cannot get out of sync on a restart.
const LIST: &str = "/data/local/tmp/openui-shield-light.txt";
pub const LIMIT: usize = 10 * 1024 * 1024;
pub const HEADER_LIMIT: usize = 512;
const BASIC: &str = include_str!("shield/basic.txt");
static BASE: LazyLock<HashSet<&'static str>> = LazyLock::new(|| BASIC.lines().collect());
static STATE: LazyLock<Mutex<State>> = LazyLock::new(|| Mutex::new(State::default()));
static WRITER: Mutex<()> = Mutex::new(());
static WORKER: OnceLock<thread::Thread> = OnceLock::new();
type Response = (u16, Value);

#[derive(Clone, Default, Serialize, Deserialize)]
#[serde(deny_unknown_fields)]
struct Config {
    revision: u64,
    enabled: bool,
    enhanced: bool,
    allow: BTreeSet<String>,
    block: BTreeSet<String>,
}
fn domain(s: &str) -> bool {
    s.len() <= 253
        && s.rsplit_once('.')
            .is_some_and(|(_, t)| t.bytes().any(|c| c.is_ascii_alphabetic()))
        && s.split('.').all(|label| {
            (1..=63).contains(&label.len())
                && !label.starts_with('-')
                && !label.ends_with('-')
                && label
                    .bytes()
                    .all(|c| c.is_ascii_lowercase() || c.is_ascii_digit() || c == b'-')
        })
}
fn local(s: &str) -> bool {
    [".arpa", ".lan", ".local", ".localhost", ".home"]
        .iter()
        .any(|t| s.ends_with(t))
}
fn normalize(s: &str) -> String {
    let s = s.trim();
    s.strip_suffix('.').unwrap_or(s).to_ascii_lowercase()
}
impl Config {
    fn validate(&mut self) -> bool {
        for list in [&mut self.allow, &mut self.block] {
            if list.len() > 500 {
                return false;
            }
            *list = list.iter().map(|d| normalize(d)).collect();
            if list.iter().any(|d| !domain(d) || local(d)) {
                return false;
            }
        }
        self.allow.is_disjoint(&self.block)
    }
}
#[derive(Clone, Copy, Debug, PartialEq, Serialize, Deserialize)]
enum Tier {
    Light,
    Normal,
    Pro,
    #[serde(rename = "Pro++")]
    ProPlus,
    Ultimate,
}

#[derive(Default)]
struct Feed {
    tier: Option<Tier>,
    version: String,
    domains: HashSet<Box<str>>,
}
impl Feed {
    fn parse(raw: &[u8]) -> Option<Self> {
        if raw.len() > LIMIT {
            return None;
        }
        let text = std::str::from_utf8(raw).ok()?;
        let mut lines = text.lines().peekable();
        let (title, _) = lines
            .next()?
            .strip_prefix("# Title: HaGeZi's Multi ")?
            .split_once(" - ")?;
        let tier = match title {
            "LIGHT" => Tier::Light,
            "NORMAL" => Tier::Normal,
            "PRO" => Tier::Pro,
            "PRO++" => Tier::ProPlus,
            "ULTIMATE" => Tier::Ultimate,
            _ => return None,
        };
        let mut expected = None;
        let mut version = None;
        while let Some(s) = lines.next_if(|s| s.starts_with('#')) {
            if let Some(v) = s.strip_prefix("# Version: ") {
                if version.replace(v).is_some() {
                    return None;
                }
            } else if let Some(n) = s.strip_prefix("# Number of entries: ") {
                if expected.replace(n.parse::<usize>().ok()?).is_some() {
                    return None;
                }
            } else if s.starts_with("# Title:")
                || (s.starts_with("# Syntax:") && s != "# Syntax: Domains (without subdomains)")
            {
                return None;
            }
        }
        let expected = expected?;
        let version = version?;
        if !(10_000..=500_000).contains(&expected)
            || expected > raw.len() / 4
            || !(8..=32).contains(&version.len())
            || !version
                .split('.')
                .all(|v| !v.is_empty() && v.bytes().all(|b| b.is_ascii_digit()))
        {
            return None;
        }
        let mut domains = HashSet::with_capacity(expected);
        for s in lines.filter(|s| !s.is_empty()) {
            if domains.len() == expected || !domain(s) || !domains.insert(s.into()) {
                return None;
            }
        }
        (domains.len() == expected).then(|| Self {
            tier: Some(tier),
            version: version.into(),
            domains,
        })
    }
}
#[derive(Default, Serialize)]
struct Counts {
    queries: u64,
    blocked: u64,
}
#[derive(Serialize)]
struct Hit {
    rule: String,
    path: usize,
    count: u64,
}
#[derive(Default)]
struct Stats {
    paths: [Counts; 3],
    recent: VecDeque<Hit>,
}
#[derive(Default)]
struct State {
    config: Config,
    feed: Feed,
    stats: Stats,
    until: Option<Instant>,
    running: bool,
    failed: bool,
}
fn state() -> MutexGuard<'static, State> {
    STATE.lock().unwrap()
}
fn suffix(mut name: &str, contains: impl Fn(&str) -> bool) -> Option<&str> {
    loop {
        if contains(name) {
            return Some(name);
        }
        name = name.split_once('.')?.1;
    }
}
impl State {
    fn paused(&self) -> u64 {
        self.until
            .and_then(|t| t.checked_duration_since(Instant::now()))
            .map_or(0, |d| d.as_secs() + 1)
    }
    fn status(&self) -> &'static str {
        if !self.config.enabled {
            "off"
        } else if self.failed {
            "error"
        } else if !self.running {
            "starting"
        } else if self.paused() > 0 {
            "paused"
        } else {
            "active"
        }
    }
    fn evaluate<'a>(&self, name: &'a str) -> (&'static str, &'a str) {
        if local(name) {
            return ("local", "");
        }
        if let Some(rule) = suffix(name, |d| self.config.allow.contains(d)) {
            return ("allow", rule);
        }
        if let Some(rule) = suffix(name, |d| self.config.block.contains(d)) {
            return ("custom", rule);
        }
        if let Some(rule) = suffix(name, |d| BASE.contains(d)) {
            return ("basic", rule);
        }
        if self.config.enhanced {
            if let Some(rule) = suffix(name, |d| self.feed.domains.contains(d)) {
                return ("light", rule);
            }
        }
        ("pass", "")
    }
    fn inspect(&mut self, name: &str, mark: u32) -> bool {
        if self.status() != "active" {
            return false;
        }
        let path = if mark & 0x40000000 != 0 {
            2
        } else if mark & 0x20000000 != 0 {
            1
        } else {
            0
        };
        let (kind, rule) = self.evaluate(name);
        self.stats.paths[path].queries += 1;
        if !matches!(kind, "basic" | "light" | "custom") {
            return false;
        }
        self.stats.paths[path].blocked += 1;
        let hits = &mut self.stats.recent;
        let count = hits
            .iter()
            .position(|x| x.rule == rule && x.path == path)
            .and_then(|i| hits.remove(i))
            .map_or(1, |x| x.count + 1);
        hits.push_front(Hit {
            rule: rule.to_owned(),
            path,
            count,
        });
        hits.truncate(16);
        true
    }
}
pub fn panel() -> String {
    let s = state();
    format!(
        "{}\t{}\t{}\t{}",
        s.status(),
        s.stats.paths.iter().map(|v| v.blocked).sum::<u64>(),
        s.config.revision,
        s.paused()
    )
}
pub fn start() {
    let mut config = fs::read(CONFIG)
        .ok()
        .and_then(|b| serde_json::from_slice::<Config>(&b).ok())
        .and_then(|mut c| c.validate().then_some(c))
        .unwrap_or_default();
    let feed = fs::metadata(LIST)
        .ok()
        .filter(|m| m.len() <= LIMIT as u64)
        .and_then(|_| fs::read(LIST).ok())
        .and_then(|b| Feed::parse(&b))
        .unwrap_or_default();
    config.enhanced &= !feed.domains.is_empty();
    *state() = State {
        config,
        feed,
        ..State::default()
    };
    let worker = thread::spawn(filter::supervise);
    let _ = WORKER.set(worker.thread().clone());
}
fn ok(data: Value) -> Response {
    (200, json!({"ok":true,"data":data}))
}
fn err(status: u16, msg: &str) -> Response {
    (status, json!({"ok":false,"error":msg}))
}
pub fn get() -> Response {
    let s = state();
    ok(
        json!({"config":s.config,"state":s.status(),"pause_seconds":s.paused(),"basic":BASE.len(),
            "version":s.feed.version,"tier":s.feed.tier,"entries":s.feed.domains.len(),
            "light":if s.feed.tier == Some(Tier::Light) {s.feed.domains.len()} else {0},
            "paths":s.stats.paths,"recent":s.stats.recent}),
    )
}
pub fn update(body: &[u8]) -> Response {
    let Ok(mut next) = serde_json::from_slice::<Config>(body) else {
        return err(400, "Invalid DNS settings");
    };
    if !next.validate() {
        return err(400, "Invalid or conflicting domain");
    }
    save(next, Path::new(CONFIG))
}

#[derive(Debug, PartialEq, Clone, Copy)]
pub enum PanelAction {
    Enable,
    Disable,
    Pause,
    Resume,
}

// The panel never receives or submits rule lists. save() checks the revision
// again under WRITER so a concurrent Web save cannot be overwritten.
pub fn panel_change(revision: u64, action: PanelAction) -> Response {
    change(revision, action, Path::new(CONFIG))
}
fn change(revision: u64, action: PanelAction, path: &Path) -> Response {
    let mut s = state();
    if revision != s.config.revision {
        return err(409, "DNS settings changed");
    }
    match action {
        PanelAction::Pause if s.status() == "active" => {
            s.until = Some(Instant::now() + Duration::from_secs(300));
        }
        PanelAction::Resume if s.paused() > 0 => s.until = None,
        PanelAction::Enable | PanelAction::Disable => {
            let mut next = s.config.clone();
            next.enabled = action == PanelAction::Enable;
            if next.enabled == s.config.enabled {
                return err(409, "DNS settings changed");
            }
            drop(s);
            return save(next, path);
        }
        _ => return err(409, "DNS status changed"),
    }
    ok(Value::Null)
}

fn save(mut next: Config, path: &Path) -> Response {
    let _w = WRITER.lock().unwrap();
    {
        let s = state();
        if next.revision != s.config.revision {
            return err(409, "DNS settings changed");
        }
        if next.enhanced && s.feed.domains.is_empty() {
            return err(400, "Install a HaGeZi list first");
        }
    }
    next.revision = next.revision.wrapping_add(1);
    if storage::atomic_write(path, &serde_json::to_vec(&next).unwrap()).is_err() {
        return err(500, "Cannot save DNS settings");
    }
    {
        let mut s = state();
        if !next.enabled || !s.config.enabled {
            s.until = None;
        }
        s.config = next;
    }
    if let Some(t) = WORKER.get() {
        t.unpark();
    }
    get()
}
#[derive(Deserialize)]
#[serde(tag = "op", rename_all = "lowercase", deny_unknown_fields)]
enum Action {
    Check { domain: String },
    Pause { minutes: u64 },
    Resume,
    Clear,
    Retry,
}
pub fn action(body: &[u8]) -> Response {
    let Ok(op) = serde_json::from_slice::<Action>(body) else {
        return err(400, "Invalid DNS action");
    };
    let mut s = state();
    match op {
        Action::Check { domain: name } => {
            let name = normalize(&name);
            if !domain(&name) {
                return err(400, "Invalid domain");
            }
            let (kind, rule) = s.evaluate(&name);
            return ok(json!({"kind":kind,"rule":rule,"domain":name}));
        }
        Action::Pause { minutes } if s.config.enabled && matches!(minutes, 5 | 15 | 60) => {
            s.until = Some(Instant::now() + Duration::from_secs(minutes * 60))
        }
        Action::Resume => s.until = None,
        Action::Clear => s.stats = Stats::default(),
        Action::Retry => {
            if let Some(t) = WORKER.get() {
                t.unpark();
            }
        }
        _ => return err(400, "Invalid DNS action"),
    }
    drop(s);
    get()
}
// One bounded JSON line before the unmodified official file. Check the selection
// and the state observed *before* the browser started downloading the list.
#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct Selection {
    tier: Tier,
    previous: Option<Tier>,
    version: String,
    revision: u64,
}
pub fn select(body: &[u8]) -> Response {
    let Some(end) = body.iter().take(HEADER_LIMIT).position(|&b| b == b'\n') else {
        return err(400, "Invalid DNS settings");
    };
    let Ok(selection) = serde_json::from_slice(&body[..end]) else {
        return err(400, "Invalid DNS settings");
    };
    install_at(&body[end + 1..], Some(selection), Path::new(LIST))
}
pub fn install(body: &[u8]) -> Response {
    install_at(body, None, Path::new(LIST))
}
fn install_at(body: &[u8], selection: Option<Selection>, path: &Path) -> Response {
    let Ok(_w) = WRITER.try_lock() else {
        return err(409, "DNS settings busy");
    };
    let target = {
        let s = state();
        match selection {
            Some(q)
                if q.previous == s.feed.tier
                    && q.version == s.feed.version
                    && q.revision == s.config.revision =>
            {
                q.tier
            }
            // A cached Light-only dashboard must not overwrite a newer tier.
            None if s.feed.tier.is_none() || s.feed.tier == Some(Tier::Light) => Tier::Light,
            _ => return err(409, "DNS settings changed"),
        }
    };
    let Some(feed) = Feed::parse(body) else {
        return err(400, "Invalid or incomplete HaGeZi list");
    };
    if feed.tier != Some(target) {
        return err(400, "HaGeZi tier mismatch");
    }
    if storage::atomic_write(path, body).is_err() {
        return err(500, "Cannot save HaGeZi list");
    }
    // Parse and release the old table outside the live DNS worker lock.
    let previous = std::mem::replace(&mut state().feed, feed);
    drop(previous);
    get()
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn precedence_marks_privacy_and_pause() {
        let mut s = State {
            running: true,
            ..State::default()
        };
        assert!(!s.inspect("doubleclick.net", 0));
        s.config.enabled = true;
        s.config.allow.insert("OK.DoubleClick.net.".into());
        s.config.block.insert("nested.ok.doubleclick.net".into());
        assert!(s.config.validate());
        for m in [0, 0x20000000, 0x40000000] {
            assert!(!s.inspect("nested.ok.doubleclick.net", m));
            assert!(!s.inspect("notdoubleclick.net", m));
            assert!(s.inspect("private-id.ads.doubleclick.net", m));
        }
        assert!(s
            .stats
            .paths
            .iter()
            .all(|p| p.queries == 3 && p.blocked == 1));
        assert!(s.stats.recent.iter().all(|h| h.rule == "doubleclick.net"));
        s.until = Some(Instant::now() + Duration::from_secs(5));
        assert!(!s.inspect("doubleclick.net", 0));
        s.until = Some(Instant::now() - Duration::from_secs(1));
        assert!(s.inspect("doubleclick.net", 0));
    }
    static TEST_STATE: Mutex<()> = Mutex::new(());
    #[test]
    fn tier_switch_is_atomic_and_rejects_mismatches() {
        let _guard = TEST_STATE.lock().unwrap();
        let dir = std::env::temp_dir().join(format!("shield-list-{}", std::process::id()));
        fs::create_dir(&dir).unwrap();
        let path = dir.join("feed.txt");
        let previous = std::mem::take(&mut *state());
        let mut body = String::from("# Title: HaGeZi's Multi PRO++ - sample\n# Version: 2026.1219.0000.00\n# Number of entries: 10000\n");
        for n in 0..10000 {
            body.push_str(&format!("ad{n}.example.org\n"));
        }
        for (key, tier) in [
            ("LIGHT", Tier::Light),
            ("NORMAL", Tier::Normal),
            ("PRO", Tier::Pro),
            ("PRO++", Tier::ProPlus),
            ("ULTIMATE", Tier::Ultimate),
        ] {
            assert_eq!(
                Feed::parse(body.replace("PRO++", key).as_bytes())
                    .unwrap()
                    .tier,
                Some(tier)
            );
        }
        assert!(Feed::parse(body.replace("PRO++", "PRO mini").as_bytes()).is_none());
        assert!(Feed::parse(body.replace("ad9999.", "ad1.").as_bytes()).is_none());
        let select = |tier| {
            Some(Selection {
                tier,
                previous: None,
                revision: 0,
                version: String::new(),
            })
        };
        assert_eq!(install_at(body.as_bytes(), select(Tier::Pro), &path).0, 400);
        assert!(!path.exists());
        assert_eq!(
            install_at(body.as_bytes(), select(Tier::ProPlus), &path).0,
            200
        );
        assert_eq!(
            install_at(body.as_bytes(), select(Tier::ProPlus), &path).0,
            409
        );
        assert_eq!(install_at(body.as_bytes(), None, &path).0, 409);
        let old = state().feed.version.clone();
        let current = || {
            Some(Selection {
                tier: Tier::ProPlus,
                previous: Some(Tier::ProPlus),
                version: old.clone(),
                revision: 0,
            })
        };
        assert_eq!(
            install_at(&body.as_bytes()[..body.len() - 30], current(), &path).0,
            400
        );
        assert_eq!(
            install_at(body.as_bytes(), current(), &dir.join("absent/list")).0,
            500
        );
        assert_eq!(fs::read(&path).unwrap(), body.as_bytes());
        assert_eq!(state().feed.tier, Some(Tier::ProPlus));
        *state() = previous;
        fs::remove_file(path).unwrap();
        fs::remove_dir(dir).unwrap();
    }
    #[test]
    #[ignore = "requires official wildcard/NAME-onlydomains.txt fixtures in SHIELD_FEEDS"]
    fn official_lists() {
        let dir = std::env::var("SHIELD_FEEDS").unwrap();
        for (stem, tier) in [
            ("light", Tier::Light),
            ("multi", Tier::Normal),
            ("pro", Tier::Pro),
            ("pro.plus", Tier::ProPlus),
            ("ultimate", Tier::Ultimate),
        ] {
            let raw = fs::read(Path::new(&dir).join(format!("{stem}.txt"))).unwrap();
            let mut s = State {
                feed: Feed::parse(&raw).unwrap(),
                ..State::default()
            };
            assert_eq!(s.feed.tier, Some(tier));
            let rule = s
                .feed
                .domains
                .iter()
                .find(|d| s.evaluate(d).0 == "pass")
                .unwrap()
                .to_string();
            s.config.enhanced = true;
            assert_eq!(s.evaluate(&format!("child.{rule}")).0, "light");
            s.config.allow.insert(rule.clone());
            assert_eq!(s.evaluate(&rule).0, "allow");
            println!("{tier:?}: {} rules", s.feed.domains.len());
        }
    }
    #[test]
    fn panel_switch_preserves_rules_and_rejects_stale_writes() {
        let _guard = TEST_STATE.lock().unwrap();
        use PanelAction::*;
        let dir = std::env::temp_dir().join(format!("shield-panel-{}", std::process::id()));
        fs::create_dir(&dir).unwrap();
        let path = dir.join("settings.json");
        let mut s = State::default();
        s.config.allow.insert("ok.example.org".into());
        s.config.block.insert("ads.example.org".into());
        s.feed.domains.insert("ads.example.net".into());
        s.config.enhanced = true;
        let previous = std::mem::replace(&mut *state(), s);
        assert_eq!(change(0, Enable, &path).0, 200);
        assert_eq!(panel(), "starting\t0\t1\t0");
        state().running = true;
        assert_eq!(change(0, Disable, &path).0, 409);
        assert_eq!(change(1, Pause, &path).0, 200);
        assert_eq!(state().status(), "paused");
        assert_eq!(change(1, Resume, &path).0, 200);
        assert_eq!(panel(), "active\t0\t1\t0");
        assert_eq!(change(1, Pause, &path).0, 200);
        assert_eq!(change(1, Disable, &path).0, 200);
        assert_eq!(panel(), "off\t0\t2\t0");
        let persisted: Config = serde_json::from_slice(&fs::read(&path).unwrap()).unwrap();
        assert!(persisted.enhanced && !persisted.enabled);
        assert!(persisted.allow.contains("ok.example.org"));
        assert!(persisted.block.contains("ads.example.org"));
        *state() = previous;
        fs::remove_file(path).unwrap();
        fs::remove_dir(dir).unwrap();
    }
    #[test]
    fn domain_and_feed_validation() {
        assert!(BASE.iter().all(|s| domain(s)));
        for n in [
            "*",
            "a,foo.org",
            "1.1.1.1",
            "com",
            "a..b",
            "https://e.co",
            "-.abc",
            "a.b\n",
        ] {
            assert!(!domain(n));
        }
        assert!(Feed::parse(b"# Title: HaGeZi's Multi LIGHT - trial\n# Number of entries: 14000\n# Version: 12345678\nexample.org").is_none());
    }
}
