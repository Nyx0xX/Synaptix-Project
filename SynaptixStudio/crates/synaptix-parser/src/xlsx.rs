//! Excel as an adapter, not a source of truth.
//!
//! Export writes every value as a text cell inside text-formatted columns, so
//! Excel never gets the chance to turn "00123" into 123 or 1234567890123456
//! into 1.23457E+15. Import validates every cell against the field type and
//! applies nothing unless the whole workbook is clean.
//!
//! Sheet layout matches the existing gu_in convention: row 1 = type labels
//! followed by END, row 2 = column names, data from row 3.

use calamine::{open_workbook_auto, Data, Reader};
use rust_xlsxwriter::{Format, FormatAlign, FormatBorder, Workbook};
use std::path::Path;

use crate::doc::Document;

const MAX_ERRORS: usize = 60;

pub fn export(doc: &Document, tables: &[usize], path: &Path) -> Result<(), String> {
    let mut wb = Workbook::new();
    let text = Format::new().set_num_format("@");
    let type_fmt = Format::new().set_num_format("@").set_font_color("#7C5CFF").set_italic();
    let head_fmt = Format::new()
        .set_num_format("@")
        .set_bold()
        .set_background_color("#EDEAFF")
        .set_border_bottom(FormatBorder::Thin)
        .set_align(FormatAlign::Left);

    let mut used = Vec::<String>::new();
    let mut buf = String::new();

    for &ti in tables {
        let t = &doc.tables[ti];
        let ws = wb.add_worksheet();
        ws.set_name(unique_sheet_name(&t.name, &mut used)).map_err(|e| e.to_string())?;

        let ncols = t.cols.len() as u16;
        for (c, col) in t.cols.iter().enumerate() {
            let c = c as u16;
            ws.set_column_format(c, &text).map_err(|e| e.to_string())?;
            ws.write_string_with_format(0, c, &col.ty.label, &type_fmt).map_err(|e| e.to_string())?;
            ws.write_string_with_format(1, c, &col.name, &head_fmt).map_err(|e| e.to_string())?;
            let w = (col.name.len().max(col.ty.label.len()) as f64 + 2.0).clamp(8.0, 40.0);
            ws.set_column_width(c, w).map_err(|e| e.to_string())?;
        }
        ws.write_string_with_format(0, ncols, "END", &type_fmt).map_err(|e| e.to_string())?;

        for r in 0..t.count() {
            for c in 0..t.cols.len() {
                buf.clear();
                t.cell_text(r, c, &mut buf);
                if !buf.is_empty() {
                    ws.write_string((r + 2) as u32, c as u16, &buf).map_err(|e| e.to_string())?;
                }
            }
        }
        ws.set_freeze_panes(2, 0).map_err(|e| e.to_string())?;
    }

    wb.save(path).map_err(|e| format!("can't write {}: {e}", path.display()))
}

fn unique_sheet_name(name: &str, used: &mut Vec<String>) -> String {
    let clean: String = name.chars().filter(|c| !"[]:*?/\\".contains(*c)).take(28).collect();
    let base = if clean.is_empty() { "Sheet".to_string() } else { clean };
    let mut n = base.clone();
    let mut i = 2;
    while used.iter().any(|u| u.eq_ignore_ascii_case(&n)) {
        n = format!("{base}~{i}");
        i += 1;
    }
    used.push(n.clone());
    n
}

pub struct ImportReport {
    pub tables: usize,
    pub rows: usize,
    pub changed_cells: usize,
}

/// `target`: import into this table (sheet matched by name, else the first
/// sheet). None: every sheet whose name matches a table.
pub fn import(doc: &mut Document, target: Option<usize>, path: &Path) -> Result<ImportReport, String> {
    let mut wb = open_workbook_auto(path).map_err(|e| format!("can't open {}: {e}", path.display()))?;
    let sheets = wb.sheet_names().to_vec();
    if sheets.is_empty() {
        return Err("the workbook has no sheets".into());
    }

    let mut plan: Vec<(usize, String)> = Vec::new();
    match target {
        Some(t) => {
            let name = &doc.tables[t].name;
            let sheet = sheets.iter().find(|s| s.eq_ignore_ascii_case(name)).unwrap_or(&sheets[0]).clone();
            plan.push((t, sheet));
        }
        None => {
            for s in &sheets {
                if let Some(t) = doc.tables.iter().position(|t| t.name.eq_ignore_ascii_case(s)) {
                    plan.push((t, s.clone()));
                }
            }
            if plan.is_empty() {
                return Err(format!("no sheet name matches a table in {}", doc.path.file_name().unwrap().to_string_lossy()));
            }
        }
    }

    let mut errors: Vec<String> = Vec::new();
    let mut staged: Vec<(usize, Vec<u8>, usize, usize)> = Vec::new();
    let mut scratch = Vec::new();
    let mut current = String::new();

    for (ti, sheet) in &plan {
        let range = wb.worksheet_range(sheet).map_err(|e| format!("sheet '{sheet}': {e}"))?;
        let t = &doc.tables[*ti];
        let rows: Vec<&[Data]> = range.rows().collect();
        if rows.len() < 2 {
            errors.push(format!("{sheet}: needs a type row and a name row before the data"));
            continue;
        }

        // Row 1 must restate the struct exactly — this is what catches a sheet
        // exported from a different client version before any bytes move.
        let types: Vec<String> = rows[0].iter().map(cell_text).map(|r| r.unwrap_or_default().trim().to_string()).take_while(|s| s != "END").collect();
        let types: Vec<&str> = types.iter().map(String::as_str).filter(|s| !s.is_empty()).collect();
        if types.len() != t.cols.len() {
            errors.push(format!("{sheet}: {} columns in the type row, table '{}' has {}", types.len(), t.name, t.cols.len()));
            continue;
        }
        if let Some((c, (have, col))) = types.iter().zip(&t.cols).enumerate().find(|(_, (h, col))| !h.eq_ignore_ascii_case(&col.ty.label)) {
            errors.push(format!("{sheet} {}1: type '{have}' but '{}' expects '{}'", col_letter(c), col.name, col.ty.label));
            continue;
        }

        let rs = t.row_size;
        let mut out = Vec::with_capacity(rows.len().saturating_sub(2) * rs);
        let mut n = 0usize;
        let mut changed = 0usize;
        for (ri, row) in rows.iter().enumerate().skip(2) {
            if row.iter().all(|d| matches!(d, Data::Empty)) {
                continue;
            }
            let base = if n < t.count() { t.row(n).to_vec() } else { vec![0u8; rs] };
            let at = out.len();
            out.extend_from_slice(&base);
            for (c, col) in t.cols.iter().enumerate() {
                let cell = row.get(c).unwrap_or(&Data::Empty);
                let text = match cell_text(cell) {
                    Ok(s) => s,
                    Err(e) => {
                        push_err(&mut errors, format!("{sheet} {}{}: {e}", col_letter(c), ri + 1));
                        continue;
                    }
                };
                // Unchanged values keep their original bytes, including any
                // padding after a string's terminator.
                if n < t.count() {
                    current.clear();
                    t.cell_text(n, c, &mut current);
                    if current == text {
                        continue;
                    }
                }
                scratch.resize(col.ty.size, 0);
                match t.encode_cell(c, &text, &mut scratch) {
                    Ok(()) => {
                        let s = at + col.offset;
                        if out[s..s + col.ty.size] != scratch[..] {
                            out[s..s + col.ty.size].copy_from_slice(&scratch);
                            changed += 1;
                        }
                    }
                    Err(e) => push_err(&mut errors, format!("{sheet} {}{} ({}): {e}", col_letter(c), ri + 1, col.name)),
                }
            }
            if t.seq_index {
                out[at..at + 4].copy_from_slice(&(n as u32).to_le_bytes());
            }
            n += 1;
        }
        if n != t.count() {
            changed += n.abs_diff(t.count()) * t.cols.len();
        }
        staged.push((*ti, out, n, changed));
    }

    if !errors.is_empty() {
        let more = if errors.len() >= MAX_ERRORS { "\n… more errors not shown" } else { "" };
        return Err(format!("Nothing was imported — fix these first:\n{}{more}", errors.join("\n")));
    }

    let label = format!("Import {}", path.file_name().unwrap().to_string_lossy());
    let mut report = ImportReport { tables: 0, rows: 0, changed_cells: 0 };
    doc.begin_batch(&label);
    for (ti, bytes, n, changed) in staged {
        report.tables += 1;
        report.rows += n;
        report.changed_cells += changed;
        if changed > 0 {
            doc.replace_rows(ti, bytes, n, &label);
        }
    }
    doc.end_batch();
    Ok(report)
}

fn push_err(errors: &mut Vec<String>, e: String) {
    if errors.len() < MAX_ERRORS {
        errors.push(e);
    }
}

fn cell_text(d: &Data) -> Result<String, String> {
    Ok(match d {
        Data::Empty => String::new(),
        Data::String(s) => s.clone(),
        Data::Int(i) => i.to_string(),
        Data::Float(f) => {
            if f.fract() == 0.0 && f.abs() < 1e15 {
                format!("{}", *f as i64)
            } else {
                format!("{f}")
            }
        }
        Data::Bool(b) => (if *b { "1" } else { "0" }).to_string(),
        Data::DateTime(_) | Data::DateTimeIso(_) | Data::DurationIso(_) => {
            return Err("Excel turned this into a date — format the column as Text and retype it".into())
        }
        Data::Error(e) => return Err(format!("Excel error value {e:?}")),
    })
}

fn col_letter(mut c: usize) -> String {
    let mut s = Vec::new();
    loop {
        s.push(b'A' + (c % 26) as u8);
        if c < 26 {
            break;
        }
        c = c / 26 - 1;
    }
    s.reverse();
    String::from_utf8(s).unwrap()
}
