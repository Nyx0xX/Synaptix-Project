//! Row inspector: formatted fields (with rich color runs), cross-file linked
//! records (ND name/desc, client/server counterparts, recipes), relation cards,
//! and raw byte slice with active field highlight range.

use std::collections::HashMap;
use std::path::{Path, PathBuf};

use crate::codec::Kind;
use crate::doc::{Document, Table};
use crate::layout::Layout;
use crate::rich;
use crate::workspace::{
    code_column, is_client_item_doc, is_nd_item_doc, name_column, norm_path, CellRelations,
    ParserWorkspace,
};

#[derive(Debug, Clone)]
pub struct RichRun {
    pub text: String,
    pub color_argb: u32,
    pub flag: u8,
    pub style: u8,
}

#[derive(Debug, Clone)]
pub struct InspectedField {
    pub col: usize,
    pub name: String,
    pub type_label: String,
    pub kind: Kind,
    pub offset: usize,
    pub size: usize,
    pub value: String,
    pub dirty: bool,
    pub rich_runs: Option<Vec<RichRun>>,
}

#[derive(Debug, Clone)]
pub struct LinkedRecord {
    pub tag: String,
    pub title: String,
    pub detail: String,
    pub doc_path: PathBuf,
    pub table_idx: usize,
    pub file_row: usize,
    pub col: usize,
}

#[derive(Debug, Clone)]
pub struct ItemVisualInfo {
    pub model_hex: String,
    pub icon_id: Option<u32>,
    pub icon_sheet: Option<usize>,
    pub icon_local_idx: Option<u32>,
    pub mesh_table: Option<String>,
    pub mesh_path: Option<String>,
    pub mesh_file: Option<String>,
    pub texture_path: Option<String>,
    pub bone_id: Option<String>,
    pub resource_found: bool,
}

#[derive(Debug, Clone)]
pub struct RowInspection {
    pub title: String,
    pub subtitle: String,
    pub fields: Vec<InspectedField>,
    pub linked_records: Vec<LinkedRecord>,
    pub relations: CellRelations,
    pub raw_bytes: Vec<u8>,
    pub active_field_offset: Option<(usize, usize)>,
    pub item_visual: Option<ItemVisualInfo>,
}

fn rich_runs_for(value: &str, layout: Layout) -> Vec<RichRun> {
    let st = rich::style_of(layout);
    match rich::from_markup_with_encoding(value.as_bytes(), st, crate::encoding::TextEncoding::Utf8) {
        Ok(segs) => segs
            .into_iter()
            .map(|s| RichRun {
                text: String::from_utf8_lossy(&s.text).into_owned(),
                color_argb: s.color,
                flag: s.flag,
                style: s.style,
            })
            .collect(),
        Err(_) => vec![RichRun {
            text: value.to_string(),
            color_argb: 0xFFFF_FFFF,
            flag: st.flag,
            style: 7,
        }],
    }
}

fn row_label(t: &Table, file_row: usize) -> String {
    let mut s = String::new();
    if let Some(n) = name_column(t) {
        t.cell_text(file_row, n, &mut s);
        let trimmed = s.trim();
        if !trimmed.is_empty() {
            return trimmed.chars().take(80).collect();
        }
    }
    if let Some(c) = code_column(t) {
        s.clear();
        t.cell_text(file_row, c, &mut s);
        let trimmed = s.trim();
        if !trimmed.is_empty() {
            return trimmed.chars().take(80).collect();
        }
    }
    format!("row {file_row}")
}

fn desc_index_map(desc: &Table) -> HashMap<usize, usize> {
    let mut map = HashMap::new();
    if let Some(c) = desc.cols.iter().position(|x| x.name.eq_ignore_ascii_case("Index")) {
        let mut buf = String::new();
        for r in 0..desc.count() {
            buf.clear();
            desc.cell_text(r, c, &mut buf);
            if let Ok(idx) = buf.trim().parse::<usize>() {
                map.entry(idx).or_insert(r);
            }
        }
    }
    map
}

fn open_related_for_inspector(ws: &mut ParserWorkspace, table_name: &str) {
    let base = if table_name.ends_with(" Names") || table_name.ends_with(" Desc") {
        table_name.rsplit_once(' ').map(|x| x.0).unwrap_or(table_name)
    } else {
        table_name
    }
    .to_string();

    let candidates: Vec<PathBuf> = ws
        .files
        .iter()
        .filter(|f| {
            let stem = f
                .path
                .file_stem()
                .and_then(|s| s.to_str())
                .unwrap_or("");
            stem.eq_ignore_ascii_case(&base)
                || stem.eq_ignore_ascii_case(&format!("{base}_str"))
                || stem.eq_ignore_ascii_case("nditem")
                || stem.eq_ignore_ascii_case("item")
                || stem.eq_ignore_ascii_case("resource")
        })
        .map(|f| f.path.clone())
        .collect();

    for p in candidates {
        if ws.doc(&p).is_none() {
            let _ = ws.open_file(&p);
        }
    }
}

pub fn inspect_row(
    ws: &mut ParserWorkspace,
    doc_path: &Path,
    table_idx: usize,
    file_row: usize,
    active_col: usize,
) -> Result<RowInspection, String> {
    let np = norm_path(doc_path);
    let table_name = {
        let doc = ws.doc(&np).ok_or("document not open")?;
        let t = doc.tables.get(table_idx).ok_or("no such table")?;
        if file_row >= t.count() {
            return Err("row out of range".into());
        }
        t.name.clone()
    };

    open_related_for_inspector(ws, &table_name);

    let doc = ws.doc(&np).ok_or("document not open")?;
    let t = &doc.tables[table_idx];
    let layout = doc.layout();

    let mut fields = Vec::with_capacity(t.cols.len());
    let mut buf = String::new();
    for (ci, col) in t.cols.iter().enumerate() {
        buf.clear();
        t.cell_text(file_row, ci, &mut buf);
        let rich_runs = if col.ty.label == "rich" && !buf.is_empty() {
            Some(rich_runs_for(&buf, layout))
        } else {
            None
        };
        fields.push(InspectedField {
            col: ci,
            name: col.name.clone(),
            type_label: col.ty.label.clone(),
            kind: col.ty.kind,
            offset: col.offset,
            size: col.ty.size,
            value: buf.clone(),
            dirty: t.cell_dirty(file_row, ci),
            rich_runs,
        });
    }

    let name_col = name_column(t);
    let code_col = code_column(t);
    let raw_name = name_col
        .map(|c| {
            let v = &fields[c].value;
            if let Some(ref runs) = fields[c].rich_runs {
                runs.iter().map(|r| r.text.as_str()).collect::<String>()
            } else {
                v.clone()
            }
        })
        .unwrap_or_default();
    let mut code = code_col.map(|c| fields[c].value.clone()).unwrap_or_default();

    let mut title = if !raw_name.trim().is_empty() {
        raw_name
    } else {
        format!("Row {file_row}")
    };

    let mut sub_parts = vec![t.name.clone(), format!("row {file_row}")];
    if !code.is_empty() {
        sub_parts.push(code.clone());
    }
    sub_parts.push(format!("{} bytes", t.row_size));
    let subtitle = sub_parts.join("  ·  ");

    let raw_bytes = t.row(file_row).to_vec();
    let active_field_offset = t.cols.get(active_col).map(|c| (c.offset, c.ty.size));
    let relations = ws.links_for_cell(&np, table_idx, active_col, Some(file_row));

    let mut linked_records = Vec::new();
    let file_label = |p: &Path| -> String {
        ws.files
            .iter()
            .find(|f| f.path == *p)
            .map(|f| f.label.clone())
            .unwrap_or_else(|| {
                p.file_name()
                    .and_then(|n| n.to_str())
                    .unwrap_or("")
                    .to_string()
            })
    };

    if is_client_item_doc(doc) {
        let mut nd_docs: Vec<(&PathBuf, &Document)> = ws
            .docs
            .iter()
            .filter(|(_, d)| is_nd_item_doc(d))
            .collect();
        nd_docs.sort_by_key(|(p, _)| if ws.in_locale(p) { 0 } else { 1 });

        for (ndp, nd) in nd_docs {
            let label = file_label(ndp);
            if let Some((ni, names)) = nd
                .tables
                .iter()
                .enumerate()
                .find(|(_, x)| x.name == format!("{table_name} Names"))
            {
                if file_row < names.count() {
                    let mut val = String::new();
                    names.cell_text(file_row, 0, &mut val);
                    linked_records.push(LinkedRecord {
                        tag: "ND NAME".to_string(),
                        title: val,
                        detail: format!("{label} · {} · row {file_row}", names.name),
                        doc_path: ndp.clone(),
                        table_idx: ni,
                        file_row,
                        col: 0,
                    });
                }
            }
            if let Some((di, desc)) = nd
                .tables
                .iter()
                .enumerate()
                .find(|(_, x)| x.name == format!("{table_name} Desc"))
            {
                let lookup_id = if let Some(dkc) = crate::joins::desc_ref_column(t) {
                    let mut kb = String::new();
                    t.cell_text(file_row, dkc, &mut kb);
                    kb.trim()
                        .parse::<u32>()
                        .ok()
                        .filter(|&v| v != u32::MAX)
                        .map(|v| v as usize)
                } else {
                    Some(file_row)
                };
                if let Some(dr) = lookup_id.and_then(|id| desc_index_map(desc).get(&id).copied()) {
                    let dc = desc
                        .cols
                        .iter()
                        .position(|c| c.name.eq_ignore_ascii_case("Description"))
                        .unwrap_or(0);
                    let mut val = String::new();
                    desc.cell_text(dr, dc, &mut val);
                    linked_records.push(LinkedRecord {
                        tag: "ND TEXT".to_string(),
                        title: val.chars().take(90).collect(),
                        detail: format!("{label} · {} · row {dr}", desc.name),
                        doc_path: ndp.clone(),
                        table_idx: di,
                        file_row: dr,
                        col: dc,
                    });
                }
            }
        }
    } else if is_nd_item_doc(doc) && (table_name.ends_with(" Names") || table_name.ends_with(" Desc")) {
        let base_name = table_name.rsplit_once(' ').map(|x| x.0).unwrap_or(&table_name);
        let item_row = if table_name.ends_with(" Names") {
            Some(file_row)
        } else {
            t.cols
                .iter()
                .position(|c| c.name.eq_ignore_ascii_case("Index"))
                .and_then(|ic| {
                    let mut s = String::new();
                    t.cell_text(file_row, ic, &mut s);
                    s.trim().parse::<usize>().ok()
                })
        };
        if let Some(ir) = item_row {
            for (ip, item_doc) in &ws.docs {
                if !is_client_item_doc(item_doc) {
                    continue;
                }
                if let Some((cti, ct)) = item_doc
                    .tables
                    .iter()
                    .enumerate()
                    .find(|(_, x)| x.name.eq_ignore_ascii_case(base_name))
                {
                    if ir < ct.count() {
                        let cc = code_column(ct);
                        if let Some(c) = cc {
                            let mut cs = String::new();
                            ct.cell_text(ir, c, &mut cs);
                            if !cs.is_empty() {
                                code = cs;
                            }
                        }
                        linked_records.push(LinkedRecord {
                            tag: "CLIENT".to_string(),
                            title: row_label(ct, ir),
                            detail: format!("{} · {} · row {ir}", file_label(ip), ct.name),
                            doc_path: ip.clone(),
                            table_idx: cti,
                            file_row: ir,
                            col: cc.unwrap_or(0),
                        });
                    }
                }
            }
        }
    }

    if !code.is_empty() && code != "-1" && !code.starts_with('#') {
        let code_lower = code.to_ascii_lowercase();
        let mut cell_buf = String::new();
        for (dp, d) in &ws.docs {
            for (ti, tb) in d.tables.iter().enumerate() {
                for (ci, col) in tb.cols.iter().enumerate() {
                    if !matches!(col.ty.kind, Kind::Str | Kind::Text | Kind::Code) {
                        continue;
                    }
                    for r in 0..tb.count() {
                        if *dp == np && ti == table_idx && r == file_row {
                            continue;
                        }
                        cell_buf.clear();
                        tb.cell_text(r, ci, &mut cell_buf);
                        if cell_buf.eq_ignore_ascii_case(&code_lower) {
                            if linked_records
                                .iter()
                                .any(|l| l.doc_path == *dp && l.table_idx == ti && l.file_row == r)
                            {
                                continue;
                            }
                            let tag = match tb.name.as_str() {
                                "ItemMakeData" => "RECIPE",
                                "ItemCombineData" => "COMBINE",
                                _ if d.layout() == Layout::Server => "SERVER",
                                _ => "CODE",
                            };
                            linked_records.push(LinkedRecord {
                                tag: tag.to_string(),
                                title: row_label(tb, r),
                                detail: format!("{} · {} · row {r}", file_label(dp), tb.name),
                                doc_path: dp.clone(),
                                table_idx: ti,
                                file_row: r,
                                col: ci,
                            });
                            if linked_records.len() >= 40 {
                                break;
                            }
                        }
                    }
                    if linked_records.len() >= 40 {
                        break;
                    }
                }
                if linked_records.len() >= 40 {
                    break;
                }
            }
            if linked_records.len() >= 40 {
                break;
            }
        }
    }

    if title.starts_with("Row ") {
        if let Some(nd) = linked_records
            .iter()
            .find(|l| l.tag == "ND NAME" && !l.title.trim().is_empty())
        {
            title = nd.title.clone();
        } else if let Some(named) = linked_records
            .iter()
            .find(|l| l.tag == "CODE" || l.tag == "CLIENT")
        {
            title = format!("{title}  →  {}", named.title);
        }
    }

    let item_visual = resolve_item_visual(ws, doc, table_idx, file_row, &fields, &code);

    Ok(RowInspection {
        title,
        subtitle,
        fields,
        linked_records,
        relations,
        raw_bytes,
        active_field_offset,
        item_visual,
    })
}

fn find_field_val(fields: &[InspectedField], names: &[&str]) -> Option<String> {
    for n in names {
        if let Some(f) = fields.iter().find(|f| f.name.eq_ignore_ascii_case(n)) {
            let v = f.value.trim();
            if !v.is_empty() {
                return Some(v.to_string());
            }
        }
    }
    None
}

fn resolve_item_visual(
    ws: &ParserWorkspace,
    doc: &Document,
    table_idx: usize,
    file_row: usize,
    fields: &[InspectedField],
    code: &str,
) -> Option<ItemVisualInfo> {
    let mut model_hex = find_field_val(fields, &["Model"]);
    let mut icon_str = find_field_val(fields, &["Icon", "IconID"]);

    // Fallback: look up counterpart in Client Item.edf (e.g. when inspecting Server .dat or NDItem.edf)
    if model_hex.is_none() || icon_str.is_none() {
        let base_name = doc
            .tables
            .get(table_idx)
            .map(|t| {
                let n = t.name.as_str();
                n.strip_suffix(" Names")
                    .or_else(|| n.strip_suffix(" Desc"))
                    .unwrap_or(n)
            })
            .unwrap_or("");
        for item_doc in ws.docs.values() {
            if !is_client_item_doc(item_doc) {
                continue;
            }
            for it in &item_doc.tables {
                let mut found_row = None;
                if !code.is_empty() {
                    if let Some(cc) = code_column(it) {
                        let mut cbuf = String::new();
                        for r in 0..it.count() {
                            cbuf.clear();
                            it.cell_text(r, cc, &mut cbuf);
                            if cbuf.trim().eq_ignore_ascii_case(code.trim()) {
                                found_row = Some(r);
                                break;
                            }
                        }
                    }
                } else if !base_name.is_empty() && it.name.eq_ignore_ascii_case(base_name) && file_row < it.count() {
                    found_row = Some(file_row);
                }
                if let Some(r) = found_row {
                    if model_hex.is_none() {
                        if let Some(mc) = it.cols.iter().position(|c| c.name.eq_ignore_ascii_case("Model")) {
                            let mut b = String::new();
                            it.cell_text(r, mc, &mut b);
                            if !b.trim().is_empty() {
                                model_hex = Some(b.trim().to_string());
                            }
                        }
                    }
                    if icon_str.is_none() {
                        if let Some(ic) = it.cols.iter().position(|c| {
                            c.name.eq_ignore_ascii_case("Icon") || c.name.eq_ignore_ascii_case("IconID")
                        }) {
                            let mut b = String::new();
                            it.cell_text(r, ic, &mut b);
                            if !b.trim().is_empty() {
                                icon_str = Some(b.trim().to_string());
                            }
                        }
                    }
                    break;
                }
            }
        }
    }

    let model_hex = model_hex?;
    if model_hex == "00000000" || model_hex == "0" {
        return None;
    }
    let icon_id = icon_str.and_then(|s| s.parse::<u32>().ok());
    let (icon_sheet, icon_local_idx) = match (synaptix_sprite::parse_model_hex(&model_hex), icon_id) {
        (Some(mid), Some(iid)) => match synaptix_sprite::resolve_item_icon_sheet(mid, iid) {
            Some((s, l)) => (Some(s), Some(l)),
            None => (None, None),
        },
        _ => (None, None),
    };

    let mut mesh_table = None;
    let mut mesh_path = None;
    let mut mesh_file = None;
    let mut texture_path = None;
    let mut bone_id = None;
    let mut resource_found = false;

    for rdoc in ws.docs.values() {
        let is_res = rdoc
            .path
            .file_name()
            .and_then(|n| n.to_str())
            .is_some_and(|n| n.eq_ignore_ascii_case("Resource.edf"));
        if !is_res {
            continue;
        }
        let mut id_buf = String::new();
        for rt in &rdoc.tables {
            let Some(c_id) = rt.cols.iter().position(|c| c.name.eq_ignore_ascii_case("ID")) else {
                continue;
            };
            for r in 0..rt.count() {
                id_buf.clear();
                rt.cell_text(r, c_id, &mut id_buf);
                if id_buf.trim().eq_ignore_ascii_case(&model_hex) {
                    resource_found = true;
                    mesh_table = Some(rt.name.clone());
                    let read_opt = |col_name: &str| -> Option<String> {
                        let ci = rt.cols.iter().position(|c| c.name.eq_ignore_ascii_case(col_name))?;
                        let mut b = String::new();
                        rt.cell_text(r, ci, &mut b);
                        let t = b.trim();
                        (!t.is_empty()).then(|| t.to_string())
                    };
                    mesh_path = read_opt("PathName");
                    mesh_file = read_opt("FileName");
                    texture_path = read_opt("TexturePath");
                    bone_id = read_opt("BoneID");
                    break;
                }
            }
            if resource_found {
                break;
            }
        }
    }

    Some(ItemVisualInfo {
        model_hex,
        icon_id,
        icon_sheet,
        icon_local_idx,
        mesh_table,
        mesh_path,
        mesh_file,
        texture_path,
        bone_id,
        resource_found,
    })
}
