//! Spatial world, `100.0` RF-unit sector grid (`CMapData`), `[u64; 40]` (`2,560`-bit) AOI player
//! visibility bitsets, `CGameObject::CircleReport` (`0x140120C50`) broadcast contract, `CMapOperation`
//! (`0x140136B30`) multi-map loader with SHA-256 `Arc<CBsp>` deduplication, and full binary
//! BSP v39 (`CBsp::LoadBsp` @ `0x140442E50`) + EBP v20 (`CBsp::LoadExtBsp` @ `0x140444600`) collision.

#![allow(non_snake_case, non_camel_case_types, non_upper_case_globals)]

pub mod bsp;
pub mod map_oper;
pub mod mine;
pub mod path_find;
pub mod wall_edits;

use std::collections::HashMap;
use std::sync::Arc;

use bytes::Bytes;
use zs_data::{CExtDummy, _dummy_position, _map_fld, _mon_active_fld, _mon_block_fld, _portal_fld};
use zs_protocol::MAX_PLAYER;

pub use bsp::{
    BspManifestSummary, CBsp, CheckEdge, CheckEdgeEpsilon, GetMatrixFrom3DSMAXMatrix,
    GetNormal_Checked, GetPlaneCrossPoint_FrontDown, MatrixFromQuaternion, MatrixMultiply,
    WorldError, _BSP_C_FACE, _BSP_LEAF, _BSP_NODE, _ENTRY, _TOOL_COL_LEAF, _TOOL_COL_LINE,
    BSP_HEADER_SIZE, BSP_VERSION_V39, EBP_HEADER_SIZE, EBP_VERSION_V20, FACE_ATTR_NO_COLLISION,
};
pub use map_oper::{CMapOperation, MapManifestReport, WorldLoadReport};

/// `100.0` RF-unit sector cell size (`CMapData::_LoadBspSec` @ `.c:168109`, `GetSectorIndex` @ `.c:169287`).
pub const SECTOR_CELL_SIZE_RF: f32 = 100.0;

/// Strict `±23.0` vertical floor window enforced by `CLevel::GetNextYposForServer` @ `0x140425D70` (`.c:555837`).
pub const SERVER_Y_SNAP_ABLE: f32 = 23.0;

/// Outward edge-normal seam tolerance (`+0.01`, rejects `<= -0.01`) in `CBsp::GetYposInLeafUseEdgeNormal` @ `0x140429C90`.
pub const SERVER_EDGE_NORMAL_TOLERANCE: f32 = 0.01;

/// Eye-height vertical shift (`_EYE_POINT = +16.0`) applied to 3D EBP line queries in `CBsp::GetPathCrossPoint` @ `0x1404519D0`.
pub const EBP_EYE_HEIGHT_OFFSET: f32 = 16.0;

/// Number of `u64` words required to represent `MAX_PLAYER` (`2532` bits -> `40 * 64 = 2560` bits).
pub const PLAYER_BITSET_WORDS: usize = MAX_PLAYER.div_ceil(64); // 40

/// Stack-allocated `[u64; 40]` bitset representing up to `2,532` (`0x9E4`) player slot indices
/// for zero-allocation AOI diffing (`entered = next & !prev`, `left = prev & !next`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct PlayerBitset {
    pub words: [u64; PLAYER_BITSET_WORDS],
}

impl Default for PlayerBitset {
    fn default() -> Self {
        Self::EMPTY
    }
}

impl PlayerBitset {
    pub const EMPTY: Self = Self {
        words: [0u64; PLAYER_BITSET_WORDS],
    };

    #[inline]
    pub fn insert(&mut self, slot: u16) {
        let idx = usize::from(slot);
        if idx < MAX_PLAYER {
            self.words[idx >> 6] |= 1u64 << (idx & 63);
        }
    }

    #[inline]
    pub fn remove(&mut self, slot: u16) {
        let idx = usize::from(slot);
        if idx < MAX_PLAYER {
            self.words[idx >> 6] &= !(1u64 << (idx & 63));
        }
    }

    #[inline]
    pub fn contains(&self, slot: u16) -> bool {
        let idx = usize::from(slot);
        idx < MAX_PLAYER && ((self.words[idx >> 6] >> (idx & 63)) & 1) != 0
    }

    #[inline]
    pub fn count(&self) -> u32 {
        self.words.iter().map(|w| w.count_ones()).sum()
    }

    /// Computes `(entered, exited)` visibility transitions between `prev` and `next` AOI snapshots.
    #[inline]
    pub fn diff(prev: &Self, next: &Self) -> (Self, Self) {
        let mut entered = Self::EMPTY;
        let mut exited = Self::EMPTY;
        for i in 0..PLAYER_BITSET_WORDS {
            entered.words[i] = next.words[i] & !prev.words[i];
            exited.words[i] = prev.words[i] & !next.words[i];
        }
        (entered, exited)
    }

    /// Iterates all set player slot indices (`0..2532`) in ascending order using `trailing_zeros`.
    pub fn iter_slots(&self) -> impl Iterator<Item = u16> + '_ {
        self.words.iter().enumerate().flat_map(|(word_idx, &word)| {
            let mut w = word;
            let base = (word_idx * 64) as u16;
            std::iter::from_fn(move || {
                if w == 0 {
                    None
                } else {
                    let tz = w.trailing_zeros() as u16;
                    w &= w - 1;
                    Some(base + tz)
                }
            })
        })
    }
}

/// Exact multi-floor `CollisionLevel` band-ranking formula verified identically across 4.15 ZoneServer
/// (`0x140429500`, `.c:557845-557854`) and 4.15 Client (`sub_8A08C0`).
#[inline]
pub fn CollisionLevel(org_y: f32, band_size: f32, col_y: f32) -> u32 {
    let denom = ((org_y + band_size) - org_y).max(f32::EPSILON);
    if col_y < org_y {
        2 * (((org_y - col_y) / denom) as u32) + 1
    } else {
        2 * (((col_y - org_y) / denom) as u32)
    }
}

/// Resolved portal record paired with its world-space `*dp` `_dummy_position` (`_portal_dummy` @ `.c:168452`).
#[derive(Debug, Clone)]
pub struct PortalDummyEntry {
    pub record: _portal_fld,
    pub dummy: Option<_dummy_position>,
}

/// Resolved monster block record paired with its world-space `*dm` dummies and active spawn sets (`_mon_block` @ `.c:168190`).
#[derive(Debug, Clone)]
pub struct MonsterBlockEntry {
    pub record: _mon_block_fld,
    pub dummies: Vec<_dummy_position>,
    pub is_rotate_block: bool,
    pub active_sets: Vec<Vec<_mon_active_fld>>,
}

/// Native: `class CMapData` (`OpenMap` @ `0x140124BA0`, RVA `0x124BA0`, `.c:167856-168060`).
///
/// Uses a sparse `HashMap<u32, Vec<u16>>` for occupied sector cells (`4,886,442` logical sectors
/// across all 77 maps consume `< 1 MiB` when idle instead of `117.3 MiB` of empty `Vec` headers
/// or `2.54 GiB` of dense bitsets) while preserving `O(occupied)` [`PlayerBitset`] gathering on AOI queries.
#[derive(Debug, Clone)]
pub struct CMapData {
    pub m_pMapSet: _map_fld,
    pub m_Bsp: Arc<CBsp>,
    pub m_Dummy: CExtDummy,
    pub m_pExtDummy_Town: Option<CExtDummy>,
    pub m_pPortal: Vec<PortalDummyEntry>,
    pub m_pStartDummy: Vec<_dummy_position>,
    pub m_pBindDummy: Vec<_dummy_position>,
    pub m_pStoreDummy: Vec<_dummy_position>,
    pub m_pResDummy: Vec<mine::_res_dummy>,
    /// `*dm`, `*dp` and `*dq` places of a dungeon map (`m_tbMonDumPos`, `m_tbPortalDumPos`,
    /// `m_tbQuestDumPos`).
    pub m_pDungeonDummy: Vec<_dummy_position>,
    pub m_pMonBlock: Vec<MonsterBlockEntry>,
    pub m_nMonTotalCount: usize,
    pub m_nSecNumW: usize,
    pub m_nSecNumH: usize,
    m_nTotalSectors: usize,
    sector_players: HashMap<u32, Vec<u16>>,
}

impl CMapData {
    /// Native: `CMapData::OpenMap` @ `0x140124BA0` + `CMapData::_LoadBspSec` @ `.c:168109-168117`:
    /// `nSecNumW = (maxX - minX) / 100 + 1`, `nSecNumH = (maxZ - minZ) / 100 + 1`.
    pub fn OpenMap(map_set: _map_fld, bsp: CBsp) -> Self {
        Self::OpenMap_Shared(map_set, Arc::new(bsp))
    }

    pub fn OpenMap_Shared(map_set: _map_fld, bsp: Arc<CBsp>) -> Self {
        let span_x = (i32::from(bsp.bb_max[0]) - i32::from(bsp.bb_min[0])).max(0) as usize;
        let span_z = (i32::from(bsp.bb_max[2]) - i32::from(bsp.bb_min[2])).max(0) as usize;
        let m_nSecNumW = (span_x / 100) + 1;
        let m_nSecNumH = (span_z / 100) + 1;
        let m_nTotalSectors = m_nSecNumW.saturating_mul(m_nSecNumH).max(1);
        Self {
            m_pMapSet: map_set,
            m_Bsp: bsp,
            m_Dummy: CExtDummy::default(),
            m_pExtDummy_Town: None,
            m_pPortal: Vec::new(),
            m_pStartDummy: Vec::new(),
            m_pBindDummy: Vec::new(),
            m_pStoreDummy: Vec::new(),
            m_pResDummy: Vec::new(),
            m_pDungeonDummy: Vec::new(),
            m_pMonBlock: Vec::new(),
            m_nMonTotalCount: 0,
            m_nSecNumW,
            m_nSecNumH,
            m_nTotalSectors,
            sector_players: HashMap::new(),
        }
    }

    #[inline]
    pub fn total_sectors(&self) -> usize {
        self.m_nTotalSectors
    }

    #[inline]
    pub fn occupied_sector_count(&self) -> usize {
        self.sector_players.len()
    }

    /// Returns the number of players currently registered in `sector_flat` (`O(1)` lookup).
    /// Used by M10 soft AOI culling when a sector exceeds `aoi_dense_sector_threshold` (`> 120`).
    #[inline]
    pub fn sector_player_count(&self, sector_flat: usize) -> usize {
        let Ok(key) = u32::try_from(sector_flat) else {
            return 0;
        };
        self.sector_players.get(&key).map_or(0, Vec::len)
    }

    /// Native: `CMapData::IsMapIn` @ `0x1401285B0` (`.c:169312-169331`):
    /// verifies whether `pos` falls inside the map's root BSP AABB and sector grid.
    #[inline]
    pub fn IsMapIn(&self, pos: [f32; 3]) -> bool {
        let min_x = f32::from(self.m_Bsp.bb_min[0]);
        let max_x = f32::from(self.m_Bsp.bb_max[0]);
        let min_y = f32::from(self.m_Bsp.bb_min[1]);
        let max_y = f32::from(self.m_Bsp.bb_max[1]);
        let min_z = f32::from(self.m_Bsp.bb_min[2]);
        let max_z = f32::from(self.m_Bsp.bb_max[2]);
        pos[0] >= min_x
            && pos[0] <= max_x
            && pos[1] >= min_y - 100.0
            && pos[1] <= max_y + 100.0
            && pos[2] >= min_z
            && pos[2] <= max_z
            && self.GetSectorIndex(pos[0], pos[2]).is_some()
    }

    /// Native: `CMapData::GetSectorIndex` @ `.c:169287-169310`:
    /// `nSecX = int((x - minX) / 100.0)`, `nSecY = int((maxZ - z) / 100.0)`.
    #[inline]
    pub fn GetSectorIndex(&self, x: f32, z: f32) -> Option<(usize, usize, usize)> {
        let min_x = f32::from(self.m_Bsp.bb_min[0]);
        let max_z = f32::from(self.m_Bsp.bb_max[2]);
        if x < min_x || z > max_z {
            return None;
        }
        let sec_x = ((x - min_x) / SECTOR_CELL_SIZE_RF) as usize;
        let sec_y = ((max_z - z) / SECTOR_CELL_SIZE_RF) as usize;
        if sec_x >= self.m_nSecNumW || sec_y >= self.m_nSecNumH {
            return None;
        }
        Some((sec_x, sec_y, sec_y * self.m_nSecNumW + sec_x))
    }

    /// Native: `CMapData::GetPortal` (by portal code) @ `0x140128370` (`.c:169212-169231`)
    pub fn GetPortal(&self, portal_code: &str) -> Option<&PortalDummyEntry> {
        let needle = portal_code.trim();
        self.m_pPortal
            .iter()
            .find(|p| p.record.m_strCode.eq_ignore_ascii_case(needle))
    }

    /// The number of a portal in the packets (`CMapData::GetPortalInx`).
    pub fn GetPortalInx(&self, portal_code: &str) -> Option<usize> {
        let needle = portal_code.trim();
        self.m_pPortal
            .iter()
            .position(|p| p.record.m_strCode.eq_ignore_ascii_case(needle))
    }

    /// Native: `CMapData::GetRandPosInDummy`: a place on the floor of the dummy. `a` and `b` are
    /// random numbers from 0 to 1. Without a floor there it is the centre.
    pub fn rand_pos_in(&self, dummy: &_dummy_position, a: f32, b: f32) -> [f32; 3] {
        let at = |i: usize, t: f32| dummy.m_fMin[i] + (dummy.m_fMax[i] - dummy.m_fMin[i]) * t;
        self.floor_at([at(0, a), dummy.m_fCenterPos[1], at(2, b)]).unwrap_or(dummy.m_fCenterPos)
    }

    /// Native: `CMapData::GetDummyPostion` (`.c:170010`) of a dungeon map.
    pub fn dungeon_dummy(&self, code: &str) -> Option<&_dummy_position> {
        self.m_pDungeonDummy.iter().find(|d| d.m_szCode.eq_ignore_ascii_case(code.trim()))
    }

    /// Native: `CExtDummy::IsInBBox` with the line of the dummy.
    pub fn is_in_dummy(&self, dummy: &_dummy_position, pos: [f32; 3]) -> bool {
        self.m_Dummy.IsInBBox(usize::from(dummy.m_wLineIndex), pos)
    }

    /// The place moved to the floor, when there is one within the reach of a jump.
    pub fn floor_at(&self, pos: [f32; 3]) -> Option<[f32; 3]> {
        let min = [pos[0] - 1.0, pos[1] - 100.0, pos[2] - 1.0];
        let max = [pos[0] + 1.0, pos[1] + 100.0, pos[2] + 1.0];
        let y = self.m_Bsp.GetFirstYpos_BoundsF32(pos, min, max);
        (y > -65_000.0).then_some([pos[0], y, pos[2]])
    }

    /// Native: `CMapData::_LoadStoreDummy` lookup (`m_pStoreDummy`, `*sd` tokens in `<map>.spt`).
    pub fn find_store_dummy(&self, dummy_code: &str) -> Option<&_dummy_position> {
        let needle = dummy_code.trim();
        if needle.is_empty() {
            return None;
        }
        self.m_pStoreDummy
            .iter()
            .find(|d| d.m_szCode.eq_ignore_ascii_case(needle))
    }

    pub fn insert_player_in_sector(&mut self, sector_flat: usize, player_slot: u16) {
        if usize::from(player_slot) >= MAX_PLAYER || sector_flat >= self.m_nTotalSectors {
            return;
        }
        let Ok(key) = u32::try_from(sector_flat) else {
            return;
        };
        let sec = self.sector_players.entry(key).or_default();
        if !sec.contains(&player_slot) {
            sec.push(player_slot);
        }
    }

    pub fn remove_player_from_sector(&mut self, sector_flat: usize, player_slot: u16) {
        let Ok(key) = u32::try_from(sector_flat) else {
            return;
        };
        let mut remove_key = false;
        if let Some(sec) = self.sector_players.get_mut(&key) {
            if let Some(pos) = sec.iter().position(|&s| s == player_slot) {
                sec.swap_remove(pos);
            }
            remove_key = sec.is_empty();
        }
        if remove_key {
            self.sector_players.remove(&key);
        }
    }

    /// Gathers all active player slots within `m_nRadius` sectors around `(center_sec_x, center_sec_y)`
    /// into a stack-allocated [`PlayerBitset`] (`[u64; 40]`).
    #[inline]
    pub fn gather_aoi_players(&self, center_sec_x: usize, center_sec_y: usize) -> PlayerBitset {
        let radius = self.m_pMapSet.m_nRadius.max(1) as usize;
        self.gather_aoi_players_radius(center_sec_x, center_sec_y, radius)
    }

    /// Native: `CMapData::GetRectInRadius` @ `.c:76787` (used by `CircleReport` with `m_nRadius`
    /// and by `CPlayer::pc_ChatCircleRequest` @ `0x140060850` with `radius = 3`).
    pub fn gather_aoi_players_radius(
        &self,
        center_sec_x: usize,
        center_sec_y: usize,
        radius: usize,
    ) -> PlayerBitset {
        if self.sector_players.is_empty() {
            return PlayerBitset::EMPTY;
        }
        let x0 = center_sec_x.saturating_sub(radius);
        let x1 = (center_sec_x + radius).min(self.m_nSecNumW.saturating_sub(1));
        let y0 = center_sec_y.saturating_sub(radius);
        let y1 = (center_sec_y + radius).min(self.m_nSecNumH.saturating_sub(1));

        let mut acc = PlayerBitset::EMPTY;
        for sy in y0..=y1 {
            let row_base = sy * self.m_nSecNumW;
            for sx in x0..=x1 {
                if let Ok(key) = u32::try_from(row_base + sx) {
                    if let Some(slots) = self.sector_players.get(&key) {
                        for &slot in slots {
                            acc.insert(slot);
                        }
                    }
                }
            }
        }
        acc
    }
}

/// Trait modeling native `CGameObject::CircleReport` (`0x140120C50` & `0x140120F90`) encrypt-once fan-out.
/// Logged in `docs/SYMBOL_CONCORDANCE.md`.
pub trait CircleReportTarget {
    /// Native: `CGameObject::CircleReport` (4-arg overload) @ `0x140120C50` (`.c:165671-165740`)
    fn CircleReport(&self, recipients: &PlayerBitset, encrypted_envelope: Bytes);

    /// Native: `CGameObject::CircleReport` (5-arg overload) @ `0x140120F90` (`.c:165741-165815`)
    fn CircleReport_ExceptSerial(
        &self,
        recipients: &PlayerBitset,
        except_slot: Option<u16>,
        encrypted_envelope: Bytes,
    );
}

#[cfg(test)]
mod tests {
    use std::path::Path;

    use zs_data::CaseSafeFs;

    use super::*;

    #[test]
    fn player_bitset_supports_full_2532_capacity_and_aoi_diff() {
        let mut prev = PlayerBitset::EMPTY;
        prev.insert(0);
        prev.insert(1200);
        prev.insert(2531);

        let mut next = PlayerBitset::EMPTY;
        next.insert(1200);
        next.insert(2531);
        next.insert(42);

        let (entered, exited) = PlayerBitset::diff(&prev, &next);
        assert_eq!(entered.iter_slots().collect::<Vec<_>>(), vec![42]);
        assert_eq!(exited.iter_slots().collect::<Vec<_>>(), vec![0]);
    }

    #[test]
    fn collision_level_ranks_band_0_above_band_1_exactly_like_native() {
        assert_eq!(CollisionLevel(100.0, 23.0, 105.0), 0);
        assert_eq!(CollisionLevel(100.0, 23.0, 95.0), 1);
        assert_eq!(CollisionLevel(100.0, 23.0, 130.0), 2);
    }

    #[test]
    fn sector_grid_matches_neutralc_root_bounds_with_sparse_zero_idle_storage() {
        let map_set = _map_fld {
            m_dwIndex: 0,
            m_strCode: "NeutralC".to_string(),
            m_strFileName: "NeutralC".to_string(),
            m_nMapType: 0,
            m_nLayerNum: 1,
            m_nRaceVillageCode: 1,
            m_nMonsterSetFileNum: 1,
            m_nMapClass: 0,
            m_nRadius: 7,
            m_nLevelLimit: 1,
            m_nUpLevelLim: -1,
            m_nPotionLim: 20100,
            m_nRacePvpUsable: [0, 1, 0],
        };
        let bsp = CBsp {
            m_bLoaded: true,
            bb_min: [-13_570, -2_014, -11_420],
            bb_max: [14_006, 5_912, 18_866],
            ..Default::default()
        };
        let mut map = CMapData::OpenMap(map_set, bsp);
        assert_eq!(map.m_nSecNumW, 276);
        assert_eq!(map.m_nSecNumH, 303);
        assert_eq!(map.total_sectors(), 276 * 303);
        assert_eq!(map.occupied_sector_count(), 0);

        let (sx, sy, flat) = map.GetSectorIndex(0.0, 0.0).unwrap();
        map.insert_player_in_sector(flat, 777);
        assert_eq!(map.occupied_sector_count(), 1);
        let aoi = map.gather_aoi_players(sx, sy);
        assert!(aoi.contains(777));
        assert_eq!(aoi.count(), 1);

        map.remove_player_from_sector(flat, 777);
        assert_eq!(map.occupied_sector_count(), 0);
        let aoi_after = map.gather_aoi_players(sx, sy);
        assert_eq!(aoi_after.count(), 0);
    }

    #[test]
    fn synthetic_ebp_vertical_quad_blocks_eye_height_ray_and_allows_overpass() {
        // Build a minimal 2-node (1 leaf) BSP + 1 vertical EBP wall at Z = 0, X in [-50..50], Y in [0..30]
        let mut bsp = CBsp {
            m_bLoaded: true,
            m_bLoadedEbp: true,
            bb_min: [-500, -500, -500],
            bb_max: [500, 500, 500],
            mCNNormal: vec![[0.0, 1.0, 0.0]],
            mNode: vec![
                _BSP_NODE::default(),
                _BSP_NODE {
                    f_normal_id: 0,
                    d: -10_000.0,
                    front: -2, // leaf 1
                    back: -1,  // leaf 0
                    bb_min: [-500, -500, -500],
                    bb_max: [500, 500, 500],
                },
            ],
            mLeaf: vec![_BSP_LEAF::default(), _BSP_LEAF::default()],
            mCFVertex: vec![[0.0; 3], [-50.0, 0.0, 0.0], [50.0, 0.0, 0.0]],
            mCFLine: vec![
                _TOOL_COL_LINE::default(),
                _TOOL_COL_LINE {
                    attr: 0,
                    start_v: 1,
                    end_v: 2,
                    height: 30.0,
                    front: 0,
                    back: 0,
                },
            ],
            mCFLineId: vec![1],
            mCFLeaf: vec![
                _TOOL_COL_LEAF::default(),
                _TOOL_COL_LEAF {
                    start_id: 0,
                    line_num: 1,
                },
            ],
            ..Default::default()
        };
        bsp.SetCFNormal();

        // Ground-level walk (Y=0 -> shifted to eye height Y=16, inside [0..30] wall) MUST collide!
        assert!(!bsp.CanYouGoThere([0.0, 0.0, -20.0], [0.0, 0.0, 20.0]));
        // Overpass walk (Y=40 -> shifted to eye height Y=56, above wall top Y=30) MUST pass cleanly!
        assert!(bsp.CanYouGoThere([0.0, 40.0, -20.0], [0.0, 40.0, 20.0]));
    }

    #[test]
    fn live_rf_bin_manifest_and_dungeon00_neutralbs1_bsp_ebp_raycast_if_present() {
        let live_rf_bin = Path::new(env!("CARGO_MANIFEST_DIR"))
            .parent()
            .unwrap()
            .parent()
            .unwrap()
            .parent()
            .unwrap()
            .join("RFO_AoP_415/Server/Zoneserver/RF_Bin");
        if !live_rf_bin.exists() {
            return;
        }
        let vfs = CaseSafeFs::build(&live_rf_bin).unwrap();

        // 1. Validate all 77 maps' BSP v39 + EBP v20 headers, leaf parity, .spt, portals, and blocks
        let manifest = CMapOperation::ValidateMapsManifest(&vfs).unwrap();
        assert_eq!(manifest.map_count, 77);
        assert!(manifest.total_portals > 100);
        assert!(manifest.total_bsp_leaves > 500_000);

        // 2. Full sequential stream load of Dungeon00.bsp (corrupt stored offsets stress-test!) + Dungeon00.ebp
        let d00_bsp = vfs.read_bytes("Map/Dungeon00/Dungeon00.bsp").unwrap();
        let d00_ebp = vfs.read_bytes("Map/Dungeon00/Dungeon00.ebp").unwrap();
        let d00_r3m = vfs.read_bytes("Map/Dungeon00/Dungeon00.r3m").ok();
        let mut d00 = CBsp::LoadBsp_FromBytes("Dungeon00", &d00_bsp, d00_r3m.as_deref()).unwrap();
        d00.LoadExtBsp_FromBytes("Dungeon00", &d00_ebp).unwrap();
        assert!(d00.IsLoaded());
        assert!(d00.m_bLoadedEbp);
        assert!(!d00.mCFace.is_empty());

        // 3. Load NeutralBS1 (Bellato HQ) BSP + EBP + R3M + portal dummy and verify floor snap (`±23.0`)
        let nbs1_bsp = vfs.read_bytes("Map/NeutralBS1/NeutralBS1.bsp").unwrap();
        let nbs1_ebp = vfs.read_bytes("Map/NeutralBS1/NeutralBS1.ebp").unwrap();
        let nbs1_r3m = vfs.read_bytes("Map/NeutralBS1/NeutralBS1.r3m").ok();
        let mut nbs1 =
            CBsp::LoadBsp_FromBytes("NeutralBS1", &nbs1_bsp, nbs1_r3m.as_deref()).unwrap();
        nbs1.LoadExtBsp_FromBytes("NeutralBS1", &nbs1_ebp).unwrap();

        // Portal `dpgoto_bellato_hq` sits at (-3806.0, 762.0, -2872.0) in NeutralBS1.spt
        let ground_y = nbs1.GetFirstYpos([-3806.0, 762.0, -2872.0], 0);
        assert!(ground_y < 10_000.0 && ground_y > -10_000.0);
        let snapped = nbs1
            .GetNextYposForServer(
                [-3806.0, ground_y + 5.0, -2872.0],
                [-3806.0, ground_y + 5.0, -2872.0],
            )
            .unwrap();
        assert!((snapped - ground_y).abs() <= SERVER_Y_SNAP_ABLE);
    }
}
