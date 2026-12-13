//! Hint.edf and UIHelp.edf: help texts made of coloured segments.
//!
//! Each hint / help page is a header followed by `[u8 n]` segments of
//! `[u8 flag][u8 style][u16 pad][u32 colour][u32 back][u16 len][text]`.
//! A page is one row; its segments live in one editable text cell written as
//! markup, so a page reads (and edits) like a sentence:
//!
//!   `To zoom in,{00ff00} use the mouse wheel{ffffff}.`
//!
//! `{rrggbb}` or `{aarrggbb}` starts a new segment in that colour; attributes
//! that differ from the file's usual ones are spelled out inside the tag
//! (`{a0a0a0 f=00}`), so every byte survives a round trip. `{{` is a literal
//! brace. Text before the first tag is a segment in the default style.
//!
//! UIHelp.edf is an array of UI slots — `[u32 k]` then k pages per slot, the
//! slot count fixed by the client — so its rows carry their slot number as
//! the first column and the slot count is kept in the container head.

use crate::doc::Table;
use crate::encoding::TextEncoding;
use crate::layout::{Layout, RawTable};

fn is_mbcs_lead(enc: TextEncoding, b: u8) -> bool {
    match enc {
        TextEncoding::Big5 | TextEncoding::Gbk | TextEncoding::EucKr => (0x81..=0xFE).contains(&b),
        TextEncoding::ShiftJis => (0x81..=0x9F).contains(&b) || (0xE0..=0xFC).contains(&b),
        _ => false,
    }
}

const HINT_HEAD: usize = 19; // Id, 3 bytes, Reserved, DisplayTime, Param
const HELP_HEAD: usize = 12; // Index, Key, Param
const SEG_HEAD: usize = 14;

#[derive(Clone, Debug, PartialEq)]
pub struct Seg {
    pub flag: u8,
    pub style: u8,
    pub pad: u16,
    pub color: u32,
    pub back: u32,
    pub text: Vec<u8>,
}

/// The attributes a plain `{rrggbb}` tag implies, per file.
#[derive(Clone, Copy)]
pub struct Style {
    pub flag: u8,
}

pub fn style_of(layout: Layout) -> Style {
    match layout {
        Layout::Hint => Style { flag: 0x20 },
        _ => Style { flag: 0 },
    }
}

const STYLE: u8 = 7;
const PAD: u16 = 0xCDCD;
const WHITE: u32 = 0xFFFF_FFFF;

impl Seg {
    fn plain(&self, st: Style) -> bool {
        self.flag == st.flag && self.style == STYLE && self.pad == PAD && self.back == WHITE && self.color == WHITE
    }
}

// ── Markup ──────────────────────────────────────────────────────────────

pub fn to_markup(segs: &[Seg], st: Style) -> Vec<u8> {
    to_markup_with_encoding(segs, st, TextEncoding::Latin1)
}

pub fn to_markup_with_encoding(segs: &[Seg], st: Style, enc: TextEncoding) -> Vec<u8> {
    let mut out = Vec::new();
    for (i, s) in segs.iter().enumerate() {
        let implicit = i == 0 && s.plain(st) && !s.text.is_empty();
        if !implicit {
            out.push(b'{');
            if s.color >> 24 == 0xFF {
                out.extend_from_slice(format!("{:06x}", s.color & 0xFF_FFFF).as_bytes());
            } else {
                out.extend_from_slice(format!("{:08x}", s.color).as_bytes());
            }
            if s.flag != st.flag {
                out.extend_from_slice(format!(" f={:02x}", s.flag).as_bytes());
            }
            if s.style != STYLE {
                out.extend_from_slice(format!(" s={:02x}", s.style).as_bytes());
            }
            if s.pad != PAD {
                out.extend_from_slice(format!(" p={:04x}", s.pad).as_bytes());
            }
            if s.back != WHITE {
                out.extend_from_slice(format!(" b={:08x}", s.back).as_bytes());
            }
            out.push(b'}');
        }
        let mut idx = 0;
        while idx < s.text.len() {
            let b = s.text[idx];
            if is_mbcs_lead(enc, b) && idx + 1 < s.text.len() {
                out.push(b);
                out.push(s.text[idx + 1]);
                idx += 2;
                continue;
            }
            if b == b'{' {
                out.push(b'{');
            }
            out.push(b);
            idx += 1;
        }
    }
    out
}

fn hex(s: &str, digits: usize, what: &str) -> Result<u32, String> {
    if s.len() != digits || !s.bytes().all(|c| c.is_ascii_hexdigit()) {
        return Err(format!("{what} needs {digits} hex digits, got '{s}'"));
    }
    Ok(u32::from_str_radix(s, 16).unwrap())
}

fn tag(body: &str, st: Style) -> Result<Seg, String> {
    let mut parts = body.split_whitespace();
    let c = parts.next().ok_or("empty {} tag — write a colour such as {ffffff}")?;
    let color = match c.len() {
        6 => 0xFF00_0000 | hex(c, 6, "colour")?,
        8 => hex(c, 8, "colour")?,
        _ => return Err(format!("colour '{c}' needs 6 (rrggbb) or 8 (aarrggbb) hex digits")),
    };
    let mut s = Seg { flag: st.flag, style: STYLE, pad: PAD, color, back: WHITE, text: Vec::new() };
    for p in parts {
        let (k, v) = p.split_once('=').ok_or_else(|| format!("'{p}' in a tag should look like f=20"))?;
        match k {
            "f" => s.flag = hex(v, 2, "f=")? as u8,
            "s" => s.style = hex(v, 2, "s=")? as u8,
            "p" => s.pad = hex(v, 4, "p=")? as u16,
            "b" => s.back = hex(v, 8, "b=")?,
            _ => return Err(format!("unknown tag attribute '{k}' (use f, s, p or b)")),
        }
    }
    Ok(s)
}

/// Markup bytes → segments (MBCS-aware so 0x7B/0x7D trail bytes never trigger tag parsing).
pub fn from_markup(m: &[u8], st: Style) -> Result<Vec<Seg>, String> {
    from_markup_with_encoding(m, st, TextEncoding::Latin1)
}

pub fn from_markup_with_encoding(m: &[u8], st: Style, enc: TextEncoding) -> Result<Vec<Seg>, String> {
    let mut segs: Vec<Seg> = Vec::new();
    let mut i = 0;
    while i < m.len() {
        if is_mbcs_lead(enc, m[i]) && i + 1 < m.len() {
            if segs.is_empty() {
                segs.push(Seg { flag: st.flag, style: STYLE, pad: PAD, color: WHITE, back: WHITE, text: Vec::new() });
            }
            segs.last_mut().unwrap().text.push(m[i]);
            segs.last_mut().unwrap().text.push(m[i + 1]);
            i += 2;
            continue;
        }
        if m[i] == b'{' {
            if m.get(i + 1) == Some(&b'{') {
                if segs.is_empty() {
                    segs.push(Seg { flag: st.flag, style: STYLE, pad: PAD, color: WHITE, back: WHITE, text: Vec::new() });
                }
                segs.last_mut().unwrap().text.push(b'{');
                i += 2;
                continue;
            }
            let end = m[i..].iter().position(|&c| c == b'}').ok_or("a '{' tag isn't closed with '}' (write {{ for a literal brace)")? + i;
            let body: String = m[i + 1..end].iter().map(|&c| c as char).collect();
            segs.push(tag(&body, st)?);
            i = end + 1;
            continue;
        }
        if segs.is_empty() {
            segs.push(Seg { flag: st.flag, style: STYLE, pad: PAD, color: WHITE, back: WHITE, text: Vec::new() });
        }
        segs.last_mut().unwrap().text.push(m[i]);
        i += 1;
    }
    if segs.len() > 255 {
        return Err(format!("{} colour segments — a page holds at most 255", segs.len()));
    }
    if let Some(s) = segs.iter().find(|s| s.text.len() > u16::MAX as usize) {
        return Err(format!("a segment of {} characters — at most 65535", s.text.len()));
    }
    Ok(segs)
}

/// Plain text of a markup cell (tags dropped), for previews.
pub fn plain(m: &str) -> String {
    let mut out = String::new();
    let mut it = m.chars().peekable();
    while let Some(c) = it.next() {
        if c == '{' {
            if it.peek() == Some(&'{') {
                it.next();
                out.push('{');
            } else {
                for c in it.by_ref() {
                    if c == '}' {
                        break;
                    }
                }
            }
        } else {
            out.push(c);
        }
    }
    out
}

// ── Reading ─────────────────────────────────────────────────────────────

struct Reader<'a> {
    d: &'a [u8],
    p: usize,
}

impl<'a> Reader<'a> {
    fn take(&mut self, n: usize) -> Option<&'a [u8]> {
        let s = self.d.get(self.p..self.p.checked_add(n)?)?;
        self.p += n;
        Some(s)
    }
    fn u32(&mut self) -> Option<u32> {
        self.take(4).map(|b| u32::from_le_bytes(b.try_into().unwrap()))
    }
    fn left(&self) -> usize {
        self.d.len() - self.p
    }
    fn segs(&mut self, n: usize) -> Option<Vec<Seg>> {
        let mut out = Vec::with_capacity(n.min(self.left() / SEG_HEAD));
        for _ in 0..n {
            let h = self.take(SEG_HEAD)?;
            let len = u16::from_le_bytes([h[12], h[13]]) as usize;
            let text = self.take(len)?.to_vec();
            // The cell stops at NUL; such text couldn't come back intact.
            if text.contains(&0) {
                return None;
            }
            out.push(Seg {
                flag: h[0],
                style: h[1],
                pad: u16::from_le_bytes([h[2], h[3]]),
                color: u32::from_le_bytes(h[4..8].try_into().unwrap()),
                back: u32::from_le_bytes(h[8..12].try_into().unwrap()),
                text,
            });
        }
        Some(out)
    }
}

struct Rows {
    key: u32,
    row_size: usize,
    rows: Vec<u8>,
    texts: Vec<Vec<u8>>,
}

impl Rows {
    fn new(key: u32, row_size: usize) -> Rows {
        Rows { key, row_size, rows: Vec::new(), texts: vec![vec![0]] }
    }
    fn text(&mut self, bytes: Vec<u8>) {
        self.rows.extend_from_slice(&(self.texts.len() as u32).to_le_bytes());
        self.texts.push(bytes);
    }
    fn done(self) -> RawTable {
        RawTable { key: self.key, row_size: self.row_size, count: self.rows.len() / self.row_size, rows: self.rows, texts: self.texts }
    }
}

/// Hint.edf: `[u32 count]` then per hint the header and its segments.
pub fn parse_hint(d: &[u8]) -> Option<Vec<RawTable>> {
    parse_hint_with_encoding(d, TextEncoding::Latin1)
}

pub fn parse_hint_with_encoding(d: &[u8], enc: TextEncoding) -> Option<Vec<RawTable>> {
    let st = style_of(Layout::Hint);
    let mut r = Reader { d, p: 0 };
    let n = r.u32()? as usize;
    if n.saturating_mul(HINT_HEAD + 1) > r.left() {
        return None;
    }
    let mut t = Rows::new(0, HINT_HEAD + 4);
    for _ in 0..n {
        t.rows.extend_from_slice(r.take(HINT_HEAD)?);
        let k = r.take(1)?[0] as usize;
        let segs = r.segs(k)?;
        t.text(to_markup_with_encoding(&segs, st, enc));
    }
    (r.p == d.len()).then(|| vec![t.done()])
}

/// UIHelp.edf: slots to the end of the file, each `[u32 k]` + k pages.
/// Returns the tables and the slot count (the container head).
pub fn parse_uihelp(d: &[u8]) -> Option<(Vec<RawTable>, Vec<u8>)> {
    parse_uihelp_with_encoding(d, TextEncoding::Latin1)
}

pub fn parse_uihelp_with_encoding(d: &[u8], enc: TextEncoding) -> Option<(Vec<RawTable>, Vec<u8>)> {
    let st = style_of(Layout::UiHelp);
    let mut r = Reader { d, p: 0 };
    let mut t = Rows::new(0, 4 + HELP_HEAD + 4);
    let mut slot = 0u32;
    while r.left() > 0 {
        let k = r.u32()? as usize;
        if k.saturating_mul(HELP_HEAD + 1) > r.left() {
            return None;
        }
        for _ in 0..k {
            t.rows.extend_from_slice(&slot.to_le_bytes());
            t.rows.extend_from_slice(r.take(HELP_HEAD)?);
            let n = r.take(1)?[0] as usize;
            let segs = r.segs(n)?;
            t.text(to_markup_with_encoding(&segs, st, enc));
        }
        slot += 1;
    }
    (slot > 0).then(|| (vec![t.done()], slot.to_le_bytes().to_vec()))
}

// ── Writing ─────────────────────────────────────────────────────────────

fn text_at(t: &Table, r: usize, off: usize) -> Vec<u8> {
    let id = u32::from_le_bytes(t.row(r)[off..off + 4].try_into().unwrap()) as usize;
    let texts = t.texts.borrow();
    let b = texts.get(id).map(Vec::as_slice).unwrap_or(&[]);
    let end = b.iter().position(|&c| c == 0).unwrap_or(b.len());
    b[..end].to_vec()
}

fn write_segs(out: &mut Vec<u8>, segs: &[Seg]) {
    out.push(segs.len() as u8);
    for s in segs {
        out.push(s.flag);
        out.push(s.style);
        out.extend_from_slice(&s.pad.to_le_bytes());
        out.extend_from_slice(&s.color.to_le_bytes());
        out.extend_from_slice(&s.back.to_le_bytes());
        out.extend_from_slice(&(s.text.len() as u16).to_le_bytes());
        out.extend_from_slice(&s.text);
    }
}

fn slots(head: &[u8]) -> usize {
    head.get(..4).map(|b| u32::from_le_bytes(b.try_into().unwrap()) as usize).unwrap_or(0)
}

/// Every page's markup must parse, and every UIHelp slot must exist —
/// otherwise saving would drop text.
pub fn check(tables: &[Table], layout: Layout, head: &[u8]) -> Result<(), String> {
    let st = style_of(layout);
    let t = &tables[0];
    let (text_off, slot_limit) = match layout {
        Layout::Hint => (HINT_HEAD, None),
        _ => (4 + HELP_HEAD, Some(slots(head))),
    };
    for r in 0..t.count() {
        from_markup_with_encoding(&text_at(t, r, text_off), st, t.encoding)
            .map_err(|e| format!("{} row {r}: {e}", t.name))?;
        if let Some(n) = slot_limit {
            let s = u32::from_le_bytes(t.row(r)[..4].try_into().unwrap()) as usize;
            if s >= n {
                return Err(format!("{} row {r} is in slot {s}, but the client has slots 0–{} only — fix its Slot before saving", t.name, n - 1));
            }
        }
    }
    Ok(())
}

pub fn serialize(tables: &[Table], layout: Layout, head: &[u8]) -> Vec<u8> {
    let st = style_of(layout);
    let t = &tables[0];
    let mut out = Vec::with_capacity(t.rows.len() * 4);
    let segs_of = |r: usize, off: usize| {
        from_markup_with_encoding(&text_at(t, r, off), st, t.encoding).unwrap_or_default()
    };
    if layout == Layout::Hint {
        out.extend_from_slice(&(t.count() as u32).to_le_bytes());
        for r in 0..t.count() {
            out.extend_from_slice(&t.row(r)[..HINT_HEAD]);
            write_segs(&mut out, &segs_of(r, HINT_HEAD));
        }
        return out;
    }
    let n = slots(head);
    let mut by_slot = vec![Vec::new(); n];
    for r in 0..t.count() {
        let s = u32::from_le_bytes(t.row(r)[..4].try_into().unwrap()) as usize;
        if let Some(list) = by_slot.get_mut(s) {
            list.push(r);
        }
    }
    for rows in by_slot {
        out.extend_from_slice(&(rows.len() as u32).to_le_bytes());
        for r in rows {
            out.extend_from_slice(&t.row(r)[4..4 + HELP_HEAD]);
            write_segs(&mut out, &segs_of(r, 4 + HELP_HEAD));
        }
    }
    out
}

/// A new, empty row: a hint takes its neighbour's settings and the next free
/// Id; a help page joins its neighbour's slot.
pub fn new_row(layout: Layout, t: &Table, at: usize) -> Vec<u8> {
    let mut row = vec![0u8; t.row_size];
    if t.count() == 0 {
        return row;
    }
    let near = t.row(if at > 0 { at - 1 } else { 0 });
    match layout {
        Layout::Hint => {
            row[..HINT_HEAD].copy_from_slice(&near[..HINT_HEAD]);
            // Ids are signed: a -1 placeholder mustn't wrap the next one to 0.
            let max = (0..t.count()).map(|r| i32::from_le_bytes(t.row(r)[..4].try_into().unwrap())).max().unwrap_or(0);
            row[..4].copy_from_slice(&max.saturating_add(1).max(0).to_le_bytes());
        }
        _ => row[..4 + HELP_HEAD].copy_from_slice(&near[..4 + HELP_HEAD]),
    }
    row
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn markup_round_trips_every_attribute() {
        let st = Style { flag: 0x20 };
        let segs = vec![
            Seg { flag: 0x20, style: 7, pad: 0xCDCD, color: WHITE, back: WHITE, text: b"Press ".to_vec() },
            Seg { flag: 0x20, style: 7, pad: 0xCDCD, color: 0xFF00FF00, back: WHITE, text: b"{Enter}".to_vec() },
            Seg { flag: 0, style: 9, pad: 1, color: 0x80A0A0A0, back: 0, text: Vec::new() },
            Seg { flag: 0x20, style: 7, pad: 0xCDCD, color: WHITE, back: WHITE, text: b".".to_vec() },
        ];
        let m = to_markup(&segs, st);
        assert_eq!(String::from_utf8(m.clone()).unwrap(), "Press {00ff00}{{Enter}{80a0a0a0 f=00 s=09 p=0001 b=00000000}{ffffff}.");
        assert_eq!(from_markup(&m, st).unwrap(), segs);
        // A lone empty default segment keeps its tag; no segments is "".
        let one = vec![Seg { flag: 0x20, style: 7, pad: 0xCDCD, color: WHITE, back: WHITE, text: Vec::new() }];
        assert_eq!(from_markup(&to_markup(&one, st), st).unwrap(), one);
        assert!(from_markup(b"", st).unwrap().is_empty());
        assert!(from_markup(b"{12345}x", st).is_err());
        assert!(from_markup(b"{ffffff x=1}x", st).is_err());
        assert!(from_markup(b"open {ffffff", st).is_err());
        assert_eq!(plain("Press {00ff00}{{Enter}{ffffff}."), "Press {Enter}.");
    }
}
