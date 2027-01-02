//! One workbook sheet per item family, built from the three places an item
//! lives: the client table, the server script and the language file.
//!
//! The sheet follows the server's column order (the database convention) and
//! marks every column with where it is used:
//!
//!   C+S  the client column is computed from this server column (one value)
//!   S    server only: nothing in the client reads it
//!   C    client only: the client column no server column feeds
//!   N    language text (ND), joined by the client's description index
//!
//! Where a client cell disagrees with what the server column would give, the
//! server cell is highlighted and its note holds the client's value (drift).

use std::collections::HashMap;
use std::path::Path;

use rust_xlsxwriter::{Color, Format, FormatAlign, FormatBorder, Formula, Note, Workbook, Worksheet};

use crate::doc::{Document, Table};
use crate::codec::Kind;
use crate::links::{self, doc_key, Docs, LinkSet};

/// One language-text column: the client column that holds the text's row
/// number (None: the text row is the client row itself), the language table
/// and its text column. `header` names the sheet column.
pub struct TextCol<'a> {
    pub header: &'a str,
    pub client_col: Option<&'a str>,
    pub table: &'a str,
    pub col: &'a str,
}

pub struct Spec<'a> {
    pub client_file: &'a str,
    pub client_table: &'a str,
    pub server_file: &'a str,
    pub server_table: &'a str,
    /// Language file, its description table and column.
    pub desc: Option<(Option<&'a Document>, &'a str, &'a str)>,
    /// Client column holding the description's row number.
    pub desc_ref: &'a str,
    /// More text columns (quest titles, store greetings ...) and the language file they live in.
    pub texts: &'a [TextCol<'a>],
    pub nd: Option<&'a Document>,
    /// First client row of this table's rows and how many there are, when several server
    /// files share one client table (PlayerStat: four classes, 81 rows each).
    pub client_offset: usize,
    pub client_rows: Option<usize>,
}

#[derive(Default, Debug)]
pub struct Report {
    pub rows: usize,
    pub both: usize,
    pub server_only: usize,
    pub client_only: usize,
    pub text: usize,
    pub drift: usize,
    pub unmatched_sources: usize,
    /// Rows only the client or only the server has.
    pub unpaired: usize,
    /// Rows whose codes differ between the two sides at the same position.
    pub misaligned: usize,
    /// Columns written as Excel formulas, and the cells in them.
    pub formula_cols: usize,
    pub formula_cells: usize,
}

fn table<'a>(docs: &'a Docs, key: &str, name: &str) -> Result<&'a Table, String> {
    docs.get(key)
        .and_then(|d| d.tables.iter().find(|t| t.name.eq_ignore_ascii_case(name)))
        .ok_or_else(|| format!("{key} has no table {name}"))
}

struct Styles {
    text: Format,
    cs: Format,
    s: Format,
    c: Format,
    n: Format,
    ty: Format,
    head: Format,
    dim: Format,
    drift: Format,
    calc: Format,
}

fn badge(bg: u32, fg: u32) -> Format {
    Format::new().set_bold().set_font_color(Color::RGB(fg)).set_background_color(Color::RGB(bg)).set_align(FormatAlign::Center)
}


/// A derived column: an Excel formula template ("{R}" stands for the row)
/// and the rows where the data disagrees with it (those stay plain values).
struct Derived {
    template: String,
    off: std::collections::HashSet<usize>,
    note: String,
}

/// Sheet columns of every client-only and server column the sheet shows.
struct Layout {
    server: Vec<u16>,
    client: HashMap<usize, u16>,
}

fn letter(col: u16) -> String {
    rust_xlsxwriter::utility::column_number_to_name(col)
}

/// Rewrites a rule's `[sheet|col|r]` references into cells of this sheet.
/// None when a reference can't be placed (another table, a hex column) or
/// the formula would compare numbers with text differently from the engine:
/// cells here are text, so numbers go through NUMBERVALUE.
fn excel_formula(set: &LinkSet, ri: usize, spec: &Spec, m: &Mapping, lay: &Layout, client: &Table, server: &Table) -> Option<String> {
    let rule = &set.rules[ri];
    let wb = set.sheets.get(&rule.sheet).map(|s| s.workbook.as_str()).unwrap_or("");
    let mut out = String::from("=");
    let mut rest = rule.formula.trim_start_matches('=');
    let quoted = rest.contains('"');
    while let Some(st) = rest.find('[') {
        out.push_str(&rest[..st]);
        let en = rest[st..].find(']')?;
        let p: Vec<&str> = rest[st + 1..st + en].split('|').collect();
        if p.len() != 3 || p[2] != "r" || p[1].starts_with('$') {
            return None;
        }
        let key = if p[0].is_empty() { rule.sheet.clone() } else { format!("{wb}|{}", p[0]) };
        let b = set.sheets.get(&key)?.binding.as_ref()?;
        let f = b.field_of(p[1].parse().ok()?)?;
        let (col, kind) = if b.side == "server" && b.table.eq_ignore_ascii_case(spec.server_table) {
            (*lay.server.get(f)?, server.cols.get(f)?.ty.kind)
        } else if b.side == "client" && b.table.eq_ignore_ascii_case(spec.client_table) {
            match m.fed.get(&f).copied() {
                // A client hex field can't be read in Excel; the shared server cell
                // holds the same value as text, so the formula reads that.
                Some(sc) => {
                    let kind = if client.cols.get(f)?.ty.kind == Kind::Xeh { server.cols.get(sc)?.ty.kind } else { client.cols.get(f)?.ty.kind };
                    (*lay.server.get(sc)?, kind)
                }
                None => (*lay.client.get(&f)?, client.cols.get(f)?.ty.kind),
            }
        } else {
            return None;
        };
        let cell = format!("{}{{R}}", letter(col));
        if kind == Kind::Xeh {
            return None;
        }
        if kind.is_numeric() {
            if quoted {
                return None;
            }
            out.push_str(&format!("NUMBERVALUE({cell},\".\")"));
        } else {
            out.push_str(&cell);
        }
        rest = &rest[st + en + 1..];
    }
    out.push_str(rest);
    Some(out)
}

/// Client-only columns computed by a verified `expr` rule.
fn derived_columns(set: &LinkSet, docs: &Docs, spec: &Spec, m: &Mapping, lay: &Layout, client: &Table, server: &Table) -> HashMap<usize, Derived> {
    let mut out = HashMap::new();
    for &cc in &m.client_only {
        for l in links::links_for(set, &m.ck, &client.name, cc) {
            if l.kind != "expr" || !links::check(set, docs, l.rule, 0).is_some_and(|c| c.verified()) {
                continue;
            }
            let Some(template) = excel_formula(set, l.rule, spec, m, lay, client, server) else { continue };
            let off = links::derive_rule(set, docs, l.rule).into_iter().map(|(row, _, _)| row).collect();
            out.insert(cc, Derived { template, off, note: format!("Formula: {}", l.formula.replace("1decrypt.", "")) });
            break;
        }
    }
    out
}

fn header(ws: &mut Worksheet, st: &Styles, col: u16, scope: &str, ty: &str, name: &str) -> Result<(), String> {
    let f = match scope {
        "C+S" => &st.cs,
        "S" => &st.s,
        "C" => &st.c,
        _ => &st.n,
    };
    ws.write_string_with_format(0, col, scope, f).map_err(|e| e.to_string())?;
    ws.write_string_with_format(1, col, ty, &st.ty).map_err(|e| e.to_string())?;
    ws.write_string_with_format(2, col, name, &st.head).map_err(|e| e.to_string())?;
    ws.set_column_format(col, &st.text).map_err(|e| e.to_string())?;
    ws.set_column_width(col, (name.len().max(ty.len()) as f64 + 2.0).clamp(8.0, 40.0)).map_err(|e| e.to_string())?;
    Ok(())
}

/// Where each column of the sheet lives, shared by export and import.
struct Mapping {
    ck: String,
    sk: String,
    /// client column -> server column that feeds it
    fed: HashMap<usize, usize>,
    /// Every server column a client column's rules read (fed keeps only the first).
    multi: HashMap<usize, Vec<usize>>,
    server_scope: Vec<&'static str>,
    client_only: Vec<usize>,
    unmatched: usize,
    /// Rows present on both sides (the sheet's rows).
    paired: usize,
    /// Rows only one side has (left out of the sheet).
    unpaired: usize,
    /// Same row count but different codes at the same position.
    misaligned: usize,
}

/// The client keeps only the last two digits of an item code (an "a" marks the
/// hundreds that no longer fit: ikbba00 is ikbb100), so two codes name the
/// same item when their first four characters and last two agree.
/// The client writes a quest code as its bytes backwards in hex, with the
/// kind last: Q070020 on the server is 20000710 on the client.
fn quest_code(c: &str) -> Option<String> {
    let c = c.trim();
    (c.len() == 8 && c.ends_with("10") && c.bytes().all(|b| b.is_ascii_hexdigit()))
        .then(|| format!("Q{}{}{}", &c[4..6], &c[2..4], &c[0..2]))
}

fn same_code(a: &str, b: &str) -> bool {
    if a == b {
        return true;
    }
    if let Some(q) = quest_code(a) {
        return q == b.trim();
    }
    // Skills and forces: the client writes the server's hex code zero-padded to 8 digits in lower case.
    let hex = |x: &str| !x.is_empty() && x.bytes().all(|c| c.is_ascii_hexdigit());
    if hex(a.trim()) && hex(b.trim()) && a.trim().trim_start_matches('0').eq_ignore_ascii_case(b.trim().trim_start_matches('0')) {
        return true;
    }
    let (a, b) = (a.trim().as_bytes(), b.trim().as_bytes());
    a.len() >= 6 && b.len() >= 6 && a[..4] == b[..4] && a[a.len() - 2..] == b[b.len() - 2..]
}

fn mapping(set: &LinkSet, docs: &Docs, spec: &Spec) -> Result<Mapping, String> {
    let ck = doc_key("client", spec.client_file);
    let sk = doc_key("server", spec.server_file);
    let client = table(docs, &ck, spec.client_table)?;
    let server = table(docs, &sk, spec.server_table)?;
    let off = spec.client_offset;
    let ccount = client.count().saturating_sub(off);
    let ccount = spec.client_rows.map_or(ccount, |n| n.min(ccount));
    let paired = ccount.min(server.count());
    let unpaired = ccount.max(server.count()) - paired;
    // The "Code" column ties a client row to its server row. With the same
    // row count a few moved codes are only reported; with different counts
    // every shared row must agree, since the extras are left out.
    // (Character's own Code is a packed number; its readable code is the "Code#2" text beside it.)
    let (cc, sc) = (
        client.cols.iter().position(|c| c.name == "Code" || c.name == "QCode").map(|i| {
            match client.cols.iter().position(|c| c.name == "Code#2") {
                Some(j) if client.cols[i].ty.label == "ccode" => j,
                _ => i,
            }
        }),
        server.cols.iter().position(|c| c.name == "Code"),
    );
    let mut misaligned = 0;
    if let (Some(cc), Some(sc)) = (cc, sc) {
        let (mut a, mut b) = (String::new(), String::new());
        let mut first_bad: Option<(usize, String, String)> = None;
        for r in 0..paired {
            a.clear();
            b.clear();
            client.cell_text(r + off, cc, &mut a);
            server.cell_text(r, sc, &mut b);
            if !same_code(&a, &b) {
                misaligned += 1;
                if first_bad.is_none() {
                    first_bad = Some((r, a.clone(), b.clone()));
                }
            }
        }
        // A few odd rows are normal (placeholders, renamed prefixes); a table
        // whose rows mostly disagree is not the same list on both sides.
        if let Some((r, a, b)) = first_bad.filter(|_| unpaired > 0 && misaligned * 50 > paired) {
            return Err(format!(
                "{} has {} rows on the client and {} on the server, and {misaligned} of the shared rows have different codes (first: row {} {a} vs {b}), so rows can't be paired by position",
                spec.client_table, ccount, server.count(), r + 1
            ));
        }
    } else if unpaired > 0 {
        return Err(format!("{} has {} rows on the client and {} on the server", spec.client_table, ccount, server.count()));
    }
    let mut fed: HashMap<usize, usize> = HashMap::new();
    let mut multi: HashMap<usize, Vec<usize>> = HashMap::new();
    let mut client_fed = vec![false; client.cols.len()];
    let mut unmatched = 0;
    for (cc, fed_flag) in client_fed.iter_mut().enumerate() {
        for link in links::links_for(set, &ck, &client.name, cc) {
            if link.kind == "const" {
                continue;
            }
            for (f, t, field) in &link.sources {
                if *f != sk || !t.eq_ignore_ascii_case(&server.name) {
                    continue;
                }
                match server.cols.iter().position(|c| c.name.eq_ignore_ascii_case(field)) {
                    Some(sc) => {
                        *fed_flag = true;
                        fed.entry(cc).or_insert(sc);
                        let v = multi.entry(cc).or_default();
                        if !v.contains(&sc) {
                            v.push(sc);
                        }
                    }
                    None => unmatched += 1,
                }
            }
        }
    }
    let mut server_scope = vec!["S"; server.cols.len()];
    for &sc in multi.values().flatten() {
        server_scope[sc] = "C+S";
    }
    // Client columns nothing on the server feeds. The description index is
    // replaced by the text it points at.
    let client_only: Vec<usize> = (0..client.cols.len())
        .filter(|&c| !client_fed[c] && !client.cols[c].name.eq_ignore_ascii_case(spec.desc_ref))
        .collect();
    Ok(Mapping { ck, sk, fed, multi, server_scope, client_only, unmatched, paired, unpaired, misaligned })
}

pub fn write(set: &LinkSet, docs: &Docs, spec: &Spec, path: &Path) -> Result<Report, String> {
    write_book(set, &[(docs, spec)], path).map(|mut v| v.remove(0))
}

/// One workbook with a sheet per (documents, spec) pair, in order.
pub fn write_book(set: &LinkSet, items: &[(&Docs, &Spec)], path: &Path) -> Result<Vec<Report>, String> {
    let mut wb = Workbook::new();
    let mut out = Vec::new();
    for (docs, spec) in items {
        out.push(write_sheet(&mut wb, set, docs, spec)?);
    }
    wb.save(path).map_err(|e| format!("can't write {}: {e}", path.display()))?;
    Ok(out)
}

fn write_sheet(wb: &mut Workbook, set: &LinkSet, docs: &Docs, spec: &Spec) -> Result<Report, String> {
    let m = mapping(set, docs, spec)?;
    let (ck, client_only, server_scope, fed) = (&m.ck, &m.client_only, &m.server_scope, &m.fed);
    let client = table(docs, ck, spec.client_table)?;
    let server = table(docs, &m.sk, spec.server_table)?;
    let mut rep = Report { rows: m.paired, unpaired: m.unpaired, misaligned: m.misaligned, unmatched_sources: m.unmatched, ..Report::default() };

    // Cells where the client differs from what the server gives.
    let mut drift: HashMap<(usize, usize), String> = HashMap::new();
    let off = spec.client_offset;
    for (row, cc, _want) in links::derive(set, docs, ck, &client.name) {
        if row < off || row - off >= m.paired {
            continue;
        }
        if let Some(&sc) = fed.get(&cc) {
            let mut have = String::new();
            client.cell_text(row, cc, &mut have);
            drift.insert((row - off, sc), format!("client: {have}"));
        }
    }
    rep.drift = drift.len();

    let lay = Layout {
        server: (0..server.cols.len() as u16).collect(),
        client: client_only.iter().enumerate().map(|(i, &c)| (c, server.cols.len() as u16 + i as u16)).collect(),
    };
    let derived = derived_columns(set, docs, spec, &m, &lay, client, server);
    // ToolTip is "t" + Code in every sheet the database ever had.
    let tip = server.cols.iter().position(|c| c.name.eq_ignore_ascii_case("ToolTip"));
    let code = server.cols.iter().position(|c| c.name == "Code");
    let tip_off: Option<std::collections::HashSet<usize>> = match (tip, code) {
        (Some(t), Some(c)) if !server.cols[t].ty.kind.is_numeric() && !server.cols[c].ty.kind.is_numeric() => {
            let (mut a, mut b) = (String::new(), String::new());
            let off: std::collections::HashSet<usize> = (0..m.paired)
                .filter(|&r| {
                    a.clear();
                    b.clear();
                    server.cell_text(r, t, &mut a);
                    server.cell_text(r, c, &mut b);
                    a != format!("t{b}")
                })
                .collect();
            (off.len() * 50 <= m.paired).then_some(off)
        }
        _ => None,
    };

    let st = Styles {
        text: Format::new().set_num_format("@"),
        cs: badge(0x00A99D, 0x06080B),
        s: badge(0x3A4250, 0xE6EAF0),
        c: badge(0x7C5CFF, 0xFFFFFF),
        n: badge(0xC9A227, 0x06080B),
        ty: Format::new().set_num_format("@").set_font_color("#7C5CFF").set_italic(),
        head: Format::new().set_num_format("@").set_bold().set_background_color("#EDEAFF").set_border_bottom(FormatBorder::Thin),
        dim: Format::new().set_num_format("@").set_font_color("#8A93A0"),
        drift: Format::new().set_num_format("@").set_background_color("#FFE9A8"),
        calc: Format::new().set_font_color("#8A93A0").set_italic(),
    };

    let ws = wb.add_worksheet();
    ws.set_name(spec.server_table).map_err(|e| e.to_string())?;
    let mut col = 0u16;
    let mut buf = String::new();

    for (sc, c) in server.cols.iter().enumerate() {
        header(ws, &st, col, server_scope[sc], &c.ty.label, &c.name)?;
        if tip_off.is_some() && tip == Some(sc) {
            rep.formula_cols += 1;
            ws.insert_note(2, col, &Note::new("Formula: \"t\" & Code. Rows that differ from it in the data stay plain values.")).map_err(|e| e.to_string())?;
        }
        if server_scope[sc] == "C+S" {
            rep.both += 1;
        } else {
            rep.server_only += 1;
        }
        for r in 0..m.paired {
            buf.clear();
            server.cell_text(r, sc, &mut buf);
            let row = (r + 3) as u32;
            if let (Some(off), Some(t), Some(c)) = (&tip_off, tip, code) {
                if sc == t && !off.contains(&r) {
                    let f = Formula::new(format!("=\"t\"&{}{}", letter(c as u16), r + 4)).set_result(buf.as_str());
                    ws.write_formula(row, col, f).map_err(|e| e.to_string())?;
                    rep.formula_cells += 1;
                    continue;
                }
            }
            if let Some(note) = drift.get(&(r, sc)) {
                ws.write_string_with_format(row, col, &buf, &st.drift).map_err(|e| e.to_string())?;
                ws.insert_note(row, col, &Note::new(note)).map_err(|e| e.to_string())?;
            } else if !buf.is_empty() {
                ws.write_string(row, col, &buf).map_err(|e| e.to_string())?;
            }
        }
        col += 1;
    }
    for &cc in client_only {
        let c = &client.cols[cc];
        header(ws, &st, col, "C", &c.ty.label, &c.name)?;
        rep.client_only += 1;
        let d = derived.get(&cc);
        if let Some(d) = d {
            rep.formula_cols += 1;
            ws.insert_note(2, col, &Note::new(d.note.as_str())).map_err(|e| e.to_string())?;
        }
        for r in 0..m.paired {
            buf.clear();
            client.cell_text(r + off, cc, &mut buf);
            match d {
                Some(d) if !d.off.contains(&r) => {
                    let f = Formula::new(d.template.replace("{R}", &(r + 4).to_string())).set_result(buf.as_str());
                    ws.write_formula_with_format((r + 3) as u32, col, f, &st.calc).map_err(|e| e.to_string())?;
                    rep.formula_cells += 1;
                }
                Some(_) => {
                    ws.write_string_with_format((r + 3) as u32, col, &buf, &st.drift).map_err(|e| e.to_string())?;
                    ws.insert_note((r + 3) as u32, col, &Note::new("The formula would give a different value; the data says this.")).map_err(|e| e.to_string())?;
                }
                None if !buf.is_empty() => {
                    ws.write_string_with_format((r + 3) as u32, col, &buf, &st.dim).map_err(|e| e.to_string())?;
                }
                None => {}
            }
        }
        col += 1;
    }
    if let Some((Some(nd), tname, cname)) = spec.desc {
        let t = nd.tables.iter().find(|t| t.name.eq_ignore_ascii_case(tname)).ok_or_else(|| format!("no language table {tname}"))?;
        let dc = t.cols.iter().position(|c| c.name.eq_ignore_ascii_case(cname)).ok_or_else(|| format!("no column {cname}"))?;
        let rc = client
            .cols
            .iter()
            .position(|c| c.name.eq_ignore_ascii_case(spec.desc_ref))
            .ok_or_else(|| format!("no column {}", spec.desc_ref))?;
        header(ws, &st, col, "N", "text", &format!("{cname}_en-ph"))?;
        rep.text += 1;
        for r in 0..m.paired {
            buf.clear();
            client.cell_text(r + off, rc, &mut buf);
            if let Ok(i) = buf.trim().parse::<usize>() {
                if i < t.count() {
                    buf.clear();
                    t.cell_text(i, dc, &mut buf);
                    if !buf.is_empty() {
                        ws.write_string((r + 3) as u32, col, &buf).map_err(|e| e.to_string())?;
                    }
                }
            }
        }
        col += 1;
    }
    for tc in spec.texts {
        let Some(nd) = spec.nd else { break };
        let Some(t) = nd.tables.iter().find(|t| t.name.eq_ignore_ascii_case(tc.table)) else { continue };
        let Some(dc) = t.cols.iter().position(|c| c.name.eq_ignore_ascii_case(tc.col)) else { continue };
        let rc = match tc.client_col {
            Some(n) => match client.cols.iter().position(|c| c.name.eq_ignore_ascii_case(n)) {
                Some(rc) => Some(rc),
                None => continue,
            },
            None => None,
        };
        header(ws, &st, col, "N", "text", tc.header)?;
        rep.text += 1;
        for r in 0..m.paired {
            let i = match rc {
                Some(rc) => {
                    buf.clear();
                    client.cell_text(r + off, rc, &mut buf);
                    buf.trim().parse::<usize>().ok()
                }
                None => Some(r),
            };
            if let Some(i) = i.filter(|&i| i < t.count()) {
                buf.clear();
                t.cell_text(i, dc, &mut buf);
                if !buf.is_empty() {
                    ws.write_string((r + 3) as u32, col, &buf).map_err(|e| e.to_string())?;
                }
            }
        }
        col += 1;
    }
    ws.write_string_with_format(1, col, "END", &st.ty).map_err(|e| e.to_string())?;
    ws.set_freeze_panes(3, 1).map_err(|e| e.to_string())?;
    Ok(rep)
}

// ── Import ──────────────────────────────────────────────────────────────

#[derive(Debug, Clone, serde::Serialize)]
pub struct Change {
    /// Sheet row (1-based, as Excel shows it).
    pub row: usize,
    /// First server column of the row (the item code), to recognise it.
    pub id: String,
    /// "S", "C+S", "C" or "N".
    pub scope: String,
    pub column: String,
    pub old: String,
    pub new: String,
}

#[derive(Default, Debug)]
pub struct ImportReport {
    /// Every cell the import would change (or changed), for the review screen.
    pub changes: Vec<Change>,
    /// Cells changed on the server table (columns marked S or C+S).
    pub server_cells: usize,
    /// Cells changed in client-only columns (C).
    pub client_cells: usize,
    /// Description texts changed in the language file (N).
    pub text_cells: usize,
    /// Client cells recomputed from an edited server cell.
    pub synced_cells: usize,
    pub unchanged: usize,
    pub errors: Vec<String>,
    /// False for a dry run, or when anything failed validation.
    pub applied: bool,
    /// Items in the sheet that the files don't have yet (appended at the end).
    pub added: Vec<RowOp>,
    /// Items in the files that the sheet no longer lists.
    pub removed: Vec<RowOp>,
    /// True when those removals are (or were) carried out.
    pub deleting: bool,
}

#[derive(Debug, Clone, serde::Serialize)]
pub struct RowOp {
    pub row: usize,
    pub id: String,
    pub name: String,
}

enum Target {
    Server(usize),
    Client(usize),
    Text,
    /// Index into `Spec::texts`.
    Extra(usize),
}

fn data_text(d: &calamine::Data) -> String {
    use calamine::Data;
    match d {
        Data::Empty => String::new(),
        Data::String(s) => s.clone(),
        Data::Float(f) if f.fract() == 0.0 && f.abs() < 1e15 => format!("{}", *f as i64),
        Data::Float(f) => f.to_string(),
        Data::Int(i) => i.to_string(),
        Data::Bool(b) => (*b as u8).to_string(),
        other => other.to_string(),
    }
}

/// Same text, or the same number once both are narrowed to a float32 (the
/// workbook shows floats in their shortest form).
fn same(cur: &str, new: &str) -> bool {
    let (a, b) = (cur.trim(), new.trim());
    // A line break may come back from a spreadsheet as CR LF; that is not an edit.
    if a == b || (a.contains('\r') || b.contains('\r')) && a.replace('\r', "") == b.replace('\r', "") {
        return true;
    }
    match (a.parse::<f64>(), b.parse::<f64>()) {
        (Ok(x), Ok(y)) => x as f32 == y as f32,
        _ => false,
    }
}

const MAX_ERRORS: usize = 60;
const MAX_CHANGES: usize = 20_000;

/// Reads a workbook written by `write`, checks every changed cell against its
/// column's type and, if all are fine and `apply` is set, writes the changes
/// into the documents (one undo step per document). Nothing is applied when
/// any cell fails. Rows are matched by position, so the sheet must keep its
/// row count; adding or removing items stays in the editor.
#[allow(clippy::too_many_arguments)]
pub fn import(
    set: &LinkSet,
    client: &mut Document,
    server: &mut Document,
    mut nd: Option<&mut Document>,
    spec: &Spec,
    path: &Path,
    apply: bool,
    allow_delete: bool,
) -> Result<ImportReport, String> {
    use calamine::{open_workbook_auto, Reader};
    let mut rep = ImportReport::default();

    let (m, ti_c, ti_s) = {
        let mut docs: HashMap<String, &Document> = HashMap::new();
        docs.insert(doc_key("client", spec.client_file), &*client);
        docs.insert(doc_key("server", spec.server_file), &*server);
        let m = mapping(set, &docs, spec)?;
        let find = |d: &Document, n: &str| d.tables.iter().position(|t| t.name.eq_ignore_ascii_case(n));
        (m, find(client, spec.client_table), find(server, spec.server_table))
    };
    let (ti_c, ti_s) = (ti_c.ok_or("client table missing")?, ti_s.ok_or("server table missing")?);

    let mut wb = open_workbook_auto(path).map_err(|e| format!("can't open {}: {e}", path.display()))?;
    let range = wb.worksheet_range(spec.server_table).or_else(|_| {
        let first = wb.sheet_names().first().cloned().ok_or("the workbook has no sheet")?;
        wb.worksheet_range(&first).map_err(|e| e.to_string())
    })?;
    let rows: Vec<&[calamine::Data]> = range.rows().collect();
    // A formula without a stored result (a sheet saved by a tool that doesn't
    // calculate) says nothing about the value: leave that cell alone.
    let first_sheet = wb.sheet_names().first().cloned().unwrap_or_default();
    let sheet_name = if wb.sheet_names().iter().any(|n| n.eq_ignore_ascii_case(spec.server_table)) { spec.server_table.to_string() } else { first_sheet };
    let formulas = wb.worksheet_formula(&sheet_name).ok();
    let origin = range.start().unwrap_or((0, 0));
    let has_formula = |r: usize, j: usize| -> bool {
        formulas.as_ref().and_then(|f| f.get_value((origin.0 + r as u32, origin.1 + j as u32))).is_some_and(|s| !s.is_empty())
    };
    if rows.len() < 3 {
        return Err("the sheet needs the three header rows (scope, type, name)".into());
    }

    // Header → target column.
    let mut targets: Vec<Option<Target>> = Vec::new();
    let mut seen_desc = false;
    for (j, name) in rows[2].iter().enumerate() {
        let name = data_text(name);
        let scope = rows[0].get(j).map(data_text).unwrap_or_default();
        if name.is_empty() {
            targets.push(None);
            continue;
        }
        let t = match scope.as_str() {
            "S" | "C+S" => server.tables[ti_s].cols.iter().position(|c| c.name.eq_ignore_ascii_case(&name)).map(|c| {
                if m.server_scope[c] != scope { Err(format!("column {name} is marked {scope} but is {} here", m.server_scope[c])) } else { Ok(Target::Server(c)) }
            }),
            "C" => client.tables[ti_c].cols.iter().position(|c| c.name.eq_ignore_ascii_case(&name)).map(|c| Ok(Target::Client(c))),
            "N" => Some(Ok(match spec.texts.iter().position(|t| t.header == name) {
                Some(k) => Target::Extra(k),
                None => Target::Text,
            })),
            _ => None,
        };
        match t {
            Some(Ok(t)) => {
                seen_desc |= matches!(t, Target::Text);
                targets.push(Some(t));
            }
            Some(Err(e)) => {
                rep.errors.push(e);
                targets.push(None);
            }
            None => {
                rep.errors.push(format!("column {name} ({scope}) isn't in {}", spec.server_table));
                targets.push(None);
            }
        }
    }
    if !rep.errors.is_empty() {
        return Ok(rep);
    }

    // Description text lives in the language file, found through the client's index.
    let text_slot = match (&nd, spec.desc) {
        (Some(d), Some((_, tname, cname))) if seen_desc => {
            let ti = d.tables.iter().position(|t| t.name.eq_ignore_ascii_case(tname));
            let ci = ti.and_then(|ti| d.tables[ti].cols.iter().position(|c| c.name.eq_ignore_ascii_case(cname)));
            let rc = client.tables[ti_c].cols.iter().position(|c| c.name.eq_ignore_ascii_case(spec.desc_ref));
            ti.zip(ci).zip(rc).map(|((a, b), c)| (a, b, c))
        }
        _ => None,
    };

    // Where each extra text column lives: (language table, text column, client column holding the row).
    let extra_slots: Vec<Option<(usize, usize, Option<usize>)>> = spec
        .texts
        .iter()
        .map(|tc| {
            let d = nd.as_ref()?;
            let ti = d.tables.iter().position(|t| t.name.eq_ignore_ascii_case(tc.table))?;
            let ci = d.tables[ti].cols.iter().position(|c| c.name.eq_ignore_ascii_case(tc.col))?;
            let rc = match tc.client_col {
                Some(n) => Some(client.tables[ti_c].cols.iter().position(|c| c.name.eq_ignore_ascii_case(n))?),
                None => None,
            };
            Some((ti, ci, rc))
        })
        .collect();

    // Which file row each sheet row is. A sheet that keeps its order is read by
    // position (so a code can be edited); a sorted or edited list is matched by
    // code, which is also how new and missing items show up.
    let code_j = targets.iter().position(|t| matches!(t, Some(Target::Server(0))));
    let sheet_code = |si: usize| code_j.and_then(|j| rows[si].get(j)).map(data_text).unwrap_or_default().trim().to_string();
    let name_col = server.tables[ti_s].cols.iter().position(|c| c.name.eq_ignore_ascii_case("Name"));
    let name_j = targets.iter().position(|t| matches!((t, name_col), (Some(Target::Server(c)), Some(n)) if *c == n));
    let (existing, file_codes): (std::collections::HashSet<String>, Vec<String>) = {
        let st = &server.tables[ti_s];
        let mut b = String::new();
        let all: Vec<String> = (0..st.count())
            .map(|r| {
                b.clear();
                st.cell_text(r, 0, &mut b);
                b.trim().to_string()
            })
            .collect();
        (all.iter().cloned().collect(), all)
    };
    let sheet_n = rows.len() - 3;
    let by_position = sheet_n == m.paired && (code_j.is_none() || (0..m.paired).filter(|&r| sheet_code(r + 3) == file_codes[r]).count() * 10 >= m.paired * 9);
    if !by_position && code_j.is_none() {
        return Err(format!(
            "the sheet has {sheet_n} data rows but {} has {}; without the item code column rows can't be matched",
            spec.server_table, m.paired
        ));
    }
    let mut pairs: Vec<(usize, usize)> = Vec::new(); // (index in rows, file row)
    let mut added: Vec<usize> = Vec::new(); // indices in rows
    let mut removed: Vec<usize> = Vec::new(); // file rows
    if by_position {
        pairs = (0..m.paired).map(|r| (r + 3, r)).collect();
    } else {
        let mut free: HashMap<&str, std::collections::VecDeque<usize>> = HashMap::new();
        for (r, code) in file_codes.iter().enumerate().take(m.paired) {
            free.entry(code.as_str()).or_default().push_back(r);
        }
        let mut used = vec![false; m.paired];
        for (si, row) in rows.iter().enumerate().skip(3) {
            if row.iter().all(|c| data_text(c).trim().is_empty()) {
                continue;
            }
            // Several rows can share a code; the one whose cells agree most is it.
            let pick = free.get_mut(sheet_code(si).as_str()).and_then(|q| {
                if q.len() < 2 {
                    return q.pop_front();
                }
                let st = &server.tables[ti_s];
                let diff = |r: usize| {
                    targets
                        .iter()
                        .enumerate()
                        .filter(|(j, t)| {
                            let Some(Target::Server(c)) = t else { return false };
                            let mut x = String::new();
                            st.cell_text(r, *c, &mut x);
                            !same(&x, &row.get(*j).map(data_text).unwrap_or_default())
                        })
                        .count()
                };
                let best = (0..q.len()).min_by_key(|&k| diff(q[k]))?;
                q.remove(best)
            });
            match pick {
                Some(r) => {
                    used[r] = true;
                    pairs.push((si, r));
                }
                None => added.push(si),
            }
        }
        removed = (0..m.paired).filter(|&r| !used[r]).collect();
        if m.paired > 20 && pairs.len() * 2 < m.paired {
            return Err(format!("fewer than half of the codes in the sheet are in {}; is this the right workbook?", spec.server_table));
        }
    }
    if (!added.is_empty() || !removed.is_empty()) && (m.unpaired > 0 || spec.client_rows.is_some()) {
        return Err(format!(
            "{} has {} rows on only one side (client or server), so items can't be added or removed through the workbook",
            spec.server_table, m.unpaired
        ));
    }
    if allow_delete && removed.len() * 2 > m.paired {
        return Err(format!(
            "{} of {} items are missing from the sheet; that looks like a partial sheet, so nothing is deleted",
            removed.len(), m.paired
        ));
    }

    // Changed cells: (kind, row, col, text). Kind 0 server, 1 client, 2 text.
    let mut edits: Vec<(u8, usize, usize, String)> = Vec::new();
    let mut changes: Vec<Change> = Vec::new();
    let mut buf = String::new();
    for &(si, r) in &pairs {
        let row = rows[si];
        for (j, target) in targets.iter().enumerate() {
            let Some(target) = target else { continue };
            let new = row.get(j).map(data_text).unwrap_or_default();
            if new.is_empty() && has_formula(si, j) {
                continue;
            }
            let (table, col, kind, trow) = match target {
                Target::Server(c) => (&server.tables[ti_s], *c, 0u8, r),
                Target::Client(c) => (&client.tables[ti_c], *c, 1u8, r + spec.client_offset),
                Target::Text => {
                    let Some((ti, ci, rc)) = text_slot else { continue };
                    let nd = nd.as_ref().unwrap();
                    buf.clear();
                    client.tables[ti_c].cell_text(r + spec.client_offset, rc, &mut buf);
                    let Ok(i) = buf.trim().parse::<usize>() else { continue };
                    if i >= nd.tables[ti].count() {
                        continue;
                    }
                    (&nd.tables[ti], ci, 2u8, i)
                }
                Target::Extra(k) => {
                    let Some((ti, ci, rc)) = extra_slots[*k] else { continue };
                    let Some(nd) = nd.as_ref() else { continue };
                    let i = match rc {
                        Some(rc) => {
                            buf.clear();
                            client.tables[ti_c].cell_text(r + spec.client_offset, rc, &mut buf);
                            match buf.trim().parse::<usize>() {
                                Ok(i) => i,
                                Err(_) => continue,
                            }
                        }
                        None => r + spec.client_offset,
                    };
                    if i >= nd.tables[ti].count() {
                        continue;
                    }
                    (&nd.tables[ti], ci, 3 + *k as u8, i)
                }
            };
            buf.clear();
            table.cell_text(trow, col, &mut buf);
            if same(&buf, &new) {
                rep.unchanged += 1;
                continue;
            }
            if let Err(e) = table.validate_cell(col, &new) {
                if rep.errors.len() < MAX_ERRORS {
                    rep.errors.push(format!("row {} {}: {e}", si + 1, table.cols[col].name));
                }
                continue;
            }
            if changes.len() < MAX_CHANGES {
                buf.clear();
                server.tables[ti_s].cell_text(r, 0, &mut buf);
                let scope = match target {
                    Target::Server(c) => m.server_scope[*c],
                    Target::Client(_) => "C",
                    Target::Text | Target::Extra(_) => "N",
                };
                let mut old = String::new();
                table.cell_text(trow, col, &mut old);
                changes.push(Change { row: si + 1, id: buf.clone(), scope: scope.to_string(), column: match target { Target::Extra(k) => spec.texts[*k].header.trim_end_matches("_en-ph").to_string(), _ => table.cols[col].name.clone() }, old, new: new.clone() });
            }
            edits.push((kind, trow, col, new));
        }
    }
    // Several quests can share one text row; two different texts for it cannot both win.
    {
        let mut seen: HashMap<(u8, usize, usize), &str> = HashMap::new();
        for e in edits.iter().filter(|e| e.0 >= 2) {
            if let Some(prev) = seen.insert((e.0, e.1, e.2), e.3.as_str()) {
                if prev != e.3 && rep.errors.len() < MAX_ERRORS {
                    rep.errors.push(format!("text row {} is shared by several rows of the sheet and they disagree about it", e.1));
                }
            }
        }
    }
    // New items: every cell must be valid for its column before anything is written.
    let mut new_codes: std::collections::HashSet<String> = std::collections::HashSet::new();
    for &si in &added {
        let code = sheet_code(si);
        if code.is_empty() {
            rep.errors.push(format!("row {}: a new item needs a code", si + 1));
        } else if existing.contains(&code) || !new_codes.insert(code.clone()) {
            rep.errors.push(format!("row {}: the code {code} is already used by another item", si + 1));
        }
        for (j, target) in targets.iter().enumerate() {
            let v = rows[si].get(j).map(data_text).unwrap_or_default();
            if v.trim().is_empty() {
                continue;
            }
            if matches!(target, Some(Target::Extra(_))) {
                rep.errors.push(format!("row {}: text for a new row is not supported in {} yet; leave the N columns empty", si + 1, spec.server_table));
                continue;
            }
            let checked = match target {
                Some(Target::Server(c)) => Some((&server.tables[ti_s], *c)),
                Some(Target::Client(c)) => Some((&client.tables[ti_c], *c)),
                _ => None,
            };
            if let Some((t, c)) = checked {
                if let Err(e) = t.validate_cell(c, &v) {
                    if rep.errors.len() < MAX_ERRORS {
                        rep.errors.push(format!("row {} {}: {e}", si + 1, t.cols[c].name));
                    }
                }
            }
        }
        let name = name_j.and_then(|j| rows[si].get(j)).map(data_text).unwrap_or_default();
        rep.added.push(RowOp { row: si + 1, id: code, name });
    }
    for &r in &removed {
        let mut name = String::new();
        if let Some(n) = name_col {
            server.tables[ti_s].cell_text(r, n, &mut name);
        }
        rep.removed.push(RowOp { row: r + 4, id: file_codes[r].clone(), name });
    }
    rep.deleting = allow_delete && !removed.is_empty();
    if !rep.errors.is_empty() {
        return Ok(rep);
    }
    rep.server_cells = edits.iter().filter(|e| e.0 == 0).count();
    rep.client_cells = edits.iter().filter(|e| e.0 == 1).count();
    rep.text_cells = edits.iter().filter(|e| e.0 >= 2).count();
    rep.changes = changes;
    if !apply {
        return Ok(rep);
    }

    // One undo step per file for the whole import.
    let n_before = server.tables[ti_s].count();
    let names_ti = nd
        .as_deref()
        .and_then(|d| d.tables.iter().position(|t| t.name.eq_ignore_ascii_case(&format!("{} Names", spec.server_table))).filter(|&ti| d.tables[ti].count() == n_before));
    server.begin_batch("Import workbook");
    client.begin_batch("Import workbook");
    if let Some(d) = nd.as_deref_mut() {
        d.begin_batch("Import workbook");
    }

    // Apply: server first, then what the client takes from it.
    if rep.server_cells > 0 {
        server.begin_batch("Import workbook");
        for e in edits.iter().filter(|e| e.0 == 0) {
            server.set_cell(ti_s, e.1, e.2, &e.3)?;
        }
        server.end_batch();
    }
    let touched: std::collections::HashSet<(usize, usize)> = edits.iter().filter(|e| e.0 == 0).map(|e| (e.1, e.2)).collect();
    let synced = if touched.is_empty() {
        Vec::new()
    } else {
        let mut docs: HashMap<String, &Document> = HashMap::new();
        docs.insert(doc_key("client", spec.client_file), &*client);
        docs.insert(doc_key("server", spec.server_file), &*server);
        let ct = client.tables[ti_c].name.clone();
        links::derive(set, &docs, &m.ck, &ct)
            .into_iter()
            .filter(|(row, cc, _)| *row >= spec.client_offset && m.multi.get(cc).is_some_and(|scs| scs.iter().any(|sc| touched.contains(&(*row - spec.client_offset, *sc)))))
            .collect::<Vec<_>>()
    };
    if !synced.is_empty() || rep.client_cells > 0 {
        client.begin_batch("Import workbook");
        for e in edits.iter().filter(|e| e.0 == 1) {
            client.set_cell(ti_c, e.1, e.2, &e.3)?;
        }
        for (row, cc, val) in &synced {
            client.set_cell(ti_c, *row, *cc, val)?;
        }
        client.end_batch();
    }
    rep.synced_cells = synced.len();
    if rep.text_cells > 0 {
        if let Some(d) = nd.as_deref_mut() {
            d.begin_batch("Import workbook");
            for e in edits.iter().filter(|e| e.0 >= 2) {
                let ti = if e.0 == 2 { text_slot.map(|s| s.0) } else { extra_slots[e.0 as usize - 3].map(|s| s.0) };
                if let Some(ti) = ti {
                    d.set_cell(ti, e.1, e.2, &e.3)?;
                }
            }
            d.end_batch();
        }
    }

    // Items missing from the sheet go first (highest row first), then new ones
    // are appended at the end of every file so client and server indices stay equal.
    if rep.deleting {
        for &r in removed.iter().rev() {
            server.delete_rows(ti_s, r, 1)?;
            client.delete_rows(ti_c, r, 1)?;
            if let (Some(d), Some(ti)) = (nd.as_deref_mut(), names_ti) {
                d.delete_rows(ti, r, 1)?;
            }
        }
    }
    if !added.is_empty() {
        let (sbase, cbase) = (server.tables[ti_s].count(), client.tables[ti_c].count());
        for (k, &si) in added.iter().enumerate() {
            server.insert_rows(ti_s, sbase + k, 1, None)?;
            client.insert_rows(ti_c, cbase + k, 1, None)?;
            for (j, target) in targets.iter().enumerate() {
                let v = rows[si].get(j).map(data_text).unwrap_or_default();
                if let (Some(Target::Server(c)), false) = (target, v.trim().is_empty()) {
                    server.set_cell(ti_s, sbase + k, *c, &v)?;
                }
            }
            if let (Some(d), Some(ti)) = (nd.as_deref_mut(), names_ti) {
                let at = d.tables[ti].count();
                d.insert_rows(ti, at, 1, None)?;
                let name = name_j.and_then(|j| rows[si].get(j)).map(data_text).unwrap_or_default();
                if !name.is_empty() {
                    d.set_cell(ti, at, 0, &name)?;
                }
            }
        }
        // What the client takes from the new server rows.
        let derived = {
            let mut docs: HashMap<String, &Document> = HashMap::new();
            docs.insert(doc_key("client", spec.client_file), &*client);
            docs.insert(doc_key("server", spec.server_file), &*server);
            let ct = client.tables[ti_c].name.clone();
            links::derive(set, &docs, &m.ck, &ct).into_iter().filter(|(row, _, _)| *row >= cbase).collect::<Vec<_>>()
        };
        for (row, cc, val) in &derived {
            client.set_cell(ti_c, *row, *cc, val)?;
        }
        rep.synced_cells += derived.len();
        for (k, &si) in added.iter().enumerate() {
            for (j, target) in targets.iter().enumerate() {
                let v = rows[si].get(j).map(data_text).unwrap_or_default();
                if let (Some(Target::Client(c)), false) = (target, v.trim().is_empty()) {
                    client.set_cell(ti_c, cbase + k, *c, &v)?;
                }
            }
            // Description text: a new row in the language file, or "none" (-1).
            if let Some((ti, ci, rc)) = text_slot {
                let text = targets.iter().position(|t| matches!(t, Some(Target::Text))).and_then(|j| rows[si].get(j)).map(data_text).unwrap_or_default();
                match nd.as_deref_mut() {
                    Some(d) if !text.trim().is_empty() => {
                        let idx = d.tables[ti].count();
                        d.insert_rows(ti, idx, 1, None)?;
                        if let Some(ic) = d.tables[ti].cols.iter().position(|c| c.name.eq_ignore_ascii_case("Index")) {
                            d.set_cell(ti, idx, ic, &idx.to_string())?;
                        }
                        d.set_cell(ti, idx, ci, &text)?;
                        client.set_cell(ti_c, cbase + k, rc, &idx.to_string())?;
                        rep.text_cells += 1;
                    }
                    _ => {
                        client.set_cell(ti_c, cbase + k, rc, "-1")?;
                    }
                }
            }
        }
    }
    server.end_batch();
    client.end_batch();
    if let Some(d) = nd {
        d.end_batch();
    }
    rep.applied = true;
    Ok(rep)
}
