//! Runs the shipped dungeon scripts on their real maps.

use std::path::Path;

use zs_data::dungeon_tables::{DungeonAction, DungeonResult, TABLE_DUNGEON};
use zs_data::CaseSafeFs;
use zs_protocol::world_special_wire::{_darkhole_enter_request_clzo, _darkhole_open_request_clzo};
use zs_protocol::WireMode;
use zs_world::{CMapData, CMapOperation};

use crate::inventory::_STORAGE_LIST_db_con;
use crate::test_support::{bodies, fighter, flat_world, live_tables};
use crate::{CMainThread, ClientGateCommand};

fn dungeon_maps() -> Vec<CMapData> {
    let rf_bin = Path::new(env!("CARGO_MANIFEST_DIR"))
        .join("../../../RFO_AoP_415/Server/Zoneserver/RF_Bin");
    let vfs = CaseSafeFs::build(&rf_bin).unwrap();
    CMapOperation::LoadMaps_Where(&vfs, None, |fld| fld.m_nMapType == 1).unwrap().0.m_Maps
}

fn with_item(sim: &mut CMainThread, slot: u16, record: usize) -> u16 {
    let p = &mut sim.players[usize::from(slot)];
    let item = _STORAGE_LIST_db_con {
        m_bLoad: true,
        m_byTableCode: TABLE_DUNGEON,
        m_wItemIndex: record as u16,
        m_dwDur: 1,
        ..Default::default()
    };
    let at = p.Emb_AddInven(item).unwrap();
    p.m_dbInven.m_pStorageList[usize::from(at)].m_wSerial
}

/// Runs the server clock and the dungeon loop, not the monsters.
fn pass(sim: &mut CMainThread, ms: u64, out: &mut Vec<ClientGateCommand>) {
    let step = sim.cfg.tick_interval_ms.max(1);
    for _ in 0..ms / step {
        sim.tick_count += 1;
        sim.tick_dungeons(out);
    }
}

#[test]
fn live_rf_bin_every_dungeon_script_fits_its_map_if_present() {
    let Some(tables) = live_tables() else { return };
    let maps = dungeon_maps();
    let mut open = 0;
    for (i, quest) in tables.dungeons.iter().enumerate() {
        let code = tables.item_code(TABLE_DUNGEON, i as u16).unwrap();
        let quest = quest.as_ref().unwrap_or_else(|| panic!("{code}: no script"));
        let map = maps.iter().find(|m| m.m_pMapSet.m_strCode.eq_ignore_ascii_case(&quest.map));
        let map = map.unwrap_or_else(|| panic!("{code}: no map {}", quest.map));
        let find = |name: &str| {
            map.dungeon_dummy(name).unwrap_or_else(|| panic!("{code}: no dummy {name}"))
        };
        for m in &quest.missions {
            let start = find(&m.start_pos);
            if let Some(area) = &m.area {
                assert!(map.is_in_dummy(find(area), start.m_fCenterPos), "{code}: start outside");
            }
            let spawns = m.add_monsters.iter().chain(m.respawns.iter().map(|r| &r.spawn));
            spawns.flat_map(|s| &s.area).for_each(|d| {
                find(d);
            });
            for (area, action) in &m.inner {
                area.iter().for_each(|d| {
                    find(d);
                });
                if let DungeonAction::Spawn(s) = action {
                    s.area.iter().for_each(|d| {
                        find(d);
                    });
                }
            }
        }
        open += 1;
    }
    assert_eq!(open, tables.m_tblItemData[usize::from(TABLE_DUNGEON)].record_count());
}

#[test]
fn live_rf_bin_a_party_plays_a_dungeon_to_the_reward_if_present() {
    let Some(tables) = live_tables() else { return };
    let (record, quest) = tables
        .dungeons
        .iter()
        .enumerate()
        .filter_map(|(i, q)| Some((i, q.as_ref()?)))
        .find(|(_, q)| q.party_only && q.missions.len() > 1 && q.reward_one.exp > 0.0)
        .unwrap();
    let mut sim = flat_world(WireMode::Vanilla415, Some(tables.clone()));
    sim.maps.extend(dungeon_maps());
    let mut out = Vec::new();
    for slot in 0..3 {
        fighter(&mut sim, slot, 0, 100 + u32::from(slot), [f32::from(slot), 0.0, 0.0]);
        let p = &mut sim.players[usize::from(slot)];
        p.m_byLevel = quest.level_max as u8;
        p.m_byMaxLevel = 80;
    }
    let open = |sim: &mut CMainThread, serial: u16, out: &mut Vec<ClientGateCommand>| {
        let req = _darkhole_open_request_clzo { dwItemSerial: serial.into() };
        sim.pc_DarkHoleOpenRequest(0, &req, out);
        bodies(out, 0, (35, 202)).last().unwrap()[0]
    };
    let serial = with_item(&mut sim, 0, record);
    assert_eq!(open(&mut sim, 999, &mut out), 1, "no such item");
    assert_eq!(open(&mut sim, serial, &mut out), 17, "needs a party");
    assert!(sim.party_join(0, 1, &mut out));
    out.clear();
    assert_eq!(open(&mut sim, serial, &mut out), 0);
    assert_eq!(bodies(&out, 2, (35, 101))[0].len(), 36, "everybody sees the hole");
    assert!(bodies(&out, 2, (35, 202)).is_empty() && bodies(&out, 1, (35, 202)).len() == 1);
    assert!(sim.players[0].m_dbInven.GetPtrFromSerial(serial).is_none(), "the item is used up");

    let hole = sim.m_DungeonMgr.hole.clone().unwrap();
    let req = _darkhole_enter_request_clzo {
        wHoleIndex: hole.m_wIndex,
        dwHoleSerial: hole.m_dwObjSerial,
    };
    for (slot, ret) in [(2, 6), (0, 0), (1, 0)] {
        sim.pc_DarkHoleEnterRequest(slot, &req, &mut out);
        assert_eq!(bodies(&out, slot, (35, 204)).last().unwrap()[0], ret);
        sim.players[usize::from(slot)].m_bMapIn = true;
    }
    assert_eq!(bodies(&out, 1, (35, 4))[0].len(), 41);
    let first = &quest.missions[quest.start];
    assert_eq!(bodies(&out, 1, (35, 17))[0].len(), 27 + 27 * first.jobs.len());
    assert_eq!(bodies(&out, 1, (35, 5))[0].len(), 6 + 21 * 2);
    let layer = sim.players[0].m_wMapLayer;
    assert_eq!(sim.players[1].m_wMapLayer, layer);
    let map = sim.players[0].m_wMapIndex;
    let standing = |sim: &CMainThread| {
        let here = |s: &&u16| {
            let m = &sim.monsters[usize::from(**s)];
            (m.m_wMapIndex, m.m_wMapLayer) == (map, layer)
        };
        sim.active_monster_slots.iter().filter(here).count()
    };
    assert!(standing(&sim) > 0, "the dungeon has monsters");

    // Every mission: finish the jobs, and walk through the portal where one opens.
    out.clear();
    let exp = sim.players[0].m_dExp;
    for _ in 0..quest.missions.len() * 2 {
        let index = sim.dungeon_of(0).unwrap().mission_index();
        assert!(sim.gm_finish_mission(0));
        pass(&mut sim, 1_100, &mut out);
        match quest.missions[index].result {
            DungeonResult::Complete => break,
            DungeonResult::Next(_) => {}
            DungeonResult::Portal | DungeonResult::Wait => {
                let next = (index + 1) % quest.missions.len();
                sim.dungeon_goes_on(0, next, &mut out);
                sim.players[0].m_bMapIn = true;
                sim.players[1].m_bMapIn = true;
            }
        }
    }
    assert_eq!(bodies(&out, 1, (35, 11)).len(), 1, "quest passed");
    assert_eq!(bodies(&out, 1, (35, 212)).len(), 2, "one reward message for each member");
    assert!(sim.players[0].m_dExp > exp || sim.players[0].m_byLevel > quest.level_max as u8);
    // At the next loop everybody goes home, and ten seconds later the layer is free.
    pass(&mut sim, 1_100, &mut out);
    assert_eq!((sim.players[1].m_wMapIndex, sim.players[1].m_pDHChannel), (0, None));
    assert_eq!(bodies(&out, 1, (4, 29)).last().unwrap()[14], 4);
    pass(&mut sim, 25_000, &mut out);
    assert!(sim.m_DungeonMgr.hole.is_none() && sim.m_DungeonMgr.channels.iter().all(Option::is_none));
    assert_eq!(standing(&sim), 0);
}

#[test]
fn live_rf_bin_an_unused_dungeon_closes_with_its_hole_if_present() {
    let Some(tables) = live_tables() else { return };
    let (record, quest) = tables
        .dungeons
        .iter()
        .enumerate()
        .filter_map(|(i, q)| Some((i, q.as_ref()?)))
        .find(|(_, q)| !q.party_only)
        .unwrap();
    let mut sim = flat_world(WireMode::Vanilla415, Some(tables.clone()));
    sim.maps.extend(dungeon_maps());
    fighter(&mut sim, 0, 0, 100, [0.0; 3]);
    sim.players[0].m_byLevel = quest.level_min as u8;
    let mut out = Vec::new();
    for _ in 0..2 {
        let serial = with_item(&mut sim, 0, record);
        sim.pc_DarkHoleOpenRequest(
            0,
            &_darkhole_open_request_clzo { dwItemSerial: serial.into() },
            &mut out,
        );
    }
    let answers = bodies(&out, 0, (35, 202));
    assert_eq!((answers[0][0], answers[1][0]), (0, 3), "one hole at a time on the server");
    pass(&mut sim, 17_000, &mut out);
    assert_eq!(bodies(&out, 0, (35, 102)).len(), 1);
    assert!(sim.active_monster_slots.is_empty());
}

#[test]
fn live_rf_bin_every_portal_can_be_used_from_its_own_dummy_if_present() {
    if live_tables().is_none() {
        return;
    }
    let rf_bin = Path::new(env!("CARGO_MANIFEST_DIR"))
        .join("../../../RFO_AoP_415/Server/Zoneserver/RF_Bin");
    let vfs = CaseSafeFs::build(&rf_bin).unwrap();
    let wanted = ["NeutralB", "NeutralC", "NeutralA", "resources", "NeutralBS1", "Platform01"];
    let maps = CMapOperation::LoadMaps_Where(&vfs, None, |fld| {
        wanted.iter().any(|w| w.eq_ignore_ascii_case(&fld.m_strCode))
    });
    let maps = maps.unwrap().0.m_Maps;
    let mut seen = 0;
    for map in &maps {
        for portal in &map.m_pPortal {
            let Some(d) = &portal.dummy else {
                panic!("{} {}: no dummy", map.m_pMapSet.m_strCode, portal.record.m_strCode)
            };
            let name = format!("{} {}", map.m_pMapSet.m_strCode, portal.record.m_strCode);
            assert!(map.is_in_dummy(d, d.m_fCenterPos), "{name}: center outside");
            for t in [0.1, 0.5, 0.9] {
                let pos = map.rand_pos_in(d, t, 1.0 - t);
                assert!((pos[1] - d.m_fCenterPos[1]).abs() <= 100.0, "{name}: {pos:?}");
            }
            seen += 1;
        }
    }
    assert!(seen > 30, "{seen}");
}
