//! Greetings, the region of the map, the soccer ball, marks of a leader, the record of the race
//! leaders, Elan and the gifts of a PC room.

use std::path::Path;
use std::sync::Arc;

use zs_data::regions::NO_REGION;
use zs_data::CaseSafeFs;
use zs_protocol::notice_wire::{_attack_test_request_clzo, _pc_room_reward_info_clzo};
use zs_protocol::social_wire::_set_group_target_object_request_clzo;
use zs_protocol::WireMode;
use zs_world::CMapOperation;

use crate::crafting_tests::{give, item};
use crate::chipwar::HolyScene;
use crate::patriarch::Councillor;
use crate::test_support::{bodies, fighter, flat_world, live_tables};
use crate::{CMainThread, ClientGateCommand, SimConfig};

const ME: u16 = 0;

fn cora(count: u16) -> CMainThread {
    let mut sim = flat_world(WireMode::Vanilla415, live_tables());
    for slot in 0..count {
        fighter(&mut sim, slot, 2, 1000 + u32::from(slot), [0.0; 3]);
        (sim.players[usize::from(slot)].m_byLevel, sim.players[usize::from(slot)].m_byBagNum) = (40, 5);
    }
    sim
}

fn lead(sim: &mut CMainThread, slot: u16) {
    let p = &sim.players[usize::from(slot)];
    let boss = Councillor { m_dwSerial: p.m_dwAvatorSerial, m_wszName: p.m_wszAvatorName.clone(), ..Default::default() };
    sim.m_Patriarch.m_Council[1][0] = Some(boss);
}

fn real_maps(wanted: &[&str]) -> Option<CMainThread> {
    let tables = live_tables()?;
    let rf_bin = Path::new(env!("CARGO_MANIFEST_DIR")).join("../../../RFO_AoP_415/Server/Zoneserver/RF_Bin");
    let vfs = CaseSafeFs::build(&rf_bin).unwrap();
    let maps = CMapOperation::LoadMaps_Where(&vfs, None, |fld| {
        wanted.iter().any(|w| w.eq_ignore_ascii_case(&fld.m_strCode))
    });
    let cfg = SimConfig { wire_mode: WireMode::Vanilla415, ..Default::default() };
    Some(CMainThread::new(cfg, maps.unwrap().0.m_Maps).with_data_tables(Some(tables)))
}

#[test]
fn greetings_are_told_at_login_and_kept() {
    let mut sim = cora(2);
    let mut out = Vec::new();
    sim.greet(ME, &mut out);
    let told = bodies(&out, ME, (2, 11));
    assert_eq!(told.iter().map(|b| b[0]).collect::<Vec<_>>(), [15, 16]);

    sim.set_greeting(1, 18, "Cora!");
    assert_ne!(sim.m_Greetings.race[1].1, "Cora!", "only the race leader");
    lead(&mut sim, 1);
    sim.set_greeting(1, 18, "drop; table");
    assert_ne!(sim.m_Greetings.race[1].1, "drop; table");
    sim.set_greeting(1, 18, "Cora!");
    sim.set_greeting(1, 17, "me too");
    assert_ne!(sim.m_Greetings.gm.1, "me too");
    assert_eq!(sim.m_Greetings.race[1], ("Fighter1".to_string(), "Cora!".to_string()));

    let mut next = flat_world(WireMode::Vanilla415, None);
    next.world_loaded(Some((sim.world_rows(), Vec::new())));
    assert_eq!(next.m_Greetings, sim.m_Greetings);
}

#[test]
fn an_operator_reads_the_lines_of_one_player() {
    let mut sim = cora(3);
    sim.users[2].m_byUserDgr = 3;
    assert!(!sim.gm_steal_chat(2, "Nobody"));
    assert!(sim.gm_steal_chat(2, "fighter0"));
    let mut out = Vec::new();
    sim.steal_chat(ME, 1, "hello", &mut out);
    sim.steal_chat(1, 1, "not me", &mut out);
    assert_eq!(bodies(&out, 2, (2, 15)).len(), 1);
    assert!(sim.gm_steal_chat(2, "off"));
    out.clear();
    sim.steal_chat(ME, 1, "hello", &mut out);
    assert!(out.is_empty());
}

#[test]
fn a_ball_is_taken_and_put_away() {
    let mut sim = cora(2);
    let Some(tables) = sim.data_tables.clone() else { return };
    let index = (0..tables.m_tblItemData[27].record_count() as u16).next().unwrap();
    let ball = tables.item_code(27, index).unwrap();
    let serial = give(&mut sim, item(&tables, &ball, 1, 0));
    let other = give(&mut sim, item(&tables, "ipcsa01", 5, 0));
    let mut out = Vec::new();
    sim.soccer_ball(ME, &other.to_le_bytes(), &mut out);
    assert_eq!(bodies(&out, ME, (7, 47))[0][0], 7);
    let version = sim.players[0].m_wEquipVer;
    for taken in [true, false] {
        out.clear();
        sim.soccer_ball(ME, &serial.to_le_bytes(), &mut out);
        assert_eq!(bodies(&out, ME, (7, 47))[0][0], 0);
        assert_eq!(bodies(&out, 1, (7, 48))[0].last(), Some(&u8::from(taken)));
        assert_eq!(sim.players[0].special_part().0, if taken { 2 } else { u8::MAX });
        assert_eq!(sim.player_state_flag(&sim.players[0]) >> 25 & 1, u64::from(taken));
    }
    assert_eq!(sim.players[0].m_wEquipVer, version.wrapping_add(2), "the others ask for the shape again");
}

#[test]
fn the_race_follows_the_mark_of_its_leader() {
    let mut sim = cora(3);
    fighter(&mut sim, 3, 4, 1003, [10.0, 0.0, 0.0]);
    lead(&mut sim, 0);
    sim.players[1].m_byLevel = 20;
    let ask = |byGroupType, wIndex, dwSerial| _set_group_target_object_request_clzo {
        byGroupType,
        byID: 0,
        wIndex,
        dwSerial,
    };
    let mut out = Vec::new();
    sim.pc_SetGroupTargetObjectRequest(0, &ask(2, 3, 9), &mut out);
    assert_eq!(bodies(&out, 0, (13, 107))[0][0], 3, "another serial");
    out.clear();
    sim.pc_SetGroupTargetObjectRequest(2, &ask(2, 3, 1003), &mut out);
    assert!(out.is_empty(), "no leader of the race");
    sim.pc_SetGroupTargetObjectRequest(0, &ask(2, 3, 1003), &mut out);
    for slot in 0..3 {
        assert_eq!(bodies(&out, slot, (13, 107)).len(), 1);
        assert_eq!(bodies(&out, slot, (13, 111)).len(), usize::from(slot != 1), "level 25 and up");
    }
    assert!(bodies(&out, 3, (13, 107)).is_empty());

    out.clear();
    sim.tick_group_targets(&mut out);
    assert!(out.is_empty(), "everybody sees it");
    sim.players[3].m_bLive = false;
    sim.tick_group_targets(&mut out);
    for slot in 0..3 {
        assert_eq!(bodies(&out, slot, (13, 109)), [[2]]);
    }
}

#[test]
fn wars_count_for_the_leader() {
    let mut sim = cora(1);
    lead(&mut sim, 0);
    let mut out = Vec::new();
    sim.count_battle(Some(1), &mut out);
    sim.count_battle(Some(0), &mut out);
    sim.count_battle(None, &mut out);
    let last = bodies(&out, ME, (13, 123)).pop().unwrap();
    assert_eq!(last[..2], [3, 1]);

    // A new council starts anew, but the leader keeps what he did before.
    out.clear();
    sim.new_bosses(&mut out);
    let last = bodies(&out, ME, (13, 123)).pop().unwrap();
    assert_eq!(last, [0, 0, 3, 0, 0, 0, 1, 0, 0, 0]);
    let mut next = flat_world(WireMode::Vanilla415, None);
    next.world_loaded(Some((sim.world_rows(), Vec::new())));
    assert_eq!(next.m_BossRecord, sim.m_BossRecord);
}

#[test]
fn elan_is_cleared_when_a_war_begins() {
    let Some(mut sim) = real_maps(&["Elan", "NeutralC"]) else { return };
    let elan = sim.maps.iter().position(|m| m.m_pMapSet.m_strCode == "Elan").unwrap() as u16;
    fighter(&mut sim, ME, 2, 900, [0.0; 3]);
    sim.players[0].m_wMapIndex = elan;

    let mut out = Vec::new();
    sim.elan_login(ME);
    assert!(!sim.players[0].m_bElanNoRight, "free before the keeper");
    sim.m_HolySys.m_Scene = HolyScene::KeeperGuards;
    sim.elan_login(ME);
    sim.elan_told(ME, &mut out);
    assert_eq!(bodies(&out, ME, (59, 1)), [[2]]);
    let pos = sim.players[0].m_fCurPos;
    let near = |i: usize, middle: f32| (pos[i] - middle).abs() <= 20.0;
    assert!(near(0, -5234.0) && near(2, -3603.0), "`dp_elan_start` of Elan.spt, not {pos:?}");

    out.clear();
    sim.evacuate_elan();
    let mut run = |sim: &mut CMainThread, ms: u64| {
        out.clear();
        sim.tick_count += ms / sim.cfg.tick_interval_ms;
        sim.tick_elan(&mut out);
        bodies(&out, ME, (59, 1))
    };
    assert!(run(&mut sim, 1_000).is_empty());
    assert_eq!(run(&mut sim, 3_100), [[0]]);
    assert_eq!(run(&mut sim, 10_100), [[1]]);
    assert_ne!(sim.players[0].m_wMapIndex, elan);
    assert!(run(&mut sim, 60_000).is_empty());
}

#[test]
fn regions_come_from_the_map_data() {
    let Some(mut sim) = real_maps(&["NeutralB"]) else { return };
    fighter(&mut sim, ME, 0, 900, [0.0; 3]);
    let mut out = Vec::new();
    sim.players[0].m_bMapIn = true;
    let mut seen = std::collections::HashSet::new();
    for step in 0..40 {
        sim.players[0].m_fCurPos = [step as f32 * 200.0 - 4000.0, 0.0, 0.0];
        sim.check_region(ME, &mut out);
        seen.insert(sim.players[0].m_Region.unwrap().1);
    }
    let told = bodies(&out, ME, (8, 6));
    assert!(!told.is_empty() && told.len() <= 40);
    assert!(seen.iter().any(|r| *r != NO_REGION), "{seen:?}");
    out.clear();
    sim.check_region(ME, &mut out);
    assert!(out.is_empty(), "the same region is told once");
}

#[test]
fn a_shot_in_the_test_costs_a_bullet_and_is_seen() {
    let mut sim = cora(2);
    let req = |byEffectCode, byEffectIndex| _attack_test_request_clzo {
        byEffectCode,
        byEffectIndex,
        wBulletSerial: u16::MAX,
        byWeaponPart: u8::MAX,
        ..Default::default()
    };
    let mut out = Vec::new();
    sim.attack_test(ME, &req(9, 0), &mut out);
    assert!(out.is_empty(), "an unknown effect");
    sim.attack_test(ME, &req(u8::MAX, 0), &mut out);
    if sim.data_tables.is_some() {
        assert_eq!(bodies(&out, 1, (5, 12)).len(), 1);
    }
}

fn offers(out: &[ClientGateCommand]) -> usize {
    bodies(out, ME, (11, 32)).len()
}

#[test]
fn a_pc_room_gives_a_set_once_and_takes_it_back() {
    let mut sim = cora(1);
    let Some(tables) = sim.data_tables.clone() else { return };
    assert!(tables.pc_room.rows.len() > 800 && !tables.pc_room.favor && !tables.pc_room.event);
    let mut out = Vec::new();
    sim.users[0].m_bPcBang = true;
    sim.pc_room_login(ME, &mut out);
    assert_eq!(offers(&out), 0, "off in the shipped file");

    // The given item of the exchange event is taken away even while the event is off.
    give(&mut sim, item(&tables, "irpre01", 1, 0));
    sim.pc_room_login(ME, &mut out);
    assert_eq!(bodies(&out, ME, (59, 2)), [[2]]);

    let mut on = (*tables).clone();
    let mut gifts = (*tables.pc_room).clone();
    gifts.favor = true;
    on.pc_room = Arc::new(gifts);
    sim.data_tables = Some(Arc::new(on));
    let usable = |r: &&zs_data::pc_room::PcRoomRow| r.code.starts_with("cs") && r.fixed.iter().any(|f| f.1 > 0);
    let row = tables.pc_room.rows.iter().find(usable).unwrap().code.clone();
    sim.players[0].m_szClassCode = "CSB0".to_string();
    sim.players[0].m_byLevel = row[2..].parse().unwrap();
    out.clear();
    sim.pc_room_login(ME, &mut out);
    assert_eq!(offers(&out), 1);
    let dwPcRoomIndex = sim.players[0].m_PcRoomOffer.unwrap();
    let before = sim.players[0].m_dbInven.m_pStorageList.iter().filter(|i| i.m_bLoad).count();
    let pick = _pc_room_reward_info_clzo { dwPcRoomIndex, ..Default::default() };
    sim.pc_room_choice(ME, &pick, &mut out);
    assert_eq!(bodies(&out, ME, (11, 34)), [[0]]);
    let now = |sim: &CMainThread| sim.players[0].m_dbInven.m_pStorageList.iter().filter(|i| i.m_bLoad).count();
    assert!(now(&sim) > before);
    let given = now(&sim);
    sim.pc_room_choice(ME, &pick, &mut out);
    assert_eq!(now(&sim), given, "only once");
    sim.pc_room_logout(ME, &mut out);
    assert_eq!(now(&sim), before);
}

#[test]
fn only_game_masters_see_an_observer() {
    const GM: u16 = 1;
    let mut sim = cora(3);
    sim.users[usize::from(ME)].m_byUserDgr = 2;
    sim.users[usize::from(GM)].m_byUserDgr = 1;
    let near = sim.current_aoi_for_slot(ME);
    assert!(near.contains(GM) && near.contains(2));

    let mut out = Vec::new();
    assert!(sim.trace_as_observer(ME, true, &mut out) && !sim.trace_as_observer(ME, true, &mut out));
    let to = |kind: (u8, u8)| {
        out.iter().find_map(|c| match c {
            ClientGateCommand::CircleReport { recipients, frame, .. }
                if (frame.type0, frame.type1) == kind => Some((recipients.contains(GM), recipients.contains(2))),
            _ => None,
        })
    };
    assert_eq!(to((3, 22)), Some((true, true)), "gone for everybody");
    assert_eq!(to((3, 36)), Some((true, false)), "back for game masters");

    assert!(!sim.may_see(2, ME) && sim.may_see(GM, ME) && sim.may_see(ME, 2));
    assert_eq!(sim.player_state_flag(&sim.players[0]) >> 9 & 1, 1);
    assert!(!sim.current_aoi_for_slot(ME).contains(2) && sim.is_unseen(ME));
    let me = sim.player_unit(ME, false).unwrap();
    assert!(!sim.can_be_attacked(&me, false) && !sim.sight_of(&me).contains(2));
    assert!(sim.trace_as_observer(ME, false, &mut Vec::new()));
    assert!(sim.current_aoi_for_slot(ME).contains(2) && !sim.is_unseen(ME));
}

#[test]
fn a_game_master_hides_in_the_village_of_another_race() {
    let mut sim = cora(1);
    let here = sim.players[0].m_wMapIndex;
    sim.maps[usize::from(here)].m_pMapSet.m_nRaceVillageCode = 0;
    sim.users[0].m_byUserDgr = 1;
    sim.hide_abroad_at_login(ME);
    assert!(!sim.players[0].m_bObserver, "grade 1 does not hide");
    sim.users[0].m_byUserDgr = 2;
    sim.maps[usize::from(here)].m_pMapSet.m_nRaceVillageCode = 1;
    sim.hide_abroad_at_login(ME);
    assert!(!sim.players[0].m_bObserver, "at home");
    sim.maps[usize::from(here)].m_pMapSet.m_nRaceVillageCode = 0;
    sim.hide_abroad_at_login(ME);
    assert!(sim.players[0].m_bObserver);
}

#[test]
fn a_character_that_no_merge_left_out_does_not_come_back() {
    let mut sim = cora(1);
    let ask = |sim: &mut CMainThread, case: u8| {
        let mut p = vec![case, 7, 0, 0, 0];
        p.resize(23, 0);
        let mut out = Vec::new();
        sim.handle_alive_char_request(ME, &p, &mut out);
        bodies(&out, ME, (1, 23))
    };
    let first = ask(&mut sim, 1);
    assert_eq!((first[0].len(), first[0][0]), (74, 50), "case 0 comes first");
    assert!(ask(&mut sim, 1).is_empty(), "five seconds between two requests");
    sim.tick_count += 200_000;
    assert_eq!(ask(&mut sim, 0)[0][0], 57);
    sim.tick_count += 200_000;
    assert_eq!(ask(&mut sim, 1)[0][0], 57);
}

#[test]
fn two_fighters_of_a_guild_battle_cannot_reach_each_other() {
    let mut sim = cora(2);
    for p in &mut sim.players[..2] {
        p.m_bInGuildBattle = true;
    }
    let mut out = Vec::new();
    assert!(!sim.teleport_to_player(ME, 1, false, &mut out));
    assert_eq!(bodies(&out, ME, (17, 43))[0][0], 9);
}

#[test]
fn a_communion_bullet_lends_the_force_of_the_master_to_the_animus() {
    let mut sim = cora(1);
    let Some(tables) = sim.data_tables.clone() else { return };
    let quill = (0..2_000).find(|i| {
        tables.bullet_row(*i).is_some_and(|r| r.m_strBulletType.trim_end_matches('\0') == "Q")
    });
    let Some(quill) = quill else { return };
    assert!(sim.communion_bullet(ME).is_none());
    let code = tables.item_code(10, quill).expect("code");
    let worn = item(&tables, &code, 50, 0);
    sim.players[0].m_dbEmbellish.m_pStorageList[2] = worn;
    let bullet = sim.communion_bullet(ME).expect("bullet of type Q");
    assert_eq!((bullet.storage_index, bullet.item_index), (2, quill));
    assert_eq!(sim.communion_power(ME, bullet.row.m_fGAAF), 0, "nothing without a bonus on forces");
    sim.use_ammo(ME, &bullet, 1, &mut Vec::new());
    assert_eq!(sim.players[0].m_dbEmbellish.m_pStorageList[2].m_dwDur, 49);
    println!("bullet of type Q: {code}");
}

#[test]
fn a_dead_player_reads_notices_and_chat() {
    let mut sim = cora(2);
    sim.players[1].m_bLive = false;
    let mut out = Vec::new();
    sim.pc_AllUserGMNoticeInform("hello", &mut out);
    let reaches = out.iter().any(|c| match c {
        ClientGateCommand::CircleReport { recipients, .. } => recipients.contains(1),
        _ => false,
    });
    assert!(reaches);
}
