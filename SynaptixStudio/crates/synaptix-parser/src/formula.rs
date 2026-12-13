//! A small Excel-formula evaluator for the relation rules extracted from the
//! parser database (tools/extract_links.py). Formulas arrive as row-relative
//! templates where every cell reference is `[sheet|col|row]`:
//!   `=IF([Quest|68|r]="-1",-1,0)`   `=INT([MonsterCharacter|95|r])`
//!   col: `3` or `$3` (absolute), row: `r`, `r+1`, `r-2` or `$484`.
//!
//! Supported: numbers, strings, TRUE/FALSE, + - * / ^ &, comparisons,
//! IF AND OR NOT INT ROUND ABS POWER SUM MIN MAX VLOOKUP, ranges for SUM and
//! VLOOKUP. Comparisons between a number and numeric text compare as numbers:
//! the database stores some numeric columns as text, and the intent of
//! `x="-1"` is plainly a numeric test.

use std::fmt::Write;

#[derive(Clone, Debug, PartialEq)]
pub enum Value {
    Num(f64),
    Str(String),
    Bool(bool),
    Err(String),
}

impl Value {
    pub fn num(&self) -> Result<f64, String> {
        match self {
            Value::Num(n) => Ok(*n),
            Value::Bool(b) => Ok(*b as i32 as f64),
            Value::Str(s) if s.trim().is_empty() => Ok(0.0),
            Value::Str(s) => s.trim().parse::<f64>().map_err(|_| format!("'{s}' is not a number")),
            Value::Err(e) => Err(e.clone()),
        }
    }

    fn truthy(&self) -> Result<bool, String> {
        match self {
            Value::Bool(b) => Ok(*b),
            Value::Str(s) if s.eq_ignore_ascii_case("true") => Ok(true),
            Value::Str(s) if s.eq_ignore_ascii_case("false") => Ok(false),
            other => Ok(other.num()? != 0.0),
        }
    }

    /// Text as it would be typed into the target cell.
    pub fn to_text(&self) -> Result<String, String> {
        Ok(match self {
            Value::Num(n) => fmt_num(*n),
            Value::Str(s) => s.clone(),
            Value::Bool(b) => (if *b { "1" } else { "0" }).to_string(),
            Value::Err(e) => return Err(e.clone()),
        })
    }
}

pub fn fmt_num(n: f64) -> String {
    if n.fract() == 0.0 && n.abs() < 1e17 {
        format!("{}", n as i64)
    } else {
        let mut s = String::new();
        let _ = write!(s, "{n}");
        s
    }
}

#[derive(Clone, Debug, PartialEq)]
pub enum RowRef {
    Rel(i32),
    Abs(u32),
}

#[derive(Clone, Debug, PartialEq)]
pub struct CellRef {
    pub sheet: String,
    pub col: u32,
    pub row: RowRef,
}

#[derive(Clone, Debug)]
pub enum Expr {
    Num(f64),
    Str(String),
    Bool(bool),
    Ref(CellRef),
    Range(CellRef, CellRef),
    Neg(Box<Expr>),
    Bin(char, Box<Expr>, Box<Expr>),
    Cmp(&'static str, Box<Expr>, Box<Expr>),
    Call(String, Vec<Expr>),
}

/// Resolves references for one evaluation. `row` is the Excel row of the
/// cell being computed.
pub trait Sheets {
    fn cell(&self, r: &CellRef, row: u32) -> Value;
    /// First Excel row and row count of a sheet — bounds for absolute ranges.
    fn lookup(&self, key: &Value, from: &CellRef, to: &CellRef, idx: u32, row: u32) -> Value;
}

// ── Parsing ──────────────────────────────────────────────────────────────

#[derive(Clone, Debug, PartialEq)]
enum Tok {
    Num(f64),
    Str(String),
    Ident(String),
    Ref(CellRef),
    Op(&'static str),
    LParen,
    RParen,
    Comma,
    Colon,
}

fn tokenize(src: &str) -> Result<Vec<Tok>, String> {
    let s = src.strip_prefix('=').unwrap_or(src);
    let b = s.as_bytes();
    let mut i = 0;
    let mut out = Vec::new();
    while i < b.len() {
        let c = b[i] as char;
        match c {
            ' ' => i += 1,
            '(' => { out.push(Tok::LParen); i += 1 }
            ')' => { out.push(Tok::RParen); i += 1 }
            ',' | ';' => { out.push(Tok::Comma); i += 1 }
            ':' => { out.push(Tok::Colon); i += 1 }
            '"' => {
                let mut v = String::new();
                i += 1;
                loop {
                    let ch = *b.get(i).ok_or("unterminated string")? as char;
                    if ch == '"' {
                        if b.get(i + 1) == Some(&b'"') { v.push('"'); i += 2; continue; }
                        i += 1;
                        break;
                    }
                    // Multi-byte UTF-8 passes through unchanged.
                    let len = utf8_len(b[i]);
                    v.push_str(&s[i..i + len]);
                    i += len;
                }
                out.push(Tok::Str(v));
            }
            '[' => {
                let end = s[i..].find(']').ok_or("unterminated reference")? + i;
                let parts: Vec<&str> = s[i + 1..end].split('|').collect();
                if parts.len() != 3 {
                    return Err(format!("bad reference {}", &s[i..=end]));
                }
                let col: u32 = parts[1].trim_start_matches('$').parse().map_err(|_| "bad column")?;
                let row = if let Some(a) = parts[2].strip_prefix('$') {
                    RowRef::Abs(a.parse().map_err(|_| "bad row")?)
                } else {
                    let d = parts[2].strip_prefix('r').ok_or("bad row")?;
                    RowRef::Rel(if d.is_empty() { 0 } else { d.parse().map_err(|_| "bad row offset")? })
                };
                out.push(Tok::Ref(CellRef { sheet: parts[0].to_string(), col, row }));
                i = end + 1;
            }
            '0'..='9' | '.' => {
                let st = i;
                while i < b.len() && (b[i].is_ascii_digit() || b[i] == b'.' || b[i] == b'E' || b[i] == b'e') {
                    i += 1;
                }
                out.push(Tok::Num(s[st..i].parse().map_err(|_| format!("bad number {}", &s[st..i]))?));
            }
            '<' | '>' => {
                let two = s.get(i..i + 2).unwrap_or("");
                let op = match two {
                    "<=" => "<=",
                    ">=" => ">=",
                    "<>" => "<>",
                    _ => if c == '<' { "<" } else { ">" },
                };
                i += op.len();
                out.push(Tok::Op(op));
            }
            '=' => { out.push(Tok::Op("=")); i += 1 }
            '+' => { out.push(Tok::Op("+")); i += 1 }
            '-' => { out.push(Tok::Op("-")); i += 1 }
            '*' => { out.push(Tok::Op("*")); i += 1 }
            '/' => { out.push(Tok::Op("/")); i += 1 }
            '^' => { out.push(Tok::Op("^")); i += 1 }
            '&' => { out.push(Tok::Op("&")); i += 1 }
            c if c.is_ascii_alphabetic() || c == '_' => {
                let st = i;
                while i < b.len() && (b[i].is_ascii_alphanumeric() || b[i] == b'_' || b[i] == b'.') {
                    i += 1;
                }
                out.push(Tok::Ident(s[st..i].to_ascii_uppercase()));
            }
            other => return Err(format!("unexpected '{other}'")),
        }
    }
    Ok(out)
}

fn utf8_len(b: u8) -> usize {
    match b {
        0x00..=0x7F => 1,
        0xC0..=0xDF => 2,
        0xE0..=0xEF => 3,
        _ => 4,
    }
}

const MAX_FORMULA_DEPTH: usize = 64;

struct Parser {
    t: Vec<Tok>,
    i: usize,
    depth: usize,
}

impl Parser {
    fn peek(&self) -> Option<&Tok> {
        self.t.get(self.i)
    }
    fn next(&mut self) -> Option<Tok> {
        let t = self.t.get(self.i).cloned();
        self.i += 1;
        t
    }
    fn op(&self, ops: &[&str]) -> Option<&'static str> {
        match self.peek() {
            Some(Tok::Op(o)) if ops.contains(o) => Some(o),
            _ => None,
        }
    }

    // Excel precedence, loosest first: comparison, &, + -, * /, ^, unary.
    fn cmp(&mut self) -> Result<Expr, String> {
        self.depth += 1;
        if self.depth > MAX_FORMULA_DEPTH {
            self.depth -= 1;
            return Err("formula nesting too deep".into());
        }
        let res = self.cmp_inner();
        self.depth -= 1;
        res
    }
    fn cmp_inner(&mut self) -> Result<Expr, String> {
        let mut l = self.concat()?;
        while let Some(o) = self.op(&["=", "<>", "<", ">", "<=", ">="]) {
            self.i += 1;
            let r = self.concat()?;
            l = Expr::Cmp(o, Box::new(l), Box::new(r));
        }
        Ok(l)
    }
    fn concat(&mut self) -> Result<Expr, String> {
        let mut l = self.add()?;
        while self.op(&["&"]).is_some() {
            self.i += 1;
            let r = self.add()?;
            l = Expr::Bin('&', Box::new(l), Box::new(r));
        }
        Ok(l)
    }
    fn add(&mut self) -> Result<Expr, String> {
        let mut l = self.mul()?;
        while let Some(o) = self.op(&["+", "-"]) {
            self.i += 1;
            let r = self.mul()?;
            l = Expr::Bin(o.chars().next().unwrap(), Box::new(l), Box::new(r));
        }
        Ok(l)
    }
    fn mul(&mut self) -> Result<Expr, String> {
        let mut l = self.pow()?;
        while let Some(o) = self.op(&["*", "/"]) {
            self.i += 1;
            let r = self.pow()?;
            l = Expr::Bin(o.chars().next().unwrap(), Box::new(l), Box::new(r));
        }
        Ok(l)
    }
    fn pow(&mut self) -> Result<Expr, String> {
        let mut l = self.unary()?;
        while self.op(&["^"]).is_some() {
            self.i += 1;
            let r = self.unary()?;
            l = Expr::Bin('^', Box::new(l), Box::new(r));
        }
        Ok(l)
    }
    fn unary(&mut self) -> Result<Expr, String> {
        self.depth += 1;
        if self.depth > MAX_FORMULA_DEPTH {
            self.depth -= 1;
            return Err("formula nesting too deep".into());
        }
        let res = self.unary_inner();
        self.depth -= 1;
        res
    }
    fn unary_inner(&mut self) -> Result<Expr, String> {
        if self.op(&["-"]).is_some() {
            self.i += 1;
            return Ok(Expr::Neg(Box::new(self.unary()?)));
        }
        if self.op(&["+"]).is_some() {
            self.i += 1;
        }
        self.primary()
    }
    fn primary(&mut self) -> Result<Expr, String> {
        match self.next().ok_or("unexpected end")? {
            Tok::Num(n) => Ok(Expr::Num(n)),
            Tok::Str(s) => Ok(Expr::Str(s)),
            Tok::Ref(a) => {
                if self.peek() == Some(&Tok::Colon) {
                    self.i += 1;
                    match self.next() {
                        Some(Tok::Ref(mut b)) => {
                            if b.sheet.is_empty() {
                                b.sheet = a.sheet.clone();
                            }
                            Ok(Expr::Range(a, b))
                        }
                        _ => Err("bad range".into()),
                    }
                } else {
                    Ok(Expr::Ref(a))
                }
            }
            Tok::LParen => {
                let e = self.cmp()?;
                match self.next() {
                    Some(Tok::RParen) => Ok(e),
                    _ => Err("missing )".into()),
                }
            }
            Tok::Ident(name) => {
                if self.peek() == Some(&Tok::LParen) {
                    self.i += 1;
                    let mut args = Vec::new();
                    if self.peek() != Some(&Tok::RParen) {
                        loop {
                            args.push(self.cmp()?);
                            match self.next() {
                                Some(Tok::Comma) => continue,
                                Some(Tok::RParen) => break,
                                _ => return Err(format!("bad arguments to {name}")),
                            }
                        }
                    } else {
                        self.i += 1;
                    }
                    Ok(Expr::Call(name, args))
                } else {
                    match name.as_str() {
                        "TRUE" => Ok(Expr::Bool(true)),
                        "FALSE" => Ok(Expr::Bool(false)),
                        _ => Err(format!("unknown name {name}")),
                    }
                }
            }
            t => Err(format!("unexpected {t:?}")),
        }
    }
}

pub fn parse(src: &str) -> Result<Expr, String> {
    let mut p = Parser { t: tokenize(src)?, i: 0, depth: 0 };
    let e = p.cmp()?;
    if p.i != p.t.len() {
        return Err("trailing input".into());
    }
    Ok(e)
}

// ── Evaluation ───────────────────────────────────────────────────────────

pub fn eval(e: &Expr, ctx: &dyn Sheets, row: u32) -> Value {
    match eval_inner(e, ctx, row) {
        Ok(v) => v,
        Err(m) => Value::Err(m),
    }
}

fn compare(a: &Value, b: &Value) -> Result<std::cmp::Ordering, String> {
    use std::cmp::Ordering;
    // Numbers — and text that reads as a number — compare numerically.
    if let (Ok(x), Ok(y)) = (numeric(a), numeric(b)) {
        return Ok(x.partial_cmp(&y).unwrap_or(Ordering::Equal));
    }
    let (x, y) = (a.to_text()?, b.to_text()?);
    Ok(x.to_ascii_lowercase().cmp(&y.to_ascii_lowercase()))
}

fn numeric(v: &Value) -> Result<f64, ()> {
    match v {
        Value::Num(n) => Ok(*n),
        Value::Str(s) => s.trim().parse::<f64>().map_err(|_| ()),
        _ => Err(()),
    }
}

fn eval_inner(e: &Expr, ctx: &dyn Sheets, row: u32) -> Result<Value, String> {
    Ok(match e {
        Expr::Num(n) => Value::Num(*n),
        Expr::Str(s) => Value::Str(s.clone()),
        Expr::Bool(b) => Value::Bool(*b),
        Expr::Ref(r) => match ctx.cell(r, row) {
            Value::Err(m) => return Err(m),
            v => v,
        },
        Expr::Range(..) => return Err("range used as a value".into()),
        Expr::Neg(x) => Value::Num(-eval_inner(x, ctx, row)?.num()?),
        Expr::Bin(op, a, b) => {
            let (x, y) = (eval_inner(a, ctx, row)?, eval_inner(b, ctx, row)?);
            match op {
                '&' => Value::Str(x.to_text()? + &y.to_text()?),
                '+' => Value::Num(x.num()? + y.num()?),
                '-' => Value::Num(x.num()? - y.num()?),
                '*' => Value::Num(x.num()? * y.num()?),
                '/' => {
                    let d = y.num()?;
                    if d == 0.0 {
                        return Err("#DIV/0!".into());
                    }
                    Value::Num(x.num()? / d)
                }
                '^' => Value::Num(x.num()?.powf(y.num()?)),
                _ => unreachable!(),
            }
        }
        Expr::Cmp(op, a, b) => {
            use std::cmp::Ordering::*;
            let o = compare(&eval_inner(a, ctx, row)?, &eval_inner(b, ctx, row)?)?;
            Value::Bool(match *op {
                "=" => o == Equal,
                "<>" => o != Equal,
                "<" => o == Less,
                ">" => o == Greater,
                "<=" => o != Greater,
                ">=" => o != Less,
                _ => unreachable!(),
            })
        }
        Expr::Call(name, args) => call(name, args, ctx, row)?,
    })
}

fn call(name: &str, args: &[Expr], ctx: &dyn Sheets, row: u32) -> Result<Value, String> {
    let arg = |i: usize| -> Result<Value, String> { eval_inner(args.get(i).ok_or(format!("{name}: missing argument"))?, ctx, row) };
    Ok(match name {
        "IF" => {
            if arg(0)?.truthy()? {
                arg(1)?
            } else if args.len() > 2 {
                arg(2)?
            } else {
                Value::Bool(false)
            }
        }
        "AND" => {
            let mut all = true;
            for i in 0..args.len() {
                all &= arg(i)?.truthy()?;
            }
            Value::Bool(all)
        }
        "OR" => {
            let mut any = false;
            for i in 0..args.len() {
                any |= arg(i)?.truthy()?;
            }
            Value::Bool(any)
        }
        "NOT" => Value::Bool(!arg(0)?.truthy()?),
        "INT" => Value::Num(arg(0)?.num()?.floor()),
        "ABS" => Value::Num(arg(0)?.num()?.abs()),
        "ROUND" => {
            let p = 10f64.powi(arg(1).map(|v| v.num()).unwrap_or(Ok(0.0))? as i32);
            Value::Num((arg(0)?.num()? * p).round() / p)
        }
        "POWER" => Value::Num(arg(0)?.num()?.powf(arg(1)?.num()?)),
        "SUM" | "MIN" | "MAX" => {
            let mut vals = Vec::new();
            for a in args {
                if let Expr::Range(from, to) = a {
                    let (c0, c1) = (from.col.min(to.col), from.col.max(to.col));
                    let (r0, r1) = (abs_row(&from.row, row), abs_row(&to.row, row));
                    for r in r0.min(r1)..=r0.max(r1) {
                        for c in c0..=c1 {
                            let cell = ctx.cell(&CellRef { sheet: from.sheet.clone(), col: c, row: RowRef::Abs(r) }, row);
                            if let Ok(n) = cell.num() {
                                vals.push(n);
                            }
                        }
                    }
                } else {
                    vals.push(eval_inner(a, ctx, row)?.num()?);
                }
            }
            Value::Num(match name {
                "SUM" => vals.iter().sum(),
                "MIN" => vals.iter().cloned().fold(f64::INFINITY, f64::min),
                _ => vals.iter().cloned().fold(f64::NEG_INFINITY, f64::max),
            })
        }
        "VLOOKUP" => {
            let key = arg(0)?;
            let Some(Expr::Range(from, to)) = args.get(1) else { return Err("VLOOKUP needs a range".into()) };
            let idx = arg(2)?.num()? as u32;
            match ctx.lookup(&key, from, to, idx, row) {
                Value::Err(m) => return Err(m),
                v => v,
            }
        }
        other => return Err(format!("function {other} isn't supported")),
    })
}

pub fn abs_row(r: &RowRef, row: u32) -> u32 {
    match r {
        RowRef::Abs(a) => *a,
        RowRef::Rel(d) => (row as i64 + *d as i64).max(0) as u32,
    }
}

/// Every cell a formula reads, for dependency tracking.
pub fn refs(e: &Expr, out: &mut Vec<CellRef>) {
    match e {
        Expr::Ref(r) => out.push(r.clone()),
        Expr::Range(a, b) => {
            out.push(a.clone());
            out.push(b.clone());
        }
        Expr::Neg(x) => refs(x, out),
        Expr::Bin(_, a, b) | Expr::Cmp(_, a, b) => {
            refs(a, out);
            refs(b, out);
        }
        Expr::Call(_, args) => args.iter().for_each(|a| refs(a, out)),
        _ => {}
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    struct Grid;
    impl Sheets for Grid {
        fn cell(&self, r: &CellRef, row: u32) -> Value {
            let rr = abs_row(&r.row, row);
            match (r.sheet.as_str(), r.col) {
                ("S", 0) => Value::Num(rr as f64 * 10.0),
                ("S", 1) => Value::Str("-1".into()),
                ("S", 2) => Value::Str(format!("code{rr}")),
                _ => Value::Err("no such cell".into()),
            }
        }
        fn lookup(&self, key: &Value, _: &CellRef, _: &CellRef, idx: u32, _: u32) -> Value {
            if key.to_text().unwrap() == "code4" { Value::Num(idx as f64 * 100.0) } else { Value::Err("#N/A".into()) }
        }
    }

    fn ev(f: &str, row: u32) -> Value {
        eval(&parse(f).unwrap(), &Grid, row)
    }

    #[test]
    fn evaluates_the_database_shapes() {
        assert_eq!(ev("=[S|0|r]", 3), Value::Num(30.0));
        assert_eq!(ev("=[S|0|r+1]/100", 3), Value::Num(0.4));
        assert_eq!(ev("=INT([S|0|r]/7)", 3), Value::Num(4.0));
        assert_eq!(ev("=IF([S|1|r]=\"-1\",-1,0)", 3), Value::Num(-1.0));
        assert_eq!(ev("=IF([S|1|r]=-1,-1,0)", 3), Value::Num(-1.0));
        assert_eq!(ev("=IF([S|0|r]>127,127,[S|0|r])", 20), Value::Num(127.0));
        assert_eq!(ev("=\"t\"&[S|2|r]", 5), Value::Str("tcode5".into()));
        assert_eq!(ev("=IF([S|0|r]=0,0,1)+IF([S|0|r]=0,0,POWER(2,3))", 1), Value::Num(9.0));
        assert_eq!(ev("=SUM(IF([S|1|r] =-1,0,[S|0|r]), 5)", 2), Value::Num(5.0));
        assert_eq!(ev("=IF(AND([S|0|r]>1,[S|0|r]<100),1,0)", 3), Value::Num(1.0));
        assert_eq!(ev("=VLOOKUP([S|2|r],[S|$2|$3]:[S|$4|$9],3,FALSE)", 4), Value::Num(300.0));
        assert!(matches!(ev("=VLOOKUP([S|2|r],[S|$2|$3]:[S|$4|$9],3,FALSE)", 5), Value::Err(_)));
    }

    #[test]
    fn deeply_nested_formula_returns_err_without_overflow() {
        let deep_parens = format!("={}1{}", "(".repeat(100), ")".repeat(100));
        let err = parse(&deep_parens).unwrap_err();
        assert_eq!(err, "formula nesting too deep");

        let deep_unary = format!("{}1", "-".repeat(100));
        let err = parse(&deep_unary).unwrap_err();
        assert_eq!(err, "formula nesting too deep");
    }
}
