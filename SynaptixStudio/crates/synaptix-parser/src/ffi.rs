//! C ABI for the WPF shell. Conventions:
//!  - Strings in: (ptr, len) UTF-8, no terminator.
//!  - Strings out: caller buffer (ptr, cap); returns the full length needed.
//!    If that exceeds cap, the caller grows the buffer and calls again.
//!  - Failures return a negative value; sp_last_error explains.
//!  - Every call locks the document table, so callers may use any thread.

use std::cell::RefCell;
use std::collections::HashMap;
use std::path::{Path, PathBuf};
use std::sync::{LazyLock, Mutex, RwLock};

use crate::doc::{Document, Focus};
use crate::schema::Registry;
use crate::xlsx;

static DOCS: LazyLock<Mutex<HashMap<i64, Document>>> = LazyLock::new(|| Mutex::new(HashMap::new()));
static SCHEMAS: LazyLock<RwLock<Registry>> = LazyLock::new(|| RwLock::new(Registry::default()));
static NEXT: std::sync::atomic::AtomicI64 = std::sync::atomic::AtomicI64::new(1);

thread_local! {
    static LAST_ERROR: RefCell<String> = const { RefCell::new(String::new()) };
}

fn fail(msg: impl Into<String>) {
    LAST_ERROR.with(|e| *e.borrow_mut() = msg.into());
}

unsafe fn text<'a>(ptr: *const u8, len: usize) -> &'a str {
    if ptr.is_null() || len == 0 {
        return "";
    }
    std::str::from_utf8(std::slice::from_raw_parts(ptr, len)).unwrap_or("")
}

unsafe fn put(s: &str, buf: *mut u8, cap: usize) -> i32 {
    let Ok(len) = i32::try_from(s.len()) else {
        return -1;
    };
    if !buf.is_null() && s.len() <= cap {
        std::ptr::copy_nonoverlapping(s.as_ptr(), buf, s.len());
    }
    len
}

fn with_doc<R>(h: i64, f: impl FnOnce(&mut Document) -> Result<R, String>) -> Result<R, ()> {
    let mut docs = DOCS.lock().unwrap_or_else(|p| p.into_inner());
    match docs.get_mut(&h) {
        Some(d) => f(d).map_err(fail),
        None => {
            fail("document is not open");
            Err(())
        }
    }
}

#[repr(C)]
pub struct DocInfo {
    pub layout: u32,
    pub tables: u32,
    pub encrypted: u32,
    pub dirty: u32,
    pub can_undo: u32,
    pub can_redo: u32,
    pub undo_depth: u32,
    pub redo_depth: u32,
}

#[repr(C)]
pub struct TableInfo {
    pub rows: u32,
    pub cols: u32,
    pub row_size: u32,
    pub view_rows: u32,
    /// 1 = raw view (no schema), 2 = hidden index word, 4 = sequential index.
    pub flags: u32,
    pub changed_rows: u32,
}

#[repr(C)]
pub struct ColInfo {
    pub kind: u32,
    pub size: u32,
    pub offset: u32,
    pub numeric: u32,
}

#[no_mangle]
pub extern "C" fn sp_version() -> u32 {
    2
}

/// # Safety
///
/// Any non-null output pointer must be properly aligned and writable for the
/// requested type or byte/element capacity.
#[no_mangle]
pub unsafe extern "C" fn sp_last_error(buf: *mut u8, cap: usize) -> i32 {
    LAST_ERROR.with(|e| put(&e.borrow(), buf, cap))
}

/// Returns the number of schema files loaded; problems are reported through
/// sp_last_error even when some files loaded fine.
///
/// # Safety
///
/// Any non-null input pointer must reference valid readable memory for its
/// stated byte or element length.
#[no_mangle]
pub unsafe extern "C" fn sp_load_schemas(dir: *const u8, len: usize) -> i32 {
    let (reg, errors) = Registry::load_dir(Path::new(text(dir, len)));
    let n = reg.schemas.len() as i32;
    fail(errors.join("\n"));
    *SCHEMAS.write().unwrap_or_else(|p| p.into_inner()) = reg;
    n
}

/// # Safety
///
/// Any non-null input pointer must reference valid readable memory for its
/// stated byte or element length.
#[no_mangle]
pub unsafe extern "C" fn sp_open(path: *const u8, len: usize) -> i64 {
    let path = PathBuf::from(text(path, len));
    let reg = SCHEMAS.read().unwrap_or_else(|p| p.into_inner());
    match Document::open(&path, &reg) {
        Ok(doc) => {
            let h = NEXT.fetch_add(1, std::sync::atomic::Ordering::Relaxed);
            DOCS.lock().unwrap_or_else(|p| p.into_inner()).insert(h, doc);
            h
        }
        Err(e) => {
            fail(e);
            0
        }
    }
}

#[no_mangle]
pub extern "C" fn sp_close(h: i64) {
    DOCS.lock().unwrap_or_else(|p| p.into_inner()).remove(&h);
}

/// # Safety
///
/// Any non-null output pointer must be properly aligned and writable for the
/// requested type or byte/element capacity.
#[no_mangle]
pub unsafe extern "C" fn sp_doc_info(h: i64, out: *mut DocInfo) -> i32 {
    if out.is_null() {
        fail("null output pointer");
        return -1;
    }
    with_doc(h, |d| {
        *out = DocInfo {
            layout: d.layout().code(),
            tables: d.tables.len() as u32,
            encrypted: d.envelope_kind(),
            dirty: d.dirty() as u32,
            can_undo: d.can_undo() as u32,
            can_redo: d.can_redo() as u32,
            undo_depth: d.undo_depth() as u32,
            redo_depth: d.redo_depth() as u32,
        };
        Ok(0)
    })
    .unwrap_or(-1)
}

/// what: 0 = schema file name, 1 = undo label, 2 = redo label, 3 = path.
///
/// # Safety
///
/// Any non-null output pointer must be properly aligned and writable for the
/// requested type or byte/element capacity.
#[no_mangle]
pub unsafe extern "C" fn sp_doc_text(h: i64, what: u32, buf: *mut u8, cap: usize) -> i32 {
    with_doc(h, |d| {
        let s = match what {
            0 => d.schema.clone(),
            1 => d.undo_label().to_string(),
            2 => d.redo_label().to_string(),
            _ => d.path.to_string_lossy().into_owned(),
        };
        Ok(put(&s, buf, cap))
    })
    .unwrap_or(-1)
}

/// # Safety
///
/// Any non-null output pointer must be properly aligned and writable for the
/// requested type or byte/element capacity.
#[no_mangle]
pub unsafe extern "C" fn sp_table_info(h: i64, t: u32, out: *mut TableInfo) -> i32 {
    if out.is_null() {
        fail("null output pointer");
        return -1;
    }
    with_doc(h, |d| {
        let tb = d.tables.get(t as usize).ok_or("no such table")?;
        *out = TableInfo {
            rows: tb.count() as u32,
            cols: tb.cols.len() as u32,
            row_size: tb.row_size as u32,
            view_rows: tb.view.len() as u32,
            flags: tb.generic as u32 | (tb.indexed as u32) << 1 | (tb.seq_index as u32) << 2,
            changed_rows: tb.changed_rows() as u32,
        };
        Ok(0)
    })
    .unwrap_or(-1)
}

/// what: 0 = name, 1 = schema note.
///
/// # Safety
///
/// Any non-null output pointer must be properly aligned and writable for the
/// requested type or byte/element capacity.
#[no_mangle]
pub unsafe extern "C" fn sp_table_text(h: i64, t: u32, what: u32, buf: *mut u8, cap: usize) -> i32 {
    with_doc(h, |d| {
        let tb = d.tables.get(t as usize).ok_or("no such table")?;
        Ok(put(if what == 0 { &tb.name } else { &tb.note }, buf, cap))
    })
    .unwrap_or(-1)
}

/// # Safety
///
/// Any non-null output pointer must be properly aligned and writable for the
/// requested type or byte/element capacity.
#[no_mangle]
pub unsafe extern "C" fn sp_col_info(h: i64, t: u32, c: u32, out: *mut ColInfo) -> i32 {
    if out.is_null() {
        fail("null output pointer");
        return -1;
    }
    with_doc(h, |d| {
        let col = d.tables.get(t as usize).and_then(|tb| tb.cols.get(c as usize)).ok_or("no such column")?;
        *out = ColInfo { kind: col.ty.kind.code(), size: col.ty.size as u32, offset: col.offset as u32, numeric: col.ty.kind.is_numeric() as u32 };
        Ok(0)
    })
    .unwrap_or(-1)
}

/// what: 0 = name, 1 = type label.
///
/// # Safety
///
/// Any non-null output pointer must be properly aligned and writable for the
/// requested type or byte/element capacity.
#[no_mangle]
pub unsafe extern "C" fn sp_col_text(h: i64, t: u32, c: u32, what: u32, buf: *mut u8, cap: usize) -> i32 {
    with_doc(h, |d| {
        let col = d.tables.get(t as usize).and_then(|tb| tb.cols.get(c as usize)).ok_or("no such column")?;
        Ok(put(if what == 0 { &col.name } else { &col.ty.label }, buf, cap))
    })
    .unwrap_or(-1)
}

/// Decodes whole rows in one call. For `n` rows × all columns, writes UTF-8
/// text to `buf`, `n*cols + 1` start offsets to `offs`, and one byte per cell
/// to `dirty` (1 = differs from the saved file). Returns bytes of text needed;
/// if that exceeds `cap`, offsets/dirty are still valid but the text is not.
///
/// # Safety
///
/// All non-null input pointers must reference valid readable memory for their
/// stated lengths, and all non-null output pointers must be properly aligned
/// and writable for their stated capacities without overlapping inputs.
#[allow(clippy::too_many_arguments)]
#[no_mangle]
pub unsafe extern "C" fn sp_read_rows(h: i64, t: u32, rows: *const u32, n: u32, buf: *mut u8, cap: usize, offs: *mut u32, offs_cap: u32, dirty: *mut u8, dirty_cap: u32) -> i64 {
    with_doc(h, |d| {
        let tb = d.tables.get(t as usize).ok_or("no such table")?;
        if n == 0 {
            return Ok(0);
        }
        if rows.is_null() || offs.is_null() || dirty.is_null() || (cap > 0 && buf.is_null()) {
            return Err("null buffer pointer".into());
        }
        let rows = std::slice::from_raw_parts(rows, n as usize);
        let ncols = tb.cols.len();
        let needed_cells = rows.len().checked_mul(ncols).ok_or("row/col count overflow")?;
        let needed_offs = needed_cells.checked_add(1).ok_or("offset count overflow")?;
        if needed_offs > offs_cap as usize || needed_cells > dirty_cap as usize || rows.len() > dirty_cap as usize {
            return Err("output buffer capacity too small".into());
        }
        let offs = std::slice::from_raw_parts_mut(offs, needed_offs);
        let dirty = std::slice::from_raw_parts_mut(dirty, needed_cells);
        let mut s = String::with_capacity(cap.min(1 << 20));
        let mut k = 0;
        for &r in rows {
            let r = r as usize;
            if r >= tb.count() {
                return Err("row out of range".into());
            }
            for c in 0..ncols {
                offs[k] = u32::try_from(s.len()).map_err(|_| "row text exceeds u32::MAX".to_string())?;
                tb.cell_text(r, c, &mut s);
                dirty[k] = tb.cell_dirty(r, c) as u8;
                k += 1;
            }
        }
        offs[k] = u32::try_from(s.len()).map_err(|_| "row text exceeds u32::MAX".to_string())?;
        if !s.is_empty() && !buf.is_null() && s.len() <= cap {
            std::ptr::copy_nonoverlapping(s.as_ptr(), buf, s.len());
        }
        Ok(s.len() as i64)
    })
    .unwrap_or(-1)
}

/// # Safety
///
/// Any non-null input pointer must reference valid readable memory for its
/// stated byte or element length.
#[no_mangle]
pub unsafe extern "C" fn sp_validate(h: i64, t: u32, c: u32, s: *const u8, len: usize) -> i32 {
    let v = text(s, len).to_string();
    with_doc(h, |d| d.validate(t as usize, c as usize, &v).map(|_| 0)).unwrap_or(-1)
}

/// 1 = changed, 0 = value already equal, -1 = rejected (see sp_last_error).
///
/// # Safety
///
/// Any non-null input pointer must reference valid readable memory for its
/// stated byte or element length.
#[no_mangle]
pub unsafe extern "C" fn sp_set_cell(h: i64, t: u32, row: u32, c: u32, s: *const u8, len: usize) -> i32 {
    let v = text(s, len).to_string();
    with_doc(h, |d| d.set_cell(t as usize, row as usize, c as usize, &v).map(|x| x as i32)).unwrap_or(-1)
}

/// # Safety
///
/// Any non-null input pointer must reference valid readable memory for its
/// stated byte or element length.
#[no_mangle]
pub unsafe extern "C" fn sp_begin_batch(h: i64, label: *const u8, len: usize) {
    let l = text(label, len).to_string();
    let _ = with_doc(h, |d| {
        d.begin_batch(&l);
        Ok(())
    });
}

#[no_mangle]
pub extern "C" fn sp_end_batch(h: i64) {
    let _ = with_doc(h, |d| {
        d.end_batch();
        Ok(())
    });
}

/// # Safety
///
/// Any non-null output pointer must be properly aligned and writable for the
/// requested type or byte/element capacity.
#[no_mangle]
pub unsafe extern "C" fn sp_undo(h: i64, out: *mut Focus) -> i32 {
    if out.is_null() {
        fail("null output pointer");
        return -1;
    }
    with_doc(h, |d| Ok(d.undo().map(|f| *out = f).is_some() as i32)).unwrap_or(-1)
}

/// # Safety
///
/// Any non-null output pointer must be properly aligned and writable for the
/// requested type or byte/element capacity.
#[no_mangle]
pub unsafe extern "C" fn sp_redo(h: i64, out: *mut Focus) -> i32 {
    if out.is_null() {
        fail("null output pointer");
        return -1;
    }
    with_doc(h, |d| Ok(d.redo().map(|f| *out = f).is_some() as i32)).unwrap_or(-1)
}

#[no_mangle]
pub extern "C" fn sp_insert_rows(h: i64, t: u32, at: u32, count: u32, template: i64) -> i32 {
    let tpl = (template >= 0).then_some(template as usize);
    with_doc(h, |d| d.insert_rows(t as usize, at as usize, count as usize, tpl).map(|_| 0)).unwrap_or(-1)
}

#[no_mangle]
pub extern "C" fn sp_delete_rows(h: i64, t: u32, at: u32, count: u32) -> i32 {
    with_doc(h, |d| d.delete_rows(t as usize, at as usize, count as usize).map(|_| 0)).unwrap_or(-1)
}

/// Filters/sorts the table's view. sort_col < 0 keeps file order.
/// Returns the view length, or -1 with a message for a bad expression.
///
/// # Safety
///
/// Any non-null input pointer must reference valid readable memory for its
/// stated byte or element length.
#[no_mangle]
pub unsafe extern "C" fn sp_query(h: i64, t: u32, expr: *const u8, len: usize, sort_col: i32, desc: u32) -> i64 {
    let e = text(expr, len).to_string();
    let sort = (sort_col >= 0).then_some((sort_col as usize, desc != 0));
    with_doc(h, |d| {
        let tb = d.tables.get_mut(t as usize).ok_or("no such table")?;
        tb.set_view(&e, sort).map(|n| n as i64)
    })
    .unwrap_or(-1)
}

/// # Safety
///
/// Any non-null output pointer must be properly aligned and writable for the
/// requested type or byte/element capacity.
#[no_mangle]
pub unsafe extern "C" fn sp_view(h: i64, t: u32, out: *mut u32, cap: u32) -> i64 {
    with_doc(h, |d| {
        let tb = d.tables.get(t as usize).ok_or("no such table")?;
        let n = tb.view.len().min(cap as usize);
        if n > 0 && !out.is_null() {
            std::ptr::copy_nonoverlapping(tb.view.as_ptr(), out, n);
        }
        Ok(tb.view.len() as i64)
    })
    .unwrap_or(-1)
}

/// Empty path = save over the file it was opened from.
///
/// # Safety
///
/// Any non-null input pointer must reference valid readable memory for its
/// stated byte or element length.
#[no_mangle]
pub unsafe extern "C" fn sp_save(h: i64, path: *const u8, len: usize, backup: u32) -> i32 {
    let p = text(path, len);
    let target = (!p.is_empty()).then(|| PathBuf::from(p));
    with_doc(h, |d| d.save(target.as_deref(), backup != 0).map(|_| 0)).unwrap_or(-1)
}

/// t < 0 exports every table, one sheet each.
///
/// # Safety
///
/// Any non-null input pointer must reference valid readable memory for its
/// stated byte or element length.
#[no_mangle]
pub unsafe extern "C" fn sp_export_xlsx(h: i64, t: i32, path: *const u8, len: usize) -> i32 {
    let p = PathBuf::from(text(path, len));
    with_doc(h, |d| {
        let tables: Vec<usize> = if t < 0 { (0..d.tables.len()).collect() } else { vec![t as usize] };
        xlsx::export(d, &tables, &p).map(|_| 0)
    })
    .unwrap_or(-1)
}

/// Returns cells changed (>= 0); -1 with a list of problems otherwise.
///
/// # Safety
///
/// Any non-null input pointer must reference valid readable memory for its
/// stated byte or element length.
#[no_mangle]
pub unsafe extern "C" fn sp_import_xlsx(h: i64, t: i32, path: *const u8, len: usize) -> i64 {
    let p = PathBuf::from(text(path, len));
    with_doc(h, |d| {
        let target = (t >= 0).then_some(t as usize);
        xlsx::import(d, target, &p).map(|r| {
            fail(format!("{} table(s), {} rows, {} cells changed", r.tables, r.rows, r.changed_cells));
            r.changed_cells as i64
        })
    })
    .unwrap_or(-1)
}

/// Legacy XOR EDF → client envelope on next save. 1 = converted, 0 = nothing to do.
#[no_mangle]
pub extern "C" fn sp_convert_envelope(h: i64) -> i32 {
    with_doc(h, |d| Ok(d.convert_to_client_envelope() as i32)).unwrap_or(-1)
}

/// Every cell of one column in file order: UTF-8 text in `buf`, `rows + 1`
/// start offsets in `offs`. Returns bytes needed (grow and retry if > cap).
///
/// # Safety
///
/// Any non-null output pointer must be properly aligned and writable for the
/// requested type or byte/element capacity.
#[no_mangle]
pub unsafe extern "C" fn sp_read_column(h: i64, t: u32, c: u32, buf: *mut u8, cap: usize, offs: *mut u32, offs_cap: u32) -> i64 {
    with_doc(h, |d| {
        let tb = d.tables.get(t as usize).ok_or("no such table")?;
        if c as usize >= tb.cols.len() {
            return Err("no such column".into());
        }
        let n = tb.count();
        if offs.is_null() || (offs_cap as usize) < n + 1 {
            return Err("offset buffer too small".into());
        }
        let offs = std::slice::from_raw_parts_mut(offs, n + 1);
        let mut s = String::with_capacity(n * 8);
        for (r, slot) in offs.iter_mut().take(n).enumerate() {
            *slot = s.len() as u32;
            tb.cell_text(r, c as usize, &mut s);
        }
        offs[n] = s.len() as u32;
        if !s.is_empty() && !buf.is_null() && s.len() <= cap {
            std::ptr::copy_nonoverlapping(s.as_ptr(), buf, s.len());
        }
        Ok(s.len() as i64)
    })
    .unwrap_or(-1)
}

/// Encodes `s` with column `c`'s type without touching the table — lets the
/// UI compare values the way the file would store them. Returns the width.
///
/// # Safety
///
/// All non-null input pointers must reference valid readable memory for their
/// stated lengths, and all non-null output pointers must be properly aligned
/// and writable for their stated capacities without overlapping inputs.
#[no_mangle]
pub unsafe extern "C" fn sp_encode_cell(h: i64, t: u32, c: u32, s: *const u8, len: usize, out: *mut u8, cap: usize) -> i32 {
    let v = text(s, len).to_string();
    with_doc(h, |d| {
        let col = d.tables.get(t as usize).and_then(|tb| tb.cols.get(c as usize)).ok_or("no such column")?;
        let mut b = vec![0u8; col.ty.size];
        col.ty.encode(&v, &mut b)?;
        if !out.is_null() && b.len() <= cap {
            std::ptr::copy_nonoverlapping(b.as_ptr(), out, b.len());
        }
        Ok(b.len() as i32)
    })
    .unwrap_or(-1)
}

/// Raw bytes of one row as stored in the file (arena ids for text fields).
///
/// # Safety
///
/// Any non-null output pointer must be properly aligned and writable for the
/// requested type or byte/element capacity.
#[no_mangle]
pub unsafe extern "C" fn sp_row_bytes(h: i64, t: u32, row: u32, buf: *mut u8, cap: usize) -> i32 {
    with_doc(h, |d| {
        let tb = d.tables.get(t as usize).ok_or("no such table")?;
        if row as usize >= tb.count() {
            return Err("row out of range".into());
        }
        let b = tb.row(row as usize);
        if !buf.is_null() && b.len() <= cap {
            std::ptr::copy_nonoverlapping(b.as_ptr(), buf, b.len());
        }
        Ok(b.len() as i32)
    })
    .unwrap_or(-1)
}

#[repr(C)]
pub struct Hit {
    pub table: u32,
    pub row: u32,
    pub col: u32,
}

/// Finds cells whose text matches `needle` (case-insensitive) in every table.
/// flags: 1 = whole value must match, 2 = include numeric columns (by default
/// only names, codes and text are searched). Returns the total number of hits;
/// the first `cap` are written to `out`.
///
/// # Safety
///
/// All non-null input pointers must reference valid readable memory for their
/// stated lengths, and all non-null output pointers must be properly aligned
/// and writable for their stated capacities without overlapping inputs.
#[no_mangle]
pub unsafe extern "C" fn sp_find(h: i64, needle: *const u8, len: usize, flags: u32, out: *mut Hit, cap: u32) -> i64 {
    let needle = text(needle, len).to_ascii_lowercase();
    if needle.is_empty() {
        return 0;
    }
    let exact = flags & 1 != 0;
    let numeric = flags & 2 != 0;
    with_doc(h, |d| {
        let mut n = 0i64;
        let mut buf = String::with_capacity(128);
        for (ti, tb) in d.tables.iter().enumerate() {
            for (ci, col) in tb.cols.iter().enumerate() {
                use crate::codec::Kind;
                let searchable = matches!(col.ty.kind, Kind::Str | Kind::Text | Kind::Code) || numeric;
                if !searchable {
                    continue;
                }
                for r in 0..tb.count() {
                    buf.clear();
                    tb.cell_text(r, ci, &mut buf);
                    buf.make_ascii_lowercase();
                    let hit = if exact { buf == needle } else { buf.contains(needle.as_str()) };
                    if hit {
                        if !out.is_null() && (n as u32) < cap {
                            *out.add(n as usize) = Hit { table: ti as u32, row: r as u32, col: ci as u32 };
                        }
                        n += 1;
                    }
                }
            }
        }
        Ok(n)
    })
    .unwrap_or(-1)
}

// ── Relation rules ───────────────────────────────────────────────────────

static LINKS: LazyLock<RwLock<Option<crate::links::LinkSet>>> = LazyLock::new(|| RwLock::new(None));
static LINK_DOCS: LazyLock<Mutex<HashMap<String, i64>>> = LazyLock::new(|| Mutex::new(HashMap::new()));

thread_local! {
    static LINK_RESULT: RefCell<String> = const { RefCell::new(String::new()) };
}

/// JSON results are computed once (a check takes seconds; a propagate edits),
/// kept here, and copied out with sp_links_result.
fn stash(json: String) -> i64 {
    let n = json.len() as i64;
    LINK_RESULT.with(|r| *r.borrow_mut() = json);
    n
}

/// Copies the last JSON result of this thread's sp_links_* call.
///
/// # Safety
///
/// Any non-null output pointer must be properly aligned and writable for the
/// requested type or byte/element capacity.
#[no_mangle]
pub unsafe extern "C" fn sp_links_result(buf: *mut u8, cap: usize) -> i32 {
    LINK_RESULT.with(|r| put(&r.borrow(), buf, cap))
}

/// Loads schemas/links/<name>.json. Returns the number of rules.
///
/// # Safety
///
/// Any non-null input pointer must reference valid readable memory for its
/// stated byte or element length.
#[no_mangle]
pub unsafe extern "C" fn sp_links_load(path: *const u8, len: usize) -> i32 {
    match crate::links::LinkSet::load(Path::new(text(path, len))) {
        Ok(set) => {
            let n = set.rules.len() as i32;
            *LINKS.write().unwrap_or_else(|p| p.into_inner()) = Some(set);
            n
        }
        Err(e) => {
            fail(e);
            -1
        }
    }
}

/// Registers an open document under "client:item" / "server:weaponitem".
/// h = 0 removes the key.
///
/// # Safety
///
/// Any non-null input pointer must reference valid readable memory for its
/// stated byte or element length.
#[no_mangle]
pub unsafe extern "C" fn sp_links_bind(key: *const u8, len: usize, h: i64) {
    let k = text(key, len).to_ascii_lowercase();
    let mut m = LINK_DOCS.lock().unwrap_or_else(|p| p.into_inner());
    if h == 0 {
        m.remove(&k);
    } else {
        m.insert(k, h);
    }
}

/// Read-only documents opened behind the scenes so rules can read the other
/// side (usually the server scripts). A document the user opens replaces
/// its background copy through sp_links_bind.
static LINK_BG: LazyLock<Mutex<HashMap<String, Document>>> = LazyLock::new(|| Mutex::new(HashMap::new()));

/// Opens, in the background, every file of `side` ("client"/"server") that the
/// loaded rules read, from `dir` (and its subfolders for localized tables).
/// Returns the number opened.
///
/// # Safety
///
/// Any non-null input pointer must reference valid readable memory for its
/// stated byte or element length.
#[no_mangle]
pub unsafe extern "C" fn sp_links_attach(side: *const u8, slen: usize, dir: *const u8, dlen: usize) -> i32 {
    let side = text(side, slen).to_ascii_lowercase();
    let dir = PathBuf::from(text(dir, dlen));
    let files: Vec<String> = {
        let set = LINKS.read().unwrap_or_else(|p| p.into_inner());
        let Some(set) = set.as_ref() else {
            fail("no relation rules loaded");
            return -1;
        };
        crate::links::files_needed(set, &side)
    };
    // stem → path, top level first, then subfolders in name order.
    let mut found: HashMap<String, PathBuf> = HashMap::new();
    let mut dirs = vec![dir.clone()];
    let mut subs: Vec<PathBuf> = std::fs::read_dir(&dir).map(|r| r.flatten().map(|e| e.path()).filter(|p| p.is_dir()).collect()).unwrap_or_default();
    subs.sort();
    dirs.extend(subs);
    for d in dirs {
        for e in std::fs::read_dir(&d).into_iter().flatten().flatten() {
            let p = e.path();
            let ext = p.extension().map(|x| x.to_string_lossy().to_ascii_lowercase()).unwrap_or_default();
            if ext != "dat" && ext != "edf" {
                continue;
            }
            let stem = p.file_stem().unwrap_or_default().to_string_lossy().to_ascii_lowercase();
            if files.contains(&stem) {
                found.entry(stem).or_insert(p);
            }
        }
    }
    let reg = SCHEMAS.read().unwrap_or_else(|p| p.into_inner());
    let mut opened = HashMap::new();
    for (stem, p) in found {
        if let Ok(d) = Document::open(&p, &reg) {
            opened.insert(crate::links::doc_key(&side, &stem), d);
        }
    }
    let n = opened.len() as i32;
    let mut bg = LINK_BG.lock().unwrap_or_else(|p| p.into_inner());
    bg.retain(|k, _| !k.starts_with(&format!("{side}:")));
    bg.extend(opened);
    n
}

/// Keys currently readable by the rules (background + bound), newline-separated.
///
/// # Safety
///
/// Any non-null output pointer must be properly aligned and writable for the
/// requested type or byte/element capacity.
#[no_mangle]
pub unsafe extern "C" fn sp_links_sources(buf: *mut u8, cap: usize) -> i32 {
    let mut keys: Vec<String> = LINK_BG.lock().unwrap_or_else(|p| p.into_inner()).keys().cloned().collect();
    keys.extend(LINK_DOCS.lock().unwrap_or_else(|p| p.into_inner()).keys().cloned());
    keys.sort();
    keys.dedup();
    put(&keys.join("\n"), buf, cap)
}

fn with_link_docs<R>(f: impl FnOnce(&crate::links::LinkSet, &crate::links::Docs) -> R) -> Result<R, String> {
    let set = LINKS.read().unwrap_or_else(|p| p.into_inner());
    let set = set.as_ref().ok_or("no relation rules loaded")?;
    let map = LINK_DOCS.lock().unwrap_or_else(|p| p.into_inner()).clone();
    let bg = LINK_BG.lock().unwrap_or_else(|p| p.into_inner());
    let docs = DOCS.lock().unwrap_or_else(|p| p.into_inner());
    let mut view: crate::links::Docs = bg.iter().map(|(k, d)| (k.clone(), d)).collect();
    view.extend(map.iter().filter_map(|(k, h)| docs.get(h).map(|d| (k.clone(), d))));
    Ok(f(set, &view))
}

/// Checks the rules that write into `key` ("client:item"; empty = every open
/// target). Writes a JSON array of RuleCheck.
///
/// # Safety
///
/// Any non-null input pointer must reference valid readable memory for its
/// stated byte or element length.
#[no_mangle]
pub unsafe extern "C" fn sp_links_check(key: *const u8, klen: usize) -> i64 {
    let k = text(key, klen).to_ascii_lowercase();
    let wanted = with_link_docs(|set, _| {
        (0..set.rules.len())
            .filter(|&i| {
                k.is_empty()
                    || set.sheets.get(&set.rules[i].sheet).and_then(|s| s.binding.as_ref()).is_some_and(|b| crate::links::doc_key(&b.side, &b.file) == k)
            })
            .collect::<Vec<_>>()
    });
    // One lock per rule, so the grid keeps reading rows while this runs.
    let r = wanted.and_then(|wanted| {
        let mut checks = Vec::new();
        for i in wanted {
            if let Some(c) = with_link_docs(|set, docs| crate::links::check(set, docs, i, 5))? {
                checks.push(c);
            }
        }
        Ok(serde_json::to_string(&checks).unwrap_or_default())
    });
    match r {
        Ok(json) => stash(json),
        Err(e) => {
            fail(e);
            -1
        }
    }
}

/// Rules touching one column of an open table, as JSON:
/// {"writes": [{rule, formula, kind, sources, verified, agree, rows, expected?, holds?, error?}],
///  "feeds": [{rule, formula, kind, sources, target}]}
/// `row` (a file row, or u32::MAX) adds what each writing rule computes there.
///
/// # Safety
///
/// Any non-null input pointer must reference valid readable memory for its
/// stated byte or element length.
#[no_mangle]
pub unsafe extern "C" fn sp_links_for(key: *const u8, klen: usize, table: *const u8, tlen: usize, col: u32, row: u32) -> i64 {
    let k = text(key, klen).to_ascii_lowercase();
    let t = text(table, tlen).to_string();
    let r = with_link_docs(|set, docs| {
        let writes: Vec<serde_json::Value> = crate::links::links_for(set, &k, &t, col as usize)
            .into_iter()
            .map(|l| {
                let mut v = serde_json::to_value(&l).unwrap_or_default();
                if let Some(rc) = crate::links::check(set, docs, l.rule, 0) {
                    v["verified"] = rc.verified().into();
                    v["agree"] = rc.agree.into();
                    v["rows"] = rc.rows.into();
                }
                if row != u32::MAX {
                    match crate::links::eval_at(set, docs, l.rule, row as usize) {
                        Ok((e, holds)) => {
                            v["expected"] = e.into();
                            v["holds"] = holds.into();
                        }
                        Err(e) => v["error"] = e.into(),
                    }
                }
                v
            })
            .collect();
        let feeds = crate::links::dependents(set, &k, &t, col as usize);
        serde_json::json!({ "writes": writes, "feeds": feeds }).to_string()
    });
    match r {
        Ok(json) => stash(json),
        Err(e) => {
            fail(e);
            -1
        }
    }
}

/// Linked edit: after rows of (key, table, col) changed, writes what the verified
/// rules now compute into every dependent cell of the documents the shell has
/// open (one undo step per document). Returns JSON
/// {"applied": [[key, table, row, col, value]..], "closed": [keys]} — `closed`
/// lists documents with dependent cells that aren't open for editing.
///
/// # Safety
///
/// Any non-null input pointer must reference valid readable memory for its
/// stated byte or element length.
#[no_mangle]
pub unsafe extern "C" fn sp_links_propagate(key: *const u8, klen: usize, table: *const u8, tlen: usize, col: u32, rows: *const u32, n: u32) -> i64 {
    let k = text(key, klen).to_ascii_lowercase();
    let t = text(table, tlen).to_string();
    let rows: Vec<usize> = if rows.is_null() { Vec::new() } else { std::slice::from_raw_parts(rows, n as usize).iter().map(|&r| r as usize).collect() };
    let edits = match with_link_docs(|set, docs| crate::links::propagate(set, docs, &k, &t, col as usize, &rows)) {
        Ok(e) => e,
        Err(e) => {
            fail(e);
            return -1;
        }
    };
    let bound = LINK_DOCS.lock().unwrap_or_else(|p| p.into_inner()).clone();
    let mut applied = Vec::new();
    let mut closed: Vec<String> = Vec::new();
    let mut by_doc: HashMap<String, Vec<(String, usize, usize, String)>> = HashMap::new();
    for (dk, tn, r, c, v) in edits {
        by_doc.entry(dk).or_default().push((tn, r, c, v));
    }
    for (dk, list) in by_doc {
        let Some(&h) = bound.get(&dk) else {
            closed.push(dk);
            continue;
        };
        let _ = with_doc(h, |d| {
            d.begin_batch(&format!("Linked from {t} ({} cells)", list.len()));
            for (tn, r, c, v) in &list {
                let Some(ti) = d.tables.iter().position(|x| x.name.eq_ignore_ascii_case(tn)) else { continue };
                if let Ok(true) = d.set_cell(ti, *r, *c, v) {
                    applied.push(serde_json::json!([dk, tn, r, c, v]));
                }
            }
            d.end_batch();
            Ok(())
        });
    }
    stash(serde_json::json!({ "applied": applied, "closed": closed }).to_string())
}

/// Writes every value the verified rules compute into one client table, as a
/// single undo step. `rows`: optional file rows to limit to (n = 0 → all).
/// Returns the number of cells changed — or, with apply = 0, that would change.
///
/// # Safety
///
/// Any non-null input pointer must reference valid readable memory for its
/// stated byte or element length.
#[no_mangle]
pub unsafe extern "C" fn sp_links_derive(key: *const u8, klen: usize, table: *const u8, tlen: usize, rows: *const u32, n: u32, apply: u32) -> i64 {
    let k = text(key, klen).to_ascii_lowercase();
    let t = text(table, tlen).to_string();
    let only: Option<std::collections::HashSet<usize>> =
        (n > 0 && !rows.is_null()).then(|| std::slice::from_raw_parts(rows, n as usize).iter().map(|&r| r as usize).collect());
    let rules = match with_link_docs(|set, _| crate::links::rules_into(set, &k, &t)) {
        Ok(r) => r,
        Err(e) => {
            fail(e);
            return -1;
        }
    };
    // Every rule reads the data as it stands before any of them writes.
    let mut edits = Vec::new();
    for ri in rules {
        if let Ok(e) = with_link_docs(|set, docs| crate::links::derive_rule(set, docs, ri)) {
            edits.extend(e);
        }
    }
    let Some(&h) = LINK_DOCS.lock().unwrap_or_else(|p| p.into_inner()).get(&k) else {
        fail(format!("{k} isn't open"));
        return -1;
    };
    with_doc(h, |d| {
        let ti = d.tables.iter().position(|x| x.name.eq_ignore_ascii_case(&t)).ok_or("no such table")?;
        let edits: Vec<_> = edits.into_iter().filter(|(r, _, _)| only.as_ref().is_none_or(|o| o.contains(r))).collect();
        if edits.is_empty() || apply == 0 {
            return Ok(edits.len() as i64);
        }
        d.begin_batch(&format!("Sync {} from server ({} cells)", t, edits.len()));
        let mut changed = 0i64;
        for (r, c, v) in &edits {
            if let Ok(true) = d.set_cell(ti, *r, *c, v) {
                changed += 1;
            }
        }
        d.end_batch();
        Ok(changed)
    })
    .unwrap_or(-1)
}

/// Joined text columns for filter and sort: JSON [{name, hides, values}].
/// Re-runs the current view; returns its row count.
///
/// # Safety
///
/// Any non-null input pointer must reference valid readable memory for its
/// stated byte or element length.
#[no_mangle]
pub unsafe extern "C" fn sp_set_extras(h: i64, t: u32, json: *const u8, len: usize) -> i64 {
    let extras: Vec<crate::doc::Extra> = match serde_json::from_str(text(json, len)) {
        Ok(e) => e,
        Err(e) => {
            fail(format!("extras: {e}"));
            return -1;
        }
    };
    with_doc(h, |d| {
        let tb = d.tables.get_mut(t as usize).ok_or("no such table")?;
        tb.set_extras(extras).map(|n| n as i64)
    })
    .unwrap_or(-1)
}

/// Other-side files the relation rules read to compute (key, table), one
/// key per line ("server:upperitem"). Fetch with sp_links_result.
///
/// # Safety
///
/// Any non-null input pointer must reference valid readable memory for its
/// stated byte or element length.
#[no_mangle]
pub unsafe extern "C" fn sp_links_counterparts(key: *const u8, klen: usize, table: *const u8, tlen: usize) -> i64 {
    let k = text(key, klen).to_ascii_lowercase();
    let t = text(table, tlen).to_string();
    match with_link_docs(|set, _| crate::links::counterparts(set, &k, &t).join("\n")) {
        Ok(s) => stash(s),
        Err(e) => {
            fail(e);
            -1
        }
    }
}

/// Opens `path`, re-serialises it untouched and compares. 1 = identical,
/// 0 = differs (first differing offset in sp_last_error), -1 = can't open.
///
/// # Safety
///
/// Any non-null input pointer must reference valid readable memory for its
/// stated byte or element length.
#[no_mangle]
pub unsafe extern "C" fn sp_verify_roundtrip(path: *const u8, len: usize) -> i32 {
    let p = PathBuf::from(text(path, len));
    let reg = SCHEMAS.read().unwrap_or_else(|p| p.into_inner());
    match verify(&p, &reg) {
        Ok(None) => 1,
        Ok(Some(msg)) => {
            fail(msg);
            0
        }
        Err(e) => {
            fail(e);
            -1
        }
    }
}

pub fn verify(p: &Path, reg: &Registry) -> Result<Option<String>, String> {
    let original = std::fs::read(p).map_err(|e| e.to_string())?;
    let doc = Document::open(p, reg)?;
    let again = doc.to_bytes();
    if again == original {
        return Ok(None);
    }
    let at = original.iter().zip(&again).position(|(a, b)| a != b).unwrap_or(original.len().min(again.len()));
    Ok(Some(format!("differs at byte {at} (sizes {} vs {})", original.len(), again.len())))
}

// ── Asset check ──────────────────────────────────────────────────────────

/// Checks every PathName + FileName of document `h` (Resource.edf) against
/// the client folder `root`: loose files and .RFS archive entries. The JSON
/// report (see assets::report_json) is fetched with sp_links_result; at most
/// `limit` missing rows are listed per table. Returns its length, -1 on error.
///
/// # Safety
///
/// Any non-null input pointer must reference valid readable memory for its
/// stated byte or element length.
#[no_mangle]
pub unsafe extern "C" fn sp_asset_check(h: i64, root: *const u8, len: usize, limit: i32) -> i64 {
    // Walk the folder before taking the document lock: it takes a moment.
    let ix = crate::assets::index(Path::new(text(root, len)));
    match with_doc(h, |d| Ok(crate::assets::check(d, &ix))) {
        Ok(reps) => stash(crate::assets::report_json(&ix, &reps, limit.max(0) as usize)),
        Err(()) => -1,
    }
}

// ── Item workbook (workbook.rs) ───────────────────────────────────────────

/// mode 0 = write the workbook, 1 = read one back as a dry run, 2 = read one
/// back and save the changed files (each with a .bak). Works on its own copies
/// of `client` (Item.edf), `server` (the script .dat) and `nd` (the language
/// file, may be empty), so open tabs are untouched. JSON result via sp_links_result.
///
/// # Safety
///
/// Any non-null input pointer must reference valid readable memory for its
/// stated byte or element length.
#[no_mangle]
#[allow(clippy::too_many_arguments)]
pub unsafe extern "C" fn sp_workbook(
    mode: u32,
    client: *const u8,
    clen: usize,
    server: *const u8,
    slen: usize,
    nd: *const u8,
    nlen: usize,
    table: *const u8,
    tlen: usize,
    xlsx: *const u8,
    xlen: usize,
) -> i64 {
    // Mode bits 0-1: 0 export, 1 dry run, 2 apply + save. Bit 2 (4): also delete the items the sheet no longer lists.
    let allow_delete = mode & 4 != 0;
    let mode = mode & 3;
    let (client, server, nd, table, xlsx) = (text(client, clen), text(server, slen), text(nd, nlen), text(table, tlen), PathBuf::from(text(xlsx, xlen)));
    let r = (|| -> Result<serde_json::Value, String> {
        let guard = LINKS.read().unwrap_or_else(|p| p.into_inner());
        let set = guard.as_ref().ok_or("no relation rules loaded")?;
        let reg = SCHEMAS.read().unwrap_or_else(|p| p.into_inner());
        if server.contains('|') {
            if table.eq_ignore_ascii_case("PlayerStat") {
                return player_stat(mode, set, &reg, client, server, &xlsx, "PlayerStat", &["Warrior", "Ranger", "Spiritualist", "Specialist"]);
            }
            if table.eq_ignore_ascii_case("ClassPart") {
                return player_stat(mode, set, &reg, client, server, &xlsx, "ClassPart", &["Paimon", "Hecate", "Inanna", "Isis", "Paimon S", "Hecate S", "Inanna S", "Isis S"]);
            }
        }
        let mut c = Document::open(Path::new(client), &reg)?;
        let mut s = Document::open(Path::new(server), &reg)?;
        let mut n = if nd.is_empty() { None } else { Some(Document::open(Path::new(nd), &reg)?) };
        let desc_table = format!("{table} Desc");
        let server_file = Path::new(server).file_stem().unwrap_or_default().to_string_lossy().to_ascii_lowercase();
        let client_file = Path::new(client).file_stem().unwrap_or_default().to_string_lossy().to_ascii_lowercase();
        let nref = if nd.is_empty() {
            None
        } else {
            Some(Document::open(Path::new(nd), &reg)?)
        };
        // Item scripts name their table like the client's; other families (Store/StoreList) don't.
        let server_table = s.tables.iter().find(|t| t.name.eq_ignore_ascii_case(table)).or(s.tables.first()).map(|t| t.name.clone()).ok_or("server file has no table")?;
        // Language text beyond the item description: quest texts by index, store texts by row.
        let quest_cols: Vec<String> = ["TaskInGUI", "TaskInBrief"].iter().flat_map(|n| ["", "#2", "#3"].map(|x| format!("{n}{x}")))
            .chain((1..=5).map(|i| format!("QSDesc{i}"))).chain((1..=5).map(|i| format!("QFDesc{i}")))
            .chain(["QTitle".to_string()]).chain((1..=5).map(|i| format!("QDesc{i}"))).chain(["BriefDesc".to_string()]).collect();
        let fam = match client_file.as_str() {
            "quest" if !table.eq_ignore_ascii_case("Quest") => "",
            "character" if !table.eq_ignore_ascii_case("Monster") => "",
            f => f,
        };
        let heads: Vec<String> = match fam {
            "quest" => quest_cols.iter().map(|c| format!("{c}_en-ph")).collect(),
            "store" => ["NPCMapName", "NPCName", "Description"].iter().map(|c| format!("{c}_en-ph")).collect(),
            "character" => vec!["Name_en-ph".to_string()],
            "skillforce" => vec!["Name_en-ph".to_string(), "Description_en-ph".to_string()],
            _ => Vec::new(),
        };
        let texts: Vec<crate::workbook::TextCol> = match fam {
            "quest" => quest_cols.iter().zip(&heads).map(|(c, h)| crate::workbook::TextCol { header: h, client_col: Some(c), table: "Quest Text", col: "Text" }).collect(),
            "store" => ["NPCMapName", "NPCName", "Description"].iter().zip(&heads).map(|(c, h)| crate::workbook::TextCol { header: h, client_col: None, table: "Store Text", col: c }).collect(),
            "character" => vec![crate::workbook::TextCol { header: &heads[0], client_col: None, table: "Monster", col: "Name" }],
            "skillforce" => vec![
                crate::workbook::TextCol { header: &heads[0], client_col: None, table, col: "Name" },
                crate::workbook::TextCol { header: &heads[1], client_col: None, table, col: "Description" },
            ],
            _ => Vec::new(),
        };
        let spec = crate::workbook::Spec {
            client_file: &client_file,
            client_table: if client_file == "character" && table.eq_ignore_ascii_case("Class") { "Character" } else { table },
            server_file: &server_file,
            server_table: &server_table,
            desc: nref.as_ref().filter(|d| d.tables.iter().any(|t| t.name.eq_ignore_ascii_case(&desc_table)) && c.tables.iter().any(|t| t.name.eq_ignore_ascii_case(table) && t.cols.iter().any(|x| x.name.eq_ignore_ascii_case("Descripton")))).map(|d| (Some(d), desc_table.as_str(), "Description")),
            desc_ref: "Descripton", client_offset: 0, client_rows: None,
            texts: &texts,
            nd: nref.as_ref(),
        };
        if mode == 0 {
            let mut docs: crate::links::Docs = HashMap::new();
            docs.insert(crate::links::doc_key("client", &client_file), &c);
            docs.insert(crate::links::doc_key("server", &server_file), &s);
            let r = crate::workbook::write(set, &docs, &spec, &xlsx)?;
            return Ok(serde_json::json!({"rows": r.rows, "both": r.both, "server_only": r.server_only, "client_only": r.client_only, "text": r.text, "drift": r.drift, "unpaired": r.unpaired, "misaligned": r.misaligned, "formula_cols": r.formula_cols, "formula_cells": r.formula_cells}));
        }
        // A dry run still applies, to its own in-memory copies, so the review can
        // say how many client cells follow; nothing is saved unless mode is 2.
        let r = crate::workbook::import(set, &mut c, &mut s, n.as_mut(), &spec, &xlsx, true, allow_delete)?;
        let mut saved: Vec<String> = Vec::new();
        if r.applied && mode == 2 {
            for d in [Some(&mut c), Some(&mut s), n.as_mut()].into_iter().flatten() {
                if d.dirty() {
                    d.save(None, true)?;
                    saved.push(d.path.to_string_lossy().to_string());
                }
            }
        }
        Ok(serde_json::json!({
            "server_cells": r.server_cells, "client_cells": r.client_cells, "text_cells": r.text_cells,
            "synced_cells": r.synced_cells, "unchanged": r.unchanged, "errors": r.errors,
            "applied": r.applied && mode == 2, "valid": r.errors.is_empty(), "changes": r.changes, "saved": saved, "added": r.added, "removed": r.removed, "deleting": r.deleting,
        }))
    })();
    match r {
        Ok(v) => stash(v.to_string()),
        Err(e) => {
            fail(e);
            -1
        }
    }
}

/// PlayerStat (four classes) and ClassPart (eight blocks) hold several servers' tables in one client table, 81 rows each.
/// PlayerStat holds four classes in one client table (81 rows each); each class has its own
/// server file. One workbook, one sheet per class; `servers` is the four paths joined by '|'
/// in the order of the client blocks (Warrior, Ranger, Spiritualist, Specialist).
#[allow(clippy::too_many_arguments)]
fn player_stat(mode: u32, set: &crate::links::LinkSet, reg: &crate::schema::Registry, client: &str, servers: &str, xlsx: &Path, client_table: &'static str, classes: &[&str]) -> Result<serde_json::Value, String> {
    let n = classes.len();
    let paths: Vec<&str> = servers.split('|').collect();
    if paths.len() != n {
        return Err(format!("{client_table} needs {n} server files"));
    }
    let mut c = Document::open(Path::new(client), reg)?;
    let mut ss: Vec<Document> = paths.iter().map(|p| Document::open(Path::new(p), reg)).collect::<Result<_, _>>()?;
    let stems: Vec<String> = paths.iter().map(|p| Path::new(p).file_stem().unwrap_or_default().to_string_lossy().to_ascii_lowercase()).collect();
    let tnames: Vec<String> = ss.iter().map(|d| d.tables.first().map(|t| t.name.clone()).unwrap_or_default()).collect();
    let mk = |i: usize| crate::workbook::Spec {
        client_file: "character",
        client_table,
        server_file: &stems[i],
        server_table: &tnames[i],
        desc: None,
        desc_ref: "Descripton",
        client_offset: 81 * i,
        client_rows: Some(81),
        texts: &[],
        nd: None,
    };
    if mode == 0 {
        let docs: Vec<crate::links::Docs> = (0..n)
            .map(|i| {
                let mut d: crate::links::Docs = HashMap::new();
                d.insert(crate::links::doc_key("client", "character"), &c);
                d.insert(crate::links::doc_key("server", &stems[i]), &ss[i]);
                d
            })
            .collect();
        let specs: Vec<crate::workbook::Spec> = (0..n).map(mk).collect();
        let items: Vec<(&crate::links::Docs, &crate::workbook::Spec)> = docs.iter().zip(&specs).collect();
        let reps = crate::workbook::write_book(set, &items, xlsx)?;
        let sum = |f: fn(&crate::workbook::Report) -> usize| reps.iter().map(f).sum::<usize>();
        return Ok(serde_json::json!({"rows": sum(|r| r.rows), "both": sum(|r| r.both), "server_only": sum(|r| r.server_only), "client_only": sum(|r| r.client_only), "text": 0, "drift": sum(|r| r.drift), "unpaired": sum(|r| r.unpaired), "misaligned": sum(|r| r.misaligned), "formula_cols": sum(|r| r.formula_cols), "formula_cells": sum(|r| r.formula_cells)}));
    }
    let (mut server_cells, mut client_cells, mut synced, mut unchanged) = (0, 0, 0, 0);
    let (mut changes, mut errors, mut all_applied) = (Vec::new(), Vec::new(), true);
    for i in 0..n {
        let spec = mk(i);
        let r = crate::workbook::import(set, &mut c, &mut ss[i], None, &spec, xlsx, true, false)?;
        server_cells += r.server_cells;
        client_cells += r.client_cells;
        synced += r.synced_cells;
        unchanged += r.unchanged;
        all_applied &= r.applied;
        changes.extend(r.changes.into_iter().map(|mut ch| {
            ch.column = format!("{} · {}", classes[i], ch.column);
            ch
        }));
        errors.extend(r.errors.into_iter().map(|e| format!("{}: {e}", classes[i])));
    }
    let mut saved: Vec<String> = Vec::new();
    if all_applied && errors.is_empty() && mode == 2 {
        for d in std::iter::once(&mut c).chain(ss.iter_mut()) {
            if d.dirty() {
                d.save(None, true)?;
                saved.push(d.path.to_string_lossy().to_string());
            }
        }
    }
    Ok(serde_json::json!({
        "server_cells": server_cells, "client_cells": client_cells, "text_cells": 0,
        "synced_cells": synced, "unchanged": unchanged, "errors": errors,
        "applied": all_applied && errors.is_empty() && mode == 2, "valid": errors.is_empty(), "changes": changes, "saved": saved, "added": Vec::<String>::new(), "removed": Vec::<String>::new(), "deleting": false,
    }))
}

#[cfg(test)]
mod tests {
    use super::*;

    fn open_test_doc() -> i64 {
        // Chain layout: 1 table, 1 row of 4 bytes.
        let mut bytes = Vec::new();
        bytes.extend_from_slice(&1u32.to_le_bytes());
        bytes.extend_from_slice(&4u32.to_le_bytes());
        bytes.extend_from_slice(&42u32.to_le_bytes());
        let doc = Document::open_bytes(Path::new("test_chain.dat"), bytes, &Registry::default()).unwrap();
        let h = NEXT.fetch_add(1, std::sync::atomic::Ordering::Relaxed);
        DOCS.lock().unwrap_or_else(|p| p.into_inner()).insert(h, doc);
        h
    }

    #[test]
    fn ffi_null_out_pointers_return_error() {
        let h = open_test_doc();
        unsafe {
            assert_eq!(sp_doc_info(h, std::ptr::null_mut()), -1);
            assert_eq!(sp_table_info(h, 0, std::ptr::null_mut()), -1);
            assert_eq!(sp_col_info(h, 0, 0, std::ptr::null_mut()), -1);
            assert_eq!(sp_undo(h, std::ptr::null_mut()), -1);
            assert_eq!(sp_redo(h, std::ptr::null_mut()), -1);
        }
        sp_close(h);
    }

    #[test]
    fn sp_read_rows_checks_nulls_and_capacities() {
        let h = open_test_doc();
        let rows = [0u32];
        let mut buf = [0u8; 64];
        let mut offs = [0u32; 2];
        let mut dirty = [0u8; 1];

        unsafe {
            // Null pointers when n > 0
            assert_eq!(sp_read_rows(h, 0, std::ptr::null(), 1, buf.as_mut_ptr(), buf.len(), offs.as_mut_ptr(), offs.len() as u32, dirty.as_mut_ptr(), dirty.len() as u32), -1);
            assert_eq!(sp_read_rows(h, 0, rows.as_ptr(), 1, buf.as_mut_ptr(), buf.len(), std::ptr::null_mut(), offs.len() as u32, dirty.as_mut_ptr(), dirty.len() as u32), -1);
            assert_eq!(sp_read_rows(h, 0, rows.as_ptr(), 1, buf.as_mut_ptr(), buf.len(), offs.as_mut_ptr(), offs.len() as u32, std::ptr::null_mut(), dirty.len() as u32), -1);
            assert_eq!(sp_read_rows(h, 0, rows.as_ptr(), 1, std::ptr::null_mut(), 16, offs.as_mut_ptr(), offs.len() as u32, dirty.as_mut_ptr(), dirty.len() as u32), -1);

            // Insufficient offs_cap (needs 1*1 + 1 = 2)
            assert_eq!(sp_read_rows(h, 0, rows.as_ptr(), 1, buf.as_mut_ptr(), buf.len(), offs.as_mut_ptr(), 1, dirty.as_mut_ptr(), dirty.len() as u32), -1);

            // Insufficient dirty_cap (needs 1*1 = 1)
            assert_eq!(sp_read_rows(h, 0, rows.as_ptr(), 1, buf.as_mut_ptr(), buf.len(), offs.as_mut_ptr(), offs.len() as u32, dirty.as_mut_ptr(), 0), -1);

            // Valid call succeeds
            let n = sp_read_rows(h, 0, rows.as_ptr(), 1, buf.as_mut_ptr(), buf.len(), offs.as_mut_ptr(), offs.len() as u32, dirty.as_mut_ptr(), dirty.len() as u32);
            assert!(n > 0);
            assert_eq!(offs[0], 0);
            assert_eq!(offs[1], n as u32);
        }
        sp_close(h);
    }
}
