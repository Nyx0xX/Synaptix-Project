use zs_protocol::WireMode;

use super::*;
use crate::test_support::{bodies, fighter, flat_world, live_tables};

/// One player of each race and three stones, without the real mine map.
fn war() -> CMainThread {
    let mut sim = flat_world(WireMode::Vanilla415, live_tables());
    for (slot, race_sex) in [(0u16, 0u8), (1, 2), (2, 4)] {
        fighter(&mut sim, slot, race_sex, 1001 + u32::from(slot), [f32::from(slot) * 5.0, 0.0, 0.0]);
        sim.players[usize::from(slot)].m_dPvpPoint = 10_000.0;
    }
    sim.m_HolySys.m_wMapIndex = 0;
    for s in &mut sim.m_HolySys.m_Stones {
        s.m_bLive = true;
        s.m_Row.m_fMaxHP = 1000.0;
    }
    sim
}

#[test]
fn a_fallen_stone_ends_the_battle() {
    let mut sim = war();
    let mut out = Vec::new();
    sim.start_war(1, &mut out);
    assert_eq!(sim.m_HolySys.m_Scene, HolyScene::Battle);
    assert!((0..3).all(|s| sim.players[s].m_War.m_byHSKQuestCode != NO_WAR_QUEST));
    let hp = sim.m_HolySys.m_Stones[0].m_dwHP;
    assert!(hp > 0);

    // Staff accounts do nothing to the stones on a released server.
    sim.cfg.release_service_mode = true;
    sim.users[1].m_byUserDgr = 2;
    assert!(!sim.apply_holy_stone_damage(0, 1, hp, &mut out));
    assert_eq!(sim.m_HolySys.m_Stones[0].m_dwHP, hp);
    sim.users[1].m_byUserDgr = 0;

    let points = sim.holy_tables().points;
    sim.players[2].m_dPvpPoint = 1.0;
    out.clear();
    assert!(!sim.apply_holy_stone_damage(0, 1, hp - 1, &mut out));
    assert!(sim.apply_holy_stone_damage(0, 1, 1, &mut out));
    let sys = &sim.m_HolySys;
    assert_eq!((sys.m_Scene, sys.m_byMasterRace, sys.m_byDestroyStoneRace), (HolyScene::Wait, 1, 0));
    assert_eq!((sys.m_dwDestroyerSerial, sys.m_Runner), (1002, Runner::OnTheWay));
    assert_eq!((sys.m_Result.now, sys.m_Result.shown), ([1, 2, 0], false));
    assert!(sys.m_Stones.iter().all(|s| !s.m_bOper));
    // The shipped amounts are positive: who owns enough gains, who owns less loses everything.
    assert_eq!(sim.players[0].m_dPvpPoint, 10_000.0 + f64::from(points[2][1]));
    if points[1][1].abs() > 1 {
        assert_eq!(sim.players[2].m_dPvpPoint, 0.0);
    }
    // Nobody can hit a stone after the battle.
    assert!(!sim.apply_holy_stone_damage(2, 1, u32::MAX, &mut out));
}

#[test]
fn a_battle_without_a_winner_leaves_the_mine_free() {
    let mut sim = war();
    let mut out = Vec::new();
    sim.start_war(2, &mut out);
    sim.set_scene(HolyScene::Wait, &mut out);
    assert!(!sim.m_HolySys.has_master());
    sim.set_scene(HolyScene::KeeperOpen, &mut out);
    assert!(!sim.m_HolySys.m_Keeper.m_bLive);
}

#[test]
fn war_effects_and_the_potion_against_them() {
    let mut sim = war();
    if sim.data_tables.is_none() {
        return;
    }
    let mut out = Vec::new();
    sim.start_war(1, &mut out);
    let hp = sim.m_HolySys.m_Stones[0].m_dwHP;
    assert!(sim.apply_holy_stone_damage(0, 1, hp, &mut out));
    assert!(sim.players[0].m_War.m_Buff.is_none(), "not before the keeper phase is over");
    out.clear();
    sim.set_scene(HolyScene::KeeperGuards, &mut out);
    for slot in 0..3usize {
        assert!(sim.players[slot].m_War.m_Buff.is_some());
    }
    assert!(!bodies(&out, 0, (17, 36)).is_empty());

    // The effect of a loser is of kind 2; the potion for kind 1 is used up without a result.
    let level = sim.race_buff_level(0).expect("a result");
    out.clear();
    assert!(sim.release_race_buff(0, 2, level, &mut out));
    assert!(sim.players[0].m_War.m_Buff.is_none());
    assert_eq!(bodies(&out, 0, (17, 37)), [vec![0; 4]]);
    assert!(!sim.release_race_buff(0, 2, level, &mut out), "once per war");
    assert!(sim.release_race_buff(2, 2, level, &mut out));
    assert!(sim.players[2].m_War.m_Buff.is_some());
    sim.war_login(0, &mut out);
    assert!(sim.players[0].m_War.m_Buff.is_none(), "also after a relog");
}

#[test]
fn the_war_survives_a_restart() {
    let mut sim = war();
    let mut out = Vec::new();
    sim.start_war(1, &mut out);
    let hp = sim.m_HolySys.m_Stones[2].m_dwHP;
    sim.apply_holy_stone_damage(2, 0, hp, &mut out);
    let mut next = war();
    next.world_loaded(Some((sim.world_rows(), Vec::new())));
    let (a, b) = (&sim.m_HolySys, &next.m_HolySys);
    assert_eq!((a.m_byMasterRace, a.m_WarKey), (b.m_byMasterRace, b.m_WarKey));
    assert_eq!(a.m_Result.now, b.m_Result.now);
}
