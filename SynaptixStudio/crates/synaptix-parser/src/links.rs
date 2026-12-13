//! Relation rules between tables (schemas/links/*.json, from
//! tools/extract_links.py): each derived column is a formula over master
//! columns, evaluated here directly on the binary tables — no Excel.
//!
//! Rules are never trusted blindly. `check` evaluates a rule on every row and
//! compares with the bytes actually in the file; only rules the real data
//! agrees with are used to derive values.

use std::cell::Cell;
use std::collections::HashMap;

use serde::{Deserialize, Serialize};

use crate::codec::Kind;
use crate::doc::{Document, Table};
use crate::formula::{self, abs_row, CellRef, Expr, RowRef, Sheets, Value};

#[derive(Deserialize)]
struct LinksFile {
    sheets: HashMap<String, SheetJson>,
    rules: Vec<RuleJson>,
}

#[derive(Deserialize)]
struct SheetJson {
    workbook: String,
    sheet: String,
    rows: u32,
    first_row: u32,
    #[serde(default)]
    binding: Option<Binding>,
    /// Database column types ("dword", "custom", "string[64]"…), by sheet column.
    #[serde(default)]
    types: Vec<String>,
}

fn client() -> String {
    "client".into()
}

#[derive(Deserialize, Clone)]
pub struct Binding {
    /// "client" or "server" — the same stem can exist on both sides
    /// (PlayerCharacter.edf vs PlayerCharacter.dat).
    #[serde(default = "client")]
    pub side: String,
    pub file: String,
    pub table: String,
    pub row_offset: u32,
    pub fields: Vec<String>,
    /// Sheet column -> field index; -1 for sheet-only columns (param2).
    /// Empty means identity.
    #[serde(default)]
    pub cols: Vec<i32>,
}

impl Binding {
    pub fn field_of(&self, sheet_col: u32) -> Option<usize> {
        if self.cols.is_empty() {
            return Some(sheet_col as usize);
        }
        match self.cols.get(sheet_col as usize) {
            Some(&f) if f >= 0 => Some(f as usize),
            _ => None,
        }
    }
}

#[derive(Deserialize)]
struct RuleJson {
    sheet: String,
    col: u32,
    field: String,
    kind: String,
    formula: String,
}

pub struct SheetInfo {
    pub workbook: String,
    pub name: String,
    pub rows: u32,
    pub first_row: u32,
    pub binding: Option<Binding>,
    pub types: Vec<String>,
}

impl SheetInfo {
    fn ty(&self, col: u32) -> &str {
        self.types.get(col as usize).map(String::as_str).unwrap_or("")
    }
}

pub struct Rule {
    pub sheet: String,
    pub col: u32,
    pub field: String,
    pub kind: String,
    pub formula: String,
    pub expr: Result<Expr, String>,
}

pub struct LinkSet {
    pub sheets: HashMap<String, SheetInfo>,
    pub rules: Vec<Rule>,
    by_cell: HashMap<(String, u32), usize>,
}

impl LinkSet {
    pub fn load(path: &std::path::Path) -> Result<LinkSet, String> {
        let text = std::fs::read_to_string(path).map_err(|e| format!("{}: {e}", path.display()))?;
        Self::load_str(&text, &path.display().to_string())
    }

    pub fn load_str(text: &str, origin: &str) -> Result<LinkSet, String> {
        let f: LinksFile = serde_json::from_str(text).map_err(|e| format!("{origin}: {e}"))?;
        let sheets = f
            .sheets
            .into_iter()
            .map(|(k, s)| (k, SheetInfo { workbook: s.workbook, name: s.sheet, rows: s.rows, first_row: s.first_row, binding: s.binding, types: s.types }))
            .collect();
        let mut rules = Vec::new();
        let mut by_cell = HashMap::new();
        for r in f.rules {
            if r.kind == "varies" {
                continue;
            }
            let expr = if r.kind == "const" {
                Ok(match r.formula.trim().parse::<f64>() {
                    Ok(n) => Expr::Num(n),
                    Err(_) => Expr::Str(r.formula.clone()),
                })
            } else {
                formula::parse(&r.formula)
            };
            by_cell.insert((r.sheet.clone(), r.col), rules.len());
            rules.push(Rule { sheet: r.sheet, col: r.col, field: r.field, kind: r.kind, formula: r.formula, expr });
        }
        Ok(LinkSet { sheets, rules, by_cell })
    }

    /// Loads the AoP relation rules embedded at compile time.
    pub fn load_embedded() -> Result<LinkSet, String> {
        Self::load_str(crate::embedded::EMBEDDED_LINKS_AOP, "embedded:links/aop.json")
    }

    /// Loads from `<exe_dir>/schemas/links/` if present, otherwise loads embedded rules.
    pub fn load_default() -> Result<LinkSet, String> {
        if let Ok(exe) = std::env::current_exe() {
            if let Some(dir) = exe.parent() {
                let links_dir = dir.join("schemas").join("links");
                if links_dir.is_dir() {
                    let mut files: Vec<_> = std::fs::read_dir(&links_dir)
                        .into_iter()
                        .flatten()
                        .flatten()
                        .map(|e| e.path())
                        .filter(|p| p.extension().is_some_and(|x| x.eq_ignore_ascii_case("json")))
                        .collect();
                    files.sort();
                    if let Some(first) = files.first() {
                        return Self::load(first);
                    }
                }
            }
        }
        Self::load_embedded()
    }

    /// "WeaponItem.Name" style text for a rule, for people rather than parsers.
    pub fn readable(&self, rule: &Rule) -> String {
        let wb = self.sheets.get(&rule.sheet).map(|s| s.workbook.as_str()).unwrap_or("");
        let mut out = String::new();
        let mut rest = rule.formula.as_str();
        while let Some(st) = rest.find('[') {
            out.push_str(&rest[..st]);
            let Some(en) = rest[st..].find(']') else { break };
            let inner = &rest[st + 1..st + en];
            let p: Vec<&str> = inner.split('|').collect();
            let sheet_key = if p[0].is_empty() { rule.sheet.clone() } else { format!("{wb}|{}", p[0]) };
            let col: usize = p[1].trim_start_matches('$').parse().unwrap_or(0);
            let (sname, field) = match self.sheets.get(&sheet_key) {
                Some(s) => (
                    s.name.clone(),
                    s.binding.as_ref().and_then(|b| b.field_of(col as u32)).and_then(|f| s.binding.as_ref()?.fields.get(f).cloned()).unwrap_or_else(|| format!("col{col}")),
                ),
                None => (p[0].to_string(), format!("col{col}")),
            };
            let row = if p[2] == "r" { String::new() } else { format!("[{}]", p[2]) };
            let _ = std::fmt::Write::write_fmt(&mut out, format_args!("{sname}.{field}{row}"));
            rest = &rest[st + en + 1..];
        }
        out.push_str(rest);
        out
    }
}

/// Open documents by "side:stem" ("client:item", "server:weaponitem").
pub type Docs<'a> = HashMap<String, &'a Document>;

pub fn doc_key(side: &str, stem: &str) -> String {
    format!("{}:{}", side.to_ascii_lowercase(), stem.to_ascii_lowercase())
}

struct Ctx<'a> {
    set: &'a LinkSet,
    docs: &'a Docs<'a>,
    sheet: &'a str,
    depth: &'a Cell<u32>,
}

/// The bound table — but only if it has exactly the columns the rules were
/// extracted against. A file opened with a different schema must never be
/// read or written through these rules.
fn find_table<'a>(docs: &'a Docs, b: &Binding) -> Option<&'a Table> {
    let t = docs.get(&doc_key(&b.side, &b.file))?.tables.iter().find(|t| t.name.eq_ignore_ascii_case(&b.table))?;
    (t.cols.len() == b.fields.len()).then_some(t)
}

fn cell_value(t: &Table, row: usize, col: usize) -> Value {
    let kind = t.cols[col].ty.kind;
    // Floats display as their shortest text; whole values read exactly so
    // -2147483648 doesn't come back as -2147483600.
    if kind == Kind::F32 {
        let b = t.field(row, col);
        let v = f32::from_le_bytes([b[0], b[1], b[2], b[3]]) as f64;
        if v.fract() == 0.0 {
            return Value::Num(v);
        }
    }
    let mut s = String::new();
    t.cell_text(row, col, &mut s);
    if kind == Kind::Xeh {
        if let Ok(v) = u32::from_str_radix(s.trim(), 16) {
            return Value::Num(v as f64);
        }
    }
    if kind.is_numeric() {
        if let Ok(n) = s.parse::<f64>() {
            return Value::Num(n);
        }
    }
    Value::Str(s)
}

impl Ctx<'_> {
    fn key(&self, r: &CellRef) -> String {
        if r.sheet.is_empty() {
            self.sheet.to_string()
        } else {
            let wb = self.set.sheets.get(self.sheet).map(|s| s.workbook.as_str()).unwrap_or("");
            format!("{wb}|{}", r.sheet)
        }
    }

    fn read(&self, key: &str, col: u32, row: u32) -> Value {
        // A derived column reads its own computed value, so chains of
        // formulas resolve the way Excel would.
        if let Some(&ri) = self.set.by_cell.get(&(key.to_string(), col)) {
            if self.depth.get() < 6 {
                let rule = &self.set.rules[ri];
                if let Ok(e) = &rule.expr {
                    self.depth.set(self.depth.get() + 1);
                    let sub = Ctx { set: self.set, docs: self.docs, sheet: &rule.sheet, depth: self.depth };
                    let v = formula::eval(e, &sub, row);
                    self.depth.set(self.depth.get() - 1);
                    return v;
                }
            }
        }
        let Some(info) = self.set.sheets.get(key) else { return Value::Err(format!("unknown sheet {key}")) };
        let Some(b) = &info.binding else { return Value::Err(format!("sheet '{}' isn't bound to a data file", info.name)) };
        let Some(t) = find_table(self.docs, b) else { return Value::Err(format!("{} isn't open", b.file)) };
        if row < info.first_row {
            return Value::Err("header row".into());
        }
        let tr = (row - info.first_row + b.row_offset) as usize;
        let Some(fc) = b.field_of(col) else { return Value::Num(0.0) };
        if tr >= t.count() || fc >= t.cols.len() {
            return Value::Err(format!("row {tr} is beyond {}", t.name));
        }
        cell_value(t, tr, fc)
    }
}

impl Sheets for Ctx<'_> {
    fn cell(&self, r: &CellRef, row: u32) -> Value {
        self.read(&self.key(r), r.col, abs_row(&r.row, row))
    }

    fn lookup(&self, key: &Value, from: &CellRef, to: &CellRef, idx: u32, row: u32) -> Value {
        let sk = self.key(from);
        let (r0, r1) = (abs_row(&from.row, row), abs_row(&to.row, row));
        let want = key.to_text().unwrap_or_default().to_ascii_lowercase();
        let wantn = key.num().ok();
        for r in r0.min(r1)..=r0.max(r1) {
            let v = self.read(&sk, from.col, r);
            let hit = match (&v, wantn) {
                (Value::Num(n), Some(w)) => *n == w,
                _ => v.to_text().map(|t| t.to_ascii_lowercase() == want).unwrap_or(false),
            };
            if hit {
                return self.read(&sk, from.col + idx - 1, r);
            }
        }
        Value::Err("#N/A".into())
    }
}

#[derive(Debug, Serialize, Default, Clone)]
pub struct Sample {
    pub row: u32,
    pub expected: String,
    pub actual: String,
}

#[derive(Serialize, Default, Clone)]
pub struct RuleCheck {
    pub rule: usize,
    pub file: String,
    pub table: String,
    pub field: String,
    pub col: u32,
    pub kind: String,
    pub formula: String,
    pub rows: u32,
    pub agree: u32,
    pub differ: u32,
    pub errors: u32,
    pub first_error: String,
    pub samples: Vec<Sample>,
}

impl RuleCheck {
    /// Rules the shipped data follows on (nearly) every row. A handful of
    /// hand-fixed rows is normal — the parser manual lists some.
    pub fn verified(&self) -> bool {
        let n = self.agree + self.differ;
        n > 0 && self.errors * 10 <= self.rows && self.agree as f64 >= n as f64 * 0.98
    }
}

/// What the compiler actually stores for `value` in this column. Mirrors the
/// conversions the database's compiler applies beyond the formula itself:
/// fixed strings keep size-1 characters; integer fields round and wrap to
/// their width (500 in a signed byte is -12); "custom" columns read hex
/// text ("7F020"); item codes keep their last two digits.
pub fn coerce(t: &Table, col: usize, value: &str, sheet_type: &str) -> String {
    let c = &t.cols[col];
    match c.ty.kind {
        Kind::Str => value.chars().take(c.ty.size.saturating_sub(1)).collect(),
        Kind::I8 | Kind::U8 | Kind::I16 | Kind::U16 | Kind::I32 | Kind::U32 | Kind::U64 => {
            let v = value.trim();
            let n = if sheet_type.starts_with("custom") && !v.is_empty() && v.len() <= 8 && v.bytes().all(|b| b.is_ascii_hexdigit()) {
                u32::from_str_radix(v, 16).map(|x| x as f64).ok()
            } else {
                v.parse::<f64>().ok()
            };
            let Some(f) = n.filter(|f| f.is_finite()) else { return value.to_string() };
            let i = f.round() as i64;
            let w = match c.ty.kind {
                Kind::I8 => i as i8 as i64,
                Kind::U8 => i as u8 as i64,
                Kind::I16 => i as i16 as i64,
                Kind::U16 => i as u16 as i64,
                Kind::I32 => i as i32 as i64,
                Kind::U32 => i as u32 as i64,
                _ => return (i as u64).to_string(),
            };
            w.to_string()
        }
        Kind::Code => {
            let v = value.trim();
            let letters = v.bytes().skip(2).take_while(u8::is_ascii_alphabetic).count() + 2;
            if v.len() > letters + 2 && v.bytes().all(|b| b.is_ascii_alphanumeric()) {
                format!("{}{}{}", &v[..letters], "0".repeat(v.len() - letters - 2), &v[v.len() - 2..])
            } else {
                v.to_string()
            }
        }
        _ => value.to_string(),
    }
}

/// Compares what the formula yields with what the target cell holds.
fn same(t: &Table, row: usize, col: usize, expected: &str, sheet_type: &str) -> bool {
    let c = &t.cols[col];
    let expected = coerce(t, col, expected, sheet_type);
    match c.ty.kind {
        Kind::Str | Kind::Text => {
            let mut s = String::new();
            t.cell_text(row, col, &mut s);
            s == expected
        }
        _ => {
            let mut b = vec![0u8; c.ty.size];
            if c.ty.encode(&expected, &mut b).is_ok() && b == t.field(row, col) {
                return true;
            }
            // Codes carry their own prefix: "umbb000" in a column shown as "un…".
            if c.ty.kind == Kind::Code {
                let mut loose = c.ty.clone();
                loose.prefix = None;
                return loose.encode(&expected, &mut b).is_ok() && b == t.field(row, col);
            }
            false
        }
    }
}

fn target<'a>(set: &'a LinkSet, docs: &'a Docs, rule: &Rule) -> Option<(&'a SheetInfo, &'a Binding, &'a Table)> {
    let info = set.sheets.get(&rule.sheet)?;
    let b = info.binding.as_ref()?;
    Some((info, b, find_table(docs, b)?))
}

/// Evaluates one rule on every row. None when its target isn't open.
pub fn check(set: &LinkSet, docs: &Docs, ri: usize, max_samples: usize) -> Option<RuleCheck> {
    check_collect(set, docs, ri, max_samples, None)
}

/// `check`, also collecting the coerced value for every row that differs.
fn check_collect(set: &LinkSet, docs: &Docs, ri: usize, max_samples: usize, mut edits: Option<&mut Vec<(usize, usize, String)>>) -> Option<RuleCheck> {
    let rule = &set.rules[ri];
    let (info, b, t) = target(set, docs, rule)?;
    let fc = b.field_of(rule.col)?;
    let mut rc = RuleCheck {
        rule: ri,
        file: doc_key(&b.side, &b.file),
        table: t.name.clone(),
        field: rule.field.clone(),
        col: fc as u32,
        kind: rule.kind.clone(),
        formula: set.readable(rule),
        ..Default::default()
    };
    let expr = match &rule.expr {
        Ok(e) => e,
        Err(e) => {
            rc.first_error = e.clone();
            rc.errors = info.rows;
            rc.rows = info.rows;
            return Some(rc);
        }
    };
    let depth = Cell::new(0);
    let ctx = Ctx { set, docs, sheet: &rule.sheet, depth: &depth };
    for i in 0..info.rows {
        let tr = (i + b.row_offset) as usize;
        if tr >= t.count() || fc >= t.cols.len() {
            break;
        }
        rc.rows += 1;
        let v = formula::eval(expr, &ctx, info.first_row + i);
        match v.to_text() {
            Err(e) => {
                rc.errors += 1;
                if rc.first_error.is_empty() {
                    rc.first_error = format!("row {tr}: {e}");
                }
            }
            Ok(text) => {
                if same(t, tr, fc, &text, info.ty(rule.col)) {
                    rc.agree += 1;
                } else {
                    rc.differ += 1;
                    if let Some(e) = edits.as_deref_mut() {
                        e.push((tr, fc, coerce(t, fc, &text, info.ty(rule.col))));
                    }
                    if rc.samples.len() < max_samples {
                        let mut actual = String::new();
                        t.cell_text(tr, fc, &mut actual);
                        rc.samples.push(Sample { row: tr as u32, expected: text, actual });
                    }
                }
            }
        }
    }
    Some(rc)
}

/// Every rule whose target and sources are available.
pub fn check_all(set: &LinkSet, docs: &Docs, max_samples: usize) -> Vec<RuleCheck> {
    (0..set.rules.len()).filter_map(|i| check(set, docs, i, max_samples)).collect()
}

/// Files of `side` that the rules writing client tables read, directly or
/// through derived columns. Server-only relations (combine tables, looting)
/// never reach the client, so their large scripts needn't be loaded.
pub fn files_needed(set: &LinkSet, side: &str) -> Vec<String> {
    let mut files = std::collections::BTreeSet::new();
    let mut seen = vec![false; set.rules.len()];
    let mut todo: Vec<usize> = (0..set.rules.len())
        .filter(|&ri| set.sheets.get(&set.rules[ri].sheet).and_then(|s| s.binding.as_ref()).is_some_and(|b| b.side.eq_ignore_ascii_case("client")))
        .collect();
    while let Some(ri) = todo.pop() {
        if std::mem::replace(&mut seen[ri], true) {
            continue;
        }
        let r = &set.rules[ri];
        let Some(info) = set.sheets.get(&r.sheet) else { continue };
        if let Some(b) = &info.binding {
            if b.side.eq_ignore_ascii_case(side) {
                files.insert(b.file.to_ascii_lowercase());
            }
        }
        let mut refs = Vec::new();
        if let Ok(e) = &r.expr {
            formula::refs(e, &mut refs);
        }
        for c in refs {
            let key = if c.sheet.is_empty() { r.sheet.clone() } else { format!("{}|{}", info.workbook, c.sheet) };
            if let Some(b) = set.sheets.get(&key).and_then(|s| s.binding.as_ref()) {
                if b.side.eq_ignore_ascii_case(side) {
                    files.insert(b.file.to_ascii_lowercase());
                }
            }
            if let Some(&next) = set.by_cell.get(&(key, c.col)) {
                todo.push(next);
            }
        }
    }
    files.into_iter().collect()
}

/// What rule `ri` computes for target row `tr`, coerced the way the compiler
/// stores it, and whether the cell already holds it.
pub fn eval_at(set: &LinkSet, docs: &Docs, ri: usize, tr: usize) -> Result<(String, bool), String> {
    let rule = &set.rules[ri];
    let (info, b, t) = target(set, docs, rule).ok_or("target isn't open")?;
    let fc = b.field_of(rule.col).ok_or("column isn't stored")?;
    let i = tr.checked_sub(b.row_offset as usize).ok_or("row has no source")?;
    if i >= info.rows as usize || tr >= t.count() {
        return Err("row has no source".into());
    }
    let expr = rule.expr.as_ref().map_err(|e| e.clone())?;
    let depth = Cell::new(0);
    let ctx = Ctx { set, docs, sheet: &rule.sheet, depth: &depth };
    let text = formula::eval(expr, &ctx, info.first_row + i as u32).to_text()?;
    let holds = same(t, tr, fc, &text, info.ty(rule.col));
    Ok((coerce(t, fc, &text, info.ty(rule.col)), holds))
}

/// Row shifts (target sheet row - source sheet row) through which rule `ri`
/// reads the given source column, following derived columns. Absolute
/// references (lookup ranges) aren't row-for-row and are left out.
fn reads_from(set: &LinkSet, ri: usize, src: (&str, &str, usize), depth: u32, out: &mut Vec<(String, i64)>) {
    if depth > 6 {
        return;
    }
    let r = &set.rules[ri];
    let Some(info) = set.sheets.get(&r.sheet) else { return };
    let Ok(e) = &r.expr else { return };
    let mut refs = Vec::new();
    formula::refs(e, &mut refs);
    for c in refs {
        let RowRef::Rel(d) = c.row else { continue };
        let key = if c.sheet.is_empty() { r.sheet.clone() } else { format!("{}|{}", info.workbook, c.sheet) };
        if let Some(&next) = set.by_cell.get(&(key.clone(), c.col)) {
            let mut inner = Vec::new();
            reads_from(set, next, src, depth + 1, &mut inner);
            out.extend(inner.into_iter().map(|(k, x)| (k, x - d as i64)));
            continue;
        }
        let Some(b) = set.sheets.get(&key).and_then(|s| s.binding.as_ref()) else { continue };
        if doc_key(&b.side, &b.file) == src.0 && b.table.eq_ignore_ascii_case(src.1) && b.field_of(c.col) == Some(src.2) {
            out.push((key, -(d as i64)));
        }
    }
}

/// A linked edit: the cells the verified rules recompute after (file, table,
/// col, row) changed, as (file key, table, row, col, value) — only those
/// whose stored value no longer matches.
pub fn propagate(set: &LinkSet, docs: &Docs, file: &str, table: &str, col: usize, rows: &[usize]) -> Vec<(String, String, usize, usize, String)> {
    let file = file.to_ascii_lowercase();
    let mut out = Vec::new();
    for ri in 0..set.rules.len() {
        let mut shifts = Vec::new();
        reads_from(set, ri, (&file, table, col), 0, &mut shifts);
        if shifts.is_empty() {
            continue;
        }
        let rule = &set.rules[ri];
        let Some((info, b, t)) = target(set, docs, rule) else { continue };
        let Some(fc) = b.field_of(rule.col) else { continue };
        if !check(set, docs, ri, 0).is_some_and(|rc| rc.verified()) {
            continue;
        }
        shifts.sort();
        shifts.dedup();
        for (sk, sh) in shifts {
            let Some(si) = set.sheets.get(&sk) else { continue };
            let Some(sb) = &si.binding else { continue };
            for &row in rows {
                let src_sheet_row = si.first_row as i64 + row as i64 - sb.row_offset as i64;
                let r = src_sheet_row + sh - info.first_row as i64;
                if r < 0 || r >= info.rows as i64 {
                    continue;
                }
                let tr = r as usize + b.row_offset as usize;
                if let Ok((value, false)) = eval_at(set, docs, ri, tr) {
                    out.push((doc_key(&b.side, &b.file), t.name.clone(), tr, fc, value));
                }
            }
        }
    }
    out
}

/// Files the rules writing (file, table) read, other than that file itself,
/// following derived columns — the table's counterparts on the other side.
pub fn counterparts(set: &LinkSet, file: &str, table: &str) -> Vec<String> {
    let file = file.to_ascii_lowercase();
    let mut out = std::collections::BTreeSet::new();
    let mut seen = vec![false; set.rules.len()];
    let mut todo = rules_into(set, &file, table);
    while let Some(ri) = todo.pop() {
        if std::mem::replace(&mut seen[ri], true) {
            continue;
        }
        let r = &set.rules[ri];
        let Some(info) = set.sheets.get(&r.sheet) else { continue };
        let mut refs = Vec::new();
        if let Ok(e) = &r.expr {
            formula::refs(e, &mut refs);
        }
        for c in refs {
            let key = if c.sheet.is_empty() { r.sheet.clone() } else { format!("{}|{}", info.workbook, c.sheet) };
            if let Some(&next) = set.by_cell.get(&(key.clone(), c.col)) {
                todo.push(next);
                continue;
            }
            if let Some(b) = set.sheets.get(&key).and_then(|s| s.binding.as_ref()) {
                let k = doc_key(&b.side, &b.file);
                if k != file {
                    out.insert(k);
                }
            }
        }
    }
    out.into_iter().collect()
}

/// Rules whose target is (file, table).
pub fn rules_into(set: &LinkSet, file: &str, table: &str) -> Vec<usize> {
    let file = file.to_ascii_lowercase();
    (0..set.rules.len())
        .filter(|&ri| {
            let Some(b) = set.sheets.get(&set.rules[ri].sheet).and_then(|s| s.binding.as_ref()) else { return false };
            doc_key(&b.side, &b.file) == file && b.table.eq_ignore_ascii_case(table) && b.field_of(set.rules[ri].col).is_some()
        })
        .collect()
}

/// Values one rule wants written, as (row, col, text) — only when the rule
/// is verified on the data as it stands.
pub fn derive_rule(set: &LinkSet, docs: &Docs, ri: usize) -> Vec<(usize, usize, String)> {
    let mut edits = Vec::new();
    match check_collect(set, docs, ri, 0, Some(&mut edits)) {
        Some(rc) if rc.verified() => edits,
        _ => Vec::new(),
    }
}

/// Values the verified rules want written into (file, table): (row, col, text).
pub fn derive(set: &LinkSet, docs: &Docs, file: &str, table: &str) -> Vec<(usize, usize, String)> {
    rules_into(set, file, table).into_iter().flat_map(|ri| derive_rule(set, docs, ri)).collect()
}

/// Rules that write (file, table, col), and the source columns they read.
#[derive(Debug, Clone, Serialize)]
pub struct CellLinks {
    pub rule: usize,
    pub formula: String,
    pub kind: String,
    pub sources: Vec<(String, String, String)>,
    /// For dependents: the column the rule writes.
    #[serde(skip_serializing_if = "Option::is_none")]
    pub target: Option<(String, String, String)>,
}

pub fn links_for(set: &LinkSet, file: &str, table: &str, col: usize) -> Vec<CellLinks> {
    let mut out = Vec::new();
    for (ri, r) in set.rules.iter().enumerate() {
        let Some(info) = set.sheets.get(&r.sheet) else { continue };
        let Some(b) = &info.binding else { continue };
        if doc_key(&b.side, &b.file) != file.to_ascii_lowercase() || !b.table.eq_ignore_ascii_case(table) || b.field_of(r.col) != Some(col) {
            continue;
        }
        out.push(CellLinks { rule: ri, formula: set.readable(r), kind: r.kind.clone(), sources: sources(set, r, info), target: None });
    }
    out
}

/// The bound columns a rule reads: (file key, table, field, field index).
fn source_cols(set: &LinkSet, r: &Rule, info: &SheetInfo) -> Vec<(String, String, String, usize)> {
    let mut refs = Vec::new();
    if let Ok(e) = &r.expr {
        formula::refs(e, &mut refs);
    }
    let mut out: Vec<(String, String, String, usize)> = Vec::new();
    for c in &refs {
        let key = if c.sheet.is_empty() { r.sheet.clone() } else { format!("{}|{}", info.workbook, c.sheet) };
        let Some(s) = set.sheets.get(&key) else { continue };
        let Some(sb) = s.binding.as_ref() else { continue };
        let Some(f) = sb.field_of(c.col) else { continue };
        let item = (doc_key(&sb.side, &sb.file), sb.table.clone(), sb.fields.get(f).cloned().unwrap_or_default(), f);
        if !out.contains(&item) {
            out.push(item);
        }
    }
    out
}

fn sources(set: &LinkSet, r: &Rule, info: &SheetInfo) -> Vec<(String, String, String)> {
    source_cols(set, r, info).into_iter().map(|(a, b, c, _)| (a, b, c)).collect()
}

/// Rules that read (file, table, col) — the cells an edit here flows into.
pub fn dependents(set: &LinkSet, file: &str, table: &str, col: usize) -> Vec<CellLinks> {
    let file = file.to_ascii_lowercase();
    let mut out = Vec::new();
    for (ri, r) in set.rules.iter().enumerate() {
        let Some(info) = set.sheets.get(&r.sheet) else { continue };
        let Some(b) = &info.binding else { continue };
        let reads = source_cols(set, r, info).iter().any(|(f, t, _, c)| *f == file && t.eq_ignore_ascii_case(table) && *c == col);
        if !reads || b.field_of(r.col).is_none() {
            continue;
        }
        out.push(CellLinks {
            rule: ri,
            formula: set.readable(r),
            kind: r.kind.clone(),
            sources: sources(set, r, info),
            target: Some((doc_key(&b.side, &b.file), b.table.clone(), r.field.clone())),
        });
    }
    out
}

#[allow(dead_code)]
fn _row_ref_used(_: RowRef) {}
