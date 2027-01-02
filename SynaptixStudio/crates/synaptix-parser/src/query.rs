//! Row filter language and sorting.
//!
//! Terms are separated by spaces and must all match (AND):
//!   blade            any column contains "blade" (case-insensitive)
//!   -blade           no column contains "blade"
//!   name:blade       Name contains "blade"
//!   level>=50        numeric compare (also > < <= = !=)
//!   grade=3 civil!=0
//!   "two words"      quotes group spaces
//! Column names match exactly (case-insensitive) or by unique prefix.

use crate::doc::Table;
use std::cmp::Ordering;

enum Op {
    Contains,
    Eq,
    Ne,
    Gt,
    Ge,
    Lt,
    Le,
}

enum Term {
    Any { needle: String, negate: bool },
    Col { col: usize, op: Op, text: String, lower: String, num: Option<f64> },
}

pub fn run(t: &Table, expr: &str, sort: Option<(usize, bool)>) -> Result<Vec<u32>, String> {
    let terms = parse(t, expr)?;
    let mut buf = String::with_capacity(128);

    let mut view: Vec<u32> = if terms.is_empty() {
        (0..t.count() as u32).collect()
    } else {
        (0..t.count()).filter(|&r| terms.iter().all(|term| eval(t, r, term, &mut buf))).map(|r| r as u32).collect()
    };

    if let Some((c, desc)) = sort {
        if c >= t.cols.len() + t.extra.len() {
            return Err("sort column out of range".into());
        }
        sort_view(t, &mut view, c, desc);
    }
    Ok(view)
}

/// Text of any column, joined ones included.
fn text_of(t: &Table, r: usize, c: usize, out: &mut String) {
    if c < t.cols.len() {
        t.cell_text(r, c, out);
    } else {
        out.push_str(t.extra_text(c - t.cols.len(), r));
    }
}

fn sort_view(t: &Table, view: &mut [u32], c: usize, desc: bool) {
    if c >= t.cols.len() {
        return sort_text(t, view, c, desc);
    }
    let ty = &t.cols[c].ty;
    if ty.kind.is_numeric() {
        let mut keyed: Vec<(f64, u32)> = view.iter().map(|&r| (ty.number(t.field(r as usize, c)).unwrap_or(f64::NAN), r)).collect();
        keyed.sort_by(|a, b| {
            let o = a.0.partial_cmp(&b.0).unwrap_or_else(|| a.0.is_nan().cmp(&b.0.is_nan()));
            if desc { o.reverse() } else { o }
        });
        view.iter_mut().zip(keyed).for_each(|(v, (_, r))| *v = r);
    } else {
        sort_text(t, view, c, desc);
    }
}

fn sort_text(t: &Table, view: &mut [u32], c: usize, desc: bool) {
    {
        let mut keyed: Vec<(String, u32)> = view
            .iter()
            .map(|&r| {
                let mut s = String::new();
                text_of(t, r as usize, c, &mut s);
                s.make_ascii_lowercase();
                (s, r)
            })
            .collect();
        // Empty strings sink to the bottom in both directions — they're
        // almost always unused slots, not data anyone is looking for.
        keyed.sort_by(|a, b| match (a.0.is_empty(), b.0.is_empty()) {
            (true, false) => Ordering::Greater,
            (false, true) => Ordering::Less,
            _ => {
                let o = a.0.cmp(&b.0);
                if desc { o.reverse() } else { o }
            }
        });
        view.iter_mut().zip(keyed).for_each(|(v, (_, r))| *v = r);
    }
}

fn eval(t: &Table, r: usize, term: &Term, buf: &mut String) -> bool {
    match term {
        Term::Any { needle, negate } => {
            let hit = (0..t.cols.len() + t.extra.len()).any(|c| {
                buf.clear();
                text_of(t, r, c, buf);
                buf.make_ascii_lowercase();
                buf.contains(needle.as_str())
            });
            hit != *negate
        }
        Term::Col { col, op, text, lower, num } if *col >= t.cols.len() => {
            let _ = text;
            buf.clear();
            text_of(t, r, *col, buf);
            if let (Some(want), Ok(have)) = (num, buf.trim().parse::<f64>()) {
                if !matches!(op, Op::Contains) {
                    return compare_num(op, have, *want);
                }
            }
            buf.make_ascii_lowercase();
            compare_text(op, buf, lower)
        }
        Term::Col { col, op, text, lower, num } => {
            let ty = &t.cols[*col].ty;
            let bytes = t.field(r, *col);
            if let (Some(want), Some(have)) = (num, ty.number(bytes)) {
                if !matches!(op, Op::Contains) {
                    return match op {
                        Op::Eq => have == *want,
                        Op::Ne => have != *want,
                        Op::Gt => have > *want,
                        Op::Ge => have >= *want,
                        Op::Lt => have < *want,
                        Op::Le => have <= *want,
                        Op::Contains => unreachable!(),
                    };
                }
            }
            buf.clear();
            t.cell_text(r, *col, buf);
            buf.make_ascii_lowercase();
            let _ = text;
            match op {
                Op::Contains => buf.contains(lower.as_str()),
                Op::Eq => *buf == *lower,
                Op::Ne => *buf != *lower,
                Op::Gt => buf.as_str() > lower.as_str(),
                Op::Ge => buf.as_str() >= lower.as_str(),
                Op::Lt => buf.as_str() < lower.as_str(),
                Op::Le => buf.as_str() <= lower.as_str(),
            }
        }
    }
}

fn compare_num(op: &Op, have: f64, want: f64) -> bool {
    match op {
        Op::Eq => have == want,
        Op::Ne => have != want,
        Op::Gt => have > want,
        Op::Ge => have >= want,
        Op::Lt => have < want,
        Op::Le => have <= want,
        Op::Contains => false,
    }
}

fn compare_text(op: &Op, have: &str, want: &str) -> bool {
    match op {
        Op::Contains => have.contains(want),
        Op::Eq => have == want,
        Op::Ne => have != want,
        Op::Gt => have > want,
        Op::Ge => have >= want,
        Op::Lt => have < want,
        Op::Le => have <= want,
    }
}

fn tokenize(expr: &str) -> Vec<String> {
    let mut out = Vec::new();
    let mut cur = String::new();
    let mut quoted = false;
    for ch in expr.chars() {
        match ch {
            '"' => quoted = !quoted,
            c if c.is_whitespace() && !quoted => {
                if !cur.is_empty() {
                    out.push(std::mem::take(&mut cur));
                }
            }
            c => cur.push(c),
        }
    }
    if !cur.is_empty() {
        out.push(cur);
    }
    out
}

fn find_column(t: &Table, name: &str) -> Result<Option<usize>, String> {
    let lower = name.to_ascii_lowercase();
    // Joined columns first; a real column one of them stands in for is out.
    let hidden: Vec<usize> = t.extra.iter().filter_map(|e| e.hides).collect();
    let named: Vec<(usize, &str)> = t
        .extra
        .iter()
        .enumerate()
        .map(|(i, e)| (t.cols.len() + i, e.name.as_str()))
        .chain(t.cols.iter().enumerate().filter(|(i, _)| !hidden.contains(i)).map(|(i, c)| (i, c.name.as_str())))
        .collect();
    if let Some(&(i, _)) = named.iter().find(|(_, n)| n.to_ascii_lowercase() == lower) {
        return Ok(Some(i));
    }
    let hits: Vec<&(usize, &str)> = named.iter().filter(|(_, n)| n.to_ascii_lowercase().starts_with(&lower)).collect();
    match hits.len() {
        0 => Ok(None),
        1 => Ok(Some(hits[0].0)),
        _ => Err(format!("'{name}' matches several columns: {}", hits.iter().take(5).map(|h| h.1).collect::<Vec<_>>().join(", "))),
    }
}

fn parse(t: &Table, expr: &str) -> Result<Vec<Term>, String> {
    type OpSpec = (&'static str, fn() -> Op);
    type OpMatch = (usize, &'static str, fn() -> Op);

    const OPS: [OpSpec; 7] = [
        (">=", || Op::Ge),
        ("<=", || Op::Le),
        ("!=", || Op::Ne),
        ("=", || Op::Eq),
        (">", || Op::Gt),
        ("<", || Op::Lt),
        (":", || Op::Contains),
    ];

    let mut terms = Vec::new();
    'tokens: for tok in tokenize(expr) {
        // Earliest operator in the token wins; for equal positions the
        // two-character operators are listed first.
        let mut best: Option<OpMatch> = None;
        for (sym, mk) in OPS {
            if let Some(p) = tok.find(sym) {
                if p > 0 && best.is_none_or(|(bp, _, _)| p < bp) {
                    best = Some((p, sym, mk));
                }
            }
        }
        if let Some((p, sym, mk)) = best {
            let name = &tok[..p];
            if let Some(col) = find_column(t, name)? {
                let text = tok[p + sym.len()..].to_string();
                let num = text.trim().parse::<f64>().ok().or_else(|| {
                    let h = text.trim();
                    h.strip_prefix("0x").and_then(|x| u64::from_str_radix(x, 16).ok()).map(|v| v as f64)
                });
                let op = mk();
                if !matches!(op, Op::Contains | Op::Eq | Op::Ne) && num.is_none() && col < t.cols.len() && t.cols[col].ty.kind.is_numeric() {
                    return Err(format!("'{text}' isn't a number, but {} is numeric", t.cols[col].name));
                }
                terms.push(Term::Col { col, op, lower: text.to_ascii_lowercase(), text, num });
                continue 'tokens;
            }
            // Not a known column — fall through and treat the token as text.
        }
        let (negate, body) = match tok.strip_prefix('-') {
            Some(b) if !b.is_empty() => (true, b),
            _ => (false, tok.as_str()),
        };
        terms.push(Term::Any { needle: body.to_ascii_lowercase(), negate });
    }
    Ok(terms)
}
