//! AoP 4.15 <-> RF 4.55 format detection and lossless structural converter
//! for `Item.edf` (F1 container), `NDItem.edf` (stream container),
//! and `ItemCombine.edf` (chain container).

use crate::doc::Document;
use crate::edf;
use crate::layout::Layout;
use crate::schema::Registry;
use crate::stream;
use crate::workspace::{is_client_item_doc, is_nd_item_doc};

fn is_item_combine_doc(doc: &Document) -> bool {
    doc.path
        .file_stem()
        .and_then(|n| n.to_str())
        .is_some_and(|s| s.eq_ignore_ascii_case("itemcombine"))
        && doc.layout() == Layout::Chain
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum ItemFormatVersion {
    Aop415,
    Rf455,
}

impl ItemFormatVersion {
    pub fn label(self) -> &'static str {
        match self {
            Self::Aop415 => "AoP 4.15",
            Self::Rf455 => "RF 4.55",
        }
    }

    pub fn other(self) -> Self {
        match self {
            Self::Aop415 => Self::Rf455,
            Self::Rf455 => Self::Aop415,
        }
    }
}

#[derive(Clone, Debug)]
pub struct ItemConversionReport {
    pub from: ItemFormatVersion,
    pub to: ItemFormatVersion,
    pub resized_tables: Vec<(String, usize, usize)>,
    pub added_blocks: usize,
    pub dropped_blocks: usize,
    pub dropped_rows: Vec<(String, usize)>,
}

/// Detects whether an open `Item.edf`, `NDItem.edf`, or `ItemCombine.edf` document is AoP 4.15 or RF 4.55.
/// Returns `None` for any other file.
pub fn detect_item_version(doc: &Document) -> Option<ItemFormatVersion> {
    if is_client_item_doc(doc) {
        let is_455 = doc.tables.len() >= 47
            || doc.tables.get(1).is_some_and(|t| t.row_size == 244);
        Some(if is_455 {
            ItemFormatVersion::Rf455
        } else {
            ItemFormatVersion::Aop415
        })
    } else if is_nd_item_doc(doc) {
        let is_455 = doc.tables.len() >= 93;
        Some(if is_455 {
            ItemFormatVersion::Rf455
        } else {
            ItemFormatVersion::Aop415
        })
    } else if is_item_combine_doc(doc) {
        match doc.tables.first().map(|t| t.row_size) {
            Some(128) => Some(ItemFormatVersion::Rf455),
            Some(124) => Some(ItemFormatVersion::Aop415),
            _ => None,
        }
    } else {
        None
    }
}

/// Converts an `Item.edf`, `NDItem.edf`, or `ItemCombine.edf` document to `target` format in memory.
/// Preserves the EDF envelope and text encoding, and marks the resulting document unsaved.
pub fn convert_document(
    doc: &Document,
    target: ItemFormatVersion,
    reg: &Registry,
) -> Result<(Document, ItemConversionReport), String> {
    let from = detect_item_version(doc)
        .ok_or_else(|| "Format switching is only supported for Item.edf, NDItem.edf, and ItemCombine.edf".to_string())?;
    if from == target {
        return Err(format!("Document is already in {} format", target.label()));
    }

    let (payload, report) = if is_client_item_doc(doc) {
        convert_item_edf_payload(doc, from, target)?
    } else if is_nd_item_doc(doc) {
        convert_nditem_edf_payload(doc, from, target)?
    } else if is_item_combine_doc(doc) {
        convert_itemcombine_edf_payload(doc, from, target)?
    } else {
        return Err("Unsupported document type".into());
    };

    let raw_bytes = match doc.envelope() {
        Some(env) => edf::seal(&payload, env),
        None => payload,
    };

    let mut converted = Document::open_bytes(&doc.path, raw_bytes, reg)?;
    converted.set_encoding(doc.encoding());
    converted.mark_unsaved();
    Ok((converted, report))
}

fn push_f1_block(out: &mut Vec<u8>, f1_id: u16, count: usize, row_size: usize, rows: &[u8]) {
    let own = out.len() as u32;
    out.extend_from_slice(&f1_id.to_le_bytes());
    out.extend_from_slice(&((rows.len() + 8) as u32).to_le_bytes());
    out.extend_from_slice(&own.to_le_bytes());
    out.extend_from_slice(&(count as u32).to_le_bytes());
    out.extend_from_slice(&(row_size as u32).to_le_bytes());
    out.extend_from_slice(rows);
}

fn push_f1_raw(out: &mut Vec<u8>, f1_id: u16, body: &[u8]) {
    let own = out.len() as u32;
    out.extend_from_slice(&f1_id.to_le_bytes());
    out.extend_from_slice(&(body.len() as u32).to_le_bytes());
    out.extend_from_slice(&own.to_le_bytes());
    out.extend_from_slice(body);
}

fn convert_item_edf_payload(
    doc: &Document,
    from: ItemFormatVersion,
    to: ItemFormatVersion,
) -> Result<(Vec<u8>, ItemConversionReport), String> {
    if doc.tables.len() < 46 {
        return Err(format!(
            "Expected at least 46 F1 tables in Item.edf, found {}",
            doc.tables.len()
        ));
    }

    let mut out = Vec::with_capacity(18 * 1024 * 1024);
    let mut report = ItemConversionReport {
        from,
        to,
        resized_tables: Vec::new(),
        added_blocks: 0,
        dropped_blocks: 0,
        dropped_rows: Vec::new(),
    };

    let existing_raw: Option<&[u8]> = doc.container().parts.iter().find_map(|p| match p {
        crate::layout::Part::F1Raw { body, .. } => Some(body.as_slice()),
        _ => None,
    });

    for (idx, t) in doc.tables.iter().enumerate() {
        let f1_id = doc
            .container()
            .f1_ids
            .get(idx)
            .copied()
            .unwrap_or_else(|| if idx == 46 { 0xF12F } else { 0xF100 + idx as u16 });

        match to {
            ItemFormatVersion::Aop415 => {
                if idx == 46 {
                    // MountItem (0xF12F) only exists as a table in RF 4.55.
                    report.dropped_blocks += 1;
                    if t.count() > 0 {
                        report.dropped_rows.push((t.name.clone(), t.count()));
                    }
                    continue;
                }
                let (new_rs, new_rows) = convert_item_table_455_to_415(idx, t)?;
                if new_rs != t.row_size {
                    report
                        .resized_tables
                        .push((t.name.clone(), t.row_size, new_rs));
                }
                push_f1_block(&mut out, f1_id, t.count(), new_rs, &new_rows);
            }
            ItemFormatVersion::Rf455 => {
                if idx == 46 {
                    continue;
                }
                let (new_rs, new_rows) = convert_item_table_415_to_455(idx, t)?;
                if new_rs != t.row_size {
                    report
                        .resized_tables
                        .push((t.name.clone(), t.row_size, new_rs));
                }
                push_f1_block(&mut out, f1_id, t.count(), new_rs, &new_rows);
            }
        }
    }

    match to {
        ItemFormatVersion::Aop415 => {
            // Re-emit trailing F1Raw metadata block as 0xF12F (368 bytes for AoP 4.15).
            if let Some(raw) = existing_raw {
                let len = raw.len().min(368);
                push_f1_raw(&mut out, 0xF12F, &raw[..len]);
            }
        }
        ItemFormatVersion::Rf455 => {
            // Append empty MountItem (0xF12F, 204B) and trailing F1Raw (0xF130).
            if doc.tables.len() < 47 {
                push_f1_block(&mut out, 0xF12F, 0, 204, &[]);
                report.added_blocks += 1;
            }
            if let Some(raw) = existing_raw {
                push_f1_raw(&mut out, 0xF130, raw);
            }
        }
    }

    Ok((out, report))
}

/// Converts a single RF 4.55 `Item.edf` row into AoP 4.15 row bytes.
/// Tables that already share the same width are returned unchanged.
pub fn convert_item_row_455_to_415(idx: usize, row: &[u8]) -> Vec<u8> {
    let rs = row.len();
    match idx {
        // Upper, Lower, Gauntlet, Shoe, Helmet, Shield: 244 -> 240
        1 | 2 | 3 | 4 | 5 | 7 if rs == 244 => row[..240].to_vec(),
        // CloakItem: 248 -> 244 (keep BoostSpd & Reserved#3 at 240..248)
        8 if rs == 248 => {
            let mut out = Vec::with_capacity(244);
            out.extend_from_slice(&row[..236]);
            out.extend_from_slice(&row[240..248]);
            out
        }
        // BulletItem: 240 -> 232 (keep EffectIndex & tail at 224..240)
        11 if rs == 240 => {
            let mut out = Vec::with_capacity(232);
            out.extend_from_slice(&row[..216]);
            out.extend_from_slice(&row[224..240]);
            out
        }
        // NPCLinkItem: 212 -> 180
        35 if rs == 212 => {
            let mut out = Vec::with_capacity(180);
            out.extend_from_slice(&row[..156]);
            out.extend_from_slice(&row[160..164]);
            for k in 0..10 {
                let v = u32::from_le_bytes(row[164 + k * 4..168 + k * 4].try_into().unwrap());
                out.push(v.min(255) as u8);
            }
            out.extend_from_slice(&[0u8; 2]);
            out.extend_from_slice(&row[204..212]);
            out
        }
        // UnitBullet: 252 -> 240
        43 if rs == 252 => row[..240].to_vec(),
        _ => row.to_vec(),
    }
}

fn convert_item_table_455_to_415(
    idx: usize,
    t: &crate::doc::Table,
) -> Result<(usize, Vec<u8>), String> {
    let n = t.count();
    let rs = t.row_size;
    match idx {
        // Upper, Lower, Gauntlet, Shoe, Helmet, Shield: 244 -> 240 (drop trailing 4B Ext455)
        1 | 2 | 3 | 4 | 5 | 7 if rs == 244 => {
            let mut out = Vec::with_capacity(n * 240);
            for r in 0..n {
                out.extend_from_slice(&convert_item_row_455_to_415(idx, t.row(r)));
            }
            Ok((240, out))
        }
        // CloakItem: 248 -> 244 (drop 4B Ext455 at offset 236..240, keep BoostSpd & Reserved#3)
        8 if rs == 248 => {
            let mut out = Vec::with_capacity(n * 244);
            for r in 0..n {
                out.extend_from_slice(&convert_item_row_455_to_415(idx, t.row(r)));
            }
            Ok((244, out))
        }
        // BulletItem: 240 -> 232 (drop 8B Ext455_1..2 at 216..224, keep EffectIndex & tail)
        11 if rs == 240 => {
            let mut out = Vec::with_capacity(n * 232);
            for r in 0..n {
                out.extend_from_slice(&convert_item_row_455_to_415(idx, t.row(r)));
            }
            Ok((232, out))
        }
        // NPCLinkItem: 212 -> 180
        35 if rs == 212 => {
            let mut out = Vec::with_capacity(n * 180);
            for r in 0..n {
                out.extend_from_slice(&convert_item_row_455_to_415(idx, t.row(r)));
            }
            Ok((180, out))
        }
        // UnitBullet: 252 -> 240 (drop trailing 12B Ext455_1..3)
        43 if rs == 252 => {
            let mut out = Vec::with_capacity(n * 240);
            for r in 0..n {
                out.extend_from_slice(&convert_item_row_455_to_415(idx, t.row(r)));
            }
            Ok((240, out))
        }
        _ => Ok((rs, t.rows.clone())),
    }
}

fn convert_item_table_415_to_455(
    idx: usize,
    t: &crate::doc::Table,
) -> Result<(usize, Vec<u8>), String> {
    let n = t.count();
    let rs = t.row_size;
    match idx {
        // Upper, Lower, Gauntlet, Shoe, Helmet, Shield: 240 -> 244 (append 4B zero)
        1 | 2 | 3 | 4 | 5 | 7 if rs == 240 => {
            let mut out = Vec::with_capacity(n * 244);
            for r in 0..n {
                out.extend_from_slice(t.row(r));
                out.extend_from_slice(&[0u8; 4]);
            }
            Ok((244, out))
        }
        // CloakItem: 244 -> 248 (insert 4B zero at 236)
        8 if rs == 244 => {
            let mut out = Vec::with_capacity(n * 248);
            for r in 0..n {
                let row = t.row(r);
                out.extend_from_slice(&row[..236]);
                out.extend_from_slice(&[0u8; 4]);
                out.extend_from_slice(&row[236..244]);
            }
            Ok((248, out))
        }
        // BulletItem: 232 -> 240 (insert 8B zero at 216)
        11 if rs == 232 => {
            let mut out = Vec::with_capacity(n * 240);
            for r in 0..n {
                let row = t.row(r);
                out.extend_from_slice(&row[..216]);
                out.extend_from_slice(&[0u8; 8]);
                out.extend_from_slice(&row[216..232]);
            }
            Ok((240, out))
        }
        // NPCLinkItem: 180 -> 212
        35 if rs == 180 => {
            let mut out = Vec::with_capacity(n * 212);
            for r in 0..n {
                let row = t.row(r);
                out.extend_from_slice(&row[..156]);
                // Ext455 = -1 (0xFFFFFFFF)
                out.extend_from_slice(&0xFFFF_FFFFu32.to_le_bytes());
                // NPCCode (156..160)
                out.extend_from_slice(&row[156..160]);
                // Widen 10x byte NPCClass1..10 (160..170) -> 10x dword
                for k in 0..10 {
                    out.extend_from_slice(&(row[160 + k] as u32).to_le_bytes());
                }
                // StoragePart + hz (172..180)
                out.extend_from_slice(&row[172..180]);
            }
            Ok((212, out))
        }
        // UnitBullet: 240 -> 252 (append 12B zero)
        43 if rs == 240 => {
            let mut out = Vec::with_capacity(n * 252);
            for r in 0..n {
                out.extend_from_slice(t.row(r));
                out.extend_from_slice(&[0u8; 12]);
            }
            Ok((252, out))
        }
        _ => Ok((rs, t.rows.clone())),
    }
}

fn convert_nditem_edf_payload(
    doc: &Document,
    from: ItemFormatVersion,
    to: ItemFormatVersion,
) -> Result<(Vec<u8>, ItemConversionReport), String> {
    let mut report = ItemConversionReport {
        from,
        to,
        resized_tables: Vec::new(),
        added_blocks: 0,
        dropped_blocks: 0,
        dropped_rows: Vec::new(),
    };

    let mut out = Vec::with_capacity(10 * 1024 * 1024);
    let heads = &doc.container().stream_heads;

    match to {
        ItemFormatVersion::Aop415 => {
            if doc.tables.len() != 93 {
                return Err(format!(
                    "Expected 93 sections in RF 4.55 NDItem.edf, found {}",
                    doc.tables.len()
                ));
            }
            for (idx, t) in doc.tables.iter().enumerate() {
                if idx == 44 || idx == 91 {
                    report.dropped_blocks += 1;
                    if t.count() > 0 {
                        report.dropped_rows.push((t.name.clone(), t.count()));
                    }
                    continue;
                }
                let head = heads.get(idx).copied().flatten();
                out.extend_from_slice(&stream::serialize(std::slice::from_ref(t), &[head]));
            }
        }
        ItemFormatVersion::Rf455 => {
            if doc.tables.len() != 91 {
                return Err(format!(
                    "Expected 91 sections in AoP 4.15 NDItem.edf, found {}",
                    doc.tables.len()
                ));
            }
            for (idx, t) in doc.tables.iter().enumerate() {
                if idx == 44 {
                    // Insert empty MountItem Names section before FaceItem Desc
                    out.extend_from_slice(&0u32.to_le_bytes());
                    report.added_blocks += 1;
                } else if idx == 90 {
                    // Insert empty MountItem Desc section before Dungeon Desc
                    out.extend_from_slice(&0u32.to_le_bytes());
                    report.added_blocks += 1;
                }
                let head = heads.get(idx).copied().flatten();
                out.extend_from_slice(&stream::serialize(std::slice::from_ref(t), &[head]));
            }
        }
    }

    Ok((out, report))
}

fn push_chain_block(out: &mut Vec<u8>, count: usize, row_size: usize, rows: &[u8]) {
    out.extend_from_slice(&(count as u32).to_le_bytes());
    out.extend_from_slice(&(row_size as u32).to_le_bytes());
    out.extend_from_slice(rows);
}

fn convert_itemcombine_edf_payload(
    doc: &Document,
    from: ItemFormatVersion,
    to: ItemFormatVersion,
) -> Result<(Vec<u8>, ItemConversionReport), String> {
    let t0 = doc
        .tables
        .first()
        .ok_or_else(|| "Expected at least 1 table in ItemCombine.edf".to_string())?;

    let mut report = ItemConversionReport {
        from,
        to,
        resized_tables: Vec::new(),
        added_blocks: 0,
        dropped_blocks: 0,
        dropped_rows: Vec::new(),
    };

    let n = t0.count();
    let dst_rs = match to {
        ItemFormatVersion::Aop415 => {
            if t0.row_size != 128 {
                return Err(format!(
                    "Expected 128-byte Combine rows in RF 4.55 ItemCombine.edf, found {}",
                    t0.row_size
                ));
            }
            124
        }
        ItemFormatVersion::Rf455 => {
            if t0.row_size != 124 {
                return Err(format!(
                    "Expected 124-byte Combine rows in AoP 4.15 ItemCombine.edf, found {}",
                    t0.row_size
                ));
            }
            128
        }
    };

    let mut block0_rows = Vec::with_capacity(n * dst_rs);
    for r in 0..n {
        let row = t0.row(r);
        match to {
            ItemFormatVersion::Aop415 => {
                // RF 4.55 inserts 4 bytes at offset +8 between OutNum and Commit.
                block0_rows.extend_from_slice(&row[..8]);
                block0_rows.extend_from_slice(&row[12..128]);
            }
            ItemFormatVersion::Rf455 => {
                block0_rows.extend_from_slice(&row[..8]);
                block0_rows.extend_from_slice(&[0u8; 4]);
                block0_rows.extend_from_slice(&row[8..124]);
            }
        }
    }

    report
        .resized_tables
        .push((t0.name.clone(), t0.row_size, dst_rs));

    let tail_cap: usize = doc.tables[1..].iter().map(|t| 8 + t.rows.len()).sum();
    let mut out = Vec::with_capacity(8 + block0_rows.len() + tail_cap);
    push_chain_block(&mut out, n, dst_rs, &block0_rows);
    for t in &doc.tables[1..] {
        push_chain_block(&mut out, t.count(), t.row_size, &t.rows);
    }

    Ok((out, report))
}
