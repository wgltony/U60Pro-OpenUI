//! Saved cell lock bookmarks (named NR/LTE PCI + ARFCN/EARFCN presets).
use crate::storage;
use serde::{Deserialize, Serialize};
use serde_json::{json, Value};
use std::{
    fs,
    path::Path,
    sync::{Mutex, OnceLock},
    time::{SystemTime, UNIX_EPOCH},
};

const FILE: &str = "/data/local/tmp/openui-cell-bookmarks.json";
const MAX_BOOKMARKS: usize = 24;

#[derive(Clone, Debug, Serialize, Deserialize, PartialEq)]
pub struct CellBookmark {
    pub id: u64,
    pub name: String,
    pub tech: String, // "nr" | "lte"
    pub band: String, // e.g. "n78" or "B41" (numeric or prefixed)
    pub pci: u32,
    pub arfcn: u32,
    #[serde(default)]
    pub rsrp: Option<i32>,
    #[serde(default)]
    pub note: String,
    #[serde(default)]
    pub created_at: u64,
}

impl CellBookmark {
    fn valid(&self) -> bool {
        let name_ok = !self.name.trim().is_empty()
            && self.name.chars().count() <= 40
            && !self.name.chars().any(char::is_control);
        let tech_ok = matches!(self.tech.as_str(), "nr" | "lte");
        let band_ok = self.band.len() <= 16
            && self
                .band
                .chars()
                .all(|c| c.is_ascii_alphanumeric() || c == '_');
        let note_ok = self.note.chars().count() <= 80 && !self.note.chars().any(char::is_control);
        let pci_ok = if self.tech == "nr" {
            self.pci <= 1007
        } else {
            self.pci <= 503
        };
        name_ok && tech_ok && band_ok && note_ok && pci_ok && self.arfcn > 0
    }
}

fn state() -> &'static Mutex<Vec<CellBookmark>> {
    static STATE: OnceLock<Mutex<Vec<CellBookmark>>> = OnceLock::new();
    STATE.get_or_init(|| {
        let items = fs::read(FILE)
            .ok()
            .and_then(|b| serde_json::from_slice::<Vec<CellBookmark>>(&b).ok())
            .unwrap_or_default();
        Mutex::new(
            items
                .into_iter()
                .filter(CellBookmark::valid)
                .take(MAX_BOOKMARKS)
                .collect(),
        )
    })
}

fn save(items: &[CellBookmark]) -> std::io::Result<()> {
    storage::atomic_write(Path::new(FILE), &serde_json::to_vec(items)?)
}

pub fn list() -> (u16, Value) {
    let items = state().lock().unwrap().clone();
    (200, json!({"ok": true, "data": {"bookmarks": items}}))
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct AddBody {
    name: String,
    tech: String,
    #[serde(default)]
    band: String,
    pci: u32,
    arfcn: u32,
    #[serde(default)]
    rsrp: Option<i32>,
    #[serde(default)]
    note: String,
}

pub fn add(body: &[u8]) -> (u16, Value) {
    let Ok(req) = serde_json::from_slice::<AddBody>(body) else {
        return (400, json!({"ok":false,"error":"Invalid cell bookmark"}));
    };
    let mut items = state().lock().unwrap();
    if items.len() >= MAX_BOOKMARKS {
        return (
            400,
            json!({"ok":false,"error":"Bookmark limit reached (max 24)"}),
        );
    }
    let next_id = items.iter().map(|b| b.id).max().unwrap_or(0) + 1;
    let item = CellBookmark {
        id: next_id,
        name: req.name.trim().to_string(),
        tech: req.tech.trim().to_ascii_lowercase(),
        band: req.band.trim().to_string(),
        pci: req.pci,
        arfcn: req.arfcn,
        rsrp: req.rsrp,
        note: req.note.trim().to_string(),
        created_at: SystemTime::now()
            .duration_since(UNIX_EPOCH)
            .unwrap_or_default()
            .as_secs(),
    };
    if !item.valid() {
        return (
            400,
            json!({"ok":false,"error":"Invalid bookmark parameters"}),
        );
    }
    // Replace if same (tech, pci, arfcn) already exists
    items.retain(|b| !(b.tech == item.tech && b.pci == item.pci && b.arfcn == item.arfcn));
    items.insert(0, item);
    if save(&items).is_err() {
        return (
            500,
            json!({"ok":false,"error":"Failed to save cell bookmark"}),
        );
    }
    (200, json!({"ok": true, "data": {"bookmarks": *items}}))
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct DeleteBody {
    id: u64,
}

pub fn delete(body: &[u8]) -> (u16, Value) {
    let Ok(req) = serde_json::from_slice::<DeleteBody>(body) else {
        return (400, json!({"ok":false,"error":"Invalid bookmark id"}));
    };
    let mut items = state().lock().unwrap();
    let before = items.len();
    items.retain(|b| b.id != req.id);
    if items.len() != before && save(&items).is_err() {
        return (
            500,
            json!({"ok":false,"error":"Failed to delete cell bookmark"}),
        );
    }
    (200, json!({"ok": true, "data": {"bookmarks": *items}}))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn validates_nr_and_lte_bounds() {
        let nr = CellBookmark {
            id: 1,
            name: "Window n78".into(),
            tech: "nr".into(),
            band: "n78".into(),
            pci: 801,
            arfcn: 630912,
            rsrp: Some(-78),
            note: "Fast".into(),
            created_at: 0,
        };
        assert!(nr.valid());
        assert!(!CellBookmark {
            pci: 1008,
            ..nr.clone()
        }
        .valid());
        assert!(!CellBookmark {
            tech: "lte".into(),
            pci: 504,
            ..nr.clone()
        }
        .valid());
        assert!(!CellBookmark {
            name: "".into(),
            ..nr
        }
        .valid());
    }
}
