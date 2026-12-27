//! Multi-map orchestrator (`CMapOperation` @ `0x140136B30` / `LoadMaps` @ `0x140136F80`) with
//! SHA-256 `Arc<CBsp>` deduplication across shared channel/dungeon maps (`40` unique BSPs across
//! `77` `Map_Data.spt` entries) and fast `--check-config` manifest verification.

use std::collections::HashMap;
use std::sync::Arc;

use sha2::{Digest, Sha256};
use zs_data::{
    parse_map_data_spt, CDummyPosTable, CExtDummy, CRecordData, CaseSafeFs, MonsterSetIni,
    _dummy_position, _mon_active_fld, _mon_block_fld, _portal_fld,
};

use crate::bsp::{CBsp, WorldError};
use crate::{CMapData, MonsterBlockEntry, PortalDummyEntry};

#[derive(Debug, Clone, Copy, Default, PartialEq, Eq)]
pub struct MapManifestReport {
    pub map_count: usize,
    pub total_sectors: usize,
    pub total_portals: usize,
    pub total_mon_blocks: usize,
    pub total_bsp_leaves: usize,
    pub total_ebp_lines: usize,
}

#[derive(Debug, Clone, Copy, Default, PartialEq, Eq)]
pub struct WorldLoadReport {
    pub map_count: usize,
    pub unique_bsp_count: usize,
    pub total_sectors: usize,
    pub total_portals: usize,
    pub total_store_dummies: usize,
    pub total_mon_blocks: usize,
    pub total_mon_spawn_cap: usize,
}

/// Native: `class CMapOperation` (`g_MapOper` @ `.c:33376`, `Init` @ `0x140136B30`, `LoadMaps` @ `0x140136F80`).
#[derive(Debug, Clone, Default)]
pub struct CMapOperation {
    pub m_Maps: Vec<CMapData>,
    code_to_index: HashMap<String, usize>,
}

impl CMapOperation {
    /// Fast `< 50 ms`, `< 5 MiB` RAM `--check-config` manifest verifier across all 77 maps in `Map_Data.spt`:
    /// verifies every `.bsp` v39 stream size & root `mNode[1]` bounds, `.ebp` v20 stream & `CFLeaf` leaf parity,
    /// `<map>.spt`, `-[PORTAL].dat` (`376 B`), and `-[BLOCK].dat` (`1444 B`).
    pub fn ValidateMapsManifest(vfs: &CaseSafeFs) -> Result<MapManifestReport, WorldError> {
        let spt_bytes = vfs.read_bytes("Map/Map_Data.spt")?;
        let spt_text = String::from_utf8_lossy(&spt_bytes);
        let map_flds = parse_map_data_spt(&spt_text)?;

        let mut report = MapManifestReport {
            map_count: map_flds.len(),
            ..Default::default()
        };

        for fld in &map_flds {
            let fname = &fld.m_strFileName;
            let bsp_bytes = vfs.read_bytes(&format!("Map/{fname}/{fname}.bsp"))?;
            let ebp_bytes = vfs.read_bytes(&format!("Map/{fname}/{fname}.ebp"))?;
            let summary = CBsp::inspect_manifest_headers(fname, &bsp_bytes, &ebp_bytes)?;

            let span_x = (i32::from(summary.bb_max[0]) - i32::from(summary.bb_min[0])).max(0) as usize;
            let span_z = (i32::from(summary.bb_max[2]) - i32::from(summary.bb_min[2])).max(0) as usize;
            let sec_w = (span_x / 100) + 1;
            let sec_h = (span_z / 100) + 1;
            report.total_sectors += sec_w * sec_h;
            report.total_bsp_leaves += summary.leaf_count;
            report.total_ebp_lines += summary.ebp_line_count;

            let _spt = vfs.read_bytes(&format!("Map/{fname}/{fname}.spt"))?;
            let portal_bytes = vfs.read_bytes(&format!("Map/{fname}/{fname}-[PORTAL].dat"))?;
            let portal_tbl = CRecordData::LoadRecordData_FromBytes(
                format!("{fname}-[PORTAL].dat"),
                &portal_bytes,
                Some(_portal_fld::SIZE),
            )?;
            report.total_portals += portal_tbl.record_count();

            if fld.m_nMapType != 2 {
                let blk_rel = format!("Map/{fname}/{fname}-[BLOCK].dat");
                if vfs.contains(&blk_rel) {
                    let blk_bytes = vfs.read_bytes(&blk_rel)?;
                    let blk_tbl = CRecordData::LoadRecordData_FromBytes(
                        &blk_rel,
                        &blk_bytes,
                        Some(_mon_block_fld::SIZE),
                    )?;
                    report.total_mon_blocks += blk_tbl.record_count();
                }
            }
        }

        Ok(report)
    }

    /// Native: `CMapOperation::Init` (`0x140136B30`) -> `CMapOperation::LoadMaps` (`0x140136F80`).
    /// Loads all maps from `Map/Map_Data.spt`, deduplicating identical `.bsp`/`.ebp`/`.r3m` triples
    /// (`40` unique geometries across `77` maps) into shared `Arc<CBsp>` instances.
    pub fn LoadMaps(
        vfs: &CaseSafeFs,
        monster_set: Option<&MonsterSetIni>,
    ) -> Result<(Self, WorldLoadReport), WorldError> {
        Self::LoadMaps_Where(vfs, monster_set, |_| true)
    }

    /// [`Self::LoadMaps`] for some of the maps only.
    pub fn LoadMaps_Where(
        vfs: &CaseSafeFs,
        monster_set: Option<&MonsterSetIni>,
        wanted: impl Fn(&crate::_map_fld) -> bool,
    ) -> Result<(Self, WorldLoadReport), WorldError> {
        let spt_bytes = vfs.read_bytes("Map/Map_Data.spt")?;
        let spt_text = String::from_utf8_lossy(&spt_bytes);
        let mut map_flds = parse_map_data_spt(&spt_text)?;
        map_flds.retain(wanted);

        let mut bsp_cache: HashMap<[u8; 32], Arc<CBsp>> = HashMap::new();
        let mut maps = Vec::with_capacity(map_flds.len());
        let mut code_to_index = HashMap::with_capacity(map_flds.len());
        let mut report = WorldLoadReport {
            map_count: map_flds.len(),
            ..Default::default()
        };

        for mut fld in map_flds {
            // Native `CMapData::OpenMap` (`.c:167895-167898`) clamps normal field maps (`m_nMapType == 0`) to 1 layer/set.
            if fld.m_nMapType == 0 && fld.m_nLayerNum > 1 {
                fld.m_nLayerNum = 1;
            }
            if fld.m_nMapType == 0 && fld.m_nMonsterSetFileNum > 1 {
                fld.m_nMonsterSetFileNum = 1;
            }

            let fname = fld.m_strFileName.clone();
            let bsp_bytes = vfs.read_bytes(&format!("Map/{fname}/{fname}.bsp"))?;
            let ebp_bytes = vfs.read_bytes(&format!("Map/{fname}/{fname}.ebp"))?;
            let r3m_rel = format!("Map/{fname}/{fname}.r3m");
            let r3m_bytes = if vfs.contains(&r3m_rel) {
                vfs.read_bytes(&r3m_rel).ok()
            } else {
                None
            };

            // Include `.bsp` + `.ebp` + optional `.r3m` inside the SHA-256 cache digest so
            // maps with distinct R3M non-collidable face masks never collide in `bsp_cache`.
            let mut hasher = Sha256::new();
            hasher.update((bsp_bytes.len() as u64).to_le_bytes());
            hasher.update(&bsp_bytes);
            hasher.update((ebp_bytes.len() as u64).to_le_bytes());
            hasher.update(&ebp_bytes);
            match &r3m_bytes {
                Some(r3m) => {
                    hasher.update([1u8]);
                    hasher.update((r3m.len() as u64).to_le_bytes());
                    hasher.update(r3m);
                }
                None => {
                    hasher.update([0u8]);
                }
            }
            let digest: [u8; 32] = hasher.finalize().into();

            let shared_bsp = if let Some(existing) = bsp_cache.get(&digest) {
                Arc::clone(existing)
            } else {
                let mut parsed =
                    CBsp::LoadBsp_FromBytes(&fname, &bsp_bytes, r3m_bytes.as_deref())?;
                parsed.LoadExtBsp_FromBytes(&fname, &ebp_bytes)?;
                crate::wall_edits::apply(&fname, &mut parsed);
                let arc = Arc::new(parsed);
                bsp_cache.insert(digest, Arc::clone(&arc));
                arc
            };

            let mut map_data = CMapData::OpenMap_Shared(fld.clone(), shared_bsp);

            // Load `<map>.spt` & optional `<map>EXT.spt` (`CMapData::OpenMap` `.c:167954-167963`)
            let map_spt_bytes = vfs.read_bytes(&format!("Map/{fname}/{fname}.spt"))?;
            let map_spt_text = String::from_utf8_lossy(&map_spt_bytes);
            map_data.m_Dummy = CExtDummy::LoadExtDummy_FromStr(&map_spt_text);

            let ext_rel = format!("Map/{fname}/{fname}EXT.spt");
            if vfs.contains(&ext_rel) {
                if let Ok(ext_bytes) = vfs.read_bytes(&ext_rel) {
                    if !ext_bytes.is_empty() {
                        let ext_txt = String::from_utf8_lossy(&ext_bytes);
                        map_data.m_pExtDummy_Town = Some(CExtDummy::LoadExtDummy_FromStr(&ext_txt));
                    }
                }
            }

            // Load `*ds` start dummies (`CMapData::_LoadStart` @ `0x140126D00`, `.c:168639-168742`),
            // `*bd` bind dummies (`CMapData::_LoadBind` @ `0x140127100`, `.c:168743-168815`),
            // and `*sd` store dummies (`CMapData::_LoadStoreDummy` @ `0x140126830`, `.c:168517-168595`).
            Self::load_map_start_and_bind_dummies(&map_spt_text, &mut map_data);
            CMapData::load_resource_dummies(&map_spt_text, Self::convert_dummy_to_world, &mut map_data);
            if fld.m_nMapType == 1 {
                for prefix in ["*dm", "*dp", "*dq"] {
                    let table = CDummyPosTable::LoadDummyPosition_FromStr(&map_spt_text, prefix);
                    for mut dummy in table.m_pDumPos {
                        Self::convert_dummy_to_world(&map_data, &mut dummy);
                        map_data.m_pDungeonDummy.push(dummy);
                    }
                }
            }
            report.total_store_dummies += map_data.m_pStoreDummy.len();

            // Load portals (`CMapData::_LoadPortal` @ `0x1401263D0`, `.c:168406-168512`)
            Self::load_map_portals(vfs, &fname, &map_spt_text, &mut map_data)?;
            report.total_portals += map_data.m_pPortal.len();

            // Load monster blocks (`CMapData::_LoadMonBlk` @ `0x140125670`, `.c:168124-168402`)
            if fld.m_nMapType != 2 {
                Self::load_map_mon_blocks(vfs, &fname, &map_spt_text, monster_set, &mut map_data)?;
                report.total_mon_blocks += map_data.m_pMonBlock.len();
                report.total_mon_spawn_cap += map_data.m_nMonTotalCount;
            }

            report.total_sectors += map_data.total_sectors();
            let idx = maps.len();
            code_to_index.insert(fld.m_strCode.to_ascii_lowercase(), idx);
            maps.push(map_data);
        }

        report.unique_bsp_count = bsp_cache.len();
        Ok((
            Self {
                m_Maps: maps,
                code_to_index,
            },
            report,
        ))
    }

    /// Widens `i32` local dummy AABB bounds to `i64` before midpoint/span arithmetic so extreme
    /// coordinates never overflow in debug builds (`CMapData::ConvertLocalToWorldDummy` @ `0x140129770`).
    fn convert_dummy_to_world(map: &CMapData, pos: &mut _dummy_position) {
        let li = usize::from(pos.m_wLineIndex);
        let min0 = i64::from(pos.m_zLocalMin[0]);
        let min1 = i64::from(pos.m_zLocalMin[1]);
        let min2 = i64::from(pos.m_zLocalMin[2]);
        let max0 = i64::from(pos.m_zLocalMax[0]);
        let max1 = i64::from(pos.m_zLocalMax[1]);
        let max2 = i64::from(pos.m_zLocalMax[2]);

        let lmin = [min0 as f32, min1 as f32, min2 as f32];
        let lmax = [max0 as f32, max1 as f32, max2 as f32];
        let lrt = [lmax[0], lmin[1], lmin[2]];
        let llb = [lmin[0], lmax[1], lmax[2]];
        let ldir = [
            ((max0 - min0) / 2 + min0) as f32,
            ((max1 - min1) / 2 + min1) as f32,
            min2 as f32,
        ];
        let lcenter = [
            ((min0 + max0) / 2) as f32,
            ((min1 + max1) / 2) as f32,
            ((min2 + max2) / 2) as f32,
        ];

        if let Some(wmin) = map.m_Dummy.GetWorldFromLocal(li, lmin) {
            pos.m_fMin = wmin;
        }
        if let Some(wmax) = map.m_Dummy.GetWorldFromLocal(li, lmax) {
            pos.m_fMax = wmax;
        }
        if let Some(wrt) = map.m_Dummy.GetWorldFromLocal(li, lrt) {
            pos.m_fRT = wrt;
        }
        if let Some(wlb) = map.m_Dummy.GetWorldFromLocal(li, llb) {
            pos.m_fLB = wlb;
        }
        if let Some(wdir) = map.m_Dummy.GetWorldFromLocal(li, ldir) {
            pos.m_fDirection = wdir;
        }
        if let Some(mut wcenter) = map.m_Dummy.GetWorldFromLocal(li, lcenter) {
            let bmin = [
                pos.m_fMin[0].min(pos.m_fMax[0]),
                pos.m_fMin[1].min(pos.m_fMax[1]),
                pos.m_fMin[2].min(pos.m_fMax[2]),
            ];
            let bmax = [
                pos.m_fMin[0].max(pos.m_fMax[0]),
                pos.m_fMin[1].max(pos.m_fMax[1]),
                pos.m_fMin[2].max(pos.m_fMax[2]),
            ];
            let snapped_y = map.m_Bsp.GetFirstYpos_BoundsF32(wcenter, bmin, bmax);
            if snapped_y > -65_000.0 {
                wcenter[1] = snapped_y;
                pos.m_bPosAble = true;
            }
            pos.m_fCenterPos = wcenter;
        }
    }

    fn load_map_start_and_bind_dummies(map_spt_text: &str, map: &mut CMapData) {
        let mut start_tbl = CDummyPosTable::LoadDummyPosition_FromStr(map_spt_text, "*ds");
        for pos in &mut start_tbl.m_pDumPos {
            Self::convert_dummy_to_world(map, pos);
        }
        map.m_pStartDummy = start_tbl.m_pDumPos;

        let mut bind_tbl = CDummyPosTable::LoadDummyPosition_FromStr(map_spt_text, "*bd");
        for pos in &mut bind_tbl.m_pDumPos {
            Self::convert_dummy_to_world(map, pos);
        }
        map.m_pBindDummy = bind_tbl.m_pDumPos;

        let mut store_tbl = CDummyPosTable::LoadDummyPosition_FromStr(map_spt_text, "*sd");
        for pos in &mut store_tbl.m_pDumPos {
            Self::convert_dummy_to_world(map, pos);
        }
        map.m_pStoreDummy = store_tbl.m_pDumPos;
    }

    fn load_map_portals(
        vfs: &CaseSafeFs,
        fname: &str,
        map_spt_text: &str,
        map: &mut CMapData,
    ) -> Result<(), WorldError> {
        let mut dum_tbl = CDummyPosTable::LoadDummyPosition_FromStr(map_spt_text, "*dp");
        for pos in &mut dum_tbl.m_pDumPos {
            Self::convert_dummy_to_world(map, pos);
        }

        let portal_rel = format!("Map/{fname}/{fname}-[PORTAL].dat");
        let portal_bytes = vfs.read_bytes(&portal_rel)?;
        let tbl = CRecordData::LoadRecordData_FromBytes(
            &portal_rel,
            &portal_bytes,
            Some(_portal_fld::SIZE),
        )?;

        let mut portals = Vec::with_capacity(tbl.record_count());
        for i in 0..tbl.record_count() {
            if let Some(row) = tbl.GetRecord(i) {
                let fld = _portal_fld::from_bytes(row)?;
                let dummy = dum_tbl.GetRecordByCode(&fld.m_strCode).cloned();
                portals.push(PortalDummyEntry { record: fld, dummy });
            }
        }
        map.m_pPortal = portals;
        Ok(())
    }

    fn load_map_mon_blocks(
        vfs: &CaseSafeFs,
        fname: &str,
        map_spt_text: &str,
        monster_set: Option<&MonsterSetIni>,
        map: &mut CMapData,
    ) -> Result<(), WorldError> {
        let blk_rel = format!("Map/{fname}/{fname}-[BLOCK].dat");
        if !vfs.contains(&blk_rel) {
            return Ok(());
        }

        let mut mon_dum_tbl = CDummyPosTable::LoadDummyPosition_FromStr(map_spt_text, "*dm");
        for pos in &mut mon_dum_tbl.m_pDumPos {
            Self::convert_dummy_to_world(map, pos);
        }

        let blk_bytes = vfs.read_bytes(&blk_rel)?;
        let blk_tbl = CRecordData::LoadRecordData_FromBytes(
            &blk_rel,
            &blk_bytes,
            Some(_mon_block_fld::SIZE),
        )?;

        let set_files = map.m_pMapSet.m_nMonsterSetFileNum.clamp(0, 30) as usize;
        let mut blocks = Vec::with_capacity(blk_tbl.record_count());

        for i in 0..blk_tbl.record_count() {
            let Some(row) = blk_tbl.GetRecord(i) else {
                continue;
            };
            let fld = _mon_block_fld::from_bytes(row)?;
            let mut dummies = Vec::with_capacity(fld.m_dwDummyNum as usize);
            for d_idx in 0..(fld.m_dwDummyNum as usize) {
                if let Some(info) = fld.m_DummyInfo.get(d_idx) {
                    if let Some(dpos) = mon_dum_tbl.GetRecordByCode(&info.m_strDummyCode) {
                        dummies.push(dpos.clone());
                    }
                }
            }

            let is_rotate = monster_set
                .is_some_and(|ms| ms.IsRotateBlock(&map.m_pMapSet.m_strCode, &fld.m_strCode));

            let mut active_sets = Vec::with_capacity(set_files);
            for s in 0..set_files {
                let act_rel = if map.m_pMapSet.m_nMapType == 1 {
                    format!("Map/{fname}/{}_{s}.dat", fld.m_strCode)
                } else {
                    format!("Map/{fname}/{}.dat", fld.m_strCode)
                };
                let act_bytes = vfs.read_bytes(&act_rel)?;
                let act_tbl = CRecordData::LoadRecordData_FromBytes(
                    &act_rel,
                    &act_bytes,
                    Some(_mon_active_fld::SIZE),
                )?;
                let mut recs = Vec::with_capacity(act_tbl.record_count());
                for n in 0..act_tbl.record_count() {
                    if let Some(arow) = act_tbl.GetRecord(n) {
                        let afld = _mon_active_fld::from_bytes(arow)?;
                        if s == 0 {
                            map.m_nMonTotalCount += afld.m_dwRegenLimNum as usize;
                        }
                        recs.push(afld);
                    }
                }
                active_sets.push(recs);
            }

            blocks.push(MonsterBlockEntry {
                record: fld,
                dummies,
                is_rotate_block: is_rotate,
                active_sets,
            });
        }

        map.m_pMonBlock = blocks;
        Ok(())
    }

    /// Native: `CMapOperation::GetStartMap` @ `0x140138310` (RVA `0x138310`, `.c:177201-177226`).
    /// Finds the race HQ start map (`m_nRaceVillageCode == byRaceCode`, e.g., `0`=Bellato `NeutralBS1`,
    /// `1`=Cora `NeutralCS1`, `2`=Accretia `NeutralAS1`).
    pub fn GetStartMap(maps: &[CMapData], byRaceCode: u8) -> Option<(u16, &CMapData)> {
        let target = i32::from(byRaceCode);
        maps.iter()
            .enumerate()
            .find(|(_, m)| m.m_pMapSet.m_nRaceVillageCode == target)
            .map(|(idx, m)| (idx as u16, m))
    }

    /// Native: `CMapOperation::GetPosStartMap` @ `0x1401383C0` (RVA `0x1383C0`, `.c:177227-177257`).
    /// Resolves the race HQ map index and world-space `*ds` start dummy center position.
    pub fn GetPosStartMap(maps: &[CMapData], byRaceCode: u8, seed: u32) -> Option<(u16, [f32; 3])> {
        let (map_idx, map) = Self::GetStartMap(maps, byRaceCode)?;
        if !map.m_pStartDummy.is_empty() {
            let pick = (seed as usize) % map.m_pStartDummy.len();
            return Some((map_idx, map.m_pStartDummy[pick].m_fCenterPos));
        }
        // Fallback if a custom synthetic test map has no `*ds` dummies: use BSP AABB midpoint + floor snap.
        let cx = f32::from(map.m_Bsp.bb_min[0] / 2 + map.m_Bsp.bb_max[0] / 2);
        let cy = f32::from(map.m_Bsp.bb_max[1]);
        let cz = f32::from(map.m_Bsp.bb_min[2] / 2 + map.m_Bsp.bb_max[2] / 2);
        let snapped_y = map.m_Bsp.GetFirstYpos([cx, cy, cz], 0);
        let y = if snapped_y > -65_000.0 && snapped_y < 65_000.0 {
            snapped_y
        } else {
            0.0
        };
        Some((map_idx, [cx, y, cz]))
    }

    /// Native: `CMapOperation::GetMap` (by index)
    #[inline]
    pub fn GetMap(&self, index: usize) -> Option<&CMapData> {
        self.m_Maps.get(index)
    }

    /// Native: `CMapOperation::GetMap` (by `m_strCode`, case-insensitive)
    /// Logged in `docs/SYMBOL_CONCORDANCE.md` (`CMapOperation::GetMap_ByCode`).
    #[inline]
    pub fn GetMap_ByCode(&self, map_code: &str) -> Option<&CMapData> {
        let idx = *self.code_to_index.get(&map_code.to_ascii_lowercase())?;
        self.m_Maps.get(idx)
    }
}
