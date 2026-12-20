//! Authenticated encrypted backup & restore of OpenUI configuration files.
//! Uses PBKDF2-HMAC-SHA256 (100,000 iterations) + RFC 8439 ChaCha20 +
//! Encrypt-then-MAC HMAC-SHA256 + gzip, with zero extra crate dependencies.
//! Never exports or overwrites login passwords or screen PIN hashes.
use crate::storage;
use flate2::{read::GzDecoder, write::GzEncoder, Compression};
use serde::{Deserialize, Serialize};
use serde_json::{json, Value};
use sha2::{Digest, Sha256};
use std::{
    collections::BTreeMap,
    fs,
    io::{Read, Write},
    os::unix::fs::PermissionsExt,
    path::Path,
    time::{SystemTime, UNIX_EPOCH},
};

const MAGIC: &[u8; 4] = b"OU14";
const PBKDF2_ITERS: u32 = 100_000;
const MAX_BUNDLE_B64: usize = 512 * 1024;

/// Fixed allowlist of configuration files eligible for backup/restore.
/// `(logical_name, absolute_path, contains_secrets)`
const FILES: &[(&str, &str, bool)] = &[
    (
        "earth.json",
        "/data/local/tmp/openui-devui/earth.json",
        false,
    ),
    (
        "screen_settings.json",
        "/data/local/tmp/openui-devui/settings.json",
        false,
    ),
    ("monitor.json", "/data/local/tmp/openui-monitor.json", false),
    (
        "automation.json",
        "/data/local/tmp/openui-automation.json",
        false,
    ),
    (
        "charge_limit.json",
        "/data/local/tmp/charge_limit.json",
        false,
    ),
    (
        "cell_bookmarks.json",
        "/data/local/tmp/openui-cell-bookmarks.json",
        false,
    ),
    (
        "guest_wifi.json",
        "/data/local/tmp/openui-guest-wifi.json",
        false,
    ),
    ("clock.json", "/data/local/tmp/openui-clock.json", false),
    ("alerts.json", "/data/local/tmp/openui-alerts.json", true),
    (
        "uplink.json",
        "/data/local/tmp/openui-uplink/config.json",
        true,
    ),
    (
        "wireguard.json",
        "/data/local/tmp/openui-wireguard/config.json",
        true,
    ),
    (
        "clash.json",
        "/data/local/tmp/openui-clash/config.json",
        true,
    ),
];

// ── Minimal RFC 2104 HMAC-SHA256 + PBKDF2 + RFC 8439 ChaCha20 + Base64 ───────

fn hmac_states(key: &[u8]) -> (Sha256, Sha256) {
    let mut k = [0u8; 64];
    if key.len() > 64 {
        let h = Sha256::digest(key);
        k[..32].copy_from_slice(&h);
    } else {
        k[..key.len()].copy_from_slice(key);
    }
    let mut ipad = [0x36u8; 64];
    let mut opad = [0x5cu8; 64];
    for i in 0..64 {
        ipad[i] ^= k[i];
        opad[i] ^= k[i];
    }
    let mut inner = Sha256::new();
    inner.update(ipad);
    let mut outer = Sha256::new();
    outer.update(opad);
    (inner, outer)
}

#[inline]
fn hmac_with_states(inner_base: &Sha256, outer_base: &Sha256, data: &[u8]) -> [u8; 32] {
    let mut inner = inner_base.clone();
    inner.update(data);
    let inner_hash = inner.finalize();
    let mut outer = outer_base.clone();
    outer.update(inner_hash);
    outer.finalize().into()
}

fn hmac_sha256(key: &[u8], data: &[u8]) -> [u8; 32] {
    let (inner, outer) = hmac_states(key);
    hmac_with_states(&inner, &outer, data)
}

fn derive_keys(pass: &[u8], salt: &[u8], iters: u32) -> ([u8; 32], [u8; 32]) {
    let (inner, outer) = hmac_states(pass);
    let mut msg = Vec::with_capacity(salt.len() + 4);
    msg.extend_from_slice(salt);
    msg.extend_from_slice(&1u32.to_be_bytes());
    let mut u = hmac_with_states(&inner, &outer, &msg);
    let mut mk = u;
    for _ in 1..iters {
        u = hmac_with_states(&inner, &outer, &u);
        for i in 0..32 {
            mk[i] ^= u[i];
        }
    }
    let enc_key = hmac_sha256(&mk, b"openui-backup-enc-v1");
    let mac_key = hmac_sha256(&mk, b"openui-backup-mac-v1");
    (enc_key, mac_key)
}

#[inline]
fn qr(s: &mut [u32; 16], a: usize, b: usize, c: usize, d: usize) {
    s[a] = s[a].wrapping_add(s[b]);
    s[d] ^= s[a];
    s[d] = s[d].rotate_left(16);
    s[c] = s[c].wrapping_add(s[d]);
    s[b] ^= s[c];
    s[b] = s[b].rotate_left(12);
    s[a] = s[a].wrapping_add(s[b]);
    s[d] ^= s[a];
    s[d] = s[d].rotate_left(8);
    s[c] = s[c].wrapping_add(s[d]);
    s[b] ^= s[c];
    s[b] = s[b].rotate_left(7);
}

fn chacha20_block(key: &[u8; 32], counter: u32, nonce: &[u8; 12]) -> [u8; 64] {
    let mut init = [0u32; 16];
    init[0] = 0x61707865;
    init[1] = 0x3320646e;
    init[2] = 0x79622d32;
    init[3] = 0x6b206574;
    for i in 0..8 {
        init[4 + i] = u32::from_le_bytes(key[i * 4..i * 4 + 4].try_into().unwrap());
    }
    init[12] = counter;
    for i in 0..3 {
        init[13 + i] = u32::from_le_bytes(nonce[i * 4..i * 4 + 4].try_into().unwrap());
    }
    let mut x = init;
    for _ in 0..10 {
        qr(&mut x, 0, 4, 8, 12);
        qr(&mut x, 1, 5, 9, 13);
        qr(&mut x, 2, 6, 10, 14);
        qr(&mut x, 3, 7, 11, 15);
        qr(&mut x, 0, 5, 10, 15);
        qr(&mut x, 1, 6, 11, 12);
        qr(&mut x, 2, 7, 8, 13);
        qr(&mut x, 3, 4, 9, 14);
    }
    let mut out = [0u8; 64];
    for i in 0..16 {
        let w = x[i].wrapping_add(init[i]).to_le_bytes();
        out[i * 4..i * 4 + 4].copy_from_slice(&w);
    }
    out
}

fn chacha20_xor(key: &[u8; 32], nonce: &[u8; 12], data: &mut [u8]) {
    for (idx, chunk) in data.chunks_mut(64).enumerate() {
        let ks = chacha20_block(key, (idx as u32).wrapping_add(1), nonce);
        for (b, k) in chunk.iter_mut().zip(ks.iter()) {
            *b ^= *k;
        }
    }
}

fn ct_eq(a: &[u8], b: &[u8]) -> bool {
    if a.len() != b.len() {
        return false;
    }
    let mut diff = 0u8;
    for (x, y) in a.iter().zip(b.iter()) {
        diff |= x ^ y;
    }
    diff == 0
}

fn b64_encode(input: &[u8]) -> String {
    const TAB: &[u8; 64] = b"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    let mut out = String::with_capacity(input.len().div_ceil(3) * 4);
    for chunk in input.chunks(3) {
        let b0 = chunk[0] as u32;
        let b1 = *chunk.get(1).unwrap_or(&0) as u32;
        let b2 = *chunk.get(2).unwrap_or(&0) as u32;
        let n = (b0 << 16) | (b1 << 8) | b2;
        out.push(TAB[((n >> 18) & 63) as usize] as char);
        out.push(TAB[((n >> 12) & 63) as usize] as char);
        out.push(if chunk.len() > 1 {
            TAB[((n >> 6) & 63) as usize] as char
        } else {
            '='
        });
        out.push(if chunk.len() > 2 {
            TAB[(n & 63) as usize] as char
        } else {
            '='
        });
    }
    out
}

fn b64_decode(s: &str) -> Result<Vec<u8>, &'static str> {
    let bytes: Vec<u8> = s.bytes().filter(|b| !b.is_ascii_whitespace()).collect();
    if bytes.is_empty() || !bytes.len().is_multiple_of(4) {
        return Err("invalid base64 length");
    }
    let val = |c: u8| -> Option<u32> {
        match c {
            b'A'..=b'Z' => Some((c - b'A') as u32),
            b'a'..=b'z' => Some((c - b'a' + 26) as u32),
            b'0'..=b'9' => Some((c - b'0' + 52) as u32),
            b'+' => Some(62),
            b'/' => Some(63),
            _ => None,
        }
    };
    let mut out = Vec::with_capacity(bytes.len() / 4 * 3);
    for chunk in bytes.as_chunks::<4>().0 {
        let v0 = val(chunk[0]).ok_or("invalid base64")?;
        let v1 = val(chunk[1]).ok_or("invalid base64")?;
        let p2 = chunk[2] == b'=';
        let p3 = chunk[3] == b'=';
        let v2 = if p2 {
            0
        } else {
            val(chunk[2]).ok_or("invalid base64")?
        };
        let v3 = if p3 {
            0
        } else {
            val(chunk[3]).ok_or("invalid base64")?
        };
        let n = (v0 << 18) | (v1 << 12) | (v2 << 6) | v3;
        out.push(((n >> 16) & 0xff) as u8);
        if !p2 {
            out.push(((n >> 8) & 0xff) as u8);
        }
        if !p3 {
            out.push((n & 0xff) as u8);
        }
    }
    Ok(out)
}

fn random_bytes(buf: &mut [u8]) -> Result<(), String> {
    let mut f = fs::File::open("/dev/urandom").map_err(|e| format!("urandom: {e}"))?;
    f.read_exact(buf).map_err(|e| format!("urandom read: {e}"))
}

#[derive(Serialize, Deserialize)]
struct Payload {
    version: u8,
    created_at: u64,
    files: BTreeMap<String, Value>,
}

fn encrypt_payload(payload: &Payload, passphrase: &str) -> Result<String, String> {
    let json_bytes = serde_json::to_vec(payload).map_err(|e| e.to_string())?;
    let mut gz = GzEncoder::new(Vec::new(), Compression::default());
    gz.write_all(&json_bytes).map_err(|e| e.to_string())?;
    let mut cipher = gz.finish().map_err(|e| e.to_string())?;

    let mut salt = [0u8; 16];
    let mut nonce = [0u8; 12];
    random_bytes(&mut salt)?;
    random_bytes(&mut nonce)?;

    let (enc_key, mac_key) = derive_keys(passphrase.as_bytes(), &salt, PBKDF2_ITERS);
    chacha20_xor(&enc_key, &nonce, &mut cipher);

    let mut blob = Vec::with_capacity(4 + 16 + 12 + cipher.len() + 32);
    blob.extend_from_slice(MAGIC);
    blob.extend_from_slice(&salt);
    blob.extend_from_slice(&nonce);
    blob.extend_from_slice(&cipher);
    let tag = hmac_sha256(&mac_key, &blob);
    blob.extend_from_slice(&tag);
    Ok(b64_encode(&blob))
}

fn decrypt_payload(bundle: &str, passphrase: &str) -> Result<Payload, String> {
    if bundle.len() > MAX_BUNDLE_B64 {
        return Err("Backup bundle too large".into());
    }
    let blob = b64_decode(bundle).map_err(|e| format!("Invalid backup format: {e}"))?;
    if blob.len() < 4 + 16 + 12 + 32 + 1 || &blob[..4] != MAGIC {
        return Err("Unrecognized backup format".into());
    }
    let (body, tag) = blob.split_at(blob.len() - 32);
    let salt = &body[4..20];
    let nonce: [u8; 12] = body[20..32].try_into().unwrap();
    let (enc_key, mac_key) = derive_keys(passphrase.as_bytes(), salt, PBKDF2_ITERS);
    let expected = hmac_sha256(&mac_key, body);
    if !ct_eq(&expected, tag) {
        return Err("Wrong passphrase or corrupted backup".into());
    }
    let mut plain = body[32..].to_vec();
    chacha20_xor(&enc_key, &nonce, &mut plain);
    let dec = GzDecoder::new(&plain[..]);
    let mut json_bytes = Vec::new();
    dec.take(1024 * 1024)
        .read_to_end(&mut json_bytes)
        .map_err(|_| "Corrupted backup archive")?;
    let payload: Payload =
        serde_json::from_slice(&json_bytes).map_err(|_| "Invalid backup contents")?;
    if payload.version != 1 {
        return Err("Unsupported backup version".into());
    }
    Ok(payload)
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct ExportReq {
    passphrase: String,
    #[serde(default)]
    include_secrets: bool,
}

pub fn export(body: &[u8]) -> (u16, Value) {
    let Ok(req) = serde_json::from_slice::<ExportReq>(body) else {
        return (400, json!({"ok":false,"error":"Invalid backup request"}));
    };
    if req.passphrase.len() < 6 || req.passphrase.len() > 128 {
        return (
            400,
            json!({"ok":false,"error":"Passphrase must be 6–128 characters"}),
        );
    }
    let mut files = BTreeMap::new();
    for &(name, path, is_secret) in FILES {
        if is_secret && !req.include_secrets {
            continue;
        }
        if let Ok(bytes) = fs::read(path) {
            if let Ok(val) = serde_json::from_slice::<Value>(&bytes) {
                files.insert(name.to_string(), val);
            }
        }
    }
    let created_at = SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .unwrap_or_default()
        .as_secs();
    let names: Vec<String> = files.keys().cloned().collect();
    let payload = Payload {
        version: 1,
        created_at,
        files,
    };
    match encrypt_payload(&payload, &req.passphrase) {
        Ok(bundle) => (
            200,
            json!({
                "ok": true,
                "data": {
                    "bundle": bundle,
                    "files": names,
                    "created_at": created_at,
                }
            }),
        ),
        Err(e) => (500, json!({"ok":false,"error":e})),
    }
}

#[derive(Deserialize)]
#[serde(deny_unknown_fields)]
struct RestoreReq {
    passphrase: String,
    bundle: String,
}

pub fn restore(body: &[u8]) -> (u16, Value) {
    let Ok(req) = serde_json::from_slice::<RestoreReq>(body) else {
        return (400, json!({"ok":false,"error":"Invalid restore request"}));
    };
    if req.passphrase.len() < 6 || req.passphrase.len() > 128 {
        return (
            400,
            json!({"ok":false,"error":"Passphrase must be 6–128 characters"}),
        );
    }
    let payload = match decrypt_payload(&req.bundle, &req.passphrase) {
        Ok(p) => p,
        Err(e) => return (400, json!({"ok":false,"error":e})),
    };
    let mut restored = Vec::new();
    for (name, val) in payload.files {
        let Some(&(_, dest, is_secret)) = FILES.iter().find(|&&(n, _, _)| n == name) else {
            continue;
        };
        let path = Path::new(dest);
        if let Some(parent) = path.parent() {
            if fs::create_dir_all(parent).is_err() {
                continue;
            }
            let _ = fs::set_permissions(parent, fs::Permissions::from_mode(0o700));
        }
        if let Ok(bytes) = serde_json::to_vec(&val) {
            if storage::atomic_write(path, &bytes).is_ok() {
                if is_secret {
                    let _ = fs::set_permissions(path, fs::Permissions::from_mode(0o600));
                }
                restored.push(name);
            }
        }
    }
    (
        200,
        json!({
            "ok": true,
            "data": {
                "restored": restored,
                "restart_recommended": true,
            }
        }),
    )
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn encrypted_round_trip_and_tamper_detection() {
        let mut files = BTreeMap::new();
        files.insert(
            "earth.json".into(),
            json!({"budget_gb": 100, "midnight": true}),
        );
        let payload = Payload {
            version: 1,
            created_at: 1700000000,
            files,
        };
        let bundle = encrypt_payload(&payload, "secret-pass-42").unwrap();
        let decoded = decrypt_payload(&bundle, "secret-pass-42").unwrap();
        assert_eq!(decoded.files["earth.json"]["budget_gb"], 100);
        // Wrong passphrase must fail MAC verification
        assert!(decrypt_payload(&bundle, "wrong-pass-42").is_err());
        // Tampered byte must fail MAC verification
        let mut bad = bundle.into_bytes();
        let mid = bad.len() / 2;
        bad[mid] = if bad[mid] == b'A' { b'B' } else { b'A' };
        assert!(decrypt_payload(&String::from_utf8(bad).unwrap(), "secret-pass-42").is_err());
    }
}
