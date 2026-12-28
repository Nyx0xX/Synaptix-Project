//! `Map/MAPDATA.DAT`: which region of a map a place belongs to (`LoadRegionData`, `.c:171176`).

use crate::CaseSafeFs;

/// Outside of every region (`(unsigned short)-1`).
pub const NO_REGION: u16 = u16::MAX;

#[derive(Debug, Clone, Default, PartialEq)]
pub struct RegionMap {
    /// Name of the map, in lower case.
    pub map: String,
    height: u32,
    width: u32,
    count: u16,
    /// Cell behind the last one of a run, and the region of the run.
    runs: Vec<(u32, u8)>,
}

struct Reader<'a>(&'a [u8]);

impl<'a> Reader<'a> {
    fn take(&mut self, len: usize) -> Option<&'a [u8]> {
        let (head, rest) = self.0.split_at_checked(len)?;
        self.0 = rest;
        Some(head)
    }

    fn number(&mut self) -> Option<u32> {
        Some(u32::from_le_bytes(self.take(4)?.try_into().ok()?))
    }
}

impl RegionMap {
    fn read(r: &mut Reader<'_>) -> Option<Self> {
        let (height, width) = (r.number()?, r.number()?);
        let name = r.number()? as usize;
        let name = r.take(name)?.split(|b| *b == 0).next()?;
        let count = r.number()?;
        // Colour, place and sound of each region are only for the client.
        r.take(16 * count as usize)?;
        let len = r.number()? as usize;
        let mut end = 0;
        let runs = r.take(len)?.chunks_exact(3).map(|c| {
            end += u32::from(u16::from_le_bytes([c[0], c[1]])) + 1;
            (end, c[2])
        });
        Some(Self {
            map: String::from_utf8_lossy(name).to_ascii_lowercase(),
            height,
            width,
            count: count as u16,
            runs: runs.collect(),
        })
    }

    /// `GetRegionIndex` (`.c:171337`): `x` from the west, `y` from the north edge of a map with
    /// this size.
    pub fn index_at(&self, x: f32, y: f32, size: [f32; 2]) -> u16 {
        // Truncated to whole numbers first, like the original.
        let cell = |v: f32, cells: u32, len: f32| {
            let len = (len as u64).max(1);
            (v >= 0.0).then(|| u64::from(cells) * (v as u64) / len).filter(|c| *c < u64::from(cells))
        };
        let (Some(col), Some(row)) = (cell(x, self.width, size[0]), cell(y, self.height, size[1])) else {
            return 0;
        };
        let at = (u64::from(self.width) * row + col) as u32;
        let run = self.runs.partition_point(|(end, _)| *end <= at);
        let region = self.runs.get(run).map(|r| u16::from(r.1));
        region.filter(|r| *r < self.count).unwrap_or(NO_REGION)
    }
}

pub fn load(vfs: &CaseSafeFs) -> Vec<RegionMap> {
    let Ok(bytes) = vfs.read_bytes("Map/MAPDATA.DAT") else {
        tracing::warn!("Map/MAPDATA.DAT is missing: no region names");
        return Vec::new();
    };
    let mut r = Reader(&bytes);
    let maps = r.number().unwrap_or(0);
    (0..maps).map_while(|_| RegionMap::read(&mut r)).collect()
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn the_shipped_file_covers_every_cell_of_its_maps() {
        let root = std::path::Path::new(env!("CARGO_MANIFEST_DIR"))
            .join("../../../RFO_AoP_415/Server/Zoneserver/RF_Bin");
        let Ok(vfs) = CaseSafeFs::build(&root) else { return };
        let maps = load(&vfs);
        assert_eq!(maps.len(), 30);
        for m in &maps {
            assert_eq!(m.runs.last().map(|r| r.0), Some(m.width * m.height), "{}", m.map);
        }
        let first = &maps[0];
        assert_eq!((first.map.as_str(), first.count), ("neutralb", 10));
        assert_eq!(first.index_at(0.0, 0.0, [100.0, 100.0]), NO_REGION);
        assert_eq!(first.index_at(-1.0, 0.0, [100.0, 100.0]), 0);
    }
}
