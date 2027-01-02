//! An open file: its tables as raw row buffers, the schema lens over them, and
//! the undo journal. Nothing here re-encodes bytes the user didn't touch.

use std::cell::RefCell;
use std::path::{Path, PathBuf};
use std::time::{SystemTime, UNIX_EPOCH};

use crate::codec::{FieldType, Kind};
use crate::edf;
use crate::layout::{self, Container, Layout, RawTable};
use crate::query;
use crate::schema::{Registry, SchemaFile};
use crate::stream;

/// Longest text accepted into a variable-length field. The client shows 255
/// characters of an item description; this leaves room without inviting
/// accidents like pasting a whole document into one cell.
const MAX_TEXT: usize = 2048;

pub struct Column {
    pub name: String,
    pub ty: FieldType,
    /// Byte offset within the row (after the index word, if any).
    pub offset: usize,
}

pub struct Table {
    pub name: String,
    pub key: u32,
    pub row_size: usize,
    pub rows: Vec<u8>,
    pub cols: Vec<Column>,
    /// Rows start with a u32 index word that the editor hides and maintains.
    pub indexed: bool,
    /// Index words were 0..n on load, so row inserts/deletes renumber them.
    pub seq_index: bool,
    /// No schema matched; columns are raw 4-byte slices.
    pub generic: bool,
    pub note: String,
    /// Row buffer as of the last load/save, and each current row's position in
    /// it (-1 for rows created since). Drives the per-cell "changed" markers.
    saved: Vec<u8>,
    origin: Vec<i32>,
    pub view: Vec<u32>,
    view_expr: String,
    view_sort: Option<(usize, bool)>,
    /// Variable-length text, addressed by the ids stored in Text fields.
    /// Append-only, so ids held by undo steps stay valid.
    pub texts: RefCell<Vec<Vec<u8>>>,
    /// Code column whose prefix comes from another column of the same row:
    /// (code column, type column, one FieldType per type index).
    /// (code column, type column, field type per type index).
    code_by: Vec<(usize, usize, Vec<FieldType>)>,
    /// Text columns joined in from other files (item names from NDItem, say),
    /// by file row. Filter and sort see them like real columns; they are
    /// never saved. The shell refreshes them when either side changes.
    pub extra: Vec<Extra>,
    /// Character encoding used when decoding/encoding `Kind::Str` and `Kind::Text`
    /// cells for display and editing. Untouched bytes are never re-encoded.
    pub encoding: crate::encoding::TextEncoding,
}

/// A joined, read-only text column; see `Table::extra`.
#[derive(serde::Deserialize, Clone, Default)]
pub struct Extra {
    pub name: String,
    /// A real column this one stands in for (an always-empty Name, say):
    /// filters by that name reach the joined values instead.
    #[serde(default)]
    pub hides: Option<usize>,
    #[serde(default)]
    pub values: Vec<String>,
}

impl Table {
    /// Replaces the joined columns and re-runs the current filter and sort.
    pub fn set_extras(&mut self, extras: Vec<Extra>) -> Result<usize, String> {
        self.extra = extras;
        let expr = self.view_expr.clone();
        let sort = self.view_sort.filter(|&(c, _)| c < self.cols.len() + self.extra.len());
        self.set_view(&expr, sort)
    }

    pub fn extra_text(&self, i: usize, row: usize) -> &str {
        self.extra.get(i).and_then(|e| e.values.get(row)).map(String::as_str).unwrap_or("")
    }

    pub fn count(&self) -> usize {
        self.origin.len()
    }

    pub fn row(&self, r: usize) -> &[u8] {
        &self.rows[r * self.row_size..(r + 1) * self.row_size]
    }

    pub fn field(&self, r: usize, c: usize) -> &[u8] {
        let col = &self.cols[c];
        let start = r * self.row_size + col.offset;
        &self.rows[start..start + col.ty.size]
    }

    pub fn cell_text(&self, r: usize, c: usize, out: &mut String) {
        let ty = &self.cols[c].ty;
        if ty.kind == Kind::Text {
            let id = u32::from_le_bytes(self.field(r, c).try_into().unwrap()) as usize;
            let texts = self.texts.borrow();
            if let Some(b) = texts.get(id) {
                let end = b.iter().position(|&x| x == 0).unwrap_or(b.len());
                out.push_str(&crate::encoding::decode_bytes(self.encoding, &b[..end]));
            }
            return;
        }
        if let Some((_, tc, types)) = self.code_by.iter().find(|x| x.0 == c) {
            let idx = self.cols[*tc].ty.number(self.field(r, *tc)).unwrap_or(-1.0);
            if idx >= 0.0 && (idx as usize) < types.len() {
                types[idx as usize].decode_with_encoding(self.field(r, c), self.encoding, out);
                return;
            }
        }
        ty.decode_with_encoding(self.field(r, c), self.encoding, out);
    }

    pub fn validate_cell(&self, c: usize, text: &str) -> Result<(), String> {
        let ty = &self.cols[c].ty;
        if matches!(ty.label.as_str(), "blob16" | "blob32") {
            return Err("binary data (minimap image) — kept as it is, not edited here".into());
        }
        if ty.label == "rich" {
            let bytes = text_bytes_with_encoding(text, self.encoding)?;
            return crate::rich::from_markup_with_encoding(
                &bytes,
                crate::rich::Style { flag: 0 },
                self.encoding,
            )
            .map(|_| ());
        }
        if ty.kind == Kind::Text {
            return text_bytes_with_encoding(text, self.encoding).map(|_| ());
        }
        let mut scratch = vec![0u8; ty.size];
        ty.encode_with_encoding(text, self.encoding, &mut scratch)
    }

    /// Encodes into `dst` (the field's width). Text goes to the arena and
    /// `dst` receives its id.
    pub fn encode_cell(&self, c: usize, text: &str, dst: &mut [u8]) -> Result<(), String> {
        let ty = &self.cols[c].ty;
        if ty.kind != Kind::Text {
            return ty.encode_with_encoding(text, self.encoding, dst);
        }
        let bytes = text_bytes_with_encoding(text, self.encoding)?;
        if ty.label == "rich" {
            crate::rich::from_markup_with_encoding(
                &bytes,
                crate::rich::Style { flag: 0 },
                self.encoding,
            )?;
        }
        let mut texts = self.texts.borrow_mut();
        dst.copy_from_slice(&(texts.len() as u32).to_le_bytes());
        texts.push(bytes);
        Ok(())
    }

    pub fn cell_dirty(&self, r: usize, c: usize) -> bool {
        let o = self.origin[r];
        if o < 0 {
            return true;
        }
        let col = &self.cols[c];
        let s = o as usize * self.row_size + col.offset;
        self.field(r, c) != &self.saved[s..s + col.ty.size]
    }

    pub fn changed_rows(&self) -> usize {
        let body = if self.indexed { 4 } else { 0 };
        (0..self.count())
            .filter(|&r| {
                let o = self.origin[r];
                o < 0 || {
                    let s = o as usize * self.row_size;
                    self.row(r)[body..] != self.saved[s + body..s + self.row_size]
                }
            })
            .count()
    }

    pub fn column_at_offset(&self, off: usize) -> usize {
        self.cols.iter().rposition(|c| c.offset <= off).unwrap_or(0)
    }

    fn renumber(&mut self, from: usize) {
        if !self.seq_index {
            return;
        }
        for r in from..self.count() {
            let s = r * self.row_size;
            self.rows[s..s + 4].copy_from_slice(&(r as u32).to_le_bytes());
        }
    }

    fn refresh_view(&mut self) {
        let expr = std::mem::take(&mut self.view_expr);
        let sort = self.view_sort;
        // A query that was valid a moment ago stays valid after a row change;
        // fall back to the identity view rather than surfacing an error here.
        if self.set_view(&expr, sort).is_err() {
            self.view = (0..self.count() as u32).collect();
        }
    }

    pub fn set_view(&mut self, expr: &str, sort: Option<(usize, bool)>) -> Result<usize, String> {
        self.view = query::run(self, expr, sort)?;
        self.view_expr = expr.to_string();
        self.view_sort = sort;
        Ok(self.view.len())
    }
}

enum Op {
    Patch { t: usize, row: usize, off: usize, old: Vec<u8>, new: Vec<u8> },
    Insert { t: usize, at: usize, bytes: Vec<u8>, origin: Vec<i32> },
    Delete { t: usize, at: usize, bytes: Vec<u8>, origin: Vec<i32> },
    Replace { t: usize, old: Vec<u8>, old_origin: Vec<i32>, new: Vec<u8>, new_origin: Vec<i32> },
}

struct Step {
    label: String,
    ops: Vec<Op>,
}

#[repr(C)]
#[derive(Default, Clone, Copy)]
pub struct Focus {
    pub table: i32,
    pub row: i32,
    pub col: i32,
}

pub struct Document {
    pub path: PathBuf,
    envelope: Option<edf::Envelope>,
    pub(crate) container: Container,
    pub tables: Vec<Table>,
    pub schema: String,
    undo: Vec<Step>,
    redo: Vec<Step>,
    batch: Option<Step>,
    batch_depth: u32,
    saved_at: Option<usize>,
}

impl Document {
    pub fn open(path: &Path, reg: &Registry) -> Result<Document, String> {
        let data = std::fs::read(path).map_err(|e| format!("can't read {}: {e}", path.display()))?;
        Self::open_bytes(path, data, reg)
    }

    /// `open` for bytes already in memory; `path` names the file (schema
    /// choice, save target) but isn't read.
    pub fn open_bytes(path: &Path, data: Vec<u8>, reg: &Registry) -> Result<Document, String> {
        let name = path.file_name().map(|n| n.to_string_lossy().into_owned()).unwrap_or_default();
        // NDMap stores no counts of its own: they come from Map.edf, next to
        // the language folder (or beside the file).
        let map_counts = name.to_ascii_lowercase().starts_with("ndmap.").then(|| sibling_map_counts(path)).flatten();
        Self::open_bytes_with_counts(path, data, reg, map_counts.as_ref())
    }

    pub fn open_bytes_with_counts(
        path: &Path,
        data: Vec<u8>,
        reg: &Registry,
        map_counts: Option<&crate::nested::MapCounts>,
    ) -> Result<Document, String> {
        let candidates: Vec<(Vec<u8>, Option<edf::Envelope>)> = if edf::is_edf(&data) {
            edf::open_candidates(&data)?.into_iter().map(|(p, e)| (p, Some(e))).collect()
        } else {
            vec![(data, None)]
        };

        let name = path.file_name().map(|n| n.to_string_lossy().into_owned()).unwrap_or_default();
        let enc = crate::encoding::encoding_for_path(path);

        // The envelope variant isn't marked in the file; the one whose payload
        // parses completely is the right one.
        let mut first_err = None;
        let mut parsed = None;
        for (payload, envelope) in candidates {
            match parse_payload(reg, &name, &payload, map_counts, enc) {
                Ok((container, raw, schema)) => {
                    parsed = Some((container, raw, schema, envelope));
                    break;
                }
                Err(e) => {
                    first_err.get_or_insert(e);
                }
            }
        }
        let Some((container, raw, schema, envelope)) = parsed else {
            return Err(first_err.unwrap_or_else(|| "empty file".into()));
        };
        let mut tables = raw
            .into_iter()
            .enumerate()
            .map(|(i, rt)| build_table(rt, schema, container.layout, container.f1_ids.get(i).copied()))
            .collect::<Result<Vec<_>, _>>()?;
        for t in &mut tables {
            t.encoding = enc;
        }

        Ok(Document {
            path: path.to_path_buf(),
            envelope,
            container,
            tables,
            schema: schema.map(|s| s.origin.clone()).unwrap_or_default(),
            undo: Vec::new(),
            redo: Vec::new(),
            batch: None,
            batch_depth: 0,
            saved_at: Some(0),
        })
    }

    pub fn set_encoding(&mut self, enc: crate::encoding::TextEncoding) {
        for t in &mut self.tables {
            t.encoding = enc;
        }
    }

    pub fn encoding(&self) -> crate::encoding::TextEncoding {
        self.tables
            .first()
            .map(|t| t.encoding)
            .unwrap_or_default()
    }

    pub fn layout(&self) -> Layout {
        self.container.layout
    }

    pub fn is_edf(&self) -> bool {
        self.envelope.is_some()
    }

    pub fn envelope(&self) -> Option<&edf::Envelope> {
        self.envelope.as_ref()
    }

    pub fn container(&self) -> &Container {
        &self.container
    }

    pub fn mark_unsaved(&mut self) {
        self.saved_at = None;
    }

    /// 0 = plain .dat, 1 = client EDF (±, key after payload), 2 = legacy XOR EDF.
    pub fn envelope_kind(&self) -> u32 {
        match &self.envelope {
            None => 0,
            Some(e) if e.cipher == edf::Cipher::PlusMinus => 1,
            Some(_) => 2,
        }
    }

    /// Re-wraps a legacy-XOR file in the client's envelope on the next save.
    /// The payload doesn't change; the document becomes unsaved.
    pub fn convert_to_client_envelope(&mut self) -> bool {
        match self.envelope.as_mut() {
            Some(e) if e.cipher == edf::Cipher::Xor => {
                e.cipher = edf::Cipher::PlusMinus;
                self.saved_at = None;
                true
            }
            _ => false,
        }
    }

    pub fn dirty(&self) -> bool {
        self.saved_at != Some(self.undo.len()) || self.batch.as_ref().is_some_and(|b| !b.ops.is_empty())
    }

    pub fn can_undo(&self) -> bool {
        !self.undo.is_empty()
    }

    pub fn can_redo(&self) -> bool {
        !self.redo.is_empty()
    }

    pub fn undo_depth(&self) -> usize {
        self.undo.len()
    }

    pub fn redo_depth(&self) -> usize {
        self.redo.len()
    }

    pub fn undo_label(&self) -> &str {
        self.undo.last().map(|s| s.label.as_str()).unwrap_or("")
    }

    pub fn redo_label(&self) -> &str {
        self.redo.last().map(|s| s.label.as_str()).unwrap_or("")
    }

    pub fn payload_bytes(&self) -> Vec<u8> {
        if self.container.layout == Layout::Stream {
            stream::serialize(&self.tables, &self.container.stream_heads)
        } else if self.container.layout == Layout::MapFile {
            crate::nested::serialize_map(&self.tables)
        } else if self.container.layout == Layout::NdMap {
            crate::nested::serialize_ndmap(&self.tables, &self.container.head)
        } else if matches!(self.container.layout, Layout::Hint | Layout::UiHelp) {
            crate::rich::serialize(&self.tables, self.container.layout, &self.container.head)
        } else {
            let parts: Vec<(usize, usize, &[u8])> = self.tables.iter().map(|t| (t.row_size, t.count(), t.rows.as_slice())).collect();
            layout::serialize(&self.container, &parts)
        }
    }

    pub fn to_bytes(&self) -> Vec<u8> {
        let payload = self.payload_bytes();
        match &self.envelope {
            Some(env) => edf::seal(&payload, env),
            None => payload,
        }
    }

    // ── Editing ──────────────────────────────────────────────────────────

    pub fn validate(&self, t: usize, c: usize, text: &str) -> Result<(), String> {
        self.col(t, c)?;
        self.tables[t].validate_cell(c, text)
    }

    /// Ok(true) when the cell changed, Ok(false) when the text encodes to the
    /// bytes already there (no journal entry, no dirty flag).
    pub fn set_cell(&mut self, t: usize, row: usize, c: usize, text: &str) -> Result<bool, String> {
        let table = self.tables.get(t).ok_or("no such table")?;
        if row >= table.count() {
            return Err("row out of range".into());
        }
        let col = table.cols.get(c).ok_or("no such column")?;
        if col.ty.kind == Kind::Text {
            // Arena ids differ even for equal text; compare the text itself.
            let mut cur = String::new();
            table.cell_text(row, c, &mut cur);
            if cur == text {
                return Ok(false);
            }
        }
        let mut new = vec![0u8; col.ty.size];
        table.encode_cell(c, text, &mut new).map_err(|e| format!("{}: {e}", col.name))?;
        let old = table.field(row, c).to_vec();
        if old == new {
            return Ok(false);
        }
        let off = col.offset;
        let label = format!("Edit {}", col.name);
        self.record(label, Op::Patch { t, row, off, old, new }, true);
        Ok(true)
    }

    pub fn insert_rows(&mut self, t: usize, at: usize, count: usize, template: Option<usize>) -> Result<(), String> {
        let table = self.tables.get(t).ok_or("no such table")?;
        if at > table.count() || count == 0 {
            return Err("insert position out of range".into());
        }
        let nested = matches!(self.container.layout, Layout::MapFile | Layout::NdMap);
        if nested && crate::nested::fixed(self.container.layout, table.key) {
            return Err(format!("{} rows can't be added or removed: other tables point at them by position", table.name));
        }
        let rich = matches!(self.container.layout, Layout::Hint | Layout::UiHelp);
        let mut row = match template {
            Some(r) if r < table.count() => table.row(r).to_vec(),
            Some(_) => return Err("template row out of range".into()),
            None if rich => crate::rich::new_row(self.container.layout, table, at),
            None => vec![0u8; table.row_size],
        };
        // A new portal, mine, area or point joins the parent of the row it
        // lands next to.
        if nested && template.is_none() && table.count() > 0 {
            let near = if at > 0 { at - 1 } else { 0 };
            row[..4].copy_from_slice(&table.row(near)[..4]);
        }
        let bytes = row.repeat(count);
        let label = if template.is_some() { "Duplicate row" } else { "Insert row" };
        let label = if count > 1 { format!("{label}s ×{count}") } else { label.to_string() };
        self.record(label, Op::Insert { t, at, bytes, origin: vec![-1; count] }, true);
        Ok(())
    }

    /// Appends a pre-built raw row buffer at the end of table `t`, renumbering
    /// the leading index word if `seq_index` is enabled. Returns the new row index.
    pub fn append_raw_row(&mut self, t: usize, row_bytes: Vec<u8>) -> Result<usize, String> {
        let table = self.tables.get(t).ok_or("no such table")?;
        if row_bytes.len() != table.row_size {
            return Err(format!(
                "raw row length {} does not match {} row_size {}",
                row_bytes.len(),
                table.name,
                table.row_size
            ));
        }
        let at = table.count();
        self.record(
            "Append imported row".to_string(),
            Op::Insert {
                t,
                at,
                bytes: row_bytes,
                origin: vec![-1],
            },
            true,
        );
        Ok(at)
    }

    pub fn delete_rows(&mut self, t: usize, at: usize, count: usize) -> Result<(), String> {
        let table = self.tables.get(t).ok_or("no such table")?;
        if count == 0 || at.checked_add(count).is_none_or(|end| end > table.count()) {
            return Err("delete range out of range".into());
        }
        if matches!(self.container.layout, Layout::MapFile | Layout::NdMap) && crate::nested::fixed(self.container.layout, table.key) {
            return Err(format!("{} rows can't be added or removed: other tables point at them by position", table.name));
        }
        let rs = table.row_size;
        let bytes = table.rows[at * rs..(at + count) * rs].to_vec();
        let origin = table.origin[at..at + count].to_vec();
        let label = if count == 1 { "Delete row".to_string() } else { format!("Delete {count} rows") };
        self.record(label, Op::Delete { t, at, bytes, origin }, true);
        Ok(())
    }

    /// Whole-table replacement (Excel import). `origin_of(i)` maps each new
    /// row to the current row it was derived from, if any.
    pub fn replace_rows(&mut self, t: usize, new: Vec<u8>, new_len: usize, label: &str) {
        let table = &self.tables[t];
        let old_len = table.count();
        let new_origin = (0..new_len).map(|i| if i < old_len { table.origin[i] } else { -1 }).collect();
        let op = Op::Replace { t, old: table.rows.clone(), old_origin: table.origin.clone(), new, new_origin };
        self.record(label.to_string(), op, true);
    }

    pub fn begin_batch(&mut self, label: &str) {
        if self.batch_depth == 0 {
            self.batch = Some(Step { label: label.to_string(), ops: Vec::new() });
        }
        self.batch_depth += 1;
    }

    pub fn end_batch(&mut self) {
        if self.batch_depth == 0 {
            return;
        }
        self.batch_depth -= 1;
        if self.batch_depth == 0 {
            if let Some(step) = self.batch.take() {
                if !step.ops.is_empty() {
                    self.push_step(step);
                }
            }
        }
    }

    fn record(&mut self, label: String, op: Op, apply: bool) {
        if apply {
            self.apply(&op, true);
        }
        match self.batch.as_mut() {
            Some(b) => b.ops.push(op),
            None => self.push_step(Step { label, ops: vec![op] }),
        }
    }

    fn push_step(&mut self, step: Step) {
        self.undo.push(step);
        if !self.redo.is_empty() {
            self.redo.clear();
            // The saved state lived on the redo stack; it's now unreachable.
            if self.saved_at.is_some_and(|s| s >= self.undo.len()) {
                self.saved_at = None;
            }
        }
    }

    pub fn undo(&mut self) -> Option<Focus> {
        self.end_all_batches();
        let step = self.undo.pop()?;
        for op in step.ops.iter().rev() {
            self.apply(op, false);
        }
        let f = self.focus_of(&step);
        self.redo.push(step);
        Some(f)
    }

    pub fn redo(&mut self) -> Option<Focus> {
        self.end_all_batches();
        let step = self.redo.pop()?;
        for op in &step.ops {
            self.apply(op, true);
        }
        let f = self.focus_of(&step);
        self.undo.push(step);
        Some(f)
    }

    fn end_all_batches(&mut self) {
        while self.batch_depth > 0 {
            self.end_batch();
        }
    }

    fn focus_of(&self, step: &Step) -> Focus {
        match step.ops.first() {
            Some(Op::Patch { t, row, off, .. }) => {
                let col = self.tables[*t].column_at_offset(*off);
                Focus { table: *t as i32, row: *row as i32, col: col as i32 }
            }
            Some(Op::Insert { t, at, .. }) | Some(Op::Delete { t, at, .. }) => Focus { table: *t as i32, row: *at as i32, col: -1 },
            Some(Op::Replace { t, .. }) => Focus { table: *t as i32, row: 0, col: -1 },
            None => Focus { table: -1, row: -1, col: -1 },
        }
    }

    fn apply(&mut self, op: &Op, forward: bool) {
        match op {
            Op::Patch { t, row, off, old, new } => {
                let table = &mut self.tables[*t];
                let s = row * table.row_size + off;
                let src = if forward { new } else { old };
                table.rows[s..s + src.len()].copy_from_slice(src);
            }
            Op::Insert { t, at, bytes, origin } => {
                if forward {
                    splice_in(&mut self.tables[*t], *at, bytes, origin);
                } else {
                    splice_out(&mut self.tables[*t], *at, origin.len());
                }
            }
            Op::Delete { t, at, bytes, origin } => {
                if forward {
                    splice_out(&mut self.tables[*t], *at, origin.len());
                } else {
                    splice_in(&mut self.tables[*t], *at, bytes, origin);
                }
            }
            Op::Replace { t, old, old_origin, new, new_origin } => {
                let table = &mut self.tables[*t];
                let (rows, origin) = if forward { (new, new_origin) } else { (old, old_origin) };
                table.rows = rows.clone();
                table.origin = origin.clone();
                table.renumber(0);
                table.refresh_view();
            }
        }
    }

    // ── Saving ───────────────────────────────────────────────────────────

    fn check_before_save(&self) -> Result<(), String> {
        if matches!(self.container.layout, Layout::MapFile | Layout::NdMap) {
            crate::nested::check(&self.tables, self.container.layout == Layout::NdMap)?;
        }
        if matches!(self.container.layout, Layout::Hint | Layout::UiHelp) {
            crate::rich::check(&self.tables, self.container.layout, &self.container.head)?;
        }
        Ok(())
    }

    /// Writes to a temp file beside the target, backs up the existing file,
    /// then swaps the temp file into place. A crash at any point leaves either
    /// the old file or the new one — never a half-written one.
    pub fn save(&mut self, target: Option<&Path>, backup: bool) -> Result<PathBuf, String> {
        self.end_all_batches();
        self.check_before_save()?;
        let path = target.map(Path::to_path_buf).unwrap_or_else(|| self.path.clone());
        let bytes = self.to_bytes();
        write_atomic_with_backup(&path, &bytes, backup)?;

        self.path = path.clone();
        self.saved_at = Some(self.undo.len());
        for table in &mut self.tables {
            table.saved = table.rows.clone();
            table.origin = (0..table.count() as i32).collect();
        }
        // Row origins recorded in the journal pointed into the previous saved
        // buffer. Mark them as new so markers over-report rather than lie.
        for step in self.undo.iter_mut().chain(self.redo.iter_mut()) {
            for op in &mut step.ops {
                match op {
                    Op::Insert { origin, .. } | Op::Delete { origin, .. } => origin.fill(-1),
                    Op::Replace { old_origin, new_origin, .. } => {
                        old_origin.fill(-1);
                        new_origin.fill(-1);
                    }
                    Op::Patch { .. } => {}
                }
            }
        }
        Ok(path)
    }

    /// Writes the raw decrypted payload to `path` without an OdinTeam EDF envelope,
    /// backing up any existing file into `.synaptix-backup/`.
    pub fn save_as_unencrypted(&self, path: &Path) -> Result<(), String> {
        self.check_before_save()?;
        let bytes = self.payload_bytes();
        write_atomic_with_backup(path, &bytes, true)
    }

    /// Seals the payload with the existing EDF envelope (or a fresh `Cipher::PlusMinus`
    /// envelope if opened unencrypted) and writes to `path` with `.synaptix-backup/`.
    pub fn save_as_encrypted(&mut self, path: &Path) -> Result<(), String> {
        self.check_before_save()?;
        if self.envelope.is_none() {
            self.envelope = Some(edf::Envelope::new_plus_minus());
        }
        let payload = self.payload_bytes();
        let bytes = edf::seal(&payload, self.envelope.as_ref().unwrap());
        write_atomic_with_backup(path, &bytes, true)
    }

    fn col(&self, t: usize, c: usize) -> Result<&Column, String> {
        self.tables.get(t).and_then(|tb| tb.cols.get(c)).ok_or_else(|| "no such column".to_string())
    }
}

fn splice_in(table: &mut Table, at: usize, bytes: &[u8], origin: &[i32]) {
    let s = at * table.row_size;
    table.rows.splice(s..s, bytes.iter().copied());
    table.origin.splice(at..at, origin.iter().copied());
    table.renumber(at);
    table.refresh_view();
}

fn splice_out(table: &mut Table, at: usize, count: usize) {
    let rs = table.row_size;
    table.rows.drain(at * rs..(at + count) * rs);
    table.origin.drain(at..at + count);
    table.renumber(at);
    table.refresh_view();
}

fn write_atomic_with_backup(path: &Path, bytes: &[u8], backup: bool) -> Result<(), String> {
    let mut tmp = path.to_path_buf().into_os_string();
    tmp.push(".synaptix-tmp");
    let tmp = PathBuf::from(tmp);
    std::fs::write(&tmp, bytes).map_err(|e| format!("can't write {}: {e}", tmp.display()))?;

    if backup && path.exists() {
        if let Err(e) = backup_copy(path) {
            let _ = std::fs::remove_file(&tmp);
            return Err(e);
        }
    }

    std::fs::rename(&tmp, path).map_err(|e| {
        let _ = std::fs::remove_file(&tmp);
        format!("can't replace {}: {e}", path.display())
    })
}

fn backup_copy(path: &Path) -> Result<(), String> {
    let dir = path.parent().unwrap_or(Path::new(".")).join(".synaptix-backup");
    std::fs::create_dir_all(&dir).map_err(|e| format!("can't create backup folder {}: {e}", dir.display()))?;
    let stamp = SystemTime::now().duration_since(UNIX_EPOCH).map(|d| d.as_secs()).unwrap_or(0);
    let name = path.file_name().unwrap().to_string_lossy();
    let dest = dir.join(format!("{name}.{stamp}.bak"));
    std::fs::copy(path, &dest).map_err(|e| format!("backup failed ({}): {e}", dest.display()))?;
    Ok(())
}

type Parsed<'a> = (Container, Vec<RawTable>, Option<&'a SchemaFile>);

/// Map.edf's counts, for an NDMap.edf in a language folder or beside it.
fn sibling_map_counts(path: &Path) -> Option<crate::nested::MapCounts> {
    let dir = path.parent()?;
    for p in [dir.parent().map(|d| d.join("Map.edf")), Some(dir.join("Map.edf"))].into_iter().flatten() {
        let Ok(data) = std::fs::read(&p) else { continue };
        let payloads: Vec<Vec<u8>> = if edf::is_edf(&data) {
            edf::open_candidates(&data).ok()?.into_iter().map(|(p, _)| p).collect()
        } else {
            vec![data]
        };
        if let Some(c) = payloads.iter().find_map(|d| crate::nested::parse_map(d).map(|(_, c)| c)) {
            return Some(c);
        }
    }
    None
}

fn parse_payload<'a>(reg: &'a Registry, name: &str, payload: &[u8], map_counts: Option<&crate::nested::MapCounts>, enc: crate::encoding::TextEncoding) -> Result<Parsed<'a>, String> {
    let lname = name.to_ascii_lowercase();
    if lname.starts_with("map.") {
        if let Some((raw, _)) = crate::nested::parse_map(payload) {
            let c = Container { layout: Layout::MapFile, parts: Vec::new(), head: Vec::new(), f1_ids: Vec::new(), stream_heads: Vec::new() };
            let s = reg.candidates(name, "rfmap").next();
            return Ok((c, raw, s));
        }
    }
    if lname.starts_with("hint.") {
        if let Some(raw) = crate::rich::parse_hint_with_encoding(payload, enc) {
            let c = Container { layout: Layout::Hint, parts: Vec::new(), head: Vec::new(), f1_ids: Vec::new(), stream_heads: Vec::new() };
            let s = reg.candidates(name, "rfhint").next();
            return Ok((c, raw, s));
        }
    }
    if lname.starts_with("uihelp.") {
        if let Some((raw, head)) = crate::rich::parse_uihelp_with_encoding(payload, enc) {
            let c = Container { layout: Layout::UiHelp, parts: Vec::new(), head, f1_ids: Vec::new(), stream_heads: Vec::new() };
            let s = reg.candidates(name, "rfuihelp").next();
            return Ok((c, raw, s));
        }
    }
    if lname.starts_with("ndmap.") {
        let Some(counts) = map_counts else {
            return Err("NDMap.edf keeps no counts of its own — it opens together with Map.edf, which wasn't found next to its language folder".into());
        };
        if let Some((raw, head)) = crate::nested::parse_ndmap(payload, counts) {
            let c = Container { layout: Layout::NdMap, parts: Vec::new(), head, f1_ids: Vec::new(), stream_heads: Vec::new() };
            let s = reg.candidates(name, "rfndmap").next();
            return Ok((c, raw, s));
        }
    }
    match layout::detect(payload) {
        Ok((c, raw)) => {
            let s = pick_schema(reg, name, c.layout, &raw);
            Ok((c, raw, s))
        }
        Err(e) => {
            // No self-describing layout: try every stream schema offered for
            // this file name as a parser.
            let hit = reg.candidates(name, "stream").find_map(|s| stream::parse(s, payload).map(|(raw, heads)| (s, raw, heads)));
            let Some((s, raw, heads)) = hit else { return Err(e) };
            let c = Container { layout: Layout::Stream, parts: Vec::new(), head: Vec::new(), f1_ids: Vec::new(), stream_heads: heads };
            Ok((c, raw, Some(s)))
        }
    }
}

fn pick_schema<'a>(reg: &'a Registry, file: &str, layout: Layout, raw: &[RawTable]) -> Option<&'a SchemaFile> {
    reg.candidates(file, layout.tag())
        .map(|s| {
            let score = raw
                .iter()
                .filter(|rt| s.tables.iter().any(|st| st.key == rt.key && st.width() == Some(rt.row_size)))
                .count();
            (score, s)
        })
        .filter(|(score, _)| *score > 0)
        .max_by_key(|(score, s)| (*score, s.priority))
        .map(|(_, s)| s)
}

fn build_table(rt: RawTable, schema: Option<&SchemaFile>, layout: Layout, f1_id: Option<u16>) -> Result<Table, String> {
    let matched = schema.and_then(|s| s.tables.iter().find(|st| st.key == rt.key && st.width() == Some(rt.row_size)).map(|st| (s, st)));

    let prefix_by = matched.and_then(|(_, st)| st.code_prefix_by.clone());
    let (name, indexed, fields, generic, note) = match matched {
        Some((s, st)) => (st.name.clone(), st.indexed, st.resolve()?, false, format!("{} · {}", s.origin, st.source)),
        None => {
            let indexed = rt.count >= 2 && rt.row_size >= 8 && (0..rt.count).all(|r| u32::from_le_bytes(rt.rows[r * rt.row_size..r * rt.row_size + 4].try_into().unwrap()) as usize == r);
            let name = match (layout, f1_id) {
                (Layout::F1, Some(id)) => format!("Block {:02X}", id & 0xFF),
                (Layout::Server, _) => "Script".to_string(),
                _ => format!("Table {}", rt.key),
            };
            let why = if schema.is_some() { "the schema has no table of this width" } else { "no schema for this file" };
            let note = format!("Raw view — {why} ({}-byte rows). Values are shown as 4-byte words; edits stay byte-exact.", rt.row_size);
            (name, indexed, generic_fields(rt.row_size - if indexed { 4 } else { 0 }, if indexed { 4 } else { 0 }), true, note)
        }
    };

    let mut cols = Vec::with_capacity(fields.len());
    let mut off = if indexed { 4 } else { 0 };
    for (n, mut ty) in fields {
        let size = ty.size;
        if ty.prefix.is_some() {
            let o = off;
            ty.tune_code((0..rt.count).map(|r| &rt.rows[r * rt.row_size + o..r * rt.row_size + o + 4]));
        }
        cols.push(Column { name: n, ty, offset: off });
        off += size;
    }
    debug_assert_eq!(off, rt.row_size);

    let seq_index = indexed && (0..rt.count).all(|r| u32::from_le_bytes(rt.rows[r * rt.row_size..r * rt.row_size + 4].try_into().unwrap()) as usize == r);
    let count = rt.count;
    let texts = if rt.texts.is_empty() { vec![vec![0u8]] } else { rt.texts };
    let code_by = prefix_by
        .map(|pb| {
            let find = |n: &str| cols.iter().position(|c| c.name.eq_ignore_ascii_case(n));
            let pairs: Vec<(usize, usize)> = if pb.pairs.is_empty() {
                cols.iter().position(|c| c.ty.kind == Kind::Code).zip(find(&pb.column)).into_iter().collect()
            } else {
                pb.pairs.iter().filter_map(|(c, t)| find(c).zip(find(t))).filter(|&(c, _)| cols[c].ty.kind == Kind::Code).collect()
            };
            pairs
                .into_iter()
                .map(|(cc, tc)| {
                    let base = cols[cc].ty.clone();
                    (cc, tc, pb.prefixes.iter().map(|p| base.clone().with_prefix(p)).collect::<Vec<_>>())
                })
                .collect()
        })
        .unwrap_or_default();
    Ok(Table {
        name,
        key: rt.key,
        row_size: rt.row_size,
        saved: rt.rows.clone(),
        rows: rt.rows,
        cols,
        indexed,
        seq_index,
        generic,
        note,
        origin: (0..count as i32).collect(),
        view: (0..count as u32).collect(),
        view_expr: String::new(),
        view_sort: None,
        texts: RefCell::new(texts),
        code_by,
        extra: Vec::new(),
        encoding: crate::encoding::TextEncoding::default(),
    })
}

fn text_bytes_with_encoding(text: &str, enc: crate::encoding::TextEncoding) -> Result<Vec<u8>, String> {
    let mut out = crate::encoding::encode_str(enc, text)?;
    if out.len() > MAX_TEXT {
        return Err(format!("too long: {} bytes, {MAX_TEXT} max", out.len()));
    }
    out.push(0);
    Ok(out)
}

fn generic_fields(width: usize, base: usize) -> Vec<(String, FieldType)> {
    let mut out = Vec::new();
    let words = width / 4;
    for i in 0..words {
        out.push((format!("+{:04X}", base + i * 4), FieldType::parse("dword").unwrap()));
    }
    let rest = width % 4;
    if rest > 0 {
        out.push((format!("+{:04X}", base + words * 4), FieldType::parse(&format!("raw[{rest}]")).unwrap()));
    }
    out
}
