//! Shared helpers for tests that run against the real `RF_Bin` tables.

use std::path::Path;
use std::sync::{Arc, OnceLock};

use zs_data::{CaseSafeFs, GameDataTables, _map_fld};
use zs_protocol::WireMode;
use zs_world::{CBsp, CMapData};

use crate::combat::CombatRng;
use crate::{CMainThread, ClientGateCommand, SimConfig};

/// Loads the shipped `RF_Bin` tables once per test binary, or `None` when the folder is absent.
pub(crate) fn live_tables() -> Option<Arc<GameDataTables>> {
    static TABLES: OnceLock<Option<Arc<GameDataTables>>> = OnceLock::new();
    TABLES
        .get_or_init(|| {
            let rf_bin = Path::new(env!("CARGO_MANIFEST_DIR"))
                .join("../../../RFO_AoP_415/Server/Zoneserver/RF_Bin");
            if !rf_bin.exists() {
                eprintln!("RF_Bin not found, live data test skipped");
                return None;
            }
            let vfs = CaseSafeFs::build(&rf_bin).expect("RF_Bin index");
            Some(Arc::new(
                GameDataTables::DataFileInit(&vfs).expect("RF_Bin tables"),
            ))
        })
        .clone()
}

/// A flat 1000 x 1000 map, with the real tables when they are given.
pub(crate) fn flat_world(wire_mode: WireMode, tables: Option<Arc<GameDataTables>>) -> CMainThread {
    let fld = _map_fld {
        m_strCode: "NeutralA".to_string(),
        m_strFileName: "NeutralA".to_string(),
        ..Default::default()
    };
    let bsp = CBsp {
        bb_min: [-500; 3],
        bb_max: [500; 3],
        ..Default::default()
    };
    let cfg = SimConfig { wire_mode, ..Default::default() };
    let mut sim = CMainThread::new(cfg, vec![CMapData::OpenMap(fld, bsp)]).with_data_tables(tables);
    sim.m_CombatRng = CombatRng::new(42);
    sim
}

/// Puts a living level 50 player on the map of [`flat_world`].
pub(crate) fn fighter(sim: &mut CMainThread, slot: u16, race_sex: u8, serial: u32, pos: [f32; 3]) {
    let i = usize::from(slot);
    sim.users[i].m_bActive = true;
    let p = &mut sim.players[i];
    p.m_bLoad = true;
    p.m_bLive = true;
    p.m_bMapIn = true;
    p.m_byRaceCode = race_sex;
    p.m_dwAvatorSerial = serial;
    p.m_wszAvatorName = format!("Fighter{slot}");
    p.m_byLevel = 50;
    p.m_byMoveType = 1;
    (p.m_dwHP, p.m_dwMaxHP) = (100_000, 100_000);
    (p.m_dwFP, p.m_dwMaxFP) = (10_000, 10_000);
    (p.m_dwSP, p.m_dwMaxSP) = (10_000, 10_000);
    p.m_fCurPos = pos;
    p.m_fOldPos = pos;
    if let Some((_, _, flat)) = sim.maps[0].GetSectorIndex(pos[0], pos[2]) {
        sim.maps[0].insert_player_in_sector(flat, slot);
        sim.players[i].m_curSectorFlat = Some(flat);
    }
}

/// The payloads of one packet kind that a player gets.
pub(crate) fn bodies(out: &[ClientGateCommand], viewer: u16, kind: (u8, u8)) -> Vec<Vec<u8>> {
    out.iter()
        .filter_map(|c| c.frame_for_slot(viewer))
        .filter(|f| (f.type0, f.type1) == kind)
        .map(|f| f.payload.to_vec())
        .collect()
}
