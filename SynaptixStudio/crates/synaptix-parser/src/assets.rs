//! Do the models, bones and animations Resource.edf names exist?
//!
//! The client finds an asset by folder and file name: either a loose file, or
//! an entry of one of the `.RFS` archives in that folder. An archive starts
//! with `[u32 n]` and n 64-byte entries `[name 56][u32 offset][u32 size]`;
//! only that directory is read. Paths in Resource.edf are relative to the
//! client folder (`.\CHARACTER\PLAYER\MESH\`).

use std::collections::{HashMap, HashSet};
use std::io::Read;
use std::path::Path;

use crate::doc::Document;

const ENTRY: usize = 64;
const NAME: usize = 56;

/// Folder (lower case, `/`-separated, relative to the client) → file names in it.
#[derive(Default)]
pub struct AssetIndex {
    dirs: HashMap<String, HashSet<String>>,
    pub loose: usize,
    pub archives: usize,
    pub packed: usize,
    /// Archives whose directory doesn't hold together (named, not read).
    pub damaged: Vec<String>,
}

fn norm_dir(p: &str) -> String {
    p.split(['\\', '/'])
        .filter(|s| !s.is_empty() && *s != ".")
        .map(|s| s.to_ascii_lowercase())
        .collect::<Vec<_>>()
        .join("/")
}

/// The entry names of an .RFS archive, or None if its directory is damaged.
fn archive_names(path: &Path) -> Option<Vec<String>> {
    let mut f = std::fs::File::open(path).ok()?;
    let size = f.metadata().ok()?.len();
    let mut head = [0u8; 4];
    f.read_exact(&mut head).ok()?;
    let n = u32::from_le_bytes(head) as u64;
    let end = 4 + n.checked_mul(ENTRY as u64)?;
    if end > size {
        return None;
    }
    let mut tab = vec![0u8; (end - 4) as usize];
    f.read_exact(&mut tab).ok()?;
    let mut out = Vec::with_capacity(n as usize);
    for e in tab.chunks_exact(ENTRY) {
        let name = &e[..NAME];
        let len = name.iter().position(|&c| c == 0).unwrap_or(NAME);
        let off = u32::from_le_bytes(e[NAME..NAME + 4].try_into().unwrap()) as u64;
        let sz = u32::from_le_bytes(e[NAME + 4..].try_into().unwrap()) as u64;
        if off < end || off + sz > size {
            return None;
        }
        out.push(name[..len].iter().map(|&c| (c as char).to_ascii_lowercase()).collect());
    }
    Some(out)
}

pub fn index(root: &Path) -> AssetIndex {
    let mut ix = AssetIndex::default();
    let mut stack = vec![root.to_path_buf()];
    let mut seen = 0usize;
    while let Some(dir) = stack.pop() {
        let Ok(rd) = std::fs::read_dir(&dir) else { continue };
        let rel = norm_dir(&dir.strip_prefix(root).unwrap_or(Path::new("")).to_string_lossy());
        for e in rd.flatten() {
            seen += 1;
            if seen > 500_000 {
                return ix;
            }
            let p = e.path();
            let Ok(ft) = e.file_type() else { continue };
            if ft.is_dir() {
                stack.push(p);
                continue;
            }
            let name = e.file_name().to_string_lossy().to_ascii_lowercase();
            ix.loose += 1;
            if name.ends_with(".rfs") {
                ix.archives += 1;
                match archive_names(&p) {
                    Some(names) => {
                        ix.packed += names.len();
                        ix.dirs.entry(rel.clone()).or_default().extend(names);
                    }
                    None => ix.damaged.push(p.to_string_lossy().into_owned()),
                }
            }
            ix.dirs.entry(rel.clone()).or_default().insert(name);
        }
    }
    ix
}

impl AssetIndex {
    pub fn has(&self, dir: &str, name: &str) -> bool {
        self.dirs.get(&norm_dir(dir)).is_some_and(|s| s.contains(&name.to_ascii_lowercase()))
    }
}

pub struct TableReport {
    pub table: usize,
    pub checked: usize,
    /// (row, "folder\\file") of every asset not found.
    pub missing: Vec<(usize, String)>,
}

/// Every table with PathName + FileName columns (Resource.edf).
pub fn check(doc: &Document, ix: &AssetIndex) -> Vec<TableReport> {
    let mut out = Vec::new();
    let (mut dir, mut name) = (String::new(), String::new());
    for (ti, t) in doc.tables.iter().enumerate() {
        let col = |n: &str| t.cols.iter().position(|c| c.name.eq_ignore_ascii_case(n));
        let (Some(pc), Some(fc)) = (col("PathName"), col("FileName")) else { continue };
        let mut rep = TableReport { table: ti, checked: 0, missing: Vec::new() };
        for r in 0..t.count() {
            dir.clear();
            name.clear();
            t.cell_text(r, pc, &mut dir);
            t.cell_text(r, fc, &mut name);
            if name.trim().is_empty() {
                continue;
            }
            rep.checked += 1;
            if !ix.has(&dir, name.trim()) {
                rep.missing.push((r, format!("{}{}", dir, name.trim())));
            }
        }
        out.push(rep);
    }
    out
}

fn esc(s: &str) -> String {
    let mut o = String::with_capacity(s.len() + 2);
    for c in s.chars() {
        match c {
            '"' => o.push_str("\\\""),
            '\\' => o.push_str("\\\\"),
            c if (c as u32) < 0x20 => o.push_str(&format!("\\u{:04x}", c as u32)),
            c => o.push(c),
        }
    }
    o
}

/// `{"loose":…,"archives":…,"packed":…,"damaged":[…],"tables":[{"table":i,"checked":n,"missing":m,"rows":[[r,"path"],…]}]}`
/// with at most `limit` rows listed per table.
pub fn report_json(ix: &AssetIndex, reps: &[TableReport], limit: usize) -> String {
    let mut s = format!("{{\"loose\":{},\"archives\":{},\"packed\":{},\"damaged\":[", ix.loose, ix.archives, ix.packed);
    s.push_str(&ix.damaged.iter().map(|d| format!("\"{}\"", esc(d))).collect::<Vec<_>>().join(","));
    s.push_str("],\"tables\":[");
    for (i, r) in reps.iter().enumerate() {
        if i > 0 {
            s.push(',');
        }
        s.push_str(&format!("{{\"table\":{},\"checked\":{},\"missing\":{},\"rows\":[", r.table, r.checked, r.missing.len()));
        s.push_str(&r.missing.iter().take(limit).map(|(row, p)| format!("[{row},\"{}\"]", esc(p))).collect::<Vec<_>>().join(","));
        s.push_str("]}");
    }
    s.push_str("]}");
    s
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn archive_directory_is_read_and_damage_refused() {
        let dir = std::env::temp_dir().join(format!("synaptix-rfs-{}", std::process::id()));
        std::fs::create_dir_all(dir.join("Character/Player/Mesh")).unwrap();
        let mut a = 1u32.to_le_bytes().to_vec();
        let mut e = [0u8; ENTRY];
        e[..8].copy_from_slice(b"BODY.msh");
        e[NAME..NAME + 4].copy_from_slice(&68u32.to_le_bytes());
        e[NAME + 4..].copy_from_slice(&3u32.to_le_bytes());
        a.extend_from_slice(&e);
        a.extend_from_slice(b"abc");
        std::fs::write(dir.join("Character/Player/Mesh/P1.RFS"), &a).unwrap();
        std::fs::write(dir.join("Character/Player/Mesh/LOOSE.MSH"), b"x").unwrap();
        // An entry pointing past the end: the archive is reported, not trusted.
        let mut bad = a.clone();
        bad[4 + NAME + 4..4 + NAME + 8].copy_from_slice(&999u32.to_le_bytes());
        std::fs::write(dir.join("Character/Player/Mesh/BAD.RFS"), &bad).unwrap();

        let ix = index(&dir);
        assert!(ix.has(".\\CHARACTER\\PLAYER\\MESH\\", "body.MSH"));
        assert!(ix.has(".\\CHARACTER\\PLAYER\\MESH\\", "LOOSE.MSH"));
        assert!(!ix.has(".\\CHARACTER\\PLAYER\\MESH\\", "NOPE.MSH"));
        assert!(!ix.has(".\\CHARACTER\\MONSTER\\MESH\\", "BODY.MSH"));
        assert_eq!(ix.damaged.len(), 1);
        let _ = std::fs::remove_dir_all(&dir);
    }
}
