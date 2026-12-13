//! Map.edf and NDMap.edf: nested records flattened into tables.
//!
//! Map.edf holds, per map, a header, its portals (with a parallel array of
//! portal links), mines and areas, then a trailer; after all maps come two
//! sections of minimap entries, each with its own list of points and a
//! u16-length data blob. NDMap.edf holds the localized names in the same
//! nesting — and stores none of the counts: they come from Map.edf.
//!
//! Every child table starts with a parent column (the parent's row number).
//! Counts are never stored in the tables; serialisation groups child rows by
//! parent, in table order, and writes the counts it finds. Untouched files
//! therefore come back byte for byte, and adding a portal is adding a row.
//!
//! Field meanings follow the community's DATedit definitions (mapcli.strs,
//! Map.edf.strs), which match AoP 4.15's Map.edf on every map.

use crate::doc::Table;
use crate::layout::RawTable;

const MAP_HEAD: usize = 4 + 32 + 128 + 128 + 2; // Index, Name, Location, File, Angle
const MAP_TRAIL: usize = 76;
const PORTAL: usize = 288;
const LINK: usize = 8;
const MINE: usize = 96;
const AREA: usize = 84;
const POINT: usize = 16;

/// Table keys, shared with schemas/aop/map.json and ndmap.json.
pub mod key {
    pub const MAP: u32 = 0;
    pub const PORTAL: u32 = 1;
    pub const MINE: u32 = 2;
    pub const AREA: u32 = 3;
    pub const MINIMAP: u32 = 4;
    pub const MINIMAP_POINT: u32 = 5;
    pub const DETAIL: u32 = 6;
    pub const DETAIL_POINT: u32 = 7;
}

/// Parent tables: children point at their rows by position, so their row
/// count is fixed.
pub fn fixed(layout: crate::layout::Layout, k: u32) -> bool {
    match layout {
        crate::layout::Layout::MapFile => matches!(k, key::MAP | key::MINIMAP | key::DETAIL),
        crate::layout::Layout::NdMap => k == key::MAP,
        _ => false,
    }
}

/// What NDMap needs from Map.edf to find its way.
#[derive(Clone, Debug, Default)]
pub struct MapCounts {
    pub ports: Vec<usize>,
    pub areas: Vec<usize>,
    pub minimap_points: Vec<usize>,
    pub detail_points: Vec<usize>,
}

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
    fn u16(&mut self) -> Option<u16> {
        self.take(2).map(|b| u16::from_le_bytes(b.try_into().unwrap()))
    }
    /// A count that can't possibly be satisfied by the rest of the file is corruption.
    fn count(&mut self, each: usize) -> Option<usize> {
        let n = self.u32()? as usize;
        (n.saturating_mul(each.max(1)) <= self.d.len() - self.p).then_some(n)
    }
}

struct Builder {
    key: u32,
    row_size: usize,
    rows: Vec<u8>,
    texts: Vec<Vec<u8>>,
}

impl Builder {
    fn new(key: u32, row_size: usize) -> Builder {
        Builder { key, row_size, rows: Vec::new(), texts: vec![vec![0]] }
    }
    fn text(&mut self, bytes: &[u8]) {
        self.rows.extend_from_slice(&(self.texts.len() as u32).to_le_bytes());
        self.texts.push(bytes.to_vec());
    }
    fn done(self) -> RawTable {
        let count = self.rows.len() / self.row_size;
        RawTable { key: self.key, row_size: self.row_size, count, rows: self.rows, texts: self.texts }
    }
}

/// Minimap section: `[count]` then per entry `A, B, [len]name, [n]points, [u16 len]data, flag, n as u8`.
fn read_minimap(r: &mut Reader, entries: &mut Builder, points: &mut Builder) -> Option<Vec<usize>> {
    let n = r.count(16)?;
    let mut pts = Vec::with_capacity(n);
    for e in 0..n {
        let head = r.take(8)?;
        entries.rows.extend_from_slice(head);
        let len = r.count(1)?;
        let name = r.take(len)?;
        entries.text(name);
        let k = r.count(POINT)?;
        for _ in 0..k {
            points.rows.extend_from_slice(&(e as u32).to_le_bytes());
            points.rows.extend_from_slice(r.take(POINT)?);
        }
        let dl = r.u16()? as usize;
        let data = r.take(dl)?;
        entries.text(data);
        let tail = r.take(2)?;
        entries.rows.push(tail[0]);
        entries.rows.push(tail[1]);
        pts.push(k);
    }
    Some(pts)
}

pub fn parse_map(d: &[u8]) -> Option<(Vec<RawTable>, MapCounts)> {
    let mut r = Reader { d, p: 0 };
    let mut maps = Builder::new(key::MAP, MAP_HEAD + MAP_TRAIL);
    let mut portals = Builder::new(key::PORTAL, 4 + PORTAL + LINK);
    let mut mines = Builder::new(key::MINE, 4 + MINE);
    let mut areas = Builder::new(key::AREA, 4 + AREA);
    let mut counts = MapCounts::default();

    let n = r.count(MAP_HEAD + MAP_TRAIL + 12)?;
    for m in 0..n {
        let parent = (m as u32).to_le_bytes();
        maps.rows.extend_from_slice(r.take(MAP_HEAD)?);
        let k = r.count(PORTAL + LINK)?;
        let first = portals.rows.len();
        for _ in 0..k {
            portals.rows.extend_from_slice(&parent);
            portals.rows.extend_from_slice(r.take(PORTAL)?);
            portals.rows.extend_from_slice(&[0; LINK]);
        }
        for i in 0..k {
            let at = first + i * portals.row_size + 4 + PORTAL;
            portals.rows[at..at + LINK].copy_from_slice(r.take(LINK)?);
        }
        let mk = r.count(MINE)?;
        for _ in 0..mk {
            mines.rows.extend_from_slice(&parent);
            mines.rows.extend_from_slice(r.take(MINE)?);
        }
        let ak = r.count(AREA)?;
        for _ in 0..ak {
            areas.rows.extend_from_slice(&parent);
            areas.rows.extend_from_slice(r.take(AREA)?);
        }
        maps.rows.extend_from_slice(r.take(MAP_TRAIL)?);
        counts.ports.push(k);
        counts.areas.push(ak);
    }

    let mut mm = Builder::new(key::MINIMAP, 18);
    let mut mm_pts = Builder::new(key::MINIMAP_POINT, 4 + POINT);
    counts.minimap_points = read_minimap(&mut r, &mut mm, &mut mm_pts)?;
    let mut dt = Builder::new(key::DETAIL, 18);
    let mut dt_pts = Builder::new(key::DETAIL_POINT, 4 + POINT);
    counts.detail_points = read_minimap(&mut r, &mut dt, &mut dt_pts)?;
    if r.p != d.len() {
        return None;
    }
    Some((vec![maps.done(), portals.done(), mines.done(), areas.done(), mm.done(), mm_pts.done(), dt.done(), dt_pts.done()], counts))
}

fn parent_of(t: &Table, r: usize) -> usize {
    u32::from_le_bytes(t.row(r)[..4].try_into().unwrap()) as usize
}

/// Child rows of each parent, in table order.
fn grouped(t: &Table, parents: usize) -> Vec<Vec<usize>> {
    let mut g = vec![Vec::new(); parents];
    for r in 0..t.count() {
        if let Some(list) = g.get_mut(parent_of(t, r)) {
            list.push(r);
        }
    }
    g
}

fn text_of(t: &Table, r: usize, off: usize) -> Vec<u8> {
    let id = u32::from_le_bytes(t.row(r)[off..off + 4].try_into().unwrap()) as usize;
    t.texts.borrow().get(id).cloned().unwrap_or_default()
}

fn by_key(tables: &[Table], k: u32) -> &Table {
    tables.iter().find(|t| t.key == k).expect("nested table")
}

const MAX_NDMAP_ENTRIES: usize = 65_536;

/// Rows whose parent doesn't exist would silently vanish on save.
pub fn check(tables: &[Table], ndmap: bool) -> Result<(), String> {
    let pairs: &[(u32, u32)] = if ndmap {
        &[(key::PORTAL, key::MAP), (key::AREA, key::MAP), (key::MINIMAP_POINT, key::MINIMAP), (key::DETAIL_POINT, key::DETAIL)]
    } else {
        &[(key::PORTAL, key::MAP), (key::MINE, key::MAP), (key::AREA, key::MAP), (key::MINIMAP_POINT, key::MINIMAP), (key::DETAIL_POINT, key::DETAIL)]
    };
    for &(child, parent) in pairs {
        let Some(c) = tables.iter().find(|t| t.key == child) else { continue };
        let limit = tables.iter().find(|t| t.key == parent).map(|t| t.count()).unwrap_or(0);
        let limit = if ndmap && parent != key::MAP { MAX_NDMAP_ENTRIES } else { limit };
        for r in 0..c.count() {
            let p = parent_of(c, r);
            if p >= limit {
                return Err(format!("{} row {r} belongs to {} row {p}, which doesn't exist — fix its first column before saving", c.name, parent_name(parent)));
            }
        }
    }
    Ok(())
}

fn parent_name(k: u32) -> &'static str {
    match k {
        key::MAP => "Map",
        key::MINIMAP => "Minimap",
        _ => "Minimap Detail",
    }
}

fn write_minimap(out: &mut Vec<u8>, entries: &Table, points: &Table) {
    let groups = grouped(points, entries.count());
    out.extend_from_slice(&(entries.count() as u32).to_le_bytes());
    for (e, g) in groups.iter().enumerate() {
        let row = entries.row(e);
        if row.len() < 18 {
            out.extend_from_slice(&[0u8; 8]);
            out.extend_from_slice(&0u32.to_le_bytes());
            out.extend_from_slice(&(g.len() as u32).to_le_bytes());
            for &r in g {
                let prow = points.row(r);
                if prow.len() > 4 {
                    out.extend_from_slice(&prow[4..]);
                }
            }
            out.extend_from_slice(&0u16.to_le_bytes());
            out.push(0);
            out.push(g.len().min(u8::MAX as usize) as u8);
            continue;
        }
        out.extend_from_slice(&row[..8]);
        let name = text_of(entries, e, 8);
        out.extend_from_slice(&(name.len() as u32).to_le_bytes());
        out.extend_from_slice(&name);
        out.extend_from_slice(&(g.len() as u32).to_le_bytes());
        for &r in g {
            let prow = points.row(r);
            if prow.len() > 4 {
                out.extend_from_slice(&prow[4..]);
            }
        }
        let data = text_of(entries, e, 12);
        let data_len = data.len().min(u16::MAX as usize);
        out.extend_from_slice(&(data_len as u16).to_le_bytes());
        out.extend_from_slice(&data[..data_len]);
        out.push(row[16]);
        out.push(g.len().min(u8::MAX as usize) as u8);
    }
}

pub fn serialize_map(tables: &[Table]) -> Vec<u8> {
    let maps = by_key(tables, key::MAP);
    let portals = by_key(tables, key::PORTAL);
    let mines = by_key(tables, key::MINE);
    let areas = by_key(tables, key::AREA);
    let n = maps.count();
    let (gp, gm, ga) = (grouped(portals, n), grouped(mines, n), grouped(areas, n));
    let mut out = Vec::with_capacity(maps.rows.len() + portals.rows.len() + mines.rows.len() + areas.rows.len() + 90_000);
    out.extend_from_slice(&(n as u32).to_le_bytes());
    for m in 0..n {
        let row = maps.row(m);
        out.extend_from_slice(&row[..MAP_HEAD]);
        out.extend_from_slice(&(gp[m].len() as u32).to_le_bytes());
        for &r in &gp[m] {
            out.extend_from_slice(&portals.row(r)[4..4 + PORTAL]);
        }
        for &r in &gp[m] {
            out.extend_from_slice(&portals.row(r)[4 + PORTAL..]);
        }
        out.extend_from_slice(&(gm[m].len() as u32).to_le_bytes());
        for &r in &gm[m] {
            out.extend_from_slice(&mines.row(r)[4..]);
        }
        out.extend_from_slice(&(ga[m].len() as u32).to_le_bytes());
        for &r in &ga[m] {
            out.extend_from_slice(&areas.row(r)[4..]);
        }
        out.extend_from_slice(&row[MAP_HEAD..]);
    }
    write_minimap(&mut out, by_key(tables, key::MINIMAP), by_key(tables, key::MINIMAP_POINT));
    write_minimap(&mut out, by_key(tables, key::DETAIL), by_key(tables, key::DETAIL_POINT));
    out
}

// ── NDMap.edf ───────────────────────────────────────────────────────────

const ND_NAME: usize = 64;

/// NDMap tables reuse the Map.edf keys: Map (names), Portal, Area, and the
/// minimap point tables (texts). Container head keeps the two minimap entry
/// counts, which NDMap stores but has no table for.
pub fn parse_ndmap(d: &[u8], c: &MapCounts) -> Option<(Vec<RawTable>, Vec<u8>)> {
    let mut r = Reader { d, p: 0 };
    let n = r.count(ND_NAME)?;
    if n > c.ports.len() {
        return None;
    }
    let mut maps = Builder::new(key::MAP, ND_NAME);
    let mut portals = Builder::new(key::PORTAL, 4 + ND_NAME);
    let mut areas = Builder::new(key::AREA, 4 + ND_NAME);
    for m in 0..n {
        let parent = (m as u32).to_le_bytes();
        maps.rows.extend_from_slice(r.take(ND_NAME)?);
        for _ in 0..c.ports[m] {
            portals.rows.extend_from_slice(&parent);
            portals.rows.extend_from_slice(r.take(ND_NAME)?);
        }
        for _ in 0..c.areas[m] {
            areas.rows.extend_from_slice(&parent);
            areas.rows.extend_from_slice(r.take(ND_NAME)?);
        }
    }
    let mut head = Vec::new();
    let mut sections = Vec::new();
    for (k, pts) in [(key::MINIMAP_POINT, &c.minimap_points), (key::DETAIL_POINT, &c.detail_points)] {
        let entries = r.u32()? as usize;
        if entries > pts.len() {
            return None;
        }
        head.extend_from_slice(&(entries as u32).to_le_bytes());
        let mut b = Builder::new(k, 8);
        for (e, &np) in pts[..entries].iter().enumerate() {
            for _ in 0..np {
                b.rows.extend_from_slice(&(e as u32).to_le_bytes());
                let len = r.count(1)?;
                let name = r.take(len)?;
                b.text(name);
            }
        }
        sections.push(b.done());
    }
    if r.p != d.len() {
        return None;
    }
    let mut out = vec![maps.done(), portals.done(), areas.done()];
    out.extend(sections);
    Some((out, head))
}

pub fn serialize_ndmap(tables: &[Table], head: &[u8]) -> Vec<u8> {
    let maps = by_key(tables, key::MAP);
    let n = maps.count();
    let gp = grouped(by_key(tables, key::PORTAL), n);
    let ga = grouped(by_key(tables, key::AREA), n);
    let portals = by_key(tables, key::PORTAL);
    let areas = by_key(tables, key::AREA);
    let mut out = Vec::new();
    out.extend_from_slice(&(n as u32).to_le_bytes());
    for m in 0..n {
        out.extend_from_slice(maps.row(m));
        for &r in &gp[m] {
            out.extend_from_slice(&portals.row(r)[4..]);
        }
        for &r in &ga[m] {
            out.extend_from_slice(&areas.row(r)[4..]);
        }
    }
    for (i, k) in [key::MINIMAP_POINT, key::DETAIL_POINT].into_iter().enumerate() {
        let t = by_key(tables, k);
        let stored = head.get(i * 4..i * 4 + 4).map(|b| u32::from_le_bytes(b.try_into().unwrap()) as usize).unwrap_or(0);
        let max_parent = (0..t.count())
            .filter_map(|r| parent_of(t, r).checked_add(1))
            .max()
            .unwrap_or(0);
        let entries = max_parent.max(stored).min(MAX_NDMAP_ENTRIES);
        out.extend_from_slice(&(entries as u32).to_le_bytes());
        for g in grouped(t, entries) {
            for r in g {
                let name = text_of(t, r, 4);
                out.extend_from_slice(&(name.len() as u32).to_le_bytes());
                out.extend_from_slice(&name);
            }
        }
    }
    out
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::doc::Document;
    use crate::schema::Registry;
    use std::path::Path;

    #[test]
    fn check_rejects_out_of_range_ndmap_parent() {
        let mut bytes = Vec::new();
        bytes.extend_from_slice(&1u32.to_le_bytes());
        bytes.extend_from_slice(&8u32.to_le_bytes());
        bytes.extend_from_slice(&(MAX_NDMAP_ENTRIES as u32 + 1).to_le_bytes());
        bytes.extend_from_slice(&0u32.to_le_bytes());

        let mut doc = Document::open_bytes(Path::new("test_ndmap.dat"), bytes, &Registry::default()).unwrap();
        doc.tables[0].key = key::MINIMAP_POINT;

        let err = check(&doc.tables, true).unwrap_err();
        assert!(err.contains("doesn't exist"));
    }
}
