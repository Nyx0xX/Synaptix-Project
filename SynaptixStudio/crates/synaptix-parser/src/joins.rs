//! Joined ND columns and same-file lookup joins (e.g. GameData MsgIndex -> Announcements.Text).
//! Populates `Table::extra` for native filter/sort and supports reading, validating, and editing.

use std::collections::{HashMap, HashSet};
use std::path::{Path, PathBuf};

use crate::codec::Kind;
use crate::doc::{Document, Extra, Table};
use crate::layout::Layout;
use crate::workspace::{is_nd_stem, norm_path, ParserWorkspace};

const LOOKUPS: &[(&str, &str, &str)] = &[("MsgIndex", "Announcements", "Text")];

#[derive(Debug, Clone)]
pub struct JoinedColumnMeta {
    pub extra_idx: usize,
    pub name: String,
    pub type_label: String,
    pub kind: Kind,
    pub size: usize,
    pub hides: Option<usize>,
    pub anchor: usize,
    pub source_path: PathBuf,
    pub source_table_idx: usize,
    pub source_col: usize,
    pub by_index: bool,
    pub lookup_key_col: Option<usize>,
    pub desc_key_col: Option<usize>,
}

/// Finds the client item table's `dword` description-pointer column (`Description`,
/// `Descripton`, `Descript`, `Desc`, `Descrypt`, `Dwscrypt`), if present.
pub fn desc_ref_column(table: &Table) -> Option<usize> {
    table.cols.iter().position(|c| {
        matches!(c.ty.kind, Kind::U32 | Kind::I32)
            && matches!(
                c.name.to_ascii_lowercase().as_str(),
                "description" | "descripton" | "descript" | "desc" | "descrypt" | "dwscrypt"
            )
    })
}

fn norm_name(s: &str) -> String {
    s.chars()
        .filter(|c| c.is_ascii_alphanumeric())
        .map(|c| c.to_ascii_lowercase())
        .collect()
}

pub fn nd_peers(host_name: &str, host_single_table: bool, nd: &Document) -> Vec<(usize, bool)> {
    let h = norm_name(host_name);
    let mut list: Vec<usize> = nd
        .tables
        .iter()
        .enumerate()
        .filter(|(_, x)| {
            let n = norm_name(&x.name);
            n == h || n == format!("{h}names") || n == format!("{h}desc")
        })
        .map(|(i, _)| i)
        .collect();
    if list.is_empty() && nd.tables.len() == 1 && host_single_table {
        list.push(0);
    }
    list.into_iter()
        .map(|i| {
            let by_idx = nd.tables[i]
                .cols
                .iter()
                .any(|c| c.name.eq_ignore_ascii_case("Index"));
            (i, by_idx)
        })
        .collect()
}

pub fn nd_columns(nd_table: &Table, host_doc: &Document) -> Vec<usize> {
    nd_table
        .cols
        .iter()
        .enumerate()
        .filter(|(_, col)| {
            !col.name.eq_ignore_ascii_case("Index")
                && !host_doc
                    .tables
                    .iter()
                    .any(|t| t.name.eq_ignore_ascii_case(&col.name))
                && !col.name.to_ascii_lowercase().starts_with("reserved")
                && col.ty.kind != Kind::Raw
        })
        .map(|(i, _)| i)
        .collect()
}

fn index_map(desc: &Table) -> HashMap<usize, usize> {
    let mut map = HashMap::new();
    let Some(idx_col) = desc
        .cols
        .iter()
        .position(|c| c.name.eq_ignore_ascii_case("Index"))
    else {
        return map;
    };
    let mut buf = String::new();
    for r in 0..desc.count() {
        buf.clear();
        desc.cell_text(r, idx_col, &mut buf);
        if let Ok(i) = buf.trim().parse::<usize>() {
            map.entry(i).or_insert(r);
        }
    }
    map
}

fn read_col_strings(t: &Table, col: usize) -> Vec<String> {
    let mut out = Vec::with_capacity(t.count());
    let mut buf = String::new();
    for r in 0..t.count() {
        buf.clear();
        t.cell_text(r, col, &mut buf);
        out.push(buf.clone());
    }
    out
}

fn resolve_nd_path(
    ws: &mut ParserWorkspace,
    doc_path: &Path,
    nd_stem: &str,
    host_name: &str,
    host_rows: usize,
) -> Option<PathBuf> {
    let parent = doc_path.parent()?;
    let in_ws_client = ws
        .client_dir()
        .is_some_and(|cd| norm_path(&cd) == norm_path(parent));
    if in_ws_client {
        if let Some(p) = ws.locale_file(nd_stem) {
            return Some(p);
        }
    }

    // External file (e.g. TW 4.55 Item.edf opened alongside AoP 4.15 workspace):
    // prefer sibling <doc_parent>/<locale>/ND<stem>.edf whose Name table covers host_rows.
    let mut candidates = Vec::new();
    let mut seen = HashSet::new();
    for loc in [
        ws.locale.as_str(),
        "zh-tw",
        "ko-kr",
        "en-ph",
        "en-id",
        "ru-ru",
    ] {
        let p = parent.join(loc).join(format!("{nd_stem}.edf"));
        if p.is_file() && seen.insert(norm_path(&p)) {
            candidates.push(p);
        }
    }
    let direct = parent.join(format!("{nd_stem}.edf"));
    if direct.is_file() && seen.insert(norm_path(&direct)) {
        candidates.push(direct);
    }

    let mut fallback = None;
    for cand in candidates {
        if let Ok(opened) = ws.open_file(&cand) {
            if fallback.is_none() {
                fallback = Some(opened.clone());
            }
            if let Some(nd_doc) = ws.doc(&opened) {
                let peers = nd_peers(host_name, false, nd_doc);
                if peers
                    .iter()
                    .any(|&(pi, by_idx)| !by_idx && nd_doc.tables[pi].count() >= host_rows)
                {
                    return Some(opened);
                }
            }
        }
    }
    fallback.or_else(|| ws.locale_file(nd_stem))
}

pub fn apply_joins(
    ws: &mut ParserWorkspace,
    doc_path: &Path,
    table_idx: usize,
) -> Result<Vec<JoinedColumnMeta>, String> {
    let np = norm_path(doc_path);
    let (nd_capable, nd_stem, host_name, host_single, host_rows, anchor_col) = {
        let doc = ws.doc(&np).ok_or("document not open")?;
        let t = doc.tables.get(table_idx).ok_or("no such table")?;
        let nd_cap = !matches!(doc.layout(), Layout::Server | Layout::Stream | Layout::NdMap)
            && !is_nd_stem(&np);
        let stem = np
            .file_stem()
            .and_then(|s| s.to_str())
            .unwrap_or("")
            .to_string();
        let name_col = t.cols.iter().position(|c| c.name.eq_ignore_ascii_case("Name"));
        let code_col = crate::workspace::code_column(t);
        let anchor = name_col.or(code_col).unwrap_or(0);
        (
            nd_cap,
            format!("ND{stem}"),
            t.name.clone(),
            doc.tables.len() == 1,
            t.count(),
            anchor,
        )
    };

    let nd_path = if nd_capable {
        resolve_nd_path(ws, &np, &nd_stem, &host_name, host_rows)
    } else {
        None
    };
    if let Some(ref ndp) = nd_path {
        let _ = ws.open_file(ndp);
    }

    let mut extras: Vec<Extra> = Vec::new();
    let mut metas: Vec<JoinedColumnMeta> = Vec::new();

    // Same-file lookup joins (e.g. GameData MsgIndex -> Announcements.Text)
    {
        let doc = ws.doc(&np).ok_or("document not open")?;
        let host = &doc.tables[table_idx];
        for &(key_name, target_table, text_name) in LOOKUPS {
            let Some(key_col) = host.cols.iter().position(|c| c.name.eq_ignore_ascii_case(key_name)) else {
                continue;
            };
            let Some(peer_idx) = doc
                .tables
                .iter()
                .position(|x| x.name.eq_ignore_ascii_case(target_table))
            else {
                continue;
            };
            if peer_idx == table_idx {
                continue;
            }
            let peer = &doc.tables[peer_idx];
            let Some(text_col) = peer.cols.iter().position(|c| c.name.eq_ignore_ascii_case(text_name)) else {
                continue;
            };
            let keys = read_col_strings(host, key_col);
            let all_texts = read_col_strings(peer, text_col);
            let values: Vec<String> = keys
                .into_iter()
                .map(|k| {
                    k.trim()
                        .parse::<usize>()
                        .ok()
                        .and_then(|r| all_texts.get(r).cloned())
                        .unwrap_or_default()
                })
                .collect();
            let col_name = format!("{} text", &target_table[..target_table.len().saturating_sub(1)]);
            let extra_idx = extras.len();
            extras.push(Extra {
                name: col_name.clone(),
                hides: None,
                values,
            });
            metas.push(JoinedColumnMeta {
                extra_idx,
                name: col_name,
                type_label: format!("-> {target_table} row"),
                kind: Kind::Str,
                size: 4,
                hides: None,
                anchor: key_col,
                source_path: np.clone(),
                source_table_idx: peer_idx,
                source_col: text_col,
                by_index: false,
                lookup_key_col: Some(key_col),
                desc_key_col: None,
            });
        }
    }

    // ND locale joins
    if let Some(ref ndp) = nd_path {
        if let (Some(host_doc), Some(nd_doc)) = (ws.doc(&np), ws.doc(ndp)) {
            let host = &host_doc.tables[table_idx];
            let mut used = HashSet::new();
            for (peer_idx, by_index) in nd_peers(&host_name, host_single, nd_doc) {
                let peer = &nd_doc.tables[peer_idx];
                let imap = if by_index { Some(index_map(peer)) } else { None };
                let desc_key_col = if by_index { desc_ref_column(host) } else { None };
                for c in nd_columns(peer, host_doc) {
                    let cname = peer.cols[c].name.clone();
                    if !used.insert(cname.to_ascii_lowercase()) {
                        continue;
                    }
                    let peer_vals = read_col_strings(peer, c);
                    let own = host.cols.iter().position(|x| x.name.eq_ignore_ascii_case(&cname));
                    let replace = own.is_some_and(|oc| {
                        let host_vals = read_col_strings(host, oc);
                        should_replace_column(&cname, by_index, &host_vals, &peer_vals, host_rows)
                    });
                    let shown = if replace || own.is_none() {
                        cname.clone()
                    } else {
                        format!("{cname} ({})", ws.locale)
                    };
                    let hides = if replace { own } else { None };
                    let anchor = if replace { own.unwrap() } else { anchor_col };

                    let mut values = vec![String::new(); host_rows];
                    if let Some(ref map) = imap {
                        if let Some(dkc) = desc_key_col {
                            let mut buf = String::new();
                            for (r, slot) in values.iter_mut().enumerate() {
                                buf.clear();
                                host.cell_text(r, dkc, &mut buf);
                                if let Ok(id) = buf.trim().parse::<u32>() {
                                    if id != u32::MAX {
                                        if let Some(&desc_row) = map.get(&(id as usize)) {
                                            if desc_row < peer_vals.len() {
                                                *slot = peer_vals[desc_row].clone();
                                            }
                                        }
                                    }
                                }
                            }
                        } else {
                            for (&item_row, &desc_row) in map {
                                if item_row < values.len() && desc_row < peer_vals.len() {
                                    values[item_row] = peer_vals[desc_row].clone();
                                }
                            }
                        }
                    } else {
                        for (i, v) in peer_vals.into_iter().take(host_rows).enumerate() {
                            values[i] = v;
                        }
                    }

                    let src_col = &peer.cols[c];
                    let nd_fname = ndp
                        .file_name()
                        .and_then(|n| n.to_str())
                        .unwrap_or("ND");
                    let extra_idx = extras.len();
                    extras.push(Extra {
                        name: shown.clone(),
                        hides,
                        values,
                    });
                    metas.push(JoinedColumnMeta {
                        extra_idx,
                        name: shown,
                        type_label: format!("{} · {}", ws.locale, nd_fname),
                        kind: src_col.ty.kind,
                        size: src_col.ty.size,
                        hides,
                        anchor,
                        source_path: ndp.clone(),
                        source_table_idx: peer_idx,
                        source_col: c,
                        by_index,
                        lookup_key_col: None,
                        desc_key_col,
                    });
                }
            }
        }
    }

    let doc = ws.docs.get_mut(&np).ok_or("document not open")?;
    doc.tables[table_idx].set_extras(extras)?;
    Ok(metas)
}

pub fn read_joined_cell(
    ws: &ParserWorkspace,
    meta: &JoinedColumnMeta,
    host_path: &Path,
    host_table_idx: usize,
    file_row: usize,
) -> String {
    if let Some(key_col) = meta.lookup_key_col {
        let Some(doc) = ws.doc(host_path) else {
            return String::new();
        };
        let Some(host) = doc.tables.get(host_table_idx) else {
            return String::new();
        };
        let mut ks = String::new();
        host.cell_text(file_row, key_col, &mut ks);
        let Ok(r) = ks.trim().parse::<usize>() else {
            return String::new();
        };
        let Some(peer) = doc.tables.get(meta.source_table_idx) else {
            return String::new();
        };
        if r >= peer.count() {
            return String::new();
        }
        let mut out = String::new();
        peer.cell_text(r, meta.source_col, &mut out);
        return out;
    }

    let Some(nd_doc) = ws.doc(&meta.source_path) else {
        return String::new();
    };
    let Some(peer) = nd_doc.tables.get(meta.source_table_idx) else {
        return String::new();
    };
    let target_row = if meta.by_index {
        let lookup_id = if let Some(dkc) = meta.desc_key_col {
            let Some(host_doc) = ws.doc(host_path) else {
                return String::new();
            };
            let Some(host) = host_doc.tables.get(host_table_idx) else {
                return String::new();
            };
            let mut ks = String::new();
            host.cell_text(file_row, dkc, &mut ks);
            let Ok(id) = ks.trim().parse::<u32>() else {
                return String::new();
            };
            if id == u32::MAX {
                return String::new();
            }
            id as usize
        } else {
            file_row
        };
        let map = index_map(peer);
        let Some(&r) = map.get(&lookup_id) else {
            return String::new();
        };
        r
    } else {
        if file_row >= peer.count() {
            return String::new();
        }
        file_row
    };
    let mut out = String::new();
    peer.cell_text(target_row, meta.source_col, &mut out);
    out
}

pub fn validate_joined_cell(
    ws: &ParserWorkspace,
    meta: &JoinedColumnMeta,
    text: &str,
) -> Result<(), String> {
    let doc = ws.doc(&meta.source_path).ok_or("source document not open")?;
    doc.validate(meta.source_table_idx, meta.source_col, text)
}

pub fn edit_joined_cell(
    ws: &mut ParserWorkspace,
    meta: &JoinedColumnMeta,
    host_path: &Path,
    host_table_idx: usize,
    file_row: usize,
    text: &str,
) -> Result<(), String> {
    let host_np = norm_path(host_path);
    if let Some(key_col) = meta.lookup_key_col {
        let target_row = {
            let doc = ws.doc(&host_np).ok_or("document not open")?;
            let host = doc.tables.get(host_table_idx).ok_or("no such table")?;
            let mut ks = String::new();
            host.cell_text(file_row, key_col, &mut ks);
            let r = ks.trim().parse::<usize>().map_err(|_| {
                format!("row {file_row} points at no lookup row — set key column first")
            })?;
            let peer = doc.tables.get(meta.source_table_idx).ok_or("no such peer table")?;
            if r >= peer.count() {
                return Err(format!("row {file_row} points out of range"));
            }
            r
        };
        let doc = ws.docs.get_mut(&host_np).ok_or("document not open")?;
        doc.set_cell(meta.source_table_idx, target_row, meta.source_col, text)?;
        apply_joins(ws, &host_np, host_table_idx)?;
        return Ok(());
    }

    let host_rows = ws
        .doc(&host_np)
        .and_then(|d| d.tables.get(host_table_idx))
        .map(|t| t.count())
        .ok_or("host table not open")?;

    let src_np = norm_path(&meta.source_path);
    if meta.by_index {
        if let Some(dkc) = meta.desc_key_col {
            let (desc_id, shared_count, max_host_id) = {
                let host_doc = ws.doc(&host_np).ok_or("document not open")?;
                let host = host_doc.tables.get(host_table_idx).ok_or("no such table")?;
                let mut buf = String::new();
                host.cell_text(file_row, dkc, &mut buf);
                let cur_id = buf.trim().parse::<u32>().ok().filter(|&v| v != u32::MAX);
                let mut shared = 0usize;
                let mut max_id = 0u32;
                for r in 0..host.count() {
                    buf.clear();
                    host.cell_text(r, dkc, &mut buf);
                    if let Ok(v) = buf.trim().parse::<u32>() {
                        if v != u32::MAX {
                            max_id = max_id.max(v);
                            if Some(v) == cur_id {
                                shared += 1;
                            }
                        }
                    }
                }
                (cur_id, shared, max_id)
            };

            if text.trim().is_empty() {
                if desc_id.is_some() {
                    let host_doc = ws.docs.get_mut(&host_np).ok_or("document not open")?;
                    host_doc.set_cell(host_table_idx, file_row, dkc, &u32::MAX.to_string())?;
                }
            } else {
                let new_link_id = {
                    let nd_doc = ws.docs.get_mut(&src_np).ok_or("ND document not open")?;
                    let peer = &nd_doc.tables[meta.source_table_idx];
                    let map = index_map(peer);
                    let max_peer_id = map.keys().copied().max().unwrap_or(0) as u32;
                    if let Some(id) = desc_id {
                        if let Some(&nd_row) = map.get(&(id as usize)) {
                            if shared_count <= 1 {
                                nd_doc.set_cell(meta.source_table_idx, nd_row, meta.source_col, text)?;
                                None
                            } else {
                                let new_id = max_peer_id.max(max_host_id).saturating_add(1);
                                let idx_col = peer
                                    .cols
                                    .iter()
                                    .position(|c| c.name.eq_ignore_ascii_case("Index"))
                                    .ok_or("ND table has no Index column")?;
                                let at = map
                                    .iter()
                                    .filter(|(&k, _)| k > new_id as usize)
                                    .map(|(_, &v)| v)
                                    .min()
                                    .unwrap_or(peer.count());
                                nd_doc.begin_batch(&format!("Add description for row {file_row}"));
                                nd_doc.insert_rows(meta.source_table_idx, at, 1, None)?;
                                nd_doc.set_cell(meta.source_table_idx, at, idx_col, &new_id.to_string())?;
                                nd_doc.set_cell(meta.source_table_idx, at, meta.source_col, text)?;
                                nd_doc.end_batch();
                                Some(new_id)
                            }
                        } else {
                            let new_id = if shared_count <= 1 {
                                id
                            } else {
                                max_peer_id.max(max_host_id).saturating_add(1)
                            };
                            let idx_col = peer
                                .cols
                                .iter()
                                .position(|c| c.name.eq_ignore_ascii_case("Index"))
                                .ok_or("ND table has no Index column")?;
                            let at = map
                                .iter()
                                .filter(|(&k, _)| k > new_id as usize)
                                .map(|(_, &v)| v)
                                .min()
                                .unwrap_or(peer.count());
                            nd_doc.begin_batch(&format!("Add description for row {file_row}"));
                            nd_doc.insert_rows(meta.source_table_idx, at, 1, None)?;
                            nd_doc.set_cell(meta.source_table_idx, at, idx_col, &new_id.to_string())?;
                            nd_doc.set_cell(meta.source_table_idx, at, meta.source_col, text)?;
                            nd_doc.end_batch();
                            if desc_id != Some(new_id) {
                                Some(new_id)
                            } else {
                                None
                            }
                        }
                    } else {
                        let new_id = if map.is_empty() && max_host_id == 0 {
                            0
                        } else {
                            max_peer_id.max(max_host_id).saturating_add(1)
                        };
                        let idx_col = peer
                            .cols
                            .iter()
                            .position(|c| c.name.eq_ignore_ascii_case("Index"))
                            .ok_or("ND table has no Index column")?;
                        let at = map
                            .iter()
                            .filter(|(&k, _)| k > new_id as usize)
                            .map(|(_, &v)| v)
                            .min()
                            .unwrap_or(peer.count());
                        nd_doc.begin_batch(&format!("Add description for row {file_row}"));
                        nd_doc.insert_rows(meta.source_table_idx, at, 1, None)?;
                        nd_doc.set_cell(meta.source_table_idx, at, idx_col, &new_id.to_string())?;
                        nd_doc.set_cell(meta.source_table_idx, at, meta.source_col, text)?;
                        nd_doc.end_batch();
                        Some(new_id)
                    }
                };
                if let Some(new_id) = new_link_id {
                    let host_doc = ws.docs.get_mut(&host_np).ok_or("document not open")?;
                    host_doc.set_cell(host_table_idx, file_row, dkc, &new_id.to_string())?;
                }
            }
            ws.record_transaction(vec![host_np.clone(), src_np]);
            apply_joins(ws, &host_np, host_table_idx)?;
            return Ok(());
        }
    }

    {
        let nd_doc = ws.docs.get_mut(&src_np).ok_or("ND document not open")?;
        if meta.by_index {
            let peer = &nd_doc.tables[meta.source_table_idx];
            let map = index_map(peer);
            if let Some(&r) = map.get(&file_row) {
                nd_doc.set_cell(meta.source_table_idx, r, meta.source_col, text)?;
            } else if !text.is_empty() {
                let idx_col = peer
                    .cols
                    .iter()
                    .position(|c| c.name.eq_ignore_ascii_case("Index"))
                    .ok_or("ND table has no Index column")?;
                let at = map
                    .iter()
                    .filter(|(&k, _)| k > file_row)
                    .map(|(_, &v)| v)
                    .min()
                    .unwrap_or(peer.count());
                nd_doc.begin_batch(&format!("Add description for row {file_row}"));
                nd_doc.insert_rows(meta.source_table_idx, at, 1, None)?;
                nd_doc.set_cell(meta.source_table_idx, at, idx_col, &file_row.to_string())?;
                nd_doc.set_cell(meta.source_table_idx, at, meta.source_col, text)?;
                nd_doc.end_batch();
            }
        } else {
            let peer_count = nd_doc.tables[meta.source_table_idx].count();
            nd_doc.begin_batch(&format!("Edit {} row {file_row}", meta.name));
            if file_row >= peer_count && file_row < host_rows {
                nd_doc.insert_rows(
                    meta.source_table_idx,
                    peer_count,
                    file_row + 1 - peer_count,
                    None,
                )?;
            }
            nd_doc.set_cell(meta.source_table_idx, file_row, meta.source_col, text)?;
            nd_doc.end_batch();
        }
    }

    ws.record_transaction(vec![host_np.clone(), src_np]);
    apply_joins(ws, &host_np, host_table_idx)?;
    Ok(())
}

/// Returns `true` when an `ND*.edf` column should replace the host table's own column in place
/// (either the host column is completely empty, or it's a positional `Name` column where the
/// localized `ND` table populates more rows than the host).
fn should_replace_column(
    col_name: &str,
    by_index: bool,
    host_vals: &[String],
    peer_vals: &[String],
    host_rows: usize,
) -> bool {
    let is_populated = |v: &String| {
        let t = v.trim();
        !t.is_empty() && t != "0"
    };
    let host_non_empty = host_vals.iter().filter(|v| is_populated(v)).count();
    if host_non_empty == 0 {
        return true;
    }
    if col_name.eq_ignore_ascii_case("Name") && !by_index {
        let peer_non_empty = peer_vals.iter().take(host_rows).filter(|v| is_populated(v)).count();
        return peer_non_empty > host_non_empty;
    }
    false
}

#[cfg(test)]
mod tests {
    use super::should_replace_column;

    #[test]
    fn replaces_mostly_empty_host_name_column_when_nd_has_more_names() {
        let host = vec![
            "".into(),
            "".into(),
            "Custom Item".into(),
            "0".into(),
            "".into(),
        ];
        let peer = vec![
            "Item A".into(),
            "Item B".into(),
            "Item C".into(),
            "Item D".into(),
            "Item E".into(),
        ];
        assert!(should_replace_column("Name", false, &host, &peer, 5));
        // When host already has >= peer populated names, keep host column visible.
        assert!(!should_replace_column("Name", false, &peer, &host, 5));
        assert!(!should_replace_column("Name", false, &peer, &peer, 5));
    }
}
