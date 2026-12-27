use zs_data::native_rows::{PotionEffectRow, PotionRow};
use zs_protocol::item_wire::_STORAGE_POS_INDIV;
use zs_protocol::world_special_wire::_decide_recall_request_clzo;
use zs_protocol::WireMode;

use super::*;
use crate::test_support::{bodies, fighter, flat_world, live_tables};

const TWO: [f32; 3] = [20.0, 0.0, 0.0];

/// Two Corites with the real tables.
fn two_players() -> Option<CMainThread> {
    let mut sim = flat_world(WireMode::Vanilla415, Some(live_tables()?));
    sim.tick_count = 1000;
    for (slot, serial, pos) in [(0, 1001, [0.0; 3]), (1, 1002, TWO)] {
        fighter(&mut sim, slot, 2, serial, pos);
        let p = &mut sim.players[usize::from(slot)];
        p.m_byMaxLevel = 50;
        (p.m_dwHP, p.m_dwFP, p.m_dwSP) = (100, 100, 100);
    }
    Some(sim)
}

/// Puts three pieces of the first potion that fits into the bag of player 0.
fn give(sim: &mut CMainThread, fits: impl Fn(&PotionRow, &PotionEffectRow) -> bool) -> PotionEffectRow {
    let tables = sim.data_tables.clone().expect("tables");
    let (index, effect) = (0..2000)
        .filter_map(|i| {
            let row = tables.potion_row(i)?;
            let e = tables.potion_effect_row(tables.potion_effect_index(&row.m_strEffCode)?)?;
            let level_ok = row.m_nLevelLim <= 50 && !(1..50).contains(&row.m_nUpLevelLim);
            (level_ok && row.m_nUsePCCash == 0 && fits(&row, &e)).then_some((i, e))
        })
        .next()
        .expect("such a potion exists");
    let cell = &mut sim.players[0].m_dbInven.m_pStorageList[0];
    *cell = Default::default();
    cell.m_bLoad = true;
    cell.m_byTableCode = POTION_TABLE;
    cell.m_wItemIndex = index;
    cell.m_wSerial = 7;
    cell.m_dwDur = 3;
    sim.players[0].m_dwNextUseTime = [0; DELAY_TYPES];
    effect
}

/// Uses the potion and returns the code and how many are left.
fn drink(sim: &mut CMainThread, dst: u16, out: &mut Vec<ClientGateCommand>) -> (u8, u8) {
    out.clear();
    let item = _STORAGE_POS_INDIV { byStorageCode: 0, wItemSerial: 7, byNum: 1 };
    sim.use_potion(0, dst, item, out);
    let body = bodies(out, 0, (7, 8)).pop().expect("[7, 8]");
    assert_eq!(body.len(), 10);
    (body[0], body[9])
}

#[test]
fn healing_uses_the_table_value_and_the_shared_delay() {
    let Some(mut sim) = two_players() else { return };
    let mut out = Vec::new();
    let e = give(&mut sim, |r, e| e.m_nTempEffectType == 37 && r.m_nUseState == 0);
    assert_eq!(drink(&mut sim, 0, &mut out), (0, 2));
    assert_eq!(sim.players[0].m_dwHP, 100 + e.m_fTempValue as u32);
    assert_eq!(drink(&mut sim, 0, &mut out).0, code::WAIT);
    // Nothing to heal: refused, and nothing is used up.
    sim.players[0].m_dwNextUseTime = [0; DELAY_TYPES];
    sim.players[0].m_dwHP = sim.players[0].m_dwMaxHP;
    assert_eq!(drink(&mut sim, 0, &mut out).0, code::FAILED);
    assert_eq!(sim.players[0].m_dbInven.m_pStorageList[0].m_dwDur, 2);
}

#[test]
fn a_lasting_potion_ends_and_reports_it() {
    let Some(mut sim) = two_players() else { return };
    let mut out = Vec::new();
    let e = give(&mut sim, |r, e| {
        e.m_nContEffectType != -1 && e.m_nTempEffectType == -1 && r.m_nUseState == 0
    });
    assert!(e.m_nContEffectSec > 0);
    assert_eq!(drink(&mut sim, 0, &mut out).0, 0);
    let run = sim.players[0].m_ContPotion[1].clone().expect("running");
    assert!(!run.m_Params.is_empty());
    sim.players[0].m_ContPotion[1].as_mut().expect("running").m_dwStartSec -= run.m_wDurSec;
    out.clear();
    sim.tick_potions(false, &mut out);
    assert_eq!(sim.players[0].m_ContPotion, [None, None]);
    assert_eq!(bodies(&out, 0, (7, 109)), [run.m_wIndex.to_le_bytes().to_vec()]);
}

#[test]
fn chaos_starts_and_can_only_be_ended_near_its_end() {
    let Some(mut sim) = two_players() else { return };
    let mut out = Vec::new();
    give(&mut sim, |_, e| e.m_nTempEffectType == 43);
    assert_eq!(drink(&mut sim, 0, &mut out).0, 0);
    assert!(sim.is_chaos(0) && !sim.is_chaos(1));
    let (me, other) = (sim.player_unit(0, false).expect("0"), sim.player_unit(1, false).expect("1"));
    assert_eq!(sim.side_of(&me, &other), Some(true), "a player in chaos fights the own race");

    give(&mut sim, |r, e| e.m_nTempEffectType == 44 && r.m_nDelayType == DELAY_CHAOS_END);
    assert_eq!(drink(&mut sim, 0, &mut out).0, code::STILL_CHAOS);
    let now = sim.now_ms();
    sim.players[0].m_ChaosUntil = Some(now + 1);
    assert_eq!(drink(&mut sim, 0, &mut out).0, 0);
    assert!(!sim.is_chaos(0));
}

#[test]
fn experience_and_revival() {
    let Some(mut sim) = two_players() else { return };
    let mut out = Vec::new();
    sim.players[0].m_byMaxLevel = 60;
    let e = give(&mut sim, |_, e| e.m_nTempEffectType == 50 && e.m_fTempValue < 100.0);
    let limit = sim.data_tables.as_deref().and_then(|t| t.exp_limit(50)).expect("level 50");
    assert_eq!(drink(&mut sim, 0, &mut out).0, 0);
    let want = limit * f64::from(e.m_fTempValue / 100.0);
    assert!((sim.players[0].m_dExp - want).abs() < 1.0, "no server rate on potions");

    give(&mut sim, |r, e| matches!(e.m_nTempEffectType, 52 | 72) && r.m_nUseState == 3);
    assert_eq!(drink(&mut sim, 0, &mut out).0, code::NOT_DEAD);
    sim.players[0].m_bLive = false;
    sim.players[0].m_dwHP = 0;
    assert_eq!(drink(&mut sim, 0, &mut out).0, 0);
    assert!(sim.players[0].m_bLive);
}

#[test]
fn recall_asks_and_zero_means_yes() {
    let Some(mut sim) = two_players() else { return };
    let mut out = Vec::new();
    give(&mut sim, |r, e| e.m_nTempEffectType == 48 && r.m_nUseRange < 0);
    sim.players[1].m_fCurPos = [300.0, 0.0, 300.0];
    assert_eq!(drink(&mut sim, 1, &mut out).0, 0);
    let ask = bodies(&out, 1, (17, 33)).pop().expect("the question");
    let wRequestID = u16::from_le_bytes([ask[0], ask[1]]);

    out.clear();
    let answer = _decide_recall_request_clzo { wRequestID, byAgree: 0 };
    sim.pc_DecideRecallRequest(1, &answer, &mut out);
    let pos = sim.players[1].m_fCurPos;
    assert!(dist_3d(pos, sim.players[0].m_fCurPos) < 30.0, "{pos:?}");
    assert_eq!(bodies(&out, 1, (8, 2)).len(), 1);
    // The client reports the new place; the request is gone.
    sim.players[1].m_bMapIn = true;
    out.clear();
    sim.pc_DecideRecallRequest(1, &answer, &mut out);
    assert_eq!(bodies(&out, 1, (17, 35)), [vec![5, 0xFF, 0xFF, 0xFF, 0xFF]]);

    // 1 refuses: only the caller hears of it.
    sim.players[0].m_dwNextUseTime = [0; DELAY_TYPES];
    assert_eq!(drink(&mut sim, 1, &mut out).0, 0);
    let ask = bodies(&out, 1, (17, 33)).pop().expect("the question");
    out.clear();
    let wRequestID = u16::from_le_bytes([ask[0], ask[1]]);
    sim.pc_DecideRecallRequest(1, &_decide_recall_request_clzo { wRequestID, byAgree: 1 }, &mut out);
    assert_eq!(bodies(&out, 0, (17, 32))[0][0], 4);
    assert!(bodies(&out, 1, (8, 2)).is_empty());
}

#[test]
fn delays_and_the_second_place_survive_a_relog() {
    let Some(mut sim) = two_players() else { return };
    let mut out = Vec::new();
    give(&mut sim, |_, e| e.m_nTempEffectType == 53);
    assert_eq!(drink(&mut sim, 0, &mut out).0, 0);
    assert_eq!(bodies(&out, 0, (7, 110))[0][0], 1);
    let extra = sim.players[0].extra_for_db();
    sim.players[1].load_extra(&extra);
    assert_eq!(sim.players[1].m_dwExtBufUntil, sim.players[0].m_dwExtBufUntil);
    out.clear();
    sim.potion_login(1, &mut out);
    let delays = bodies(&out, 1, (3, 60)).pop().expect("[3, 60]");
    assert_eq!((delays.len(), delays[0]), (156, 38));
    assert_eq!(bodies(&out, 1, (7, 110)).len(), 1);
}
