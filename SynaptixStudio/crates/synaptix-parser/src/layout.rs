//! Container layouts: where the tables sit inside a decrypted payload.
//!
//! Detection is strict — a layout is only accepted when it accounts for every
//! byte of the file. Anything the parser doesn't model as a table is kept as a
//! raw part and written back verbatim.

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Layout {
    /// Client Item.dat: `[u16 0xF1nn][u32 len][u32 self_offset][body]` repeated.
    F1,
    /// `[2B prefix][n × (len, offset, count)]` then table bodies — what the
    /// old C# converter wrote.
    IndexTable,
    /// Server script: `[count][ncols][row_size][rows]`.
    Server,
    /// `[count][row_size][rows]` repeated to end of file.
    Chain,
    /// Schema-driven, variable-length text (ND files). See stream.rs.
    Stream,
    /// Map.edf: maps with nested portals, mines, areas, minimaps. See nested.rs.
    MapFile,
    /// NDMap.edf: Map.edf's names, nested the same way (counts from Map.edf).
    NdMap,
    /// Hint.edf: hints of coloured text segments. See rich.rs.
    Hint,
    /// UIHelp.edf: help pages per UI slot, coloured segments. See rich.rs.
    UiHelp,
}

impl Layout {
    pub fn tag(self) -> &'static str {
        match self {
            Layout::F1 => "f1",
            Layout::IndexTable => "indextable",
            Layout::Server => "server",
            Layout::Chain => "chain",
            Layout::Stream => "stream",
            Layout::MapFile => "rfmap",
            Layout::NdMap => "rfndmap",
            Layout::Hint => "rfhint",
            Layout::UiHelp => "rfuihelp",
        }
    }

    pub fn code(self) -> u32 {
        match self {
            Layout::F1 => 1,
            Layout::IndexTable => 2,
            Layout::Server => 3,
            Layout::Chain => 4,
            Layout::Stream => 5,
            Layout::MapFile => 6,
            Layout::NdMap => 7,
            Layout::Hint => 8,
            Layout::UiHelp => 9,
        }
    }
}

pub struct RawTable {
    /// Block id for F1, ordinal otherwise — matches `SchemaTable::key`.
    pub key: u32,
    pub row_size: usize,
    pub count: usize,
    pub rows: Vec<u8>,
    /// Stream layouts: the text arena (id 0 is the empty string).
    pub texts: Vec<Vec<u8>>,
}

pub enum Part {
    Table(usize),
    /// F1 block whose body isn't a `[count][row_size]` table.
    F1Raw { id: u16, body: Vec<u8> },
}

pub struct Container {
    pub layout: Layout,
    pub parts: Vec<Part>,
    /// IndexTable's 2-byte prefix; server's column-count word.
    pub head: Vec<u8>,
    /// F1 block ids per table index.
    pub f1_ids: Vec<u16>,
    /// Stream layouts: per table, the declared row-size word if any.
    pub stream_heads: Vec<Option<u32>>,
}

fn u16_at(d: &[u8], p: usize) -> u16 {
    u16::from_le_bytes([d[p], d[p + 1]])
}

fn u32_at(d: &[u8], p: usize) -> u32 {
    u32::from_le_bytes(d[p..p + 4].try_into().unwrap())
}

/// `[count][row_size]` header at `p` describing exactly `len` bytes.
fn table_at(d: &[u8], p: usize, len: usize) -> Option<(usize, usize)> {
    if len < 8 || p.checked_add(len).is_none_or(|end| end > d.len()) {
        return None;
    }
    let count = u32_at(d, p) as i32;
    let rs = u32_at(d, p + 4) as i32;
    if count < 0 || rs <= 0 {
        return None;
    }
    let (count, rs) = (count as usize, rs as usize);
    (count.checked_mul(rs)?.checked_add(8)? == len).then_some((count, rs))
}

pub fn detect(d: &[u8]) -> Result<(Container, Vec<RawTable>), String> {
    if let Some(r) = try_f1(d) {
        return Ok(r);
    }
    if let Some(r) = try_index_table(d) {
        return Ok(r);
    }
    if let Some(r) = try_server(d) {
        return Ok(r);
    }
    if let Some(r) = try_chain(d) {
        return Ok(r);
    }
    Err("unrecognised layout — this file doesn't split into fixed-size tables (variable-length records such as ND text or Resource paths aren't supported yet)".into())
}

fn try_f1(d: &[u8]) -> Option<(Container, Vec<RawTable>)> {
    let mut pos = 0;
    let mut parts = Vec::new();
    let mut tables = Vec::new();
    let mut ids = Vec::new();
    while pos < d.len() {
        if pos + 10 > d.len() {
            return None;
        }
        let id = u16_at(d, pos);
        let len = u32_at(d, pos + 2) as usize;
        let own = u32_at(d, pos + 6) as usize;
        if id >> 8 != 0xF1 || own != pos || pos.checked_add(10).and_then(|b| b.checked_add(len)).is_none_or(|end| end > d.len()) {
            return None;
        }
        let body = pos + 10;
        if let Some((count, rs)) = table_at(d, body, len) {
            parts.push(Part::Table(tables.len()));
            ids.push(id);
            tables.push(RawTable { key: (id & 0xFF) as u32, row_size: rs, count, rows: d[body + 8..body + len].to_vec(), texts: Vec::new() });
        } else {
            parts.push(Part::F1Raw { id, body: d[body..body + len].to_vec() });
        }
        pos = body + len;
    }
    (!tables.is_empty()).then(|| (Container { layout: Layout::F1, parts, head: Vec::new(), f1_ids: ids, stream_heads: Vec::new() }, tables))
}

fn try_index_table(d: &[u8]) -> Option<(Container, Vec<RawTable>)> {
    if d.len() < 14 {
        return None;
    }
    let first_off = u32_at(d, 6) as usize;
    if first_off < 14 || !(first_off - 2).is_multiple_of(12) {
        return None;
    }
    // The directory must fit inside the file; a random header otherwise
    // asks for gigabytes.
    if first_off > d.len() {
        return None;
    }
    let n = (first_off - 2) / 12;
    let mut tables = Vec::with_capacity(n);
    let mut expect = first_off;
    for i in 0..n {
        let e = 2 + i * 12;
        let len = u32_at(d, e) as usize;
        let off = u32_at(d, e + 4) as usize;
        let cnt = u32_at(d, e + 8) as usize;
        if off != expect {
            return None;
        }
        let (count, rs) = table_at(d, off, len)?;
        if count != cnt {
            return None;
        }
        tables.push(RawTable { key: i as u32, row_size: rs, count, rows: d[off + 8..off + len].to_vec(), texts: Vec::new() });
        expect = off + len;
    }
    if expect != d.len() {
        return None;
    }
    let parts = (0..n).map(Part::Table).collect();
    Some((Container { layout: Layout::IndexTable, parts, head: d[..2].to_vec(), f1_ids: Vec::new(), stream_heads: Vec::new() }, tables))
}

fn try_server(d: &[u8]) -> Option<(Container, Vec<RawTable>)> {
    if d.len() < 12 {
        return None;
    }
    let count = u32_at(d, 0) as i32;
    let ncols = u32_at(d, 4) as i32;
    let rs = u32_at(d, 8) as i32;
    if count < 0 || ncols <= 0 || rs <= 0 || ncols >= rs {
        return None;
    }
    let (count, rs) = (count as usize, rs as usize);
    if count.checked_mul(rs)?.checked_add(12)? != d.len() {
        return None;
    }
    let t = RawTable { key: 0, row_size: rs, count, rows: d[12..].to_vec(), texts: Vec::new() };
    Some((Container { layout: Layout::Server, parts: vec![Part::Table(0)], head: d[4..8].to_vec(), f1_ids: Vec::new(), stream_heads: Vec::new() }, vec![t]))
}

fn try_chain(d: &[u8]) -> Option<(Container, Vec<RawTable>)> {
    let mut pos = 0;
    let mut tables = Vec::new();
    while pos < d.len() {
        if pos + 8 > d.len() {
            return None;
        }
        let count = u32_at(d, pos) as i32;
        let rs = u32_at(d, pos + 4) as i32;
        if count < 0 || rs <= 0 {
            return None;
        }
        let len = (count as usize).checked_mul(rs as usize)?.checked_add(8)?;
        let (count, rs) = table_at(d, pos, len)?;
        tables.push(RawTable { key: tables.len() as u32, row_size: rs, count, rows: d[pos + 8..pos + len].to_vec(), texts: Vec::new() });
        pos += len;
    }
    if tables.is_empty() {
        return None;
    }
    let parts = (0..tables.len()).map(Part::Table).collect();
    Some((Container { layout: Layout::Chain, parts, head: Vec::new(), f1_ids: Vec::new(), stream_heads: Vec::new() }, tables))
}

/// Tables are passed as (row_size, count, rows) in table-index order.
pub fn serialize(c: &Container, tables: &[(usize, usize, &[u8])]) -> Vec<u8> {
    let total: usize = tables.iter().map(|t| t.2.len() + 16).sum::<usize>() + 64;
    let mut out = Vec::with_capacity(total);
    let put = |out: &mut Vec<u8>, v: u32| out.extend_from_slice(&v.to_le_bytes());

    match c.layout {
        Layout::F1 => {
            for part in &c.parts {
                match part {
                    Part::Table(i) => {
                        let (rs, count, rows) = tables[*i];
                        let own = out.len() as u32;
                        out.extend_from_slice(&c.f1_ids[*i].to_le_bytes());
                        put(&mut out, (rows.len() + 8) as u32);
                        put(&mut out, own);
                        put(&mut out, count as u32);
                        put(&mut out, rs as u32);
                        out.extend_from_slice(rows);
                    }
                    Part::F1Raw { id, body } => {
                        let own = out.len() as u32;
                        out.extend_from_slice(&id.to_le_bytes());
                        put(&mut out, body.len() as u32);
                        put(&mut out, own);
                        out.extend_from_slice(body);
                    }
                }
            }
        }
        Layout::IndexTable => {
            out.extend_from_slice(&c.head);
            let mut off = 2 + tables.len() * 12;
            for &(_, count, rows) in tables {
                put(&mut out, (rows.len() + 8) as u32);
                put(&mut out, off as u32);
                put(&mut out, count as u32);
                off += rows.len() + 8;
            }
            for &(rs, count, rows) in tables {
                put(&mut out, count as u32);
                put(&mut out, rs as u32);
                out.extend_from_slice(rows);
            }
        }
        Layout::Server => {
            let (rs, count, rows) = tables[0];
            put(&mut out, count as u32);
            out.extend_from_slice(&c.head);
            put(&mut out, rs as u32);
            out.extend_from_slice(rows);
        }
        Layout::Stream | Layout::MapFile | Layout::NdMap | Layout::Hint | Layout::UiHelp => unreachable!("serialised by stream.rs / nested.rs / rich.rs"),
        Layout::Chain => {
            for &(rs, count, rows) in tables {
                put(&mut out, count as u32);
                put(&mut out, rs as u32);
                out.extend_from_slice(rows);
            }
        }
    }
    out
}
