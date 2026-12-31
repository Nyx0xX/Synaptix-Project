//! Attacks, skills, forces and effects from the request to the packets, on the real tables.

use std::sync::Arc;

use zs_data::GameDataTables;
use zs_protocol::combat_wire::*;
use zs_protocol::item_wire::{_STORAGE_POS_INDIV, _set_item_check_request_clzo};
use zs_protocol::monster_wire::OBJ_ID_MONSTER;
use zs_protocol::move_wire::_move_request_clzo;
use zs_protocol::WireMode;
use zs_world::{CBsp, _BSP_LEAF, _BSP_NODE, _TOOL_COL_LEAF, _TOOL_COL_LINE};

use super::*;
use crate::inventory::_STORAGE_LIST_db_con;
use crate::test_support::{bodies, fighter, flat_world, live_tables};

const NO_ITEMS: [u16; 3] = [0xFFFF; 3];

fn hit_player(target: u16) -> _attack_gen_request_clzo {
    _attack_gen_request_clzo {
        byID: 0,
        wIndex: target,
        byAttPart: 0,
        wBulletSerial: 0xFFFF,
        wEffBulletSerial: 0xFFFF,
    }
}

fn hit_monster(target: u16) -> _attack_gen_request_clzo {
    _attack_gen_request_clzo { byID: OBJ_ID_MONSTER, ..hit_player(target) }
}

fn attack_error(out: &[ClientGateCommand]) -> Option<i8> {
    bodies(out, 0, (5, 6)).first().map(|b| b[0] as i8)
}

fn myself(serial: u32) -> _CHRID {
    _CHRID { byID: 0, wIndex: 0, dwSerial: serial }
}

fn wear(sim: &mut CMainThread, tables: &GameDataTables, code: &str) {
    let proto = tables.get_item_proto_by_code(code).expect(code);
    let p = &mut sim.players[0];
    let item = _STORAGE_LIST_db_con {
        m_bLoad: true,
        m_byStorageIndex: proto.table_code,
        m_byTableCode: proto.table_code,
        m_wItemIndex: proto.item_index,
        m_wSerial: u16::from(proto.table_code),
        m_dwDur: 1,
        ..Default::default()
    };
    p.m_dbEquip.m_pStorageList[usize::from(proto.table_code)] = item;
}

/// Gives the first player the item of a force and enough mastery for all of them.
fn give_force(sim: &mut CMainThread, tables: &GameDataTables, force: u16, serial: u16) {
    let item = (0..tables.m_tblItemData[15].record_count() as u16)
        .find(|&i| tables.resolve_force_effect_index_from_item(i) == Some(force))
        .expect("force item for this force");
    sim.players[0].m_dbForce.m_pStorageList[usize::from(serial)] = _STORAGE_LIST_db_con {
        m_bLoad: true,
        m_byStorageIndex: serial as u8,
        m_byTableCode: 15,
        m_wItemIndex: item,
        m_wSerial: serial,
        ..Default::default()
    };
}

/// Forces that the first class of a race can learn as an item.
fn usable_forces(sim: &CMainThread, tables: &GameDataTables, attack: bool) -> Vec<zs_data::m5_tables::ForceEffectSummary> {
    (0..tables.m_tblEffectData[1].record_count())
        .filter_map(|i| tables.decode_force_effect(i))
        .filter(|f| f.m_bAttackable == attack && (f.m_nEffectGroup <= 2 || !attack))
        .filter(|f| {
            let index = f.m_dwIndex as u16;
            let row = tables.sf_use_row(1, index).unwrap();
            sim.players[0].sf_class_ok(tables, 1, &row)
                && sim.players[0].sf_race_ok(&row)
                && (0..tables.m_tblItemData[15].record_count() as u16)
                    .any(|i| tables.resolve_force_effect_index_from_item(i) == Some(index))
        })
        .collect()
}

/// A Cora force user with the best mastery.
fn caster(tables: &Arc<GameDataTables>) -> CMainThread {
    let mut sim = flat_world(WireMode::Vanilla415, Some(tables.clone()));
    fighter(&mut sim, 0, 2, 1001, [0.0; 3]);
    let (class, _) = tables.m_tblClass.GetRecordByCode("CFB0").expect("CFB0");
    let p = &mut sim.players[0];
    p.m_szClassCode = "CFB0".to_string();
    p.m_wClassRecordIndex = class as u16;
    p.m_StatCum = [50_000_000; 80];
    // A force attack needs a staff.
    let staff = (0..tables.m_tblItemData[6].record_count() as u16)
        .find(|i| tables.weapon_row(*i).is_some_and(|w| w.m_nType == 9))
        .expect("staff");
    p.m_dbEquip.m_pStorageList[6] = _STORAGE_LIST_db_con {
        m_bLoad: true,
        m_byStorageIndex: 6,
        m_byTableCode: 6,
        m_wItemIndex: staff,
        m_wSerial: 100,
        ..Default::default()
    };
    p.recalc_max_vitals(Some(tables));
    sim
}

fn full(sim: &mut CMainThread) {
    let p = &mut sim.players[0];
    (p.m_dwHP, p.m_dwFP, p.m_dwSP) = (p.m_dwMaxHP, 1_000_000, 1_000_000);
}

#[test]
fn a_normal_attack_hurts_an_enemy_in_both_wire_modes() {
    for (mode, entry) in [(WireMode::Vanilla415, 10), (WireMode::StatUncap32, 14)] {
        let mut sim = flat_world(mode, None);
        fighter(&mut sim, 0, 0, 1001, [0.0; 3]);
        fighter(&mut sim, 1, 2, 2002, [10.0, 0.0, 0.0]);
        let mut out = Vec::new();
        for _ in 0..20 {
            out.clear();
            sim.pc_PlayAttack_Gen(0, &hit_player(1), &mut out);
            assert_eq!(attack_error(&out), None);
            assert_eq!(bodies(&out, 0, (5, 7))[0].len(), 11 + entry);
            sim.tick_count += 100;
        }
        assert!(sim.players[1].m_dwHP < 100_000);
    }
}

#[test]
fn an_ally_is_refused_and_a_wall_does_not_block_an_attack() {
    let mut sim = flat_world(WireMode::Vanilla415, None);
    fighter(&mut sim, 0, 0, 1001, [0.0, 0.0, -20.0]);
    fighter(&mut sim, 1, 1, 1002, [0.0, 0.0, 20.0]);
    let mut out = Vec::new();
    sim.pc_PlayAttack_Gen(0, &hit_player(1), &mut out);
    assert_eq!(sim.players[1].m_dwHP, 100_000);
    assert_eq!(attack_error(&out), Some(crate::player_attack::error::TARGET));

    // Native has no line-of-sight test on player attacks, and `CanYouGoThere` reports false walls
    // on slopes and stairs.
    let mut bsp = CBsp {
        m_bLoaded: true,
        m_bLoadedEbp: true,
        bb_min: [-500; 3],
        bb_max: [500; 3],
        mCNNormal: vec![[0.0, 1.0, 0.0]],
        mNode: vec![
            _BSP_NODE::default(),
            _BSP_NODE {
                f_normal_id: 0,
                d: -10_000.0,
                front: -2,
                back: -1,
                bb_min: [-500; 3],
                bb_max: [500; 3],
            },
        ],
        mLeaf: vec![_BSP_LEAF::default(), _BSP_LEAF::default()],
        mCFVertex: vec![[0.0; 3], [-50.0, 0.0, 0.0], [50.0, 0.0, 0.0]],
        mCFLine: vec![
            _TOOL_COL_LINE::default(),
            _TOOL_COL_LINE { attr: 0, start_v: 1, end_v: 2, height: 30.0, front: 0, back: 0 },
        ],
        mCFLineId: vec![1],
        mCFLeaf: vec![_TOOL_COL_LEAF::default(), _TOOL_COL_LEAF { start_id: 0, line_num: 1 }],
        ..Default::default()
    };
    bsp.SetCFNormal();
    assert!(!bsp.CanYouGoThere([0.0, 0.0, -20.0], [0.0, 0.0, 20.0]));
    sim.maps[0].m_Bsp = Arc::new(bsp);
    fighter(&mut sim, 2, 2, 2002, [0.0, 0.0, 20.0]);
    sim.tick_count += 100;
    out.clear();
    sim.pc_PlayAttack_Gen(0, &hit_player(2), &mut out);
    assert_eq!(attack_error(&out), None);
}

#[test]
fn attack_range_uses_the_width_and_the_old_position_of_a_monster() {
    let mut sim = flat_world(WireMode::Vanilla415, None);
    fighter(&mut sim, 0, 0, 1001, [0.0; 3]);
    let mut out = Vec::new();
    let mon = sim.spawn_monster(0, 1, [0.0; 3], None, None, &mut out).unwrap();
    let m = usize::from(mon);
    sim.monsters[m].m_fWidth = 80.0;
    let mut try_at = |sim: &mut CMainThread, cur: f32, old: f32| {
        sim.monsters[m].m_dwHP = 1_000_000;
        sim.monsters[m].m_fCurPos = [cur, 0.0, 0.0];
        sim.monsters[m].m_fOldPos = [old, 0.0, 0.0];
        sim.tick_count += 200;
        out.clear();
        sim.pc_PlayAttack_Gen(0, &hit_monster(mon), &mut out);
        attack_error(&out)
    };
    let limit = (0..400).take_while(|d| try_at(&mut sim, *d as f32, 400.0).is_none()).count() as f32;
    // Half of the width and the 40 units of bare hands, plus distance 0 itself.
    assert_eq!(limit, 81.0);
    assert_eq!(try_at(&mut sim, limit + 5.0, 400.0), Some(-3));
    assert_eq!(try_at(&mut sim, limit + 5.0, limit - 5.0), None);

    sim.players[0].m_byMoveType = 2;
    assert_eq!(try_at(&mut sim, 10.0, 10.0), Some(-41));
    sim.players[0].m_byMoveType = 1;
    sim.monsters[m].m_bLive = false;
    assert_eq!(try_at(&mut sim, 10.0, 10.0), Some(-6));
}

#[test]
fn the_attack_result_is_sent_before_the_monster_is_destroyed() {
    let mut sim = flat_world(WireMode::Vanilla415, None);
    fighter(&mut sim, 0, 0, 1001, [0.0; 3]);
    let mut out = Vec::new();
    let mon = sim.spawn_monster(0, 1, [20.0, 0.0, 0.0], None, None, &mut out).unwrap();
    for _ in 0..200 {
        sim.monsters[usize::from(mon)].m_dwHP = 1;
        sim.tick_count += 200;
        out.clear();
        sim.pc_PlayAttack_Gen(0, &hit_monster(mon), &mut out);
        if !sim.monsters[usize::from(mon)].m_bLive {
            break;
        }
    }
    let at = |kind| {
        out.iter()
            .filter_map(|c| c.frame_for_slot(0))
            .position(|f| (f.type0, f.type1) == kind)
            .unwrap()
    };
    assert!(at((5, 7)) < at((3, 24)));
}

/// A caster in full armour (item effect 26) reaches 60 units farther (`sub_413F00` of the client).
#[test]
fn live_rf_bin_caster_armour_extends_force_range_if_present() {
    let Some(tables) = live_tables() else { return };
    let mut sim = flat_world(WireMode::Vanilla415, Some(tables.clone()));
    fighter(&mut sim, 0, 0, 1001, [0.0; 3]);
    for code in ["iubfa04", "ilbfa04", "igbfa04", "isbfa04", "ihbfa04"] {
        wear(&mut sim, &tables, code);
    }
    let force_range = crate::effect_param::plus::FORCE_RANGE;
    assert_eq!(sim.players[0].m_EP.plus(force_range), 0.0);
    sim.refresh_vitals_after_equip_change(0, &mut Vec::new());
    assert_eq!(sim.players[0].m_EP.plus(force_range), 60.0);
}

/// `setem01` is made of two amulets and two rings only. Goes through the real `[7, 45]` route.
#[test]
fn live_rf_bin_setem01_accessories_turn_the_set_on_if_present() {
    let Some(tables) = live_tables() else { return };
    let (set_index, def) = (0..tables.set_item_eff_count())
        .find_map(|i| Some((i, tables.decode_set_item_eff(i)?)).filter(|s| s.1.m_strCode == "setem01"))
        .unwrap();
    // The client finds the row by position, and its own row 1340 is the same set.
    assert_eq!((set_index, def.eff_rule.as_str()), (1340, "0403"));
    let mut sim = flat_world(WireMode::Vanilla415, Some(tables.clone()));
    fighter(&mut sim, 0, 2, 1001, [0.0; 3]);
    for (slot, code) in ["iieam01", "iieam02", "iaeam01", "iaeam02"].iter().enumerate() {
        let proto = tables.get_item_proto_by_code(code).unwrap();
        let item = &mut sim.players[0].m_dbEmbellish.m_pStorageList[slot];
        item.m_bLoad = true;
        item.m_byTableCode = proto.table_code;
        item.m_wItemIndex = proto.item_index;
    }
    let frame = _set_item_check_request_clzo {
        bSet: 1,
        dwSetIndex: set_index as u32,
        bySetItemNum: 4,
        bySetEffectNum: 3,
    }
    .encode();
    let (mut out, mut auth, mut dqs) = (Vec::new(), Vec::new(), Vec::new());
    sim.ClientLineAnalysis(0, [127, 0, 0, 1], &frame, &mut out, &mut auth, &mut dqs);
    assert_eq!(bodies(&out, 0, (7, 46)), [[0, 0x3C, 0x05, 0, 0, 3]]);
}

/// `setwc02` (Cora Warrior level 45, rule `0502`) needs all of its five pieces.
#[test]
fn live_rf_bin_setwc02_needs_all_five_pieces_if_present() {
    let Some(tables) = live_tables() else { return };
    let (set_index, def) = (0..tables.set_item_eff_count())
        .find_map(|i| Some((i, tables.decode_set_item_eff(i)?)).filter(|s| s.1.m_strCode == "setwc02"))
        .unwrap();
    assert_eq!(def.eff_rule, "0502");
    let mut sim = flat_world(WireMode::Vanilla415, Some(tables.clone()));
    fighter(&mut sim, 0, 2, 1001, [0.0; 3]);
    let ask = |sim: &mut CMainThread, set: usize, on: u8, eff: u8| {
        let req = _set_item_check_request_clzo {
            bSet: on,
            dwSetIndex: set as u32,
            bySetItemNum: 5,
            bySetEffectNum: eff,
        };
        let mut out = Vec::new();
        sim.pc_SetItemCheckRequest(0, &req, &mut out);
        let body = &bodies(&out, 0, (7, 46))[0];
        (body[0], body[5])
    };
    for code in ["iucwc45", "ilcwc45", "igcwc45", "iscwc45"] {
        wear(&mut sim, &tables, code);
    }
    assert_eq!(ask(&mut sim, set_index, 1, 2).0, SET_RESULT_MISSING_PIECES);

    wear(&mut sim, &tables, "ihcwc45");
    sim.refresh_vitals_after_equip_change(0, &mut Vec::new());
    let rate = |sim: &CMainThread| sim.players[0].m_EP.rate(crate::effect_param::rate::MAX_HP);
    let before = rate(&sim);
    assert_eq!(ask(&mut sim, set_index, 1, 2), (SET_RESULT_ON, 2));
    // Effect 5 of the set: 10 % HP and FP.
    assert!((rate(&sim) - before - def.eff_units[1]).abs() < 1e-4);
    assert_eq!(ask(&mut sim, set_index, 1, 1).0, SET_RESULT_BAD_TIER);

    // Taking a piece off: the client asks to switch the set off and must get code 1.
    sim.players[0].m_dbEquip.m_pStorageList[4] = Default::default();
    assert_eq!(ask(&mut sim, set_index, 0, 2), (SET_RESULT_OFF, 2));
    assert_eq!(ask(&mut sim, set_index, 0, 2).0, SET_RESULT_NOT_ON);
    assert_eq!(ask(&mut sim, 60_000, 1, 2), (SET_RESULT_NO_SET, 0));
}

/// Regression for "the booster cloak does not fly".
#[test]
fn live_rf_bin_booster_cloak_flight_lifecycle_if_present() {
    use zs_protocol::move_wire::{STATE_FLAG_FLY, STATE_FLAG_RUN};
    let Some(tables) = live_tables() else { return };
    let booster = tables.decode_skill_effect(0, usize::from(BOOSTER_SKILL_INDEX)).unwrap();
    assert_eq!(booster.m_strCode, "AF1F1");
    let cloak = (0..tables.m_tblItemData[7].record_count() as u16)
        .filter_map(|i| tables.get_item_proto(7, i))
        .find(|p| p.exist && p.booster_speed > 0.0)
        .unwrap();
    let mut sim = flat_world(WireMode::Vanilla415, Some(tables.clone()));
    fighter(&mut sim, 0, 0, 1001, [0.0; 3]);
    fighter(&mut sim, 1, 0, 1002, [30.0, 0.0, 0.0]);
    sim.SenseState(0, &mut Vec::new());
    let cast = |sim: &mut CMainThread| {
        let mut out = Vec::new();
        full(sim);
        // The 15-byte form is what the 4.15 client sends.
        let frame = _class_skill_request_clzo {
            wSkillIndex: BOOSTER_SKILL_INDEX,
            idDst: myself(1001),
            byAttackSerial: 0,
            wConsumeItemSerial: NO_ITEMS,
        }
        .encode(_class_skill_request_clzo::SKILL_TYPE1);
        assert_eq!(frame.payload.len(), 15);
        let req = _class_skill_request_clzo::decode(4, &frame.payload).unwrap();
        sim.pc_SkillRequest(0, 0, &req, &mut out);
        (bodies(&out, 0, (17, 5))[0][0], out)
    };
    let state_of = |out: &[ClientGateCommand], viewer: u16| {
        let last = bodies(out, viewer, (4, 25)).pop().unwrap();
        u64::from_le_bytes(last[4..12].try_into().unwrap())
    };

    use crate::effects::error;
    assert_eq!(cast(&mut sim).0, error::NO_CLOAK);
    wear(&mut sim, &tables, &cloak.code);
    sim.refresh_vitals_after_equip_change(0, &mut Vec::new());
    sim.players[0].m_byModeType = 1;
    assert_eq!(cast(&mut sim).0, error::COMBAT_MODE);
    sim.players[0].m_byModeType = 0;

    let ground_speed = sim.players[0].calc_add_speed();
    let (code, out) = cast(&mut sim);
    assert_eq!(code, 0);
    for viewer in [0, 1] {
        let state = state_of(&out, viewer);
        assert_ne!(state & STATE_FLAG_FLY, 0);
        assert_eq!(state & STATE_FLAG_RUN, 0);
    }
    assert_eq!(bodies(&out, 1, (17, 6))[0].len(), 18);
    assert!(bodies(&out, 0, (17, 6)).is_empty());
    let fly_speed = sim.players[0].calc_add_speed();
    assert_eq!(fly_speed, (cloak.booster_speed * 100.0).round() as i16);
    assert_ne!(fly_speed, ground_speed);

    // On delay first, then refused in the air.
    assert_eq!(cast(&mut sim).0, error::DELAY);
    let delay_ticks = booster.m_fActDelay as u64 / 50 + 1;
    sim.tick_count += delay_ticks;
    assert_eq!(cast(&mut sim).0, error::FLYING);

    // Every native way down: expiry, a hit, walking, taking the cloak off.
    type Landing = fn(&mut CMainThread, &mut Vec<ClientGateCommand>);
    let landings: [(&str, Landing); 4] = [
        ("expiry", |sim, out| sim.UpdateSFCont_AllPlayers(u32::MAX - 1, out)),
        ("damage", |sim, out| {
            sim.apply_player_damage(0, 1, out);
        }),
        ("walk", |sim, out| sim.MoveTypeChangeRequeset(0, &[0], out)),
        ("unequip", |sim, out| {
            let item = _STORAGE_POS_INDIV {
                byStorageCode: crate::inventory::STORAGE_POS_EQUIP,
                wItemSerial: 7,
                ..Default::default()
            };
            sim.pc_OffPart(0, item, out)
        }),
    ];
    for (name, land) in landings {
        if sim.players[0].booster_effect_slot().is_none() {
            sim.players[0].m_byMoveType = 1;
            sim.tick_count += delay_ticks;
            assert_eq!(cast(&mut sim).0, 0, "{name}");
        }
        let mut out = Vec::new();
        land(&mut sim, &mut out);
        assert_eq!(sim.players[0].booster_effect_slot(), None, "{name}");
        assert_eq!(state_of(&out, 0) & STATE_FLAG_FLY, 0, "{name}");
        assert_eq!(state_of(&out, 1) & STATE_FLAG_FLY, 0, "{name}");
        assert_eq!(bodies(&out, 0, (17, 11)).len(), 1, "{name}");
    }
}

/// Regression for "force attacks on monsters fail": the delay column is in milliseconds.
#[test]
fn live_rf_bin_force_attack_repeats_after_its_real_delay_if_present() {
    let Some(tables) = live_tables() else { return };
    let mut sim = caster(&tables);
    let mut out = Vec::new();
    let mon = sim.spawn_monster(0, 1, [30.0, 0.0, 0.0], None, None, &mut out).unwrap();
    let forces = usable_forces(&sim, &tables, true);
    assert!(forces.len() > 5, "{}", forces.len());
    for (n, force) in forces.iter().take(40).enumerate() {
        give_force(&mut sim, &tables, force.m_dwIndex as u16, n as u16);
        let req = _attack_force_request_clzo {
            byID: OBJ_ID_MONSTER,
            wIndex: mon,
            zAreaPos: [30, 0],
            wForceSerial: n as u16,
            wConsumeItemSerial: NO_ITEMS,
            wEffBulletSerial: 0xFFFF,
        };
        let mut cast = |sim: &mut CMainThread| {
            sim.monsters[usize::from(mon)].m_dwHP = 100_000_000;
            full(sim);
            out.clear();
            sim.pc_PlayAttack_Force(0, &req, &mut out);
            attack_error(&out)
        };
        let name = &force.m_strCode;
        sim.tick_count += 2000;
        assert_eq!(cast(&mut sim), None, "{name}");
        assert_eq!(cast(&mut sim), Some(-5), "{name}");
        // Native accepts a cast up to `AttackSpareDelay` early, and not sooner.
        let spare = u64::from(tables.world_system_ini.AttackSpareDelay) / 50;
        let delay = (force.m_fActDelay as u64).div_ceil(50);
        assert!((1..=600).contains(&delay), "{name}");
        sim.tick_count += delay - spare - 1;
        assert_eq!(cast(&mut sim), Some(-5), "{name}");
        sim.tick_count += spare + 1;
        assert_eq!(cast(&mut sim), None, "{name}");
    }
}

/// Item serials start at 0, so the first force of a player without other items has serial 0.
#[test]
fn live_rf_bin_helpful_forces_work_expire_and_can_be_cancelled_if_present() {
    let Some(tables) = live_tables() else { return };
    let mut sim = caster(&tables);
    let speed = usable_forces(&sim, &tables, false)
        .into_iter()
        .find(|f| f.m_strCode == "8005")
        .expect("Velocity");
    give_force(&mut sim, &tables, speed.m_dwIndex as u16, 0);
    let before = sim.players[0].calc_add_speed();
    let mut out = Vec::new();
    let req = _force_request_clzo {
        wForceSerial: 0,
        idDst: myself(1001),
        wConsumeItemSerial: NO_ITEMS,
        byAttackSerial: 1,
    };
    for round in 0..2 {
        full(&mut sim);
        out.clear();
        sim.pc_ForceRequest(0, &req, &mut out);
        assert_eq!(bodies(&out, 0, (17, 2))[0][0], 0);
        let added = &bodies(&out, 0, (17, 10))[0];
        assert_eq!(added[0], 1, "a new force item is level 1");
        let bit = u16::from_le_bytes([added[1], added[2]]);
        assert_eq!(u32::from(bit & 0x0FFF), speed.m_dwIndex);
        assert!(sim.players[0].calc_add_speed() > before);

        out.clear();
        if round == 0 {
            sim.UpdateSFCont_AllPlayers(u32::MAX - 1, &mut out);
        } else {
            // `Synaptix.dll` sends the hexadecimal code of the force.
            let req = _effect_cancel_request_zocl {
                byContType: SF_CONT_CODE_ASSIST as u8,
                byReserved: 0,
                wEffectCode: 0x8005,
                dwRawCode: 0x8005,
            };
            sim.pc_EffectCancelRequest(0, &req, &mut out);
        }
        let removed = &bodies(&out, 0, (17, 11))[0];
        assert_eq!(removed[..2], bit.to_le_bytes());
        assert_eq!(sim.players[0].calc_add_speed(), before);
        sim.tick_count += 20_000;
    }
}

#[test]
fn death_and_revival_are_announced() {
    let mut sim = flat_world(WireMode::StatUncap32, None);
    fighter(&mut sim, 0, 0, 1001, [0.0; 3]);
    let mut out = Vec::new();
    assert!(sim.apply_player_damage(0, 150_000, &mut out));
    assert_eq!((sim.players[0].m_bLive, sim.players[0].m_dwHP), (false, 0));
    assert_eq!(bodies(&out, 0, (3, 23)).len(), 1);

    out.clear();
    sim.pc_Revival(0, &mut out);
    let p = &sim.players[0];
    assert!(p.m_bLive);
    // Native gives the full vitals back.
    assert_eq!(p.m_dwHP, p.m_dwMaxHP);
    assert_eq!(bodies(&out, 0, (3, 38)).len(), 1);
}

/// The class way of a Bellato warrior, its reset and the price that rises.
#[test]
fn live_rf_bin_class_promotion_and_reset_if_present() {
    let Some(tables) = live_tables() else { return };
    let mut sim = flat_world(WireMode::Vanilla415, Some(tables.clone()));
    fighter(&mut sim, 0, 0, 1001, [0.0; 3]);
    let base = tables.m_tblClass.GetRecordByCode("BWB0").unwrap().0 as u16;
    let p = &mut sim.players[0];
    (p.m_wClassRecordIndex, p.m_szClassCode) = (base, "BWB0".to_string());
    (p.m_byLevel, p.m_dwGold) = (29, 1_000_000);
    p.recalc_max_vitals(Some(&tables));
    let mut out = Vec::new();
    let code = tables.class_branches(base)[0].clone();
    let next = tables.m_tblClass.GetRecordByCode(&code).unwrap().0 as u16;
    let choice = tables.class_row(next).unwrap().m_bSelectRewardItem != 0;
    let mut select = |sim: &mut CMainThread| {
        out.clear();
        let [lo, hi] = next.to_le_bytes();
        let reward = if choice { 0 } else { 255 };
        sim.pc_SelectClassRequest(0, &[lo, hi, reward], &mut out);
        bodies(&out, 0, (11, 7))[0][0]
    };
    assert_ne!(select(&mut sim), 0, "level 29 is too low");
    sim.players[0].m_byLevel = 30;
    let hp = sim.players[0].m_dwMaxHP;
    assert_eq!(select(&mut sim), 0);
    let p = &sim.players[0];
    assert_eq!(p.m_wClassRecordIndex, next);
    assert_eq!(p.m_wClassHistory[0], base);
    assert!(p.m_dwMaxHP > hp);

    let gold = p.m_dwGold;
    let mut out = Vec::new();
    sim.pc_InitClassRequest(0, &mut out);
    assert_eq!(bodies(&out, 0, (11, 25))[0][0], 0);
    let p = &sim.players[0];
    assert_eq!((p.m_wClassRecordIndex, p.m_szClassCode.as_str()), (base, "BWB0"));
    assert!(p.m_dwGold < gold);
    assert_eq!(p.m_dwClassInitCnt, 1);
}

/// Two amulets at most, in any place. The pieces of `setem01` need level 75.
#[test]
fn live_rf_bin_a_third_amulet_is_refused_if_present() {
    let Some(tables) = live_tables() else { return };
    let mut sim = flat_world(WireMode::Vanilla415, Some(tables.clone()));
    fighter(&mut sim, 0, 2, 1001, [0.0; 3]);
    for i in 0..3u16 {
        let proto = tables.get_item_proto_by_code("iaeam01").unwrap();
        sim.players[0].m_dbInven.m_pStorageList[usize::from(i)] = _STORAGE_LIST_db_con {
            m_bLoad: true,
            m_byStorageIndex: i as u8,
            m_byTableCode: proto.table_code,
            m_wItemIndex: proto.item_index,
            m_wSerial: 50 + i,
            ..Default::default()
        };
    }
    let wear = |sim: &mut CMainThread, serial: u16, change: u16| {
        let req = zs_protocol::item_wire::_embellish_request_clzo {
            Item: zs_protocol::item_wire::_STORAGE_POS_INDIV { byStorageCode: 0, wItemSerial: serial, byNum: 1 },
            wChangeSerial: change,
        };
        let mut out = Vec::new();
        sim.pc_EmbellishPart(0, req, &mut out);
        bodies(&out, 0, (7, 12))[0][0]
    };
    sim.players[0].m_byLevel = 74;
    assert_eq!(wear(&mut sim, 50, u16::MAX), 4);
    sim.players[0].m_byLevel = 75;
    assert_eq!(wear(&mut sim, 50, u16::MAX), 0);
    assert_eq!(wear(&mut sim, 51, u16::MAX), 0);
    assert_eq!(wear(&mut sim, 52, u16::MAX), 5);
    assert_eq!(wear(&mut sim, 52, 51), 0);
    let worn: Vec<u16> =
        sim.players[0].m_dbEmbellish.m_pStorageList.iter().filter(|i| i.m_bLoad).map(|i| i.m_wSerial).collect();
    assert_eq!(worn, [50, 52]);
    assert!(sim.players[0].m_dbInven.GetPtrFromSerial(51).is_some());
}

/// `[17, 110]` for every kind of effect the client shows, with the codes `Synaptix.dll` sends:
/// the hexadecimal `m_strCode` and its low half. It goes through the packet router, twice for an
/// aura, which lives in its own list.
#[test]
fn right_click_cancels_forces_skills_boosters_and_auras() {
    let Some(tables) = live_tables() else { return };
    let force = |code: &str| {
        (0..tables.m_tblEffectData[1].record_count())
            .filter_map(|i| tables.decode_force_effect(i))
            .find(|f| f.m_strCode == code)
            .map(|f| f.m_dwIndex as u16)
            .expect("force")
    };
    // Velocity, the booster (skill 47) and the mount effect (skill 48).
    let cases = [(1u8, force("8005"), 0x8005u32), (0, 47, 0xAF1F1), (0, 48, 0xAF1F2)];
    for (kind, index, raw) in cases {
        for aura in [false, true] {
            let mut sim = caster(&tables);
            let effect = _sf_continous {
                m_bExist: true,
                m_byEffectCode: kind,
                m_wEffectIndex: index,
                m_byLv: 1,
                m_wDurSec: 60,
                m_dwStartSec: zs_db::current_unix_u32(),
                ..Default::default()
            };
            let p = &mut sim.players[0];
            let lists = if aura { &mut p.m_SFContAura } else { &mut p.m_SFCont };
            lists[SF_CONT_CODE_ASSIST][3] = effect;
            let mut body = vec![1u8, 0];
            body.extend((raw as u16).to_le_bytes());
            body.extend(raw.to_le_bytes());
            let frame = zs_protocol::frame::RfFrame::new(17, 110, body);
            let (mut out, mut auth, mut db) = (Vec::new(), Vec::new(), Vec::new());
            sim.ClientLineAnalysis(0, [127, 0, 0, 1], &frame, &mut out, &mut auth, &mut db);
            let bit = CalcEffectBit(u16::from(kind), index);
            let removed = bodies(&out, 0, (17, 11));
            assert_eq!(removed.len(), 1, "{raw:#x} aura {aura}");
            assert_eq!(removed[0][..2], bit.to_le_bytes());
            assert_eq!(removed[0][2..], 1001u32.to_le_bytes());
            let p = &sim.players[0];
            assert!(!p.m_SFCont[1][3].m_bExist && !p.m_SFContAura[1][3].m_bExist);
        }
    }
}

/// `CircleReport` of the original leaves the player itself out (`.c:165732`).
#[test]
fn a_changed_part_is_told_to_the_others_only() {
    let mut sim = flat_world(WireMode::Vanilla415, None);
    fighter(&mut sim, 0, 0, 1001, [0.0; 3]);
    fighter(&mut sim, 1, 0, 1002, [5.0, 0.0, 0.0]);
    let mut out = Vec::new();
    sim.SendMsg_EquipPartChange(0, 1, &mut out);
    assert!(bodies(&out, 0, (3, 34)).is_empty());
    assert_eq!(bodies(&out, 1, (3, 34)).len(), 1);
}

/// `[1, 27]` always has 37 bytes; code 1 before the player is in the world (`.c:197725`).
#[test]
fn the_local_time_has_the_original_form() {
    let mut sim = flat_world(WireMode::Vanilla415, None);
    fighter(&mut sim, 0, 0, 1001, [0.0; 3]);
    for in_world in [true, false] {
        sim.players[0].m_bMapIn = in_world;
        let ask = zs_protocol::frame::RfFrame::new(1, 26, Vec::new());
        let (mut out, mut auth, mut db) = (Vec::new(), Vec::new(), Vec::new());
        sim.ClientLineAnalysis(0, [127, 0, 0, 1], &ask, &mut out, &mut auth, &mut db);
        let body = &bodies(&out, 0, (1, 27))[0];
        assert_eq!((body.len(), body[0]), (37, u8::from(!in_world)));
        let year = i32::from_le_bytes([body[21], body[22], body[23], body[24]]);
        assert_eq!(year > 100, in_world);
    }
}

/// `Synaptix.dll` reads `[11, 12]`, `[11, 133]`, `[17, 13]` and `[17, 14]` as 32 bit in
/// `stat_uncap32`, so a 16 bit body is read past its end. It does not patch `[17, 12]`.
#[test]
fn the_gauges_that_the_dll_reads_are_wide_in_stat_uncap32() {
    for (mode, width) in [(WireMode::Vanilla415, 2), (WireMode::StatUncap32, 4)] {
        let mut sim = flat_world(mode, None);
        fighter(&mut sim, 0, 0, 1001, [0.0; 3]);
        let sizes = |out: &[_], kind| bodies(out, 0, kind).iter().map(Vec::len).collect::<Vec<_>>();

        // Starting to run costs a little SP at once.
        let run = _move_request_clzo {
            byMoveType: 1,
            fCur: [0.0; 3],
            dwSerial: 1,
            zTar: [10, 10],
            byDirect: 0,
        };
        let mut out = Vec::new();
        let (plus, xor) = (sim.players[0].m_byPlusKey, sim.players[0].m_wXorKey);
        sim.NextPoint(0, &run.encode_encrypted(plus, xor).payload, &mut out);
        assert_eq!(sizes(&out, (11, 12)), [width]);

        out.clear();
        sim.players[0].m_dwMaxDP = 999;
        sim.refresh_vitals_after_equip_change(0, &mut out);
        assert_eq!(sizes(&out, (11, 133)), [width]);

        out.clear();
        sim.self_destruct(0, 1.0, &mut out);
        assert_eq!(sizes(&out, (17, 13)), [width]);
        assert_eq!(sizes(&out, (17, 14)), [width]);
        assert_eq!(sizes(&out, (17, 12)), [2]);
    }
}

#[test]
fn matchless_command_deals_current_hp_and_is_blocked_on_holy_stone_in_release_mode() {
    use crate::attack::{AttackParam, Splash};
    use crate::battle::{CounterRule, OBJ_ID_PLAYER};

    let mut sim = flat_world(WireMode::Vanilla415, None);
    fighter(&mut sim, 0, 0, 1001, [0.0; 3]);
    let mut out = Vec::new();
    let mon0 = sim.spawn_monster(0, 1, [20.0, 0.0, 0.0], None, None, &mut out).unwrap();
    let mon1 = sim.spawn_monster(0, 1, [25.0, 0.0, 0.0], None, None, &mut out).unwrap();
    sim.monsters[usize::from(mon0)].m_dwHP = 12_345;
    sim.monsters[usize::from(mon0)].m_dwMaxHP = 12_345;
    sim.monsters[usize::from(mon1)].m_dwHP = 6_789;
    sim.monsters[usize::from(mon1)].m_dwMaxHP = 6_789;

    // Non-GM refused and audited.
    sim.users[0].m_byUserDgr = 0;
    let denied = sim.ProcessCheatCommand(0, "matchless", &mut out);
    assert!(!denied);
    assert!(!sim.players[0].m_bCheat_Matchless);

    // GM enables matchless (second enable returns false per native mgr_matchless).
    sim.users[0].m_byUserDgr = 1;
    assert!(sim.ProcessCheatCommand(0, "matchless", &mut out));
    assert!(sim.players[0].m_bCheat_Matchless);
    assert!(!sim.ProcessCheatCommand(0, "matchless", &mut out));

    // Matchless is distinct from neverdie: m_bNeverDie remains false.
    assert!(!sim.players[0].m_bNeverDie);

    // Both primary target and area target take their exact current HP.
    let att = sim.unit(OBJ_ID_PLAYER, 0).unwrap();
    let dst0 = sim.unit(1, mon0).unwrap();
    let swing = sim.resolve_attack(
        &att,
        &AttackParam::default(),
        Splash::Area { radius: 50 },
        dst0.pos,
        Some(dst0),
        CounterRule::Never,
    );
    assert_eq!(swing.hits.len(), 2);
    assert_eq!(swing.hits[0].damage, 12_345);
    assert_eq!(swing.hits[1].damage, 6_789);

    // Release service mode blocks matchless attacker from damaging a Holy Stone even if grade == 0.
    sim.cfg.release_service_mode = true;
    sim.users[0].m_byUserDgr = 0;
    sim.m_HolySys.m_Scene = crate::chipwar::HolyScene::Battle;
    sim.m_HolySys.m_Stones[0].m_bOper = true;
    sim.m_HolySys.m_Stones[0].m_dwHP = 1_000;
    assert!(!sim.apply_holy_stone_damage(0, 0, 500, &mut out));
    assert_eq!(sim.m_HolySys.m_Stones[0].m_dwHP, 1_000);

    // nomatchless disables it (second disable returns false per native mgr_matchless).
    sim.users[0].m_byUserDgr = 1;
    assert!(sim.ProcessCheatCommand(0, "nomatchless", &mut out));
    assert!(!sim.players[0].m_bCheat_Matchless);
    assert!(!sim.ProcessCheatCommand(0, "nomatchless", &mut out));
}
