//! Schema-driven layout for files with variable-length text (ND name and
//! description files). There is no self-describing structure to detect, so a
//! stream schema is tried as a parser: it applies only if it consumes every
//! byte of the file.
//!
//! Text is kept in a per-table arena of exact original byte strings; the
//! virtual row stores a 4-byte arena id. Editing text appends to the arena and
//! patches the id, so the undo journal stays a plain byte-patch log and every
//! untouched string is written back byte-for-byte.
//!
//! Field forms:
//!   text   [u32 len][len bytes]            inline
//!   dtext  [u32 len] in the row; the bytes follow after all rows of the table

use crate::codec::Kind;
use crate::doc::Table;
use crate::layout::RawTable;
use crate::schema::SchemaFile;

fn u32_at(d: &[u8], p: usize) -> Option<u32> {
    d.get(p..p + 4).map(|b| u32::from_le_bytes(b.try_into().unwrap()))
}

/// Returns the tables plus, per table, the declared row-size word if the
/// block header has one.
pub fn parse(schema: &SchemaFile, d: &[u8]) -> Option<(Vec<RawTable>, Vec<Option<u32>>)> {
    let mut pos = 0usize;
    let mut tables = Vec::with_capacity(schema.tables.len());
    let mut heads = Vec::with_capacity(schema.tables.len());

    for st in &schema.tables {
        let fields = st.resolve().ok()?;
        let vrs: usize = fields.iter().map(|(_, f)| f.size).sum();
        let count = u32_at(d, pos)? as usize;
        pos += 4;
        // A corrupt count would otherwise make us reserve gigabytes.
        if count > d.len() {
            return None;
        }
        let head = if st.header == "count" {
            None
        } else {
            let rs = u32_at(d, pos)?;
            pos += 4;
            Some(rs)
        };

        // Reserve at most what the file could describe; rows grow past that
        // only if the data really is there.
        let mut rows = Vec::with_capacity(count.saturating_mul(vrs).min(d.len().saturating_mul(4)));
        let mut texts: Vec<Vec<u8>> = vec![vec![0]];
        let mut deferred: Vec<(usize, usize)> = Vec::new();
        for _ in 0..count {
            for (_, ft) in &fields {
                if ft.kind == Kind::Text {
                    let len = u32_at(d, pos)? as usize;
                    pos += 4;
                    if ft.label == "dtext" {
                        deferred.push((rows.len(), len));
                        rows.extend_from_slice(&[0; 4]);
                    } else {
                        let bytes = d.get(pos..pos.checked_add(len)?)?;
                        pos += len;
                        rows.extend_from_slice(&(texts.len() as u32).to_le_bytes());
                        texts.push(bytes.to_vec());
                    }
                } else {
                    rows.extend_from_slice(d.get(pos..pos + ft.size)?);
                    pos += ft.size;
                }
            }
        }
        for (slot, len) in deferred {
            let bytes = d.get(pos..pos.checked_add(len)?)?;
            pos += len;
            rows[slot..slot + 4].copy_from_slice(&(texts.len() as u32).to_le_bytes());
            texts.push(bytes.to_vec());
        }
        tables.push(RawTable { key: st.key, row_size: vrs, count, rows, texts });
        heads.push(head);
    }
    (pos == d.len()).then_some((tables, heads))
}

pub fn serialize(tables: &[Table], heads: &[Option<u32>]) -> Vec<u8> {
    let mut out = Vec::new();
    for (t, head) in tables.iter().zip(heads) {
        out.extend_from_slice(&(t.count() as u32).to_le_bytes());
        if let Some(rs) = head {
            out.extend_from_slice(&rs.to_le_bytes());
        }
        let texts = t.texts.borrow();
        let mut deferred = Vec::new();
        for r in 0..t.count() {
            let row = t.row(r);
            for col in &t.cols {
                let b = &row[col.offset..col.offset + col.ty.size];
                if col.ty.kind == Kind::Text {
                    let s = &texts[u32::from_le_bytes(b.try_into().unwrap()) as usize];
                    out.extend_from_slice(&(s.len() as u32).to_le_bytes());
                    if col.ty.label == "dtext" {
                        deferred.push(s);
                    } else {
                        out.extend_from_slice(s);
                    }
                } else {
                    out.extend_from_slice(b);
                }
            }
        }
        for s in deferred {
            out.extend_from_slice(s);
        }
    }
    out
}
