//! Field types: how a fixed-width byte span becomes text and back.
//!
//! Every conversion here is lossless in both directions for every value the
//! type can hold. Types we cannot interpret faithfully are shown as hex bytes
//! rather than guessed at — a hex view is ugly, a wrong decode corrupts data.

use std::fmt::Write;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Kind {
    I8,
    U8,
    I16,
    U16,
    I32,
    U32,
    F32,
    F64,
    U64,
    /// Bytes shown in file order as hex (PHP `pack("H8")`).
    Hex,
    /// Little-endian u32 shown as hex (PHP `xeh`, also `clcode`).
    Xeh,
    /// NUL-terminated Latin-1 text in a fixed buffer.
    Str,
    /// One hex digit per byte (PHP `stb*`).
    Nibbles,
    /// Opaque bytes, edited as hex.
    Raw,
    /// RF item code packed into 4 bytes (PHP clcode). Shown as "iwkna01"
    /// when the table's two-letter prefix is known, as "#hex" otherwise.
    Code,
    /// Variable-length text held in the table's arena; the 4 bytes in the
    /// row are an arena id (see stream.rs). Encoded by Table, not here.
    Text,
}

impl Kind {
    pub fn is_numeric(self) -> bool {
        matches!(
            self,
            Kind::I8 | Kind::U8 | Kind::I16 | Kind::U16 | Kind::I32 | Kind::U32 | Kind::F32 | Kind::F64 | Kind::U64 | Kind::Xeh
        )
    }

    /// Stable code shared with the UI (SynaptixParser.UI/Engine/Native.cs).
    pub fn code(self) -> u32 {
        match self {
            Kind::I8 | Kind::U8 | Kind::I16 | Kind::U16 | Kind::I32 | Kind::U32 | Kind::U64 => 1,
            Kind::F32 | Kind::F64 => 2,
            Kind::Str | Kind::Text => 3,
            Kind::Hex | Kind::Xeh => 4,
            Kind::Nibbles => 5,
            Kind::Raw => 6,
            Kind::Code => 7,
        }
    }
}

#[derive(Clone, Debug)]
pub struct FieldType {
    pub kind: Kind,
    pub size: usize,
    /// The label as written in the schema ("dword", "string[64]", "clcode"...).
    pub label: String,
    /// Item-type prefix for Code fields ("iw" for weapons). Not stored in the
    /// four bytes, so it has to come from the table.
    pub prefix: Option<[u8; 2]>,
    /// How many letters follow the prefix in this column's codes (0-3).
    /// Picked from the data by tune_code; decides between byte patterns that
    /// two code shapes share.
    pub code_letters: u8,
    /// Bitmask of letter counts that occur in at least 2% of the column.
    pub code_common: u8,
}

impl FieldType {
    pub fn parse(label: &str) -> Result<FieldType, String> {
        let l = label.trim();
        if let Some(n) = l.strip_prefix("string[").and_then(|r| r.strip_suffix(']')) {
            let size: usize = n.parse().map_err(|_| format!("bad string size in '{l}'"))?;
            if size == 0 {
                return Err(format!("zero-width string '{l}'"));
            }
            return Ok(FieldType { kind: Kind::Str, size, label: l.to_string(), prefix: None, code_letters: 3, code_common: 0b1111 });
        }
        if let Some(n) = l.strip_prefix("raw[").and_then(|r| r.strip_suffix(']')) {
            let size: usize = n.parse().map_err(|_| format!("bad raw size in '{l}'"))?;
            return Ok(FieldType { kind: Kind::Raw, size, label: l.to_string(), prefix: None, code_letters: 3, code_common: 0b1111 });
        }
        let (kind, size) = match l {
            "byte" => (Kind::I8, 1),
            "ubyte" => (Kind::U8, 1),
            "word" => (Kind::I16, 2),
            "uword" => (Kind::U16, 2),
            "dword" | "long" => (Kind::I32, 4),
            "udword" => (Kind::U32, 4),
            "float" => (Kind::F32, 4),
            "double" => (Kind::F64, 8),
            "xeh64" | "qword" => (Kind::U64, 8),
            "hex" => (Kind::Hex, 4),
            "xeh" => (Kind::Xeh, 4),
            "clcode" => (Kind::Code, 4),
            // blob16 / blob32: binary data behind a u16 or u32 length (Map.edf minimaps); kept, not edited.
            // rich: coloured segments as markup (Hint/UIHelp); see rich.rs.
            "text" | "dtext" | "blob16" | "blob32" | "rich" => (Kind::Text, 4),
            "stb" => (Kind::Nibbles, 8),
            "stb4" => (Kind::Nibbles, 4),
            "stb12" => (Kind::Nibbles, 12),
            "stb16" => (Kind::Nibbles, 16),
            "ccode" | "effbttype" | "qitid" | "lqitem" | "qcode" => (Kind::Raw, 4),
            "exclcode" | "store" | "bttype" | "spcode" => (Kind::Raw, 8),
            "bulltype" => (Kind::Raw, 11),
            "param1" => (Kind::Raw, 12),
            "res" => (Kind::Raw, 52),
            other => return Err(format!("unknown field type '{other}'")),
        };
        Ok(FieldType { kind, size, label: l.to_string(), prefix: None, code_letters: 3, code_common: 0b1111 })
    }

    /// Chooses the letter count that reads the most codes in this column.
    pub fn tune_code<'a>(&mut self, samples: impl Iterator<Item = &'a [u8]>) {
        let Some(p) = self.prefix else { return };
        let mut votes = [0usize; 4];
        for b in samples {
            for k in (0..4).rev() {
                if code_parts(p, k, b).is_some() {
                    votes[k as usize] += 1;
                    break;
                }
            }
        }
        // Ties go to the longer letter run, the common RF shape.
        self.code_letters = (0..4u8).rev().max_by_key(|&k| votes[k as usize]).unwrap_or(3);
        let total: usize = votes.iter().sum();
        self.code_common = (0..4u8).filter(|&k| votes[k as usize] * 50 >= total.max(1)).fold(0, |m, k| m | 1 << k);
    }

    pub fn with_prefix(mut self, prefix: &str) -> FieldType {
        let b = prefix.as_bytes();
        if self.kind == Kind::Code && b.len() == 2 && b.iter().all(u8::is_ascii_lowercase) {
            self.prefix = Some([b[0], b[1]]);
        }
        self
    }

    /// Appends the display text for `b` (exactly `self.size` bytes) to `out`.
    pub fn decode(&self, b: &[u8], out: &mut String) {
        self.decode_with_encoding(b, crate::encoding::TextEncoding::Latin1, out);
    }

    /// Appends the display text for `b` using `enc` for `Kind::Str`.
    pub fn decode_with_encoding(&self, b: &[u8], enc: crate::encoding::TextEncoding, out: &mut String) {
        match self.kind {
            Kind::I8 => write_int(out, b[0] as i8 as i64),
            Kind::U8 => write_int(out, b[0] as i64),
            Kind::I16 => write_int(out, i16::from_le_bytes([b[0], b[1]]) as i64),
            Kind::U16 => write_int(out, u16::from_le_bytes([b[0], b[1]]) as i64),
            Kind::I32 => write_int(out, i32::from_le_bytes(b[..4].try_into().unwrap()) as i64),
            Kind::U32 => write_int(out, u32::from_le_bytes(b[..4].try_into().unwrap()) as i64),
            Kind::U64 => {
                let _ = write!(out, "{}", u64::from_le_bytes(b[..8].try_into().unwrap()));
            }
            Kind::F32 => write_float(out, f32::from_le_bytes(b[..4].try_into().unwrap()) as f64, true),
            Kind::F64 => write_float(out, f64::from_le_bytes(b[..8].try_into().unwrap()), false),
            Kind::Xeh => {
                let _ = write!(out, "{:08x}", u32::from_le_bytes(b[..4].try_into().unwrap()));
            }
            Kind::Hex | Kind::Raw => write_hex(out, b),
            Kind::Code => decode_code(self.prefix, self.code_letters, self.code_common, b, out),
            Kind::Text => {}
            Kind::Str => {
                let end = b.iter().position(|&c| c == 0).unwrap_or(b.len());
                out.push_str(&crate::encoding::decode_bytes(enc, &b[..end]));
            }
            Kind::Nibbles => {
                if b.iter().all(|&c| c <= 0xF) {
                    out.extend(b.iter().map(|&c| char::from_digit(c as u32, 16).unwrap()));
                } else {
                    out.push_str("x:");
                    write_hex(out, b);
                }
            }
        }
    }

    pub fn to_text(&self, b: &[u8]) -> String {
        let mut s = String::new();
        self.decode(b, &mut s);
        s
    }

    /// Numeric value for filtering and sorting; None for text-like kinds.
    pub fn number(&self, b: &[u8]) -> Option<f64> {
        Some(match self.kind {
            Kind::I8 => b[0] as i8 as f64,
            Kind::U8 => b[0] as f64,
            Kind::I16 => i16::from_le_bytes([b[0], b[1]]) as f64,
            Kind::U16 => u16::from_le_bytes([b[0], b[1]]) as f64,
            Kind::I32 => i32::from_le_bytes(b[..4].try_into().unwrap()) as f64,
            Kind::U32 | Kind::Xeh => u32::from_le_bytes(b[..4].try_into().unwrap()) as f64,
            Kind::U64 => u64::from_le_bytes(b[..8].try_into().unwrap()) as f64,
            Kind::F32 => f32::from_le_bytes(b[..4].try_into().unwrap()) as f64,
            Kind::F64 => f64::from_le_bytes(b[..8].try_into().unwrap()),
            _ => return None,
        })
    }

    /// Writes `text` into `dst` (exactly `self.size` bytes). On error `dst`
    /// may be partially written — callers encode into scratch space.
    pub fn encode(&self, text: &str, dst: &mut [u8]) -> Result<(), String> {
        self.encode_with_encoding(text, crate::encoding::TextEncoding::Latin1, dst)
    }

    /// Writes `text` into `dst` using `enc` for `Kind::Str`.
    pub fn encode_with_encoding(&self, text: &str, enc: crate::encoding::TextEncoding, dst: &mut [u8]) -> Result<(), String> {
        debug_assert_eq!(dst.len(), self.size);
        if self.kind == Kind::Str {
            let bytes = crate::encoding::encode_str(enc, text)?;
            if bytes.len() > self.size - 1 {
                return Err(format!(
                    "too long: {} bytes in {}, {} max (one byte is the terminator)",
                    bytes.len(),
                    enc.codepage_label(),
                    self.size - 1
                ));
            }
            dst[..bytes.len()].copy_from_slice(&bytes);
            dst[bytes.len()..].fill(0);
            return Ok(());
        }
        match self.kind {
            Kind::I8 => dst[0] = int_in(text, -128, 255, "byte")? as u8,
            Kind::U8 => dst[0] = int_in(text, 0, 255, "ubyte")? as u8,
            Kind::I16 => dst.copy_from_slice(&(int_in(text, -32768, 65535, "word")? as u16).to_le_bytes()),
            Kind::U16 => dst.copy_from_slice(&(int_in(text, 0, 65535, "uword")? as u16).to_le_bytes()),
            // PHP packs dword with pack("i"), so authors write both -1 and
            // 4294967295 for the same bits. Accept the union of both ranges.
            Kind::I32 => dst.copy_from_slice(&(int_in(text, i32::MIN as i64, u32::MAX as i64, &self.label)? as u32).to_le_bytes()),
            Kind::U32 => dst.copy_from_slice(&(int_in(text, i32::MIN as i64, u32::MAX as i64, "udword")? as u32).to_le_bytes()),
            Kind::U64 => {
                let t = text.trim();
                let v = t
                    .parse::<u64>()
                    .or_else(|_| t.parse::<i64>().map(|v| v as u64))
                    .map_err(|_| format!("'{t}' is not a whole number"))?;
                dst.copy_from_slice(&v.to_le_bytes());
            }
            Kind::F32 => {
                let v: f32 = parse_float(text)? as f32;
                dst.copy_from_slice(&v.to_le_bytes());
            }
            Kind::F64 => dst.copy_from_slice(&parse_float(text)?.to_le_bytes()),
            Kind::Xeh => {
                let t = text.trim();
                let v = if t == "-1" {
                    u32::MAX
                } else {
                    let h = t.strip_prefix("0x").or_else(|| t.strip_prefix("0X")).unwrap_or(t);
                    if h.is_empty() || h.len() > 8 {
                        return Err(format!("'{t}' needs 1-8 hex digits"));
                    }
                    u32::from_str_radix(h, 16).map_err(|_| format!("'{t}' is not hex"))?
                };
                dst.copy_from_slice(&v.to_le_bytes());
            }
            Kind::Hex | Kind::Raw => parse_hex_exact(text, dst)?,
            Kind::Code => encode_code(self.prefix, text, dst)?,
            Kind::Text => return Err("text fields are encoded through their table".into()),
            Kind::Str => {
                let mut n = 0;
                for ch in text.chars() {
                    let c = ch as u32;
                    if c > 0xFF {
                        return Err(format!("'{ch}' can't be stored — this field holds 8-bit (Latin-1) text only"));
                    }
                    if c == 0 {
                        return Err("text can't contain a NUL character".into());
                    }
                    if n >= self.size - 1 {
                        let len = text.chars().count();
                        return Err(format!("too long: {len} characters, {} max (one byte is the terminator)", self.size - 1));
                    }
                    dst[n] = c as u8;
                    n += 1;
                }
                dst[n..].fill(0);
            }
            Kind::Nibbles => {
                let t = text.trim();
                if let Some(h) = t.strip_prefix("x:") {
                    parse_hex_exact(h, dst)?;
                } else {
                    if t.len() > self.size {
                        return Err(format!("too many digits: {} of {}", t.len(), self.size));
                    }
                    dst.fill(0);
                    for (i, ch) in t.chars().enumerate() {
                        dst[i] = ch.to_digit(16).ok_or_else(|| format!("'{ch}' is not a hex digit (0-9, a-f)"))? as u8;
                    }
                }
            }
        }
        Ok(())
    }
}

/// High nibble of a code's top byte, from its first letter (the $arrays table in PHP clcode).
fn code_nibble(c: u8) -> u8 {
    const N: [u8; 26] = [4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13];
    N[(c - b'a') as usize]
}

/// A PHP clcode packs "<p0 p1><k letters><5-k digits>" into bytes o0..o3
/// (o0 = most significant): o0 starts at 16*nibble(p0), the letters add into
/// o0, o1, ... in turn, the last two digits go into the next slot as a hex
/// byte ("07" -> 0x07), and the rest stay zero. Returns the letters and that
/// digit byte when `b` fits the shape with exactly `k` letters.
fn code_parts(p: [u8; 2], k: u8, b: &[u8]) -> Option<([u8; 3], u8)> {
    let o = [b[3], b[2], b[1], b[0]];
    let base = 16 * code_nibble(p[0]) as u16;
    let mut letters = [0u8; 3];
    let mut digit = 0u8;
    for i in 0..4usize {
        let v = if i == 0 { (o[0] as u16).checked_sub(base)? } else { o[i] as u16 };
        let ki = k as usize;
        if i < ki {
            if v >= 26 {
                return None;
            }
            letters[i] = b'a' + v as u8;
        } else if i == ki {
            // Codes use decimal digits, so both nibbles must read 0-9.
            if v > 0x99 || v & 0xF > 9 {
                return None;
            }
            digit = v as u8;
        } else if v != 0 {
            return None;
        }
    }
    Some((letters, digit))
}

/// Decodes a 4-byte RF `clcode` with a known 2-letter `prefix` into all valid
/// candidate 7-char codes (trying letter counts 3, 2, 1, 0 in order).
pub fn decode_clcode_candidates(prefix: [u8; 2], b: &[u8]) -> Vec<String> {
    if b.len() < 4 {
        return Vec::new();
    }
    let mut out = Vec::new();
    for k in (0..4u8).rev() {
        if let Some((letters, digit)) = code_parts(prefix, k, b) {
            let mut s = String::with_capacity(7);
            s.push(prefix[0] as char);
            s.push(prefix[1] as char);
            for &c in &letters[..k as usize] {
                s.push(c as char);
            }
            for _ in 0..(3 - k as usize) {
                s.push('0');
            }
            let _ = write!(s, "{digit:02x}");
            out.push(s);
        }
    }
    out
}

fn decode_code(prefix: Option<[u8; 2]>, preferred: u8, common: u8, b: &[u8], out: &mut String) {
    let v = u32::from_le_bytes(b[..4].try_into().unwrap());
    if v == u32::MAX {
        out.push_str("-1");
        return;
    }
    // Columns that hold items of any type (PC-bang rewards) have no prefix:
    // the bytes keep only its first letter, so an item code reads "i?cpc01"
    // (type letter unknown) — or, entered in full, "ircpc01".
    let prefix = prefix.or_else(|| (b[3] >> 4 == 0xC).then_some([b'i', b'?']));
    if let Some(p) = prefix {
        let order: Vec<u8> = std::iter::once(preferred).chain((0..4u8).rev().filter(|&k| k != preferred)).collect();
        let readings: Vec<(u8, [u8; 3], u8)> = order.iter().filter_map(|&k| code_parts(p, k, b).map(|(l, d)| (k, l, d))).collect();
        // Item numbers practically never end in 00, so when the same bytes also
        // read as a shorter code with a real number, that's the one authored.
        let pick = match readings.first() {
            // ...but only switch to a shape this column actually uses.
            Some(&(_, _, 0)) => readings.iter().find(|r| r.2 != 0 && common >> r.0 & 1 == 1).or(readings.first()),
            _ => readings.first(),
        };
        if let Some(&(k, letters, digit)) = pick {
            {
                out.push(p[0] as char);
                out.push(p[1] as char);
                out.extend(letters[..k as usize].iter().map(|&c| c as char));
                // Digits beyond the last two aren't stored; they were zeros.
                for _ in 0..(3 - k as usize) {
                    out.push('0');
                }
                let _ = write!(out, "{digit:02x}");
                return;
            }
        }
    }
    // Not a readable code: keep it exact as hex.
    let _ = write!(out, "#{v:08x}");
}

fn encode_code(prefix: Option<[u8; 2]>, text: &str, dst: &mut [u8]) -> Result<(), String> {
    let t = text.trim();
    if t == "-1" {
        dst.copy_from_slice(&u32::MAX.to_le_bytes());
        return Ok(());
    }
    let hex = t.strip_prefix('#').or_else(|| (t.len() == 8 && t.bytes().all(|c| c.is_ascii_hexdigit())).then_some(t));
    if let Some(h) = hex {
        if h.is_empty() || h.len() > 8 {
            return Err(format!("'{t}' needs 1-8 hex digits after #"));
        }
        let v = u32::from_str_radix(h, 16).map_err(|_| format!("'{t}' is not valid hex"))?;
        dst.copy_from_slice(&v.to_le_bytes());
        return Ok(());
    }
    // Columns that point at items of any type carry no prefix of their own;
    // the code's own first two letters then name the type.
    let own = t.as_bytes();
    let p = match prefix {
        Some(p) => p,
        None if own.len() == 7 && own[0].is_ascii_alphabetic() && (own[1].is_ascii_alphabetic() || own[1] == b'?') => [own[0].to_ascii_lowercase(), own[1].to_ascii_lowercase()],
        None => return Err(format!("'{t}': enter an item code like iwkna01, or hex like #ca0d0001")),
    };
    let (p0, p1) = (p[0] as char, p[1] as char);
    let c = t.to_ascii_lowercase();
    let b = c.as_bytes();
    let shape = || format!("'{t}' isn't a {p0}{p1} item code: 7 characters, '{p0}{p1}' + letters + digits (e.g. {p0}{p1}kna01, {p0}{p1}bb001)");
    if b.len() != 7 || b[..2] != p {
        return Err(shape());
    }
    let k = b[2..].iter().take_while(|c| c.is_ascii_lowercase()).count().min(3);
    let digits = &b[2 + k..];
    if digits.len() < 2 || !digits.iter().all(u8::is_ascii_digit) {
        return Err(shape());
    }
    if digits[..digits.len() - 2].iter().any(|&d| d != b'0') {
        return Err(format!("'{t}': only the last two digits are stored by the format — the others must be 0"));
    }

    let mut o = [0u16; 4];
    o[0] = 16 * code_nibble(p[0]) as u16;
    for i in 0..k {
        o[i] += (b[2 + i] - b'a') as u16;
    }
    o[k] += u16::from_str_radix(std::str::from_utf8(&digits[digits.len() - 2..]).unwrap(), 16).unwrap();
    if o[0] > 0xFF {
        return Err(format!("'{t}': the letter after '{p0}{p1}' is too far into the alphabet for this prefix"));
    }
    dst.copy_from_slice(&[o[3] as u8, o[2] as u8, o[1] as u8, o[0] as u8]);
    Ok(())
}

fn write_int(out: &mut String, v: i64) {
    let _ = write!(out, "{v}");
}

fn write_float(out: &mut String, v: f64, single: bool) {
    // Rust's Display prints the shortest text that parses back to the same
    // bits, which is exactly the round-trip guarantee we need.
    if single {
        let _ = write!(out, "{}", v as f32);
    } else {
        let _ = write!(out, "{v}");
    }
}

fn write_hex(out: &mut String, b: &[u8]) {
    for byte in b {
        let _ = write!(out, "{byte:02x}");
    }
}

fn int_in(text: &str, lo: i64, hi: i64, label: &str) -> Result<i64, String> {
    let t = text.trim();
    if t.is_empty() {
        return Err("empty — this field needs a number".into());
    }
    let v = if let Some(h) = t.strip_prefix("0x").or_else(|| t.strip_prefix("0X")) {
        i64::from_str_radix(h, 16).map_err(|_| format!("'{t}' is not valid hex"))?
    } else {
        t.parse::<i64>().map_err(|_| {
            if t.parse::<f64>().is_ok() {
                format!("'{t}' has a fraction — {label} holds whole numbers only")
            } else {
                format!("'{t}' is not a number")
            }
        })?
    };
    if v < lo || v > hi {
        return Err(format!("{v} is out of range for {label} ({lo} … {hi})"));
    }
    Ok(v)
}

fn parse_float(text: &str) -> Result<f64, String> {
    let t = text.trim();
    if t.is_empty() {
        return Err("empty — this field needs a number".into());
    }
    if t.contains(',') {
        return Err(format!("'{t}' uses a comma — use '.' as the decimal point"));
    }
    t.parse::<f64>().map_err(|_| format!("'{t}' is not a number"))
}

fn parse_hex_exact(text: &str, dst: &mut [u8]) -> Result<(), String> {
    let digits: Vec<u8> = text.bytes().filter(|c| !c.is_ascii_whitespace()).collect();
    let digits = digits.strip_prefix(b"0x").unwrap_or(&digits);
    if digits.len() != dst.len() * 2 {
        return Err(format!("needs exactly {} hex digits ({} bytes), got {}", dst.len() * 2, dst.len(), digits.len()));
    }
    for (i, pair) in digits.chunks(2).enumerate() {
        let s = std::str::from_utf8(pair).map_err(|_| "not hex".to_string())?;
        dst[i] = u8::from_str_radix(s, 16).map_err(|_| format!("'{s}' is not hex"))?;
    }
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    fn round(label: &str, bytes: &[u8]) {
        let t = FieldType::parse(label).unwrap();
        let text = t.to_text(bytes);
        let mut back = vec![0u8; t.size];
        t.encode(&text, &mut back).unwrap_or_else(|e| panic!("{label} '{text}': {e}"));
        assert_eq!(back, bytes, "{label} via '{text}'");
    }

    #[test]
    fn prefixless_item_codes_read_with_an_unknown_type_letter() {
        // PC-bang reward "ircpc01": the bytes keep 'i' but not 'r'.
        let t = FieldType::parse("clcode").unwrap();
        let bytes = [0x01, 0x02, 0x0F, 0xC2];
        assert_eq!(t.to_text(&bytes), "i?cpc01");
        for text in ["i?cpc01", "ircpc01", "IACPC01"] {
            let mut b = [0u8; 4];
            t.encode(text, &mut b).unwrap();
            assert_eq!(b, bytes, "{text}");
        }
        round("clcode", &bytes);
        // Not an item code: stays exact hex.
        assert_eq!(t.to_text(&[0x01, 0x02, 0x03, 0x04]), "#04030201");
    }

    #[test]
    fn every_kind_round_trips() {
        round("byte", &[0xFF]);
        round("ubyte", &[0x80]);
        round("word", &[0x00, 0x80]);
        round("dword", &[0xFF, 0xFF, 0xFF, 0xFF]);
        round("udword", &[0x01, 0x02, 0x03, 0xF4]);
        round("float", &0.1f32.to_le_bytes());
        round("float", &(-3.4028235e38f32).to_le_bytes());
        round("double", &1e-300f64.to_le_bytes());
        round("qword", &u64::MAX.to_le_bytes());
        round("hex", &[0xDE, 0xAD, 0xBE, 0xEF]);
        round("clcode", &[0x01, 0x02, 0x03, 0xC4]);
        let code = FieldType::parse("clcode").unwrap().with_prefix("iw");
        assert_eq!(code.to_text(&[0x01, 0x00, 0x0d, 0xca]), "iwkna01");
        let mut b = [0u8; 4];
        code.encode("iwkna01", &mut b).unwrap();
        assert_eq!(b, [0x01, 0x00, 0x0d, 0xca]);
        assert_eq!(code.to_text(&[0x01, 0x40, 0x0d, 0xca]), "#ca0d4001");
        let cloak = FieldType::parse("clcode").unwrap().with_prefix("ik");
        let mut cloak2 = cloak.clone();
        cloak2.code_letters = 2;
        assert_eq!(cloak2.to_text(&[0x00, 0x20, 0x01, 0xc1]), "ikbb020");
        cloak2.encode("ikbb020", &mut b).unwrap();
        assert_eq!(b, [0x00, 0x20, 0x01, 0xc1]);
        assert!(cloak.encode("ikbb120", &mut b).unwrap_err().contains("last two digits"));
        // Same bytes read as "trqaa00" with 3 letters; tuning picks 0 for traps.
        let mut trap = FieldType::parse("clcode").unwrap().with_prefix("tr");
        trap.code_letters = 0;
        assert_eq!(trap.to_text(&[0x00, 0x00, 0x00, 0x80]), "tr00010");
        round("clcode", &[0xff, 0xff, 0xff, 0xff]);
        // No prefix on the column: the typed code supplies it.
        FieldType::parse("clcode").unwrap().encode("iwkna01", &mut b).unwrap();
        assert_eq!(b, [0x01, 0x00, 0x0d, 0xca]);
        round("stb", &[1, 0, 1, 0, 15, 0, 0, 0]);
        round("stb4", &[0x10, 1, 2, 3]);
        round("bulltype", &[1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11]);
        round("string[8]", b"Blade\0\0\0");
        round("string[4]", &[0xE9, b'a', 0, 0]);
    }

    #[test]
    fn rejects_with_reasons() {
        let mut b = [0u8; 4];
        let s = FieldType::parse("string[4]").unwrap();
        assert!(s.encode("abcd", &mut b).unwrap_err().contains("too long"));
        let w = FieldType::parse("word").unwrap();
        assert!(w.encode("70000", &mut b[..2]).unwrap_err().contains("out of range"));
        let d = FieldType::parse("dword").unwrap();
        assert!(d.encode("1.5", &mut b).unwrap_err().contains("fraction"));
        let f = FieldType::parse("float").unwrap();
        assert!(f.encode("1,5", &mut b).unwrap_err().contains("comma"));
    }

    #[test]
    fn decode_clcode_candidates_matches_store_items() {
        let c1 = decode_clcode_candidates(*b"ia", &[0x04, 0x16, 0x13, 0xc4]);
        assert!(c1.iter().any(|s| s == "iaetw04"), "got {c1:?}");
        let c2 = decode_clcode_candidates(*b"ir", &[0x01, 0x0b, 0x13, 0xd2]);
        assert!(c2.iter().any(|s| s == "irstl01"), "got {c2:?}");
    }

    #[test]
    fn quest_lv_up_text_codes_never_zero_pad() {
        let t = FieldType::parse("string[64]").unwrap();
        for code in [
            "1", "4", "10", "70", "BWB0", "BRB0", "BFB0", "BSB0", "CWB0", "CRB0", "CFB0", "CSB0",
            "AWB0", "ARB0", "ASB0", "ARS1", "ARS2", "Q070000", "Q080000", "Q090000",
        ] {
            let mut buf = [0u8; 64];
            t.encode(code, &mut buf).unwrap();
            assert_eq!(t.to_text(&buf), code, "string[64] altered code {code}");
        }
    }
}
