//! Guilds, guild rooms and guild battles played through the real packets.

use zs_data::{_dummy_position, _map_fld, _portal_fld};
use zs_db::current_unix_u32;
use zs_protocol::WireMode;
use zs_world::{CBsp, CMapData, PortalDummyEntry};

use crate::clock::LocalTime;
use crate::guild_battle::BattlePhase;
use crate::test_support::{bodies, fighter, flat_world};
use crate::{CMainThread, CPartyPlayer, ClientGateCommand};

fn dummy(code: &str, at: [f32; 3]) -> _dummy_position {
    _dummy_position {
        m_szCode: code.to_string(),
        m_fMin: at,
        m_fMax: at,
        m_fCenterPos: at,
        m_bPosAble: true,
        ..Default::default()
    }
}

fn portal(code: &str, at: [f32; 3]) -> PortalDummyEntry {
    let record = _portal_fld { m_strCode: code.to_string(), ..Default::default() };
    PortalDummyEntry { record, dummy: Some(dummy(code, at)) }
}

fn send(
    sim: &mut CMainThread,
    slot: u16,
    minor: u8,
    body: &[u8],
) -> Vec<ClientGateCommand> {
    let mut out = Vec::new();
    sim.guild_request(slot, minor, body, &mut out);
    out
}

fn name(text: &str) -> Vec<u8> {
    let mut raw = text.as_bytes().to_vec();
    raw.resize(17, 0);
    raw
}

/// Accretia players: 0-7 in the first party and 8-15 in the second.
pub(crate) fn world() -> CMainThread {
    let mut sim = flat_world(WireMode::Vanilla415, None);
    for (party, first) in [(0u16, 0u16), (1, 8)] {
        for slot in first..first + 8 {
            let x = f32::from(slot) * 10.0 - 100.0;
            fighter(&mut sim, slot, 4, 1_000 + u32::from(slot), [x, 0.0, 0.0]);
            let p = &mut sim.players[usize::from(slot)];
            p.m_dwDalant = 30_000_000;
            p.m_dwGold = 40_000;
            p.m_byLastClassGrade = 1;
            p.m_wPartyIndex = Some(party);
        }
        let mut members = CPartyPlayer::new(party);
        members.m_members = (first..first + 8).collect();
        sim.parties[usize::from(party)] = members;
    }
    sim
}

/// Founds both guilds and makes the party leaders masters. Returns the serials.
pub(crate) fn two_guilds(sim: &mut CMainThread) -> [u32; 2] {
    [(0u16, "Alpha"), (8, "Beta")].map(|(boss, title)| {
        let out = send(sim, boss, 1, &name(title));
        assert_eq!(bodies(&out, boss, (27, 2)), Vec::<Vec<u8>>::new(), "no error for {title}");
        let guild = sim.players[usize::from(boss)].m_dwGuildSerial;
        assert_ne!(guild, 0);
        // The new guild votes for its first master.
        let mut offer = vec![6u8];
        offer.extend((1_000 + u32::from(boss)).to_le_bytes());
        offer.extend([0u8; 12]);
        offer.extend([3, b'h', b'i', 0]);
        let out = send(sim, boss, 19, &offer);
        assert_eq!(bodies(&out, boss, (27, 20)), vec![vec![0]]);
        let key = sim.m_GuildMgr.m_Guilds[&guild].m_Vote.as_ref().expect("vote").m_dwSynKey;
        for voter in boss..boss + 5 {
            let mut vote = key.to_le_bytes().to_vec();
            vote.push(0);
            send(sim, voter, 25, &vote);
        }
        let mut out = Vec::new();
        sim.tick_guilds(current_unix_u32(), &mut out);
        let g = &sim.m_GuildMgr.m_Guilds[&guild];
        assert_eq!(g.master().map(|m| m.m_dwCharSerial), Some(1_000 + u32::from(boss)));
        guild
    })
}

#[test]
fn eight_players_found_a_guild_and_elect_a_master() {
    let mut sim = world();
    let boss = send(&mut sim, 1, 1, &name("Alpha"));
    assert_eq!(bodies(&boss, 1, (27, 2)), vec![vec![2]], "only the party leader");
    let [a, b] = two_guilds(&mut sim);
    assert_ne!(a, b);
    assert_eq!(sim.players[0].m_dwDalant, 30_000_000 - 24_000_000);
    assert_eq!(sim.m_GuildMgr.m_Guilds[&a].m_Members.len(), 8);
    let again = send(&mut sim, 0, 1, &name("Gamma"));
    assert_eq!(bodies(&again, 0, (27, 2)).len(), 1, "a member cannot found another guild");
}

#[test]
fn a_player_joins_pays_and_leaves() {
    let mut sim = world();
    let [a, _] = two_guilds(&mut sim);
    fighter(&mut sim, 20, 4, 2_000, [0.0; 3]);
    let out = send(&mut sim, 20, 6, &name("Alpha"));
    assert_eq!(bodies(&out, 20, (27, 7))[0][0], 0);
    assert_eq!(bodies(&out, 0, (27, 8)).len(), 1, "the master hears of it");
    let mut accept = vec![1u8];
    accept.extend(2_000u32.to_le_bytes());
    let out = send(&mut sim, 0, 13, &accept);
    assert_eq!(sim.players[20].m_dwGuildSerial, a);
    assert_eq!(bodies(&out, 3, (27, 15)).len(), 1);

    let mut pay = 500u32.to_le_bytes().to_vec();
    pay.extend(1_000u32.to_le_bytes());
    let out = send(&mut sim, 0, 35, &pay);
    assert_eq!(bodies(&out, 0, (27, 36))[0][0], 0);
    let g = &sim.m_GuildMgr.m_Guilds[&a];
    assert_eq!((g.m_dTotalGold, g.m_dTotalDalant), (500.0, 1_000.0));

    let out = send(&mut sim, 20, 16, &[]);
    assert_eq!(bodies(&out, 20, (27, 17)), vec![vec![0]]);
    assert_eq!(sim.players[20].m_dwGuildSerial, 0);
}

#[test]
fn a_rented_room_has_its_own_layer() {
    let mut sim = world();
    let camp = portal("dpfrom_accretia_camp", [200.0, 0.0, 200.0]);
    sim.maps[0].m_pPortal.push(camp);
    let fld = _map_fld {
        m_strCode: "AccGSD".to_string(),
        m_nMapType: 1,
        m_nLayerNum: 20,
        ..Default::default()
    };
    let bsp = CBsp { bb_min: [-500; 3], bb_max: [500; 3], ..Default::default() };
    let mut room = CMapData::OpenMap(fld, bsp);
    room.m_pPortal.push(portal("dp_in", [0.0; 3]));
    sim.maps.push(room);
    let guilds = two_guilds(&mut sim);
    for (guild, boss) in guilds.into_iter().zip([0u16, 8]) {
        let g = sim.m_GuildMgr.m_Guilds.get_mut(&guild).expect("guild");
        (g.m_byGrade, g.m_dTotalDalant) = (2, 6_000_000.0);
        let mut rent = guild.to_le_bytes().to_vec();
        rent.push(0);
        let out = send(&mut sim, boss, 102, &rent);
        assert_eq!(bodies(&out, boss, (27, 103))[0][0], 10);
        assert_eq!(sim.m_GuildMgr.m_Guilds[&guild].m_dTotalDalant, 1_000_000.0);
        let out = send(&mut sim, boss, 104, &guild.to_le_bytes());
        assert_eq!(bodies(&out, boss, (27, 105))[0][0], 10);
    }
    let (p, q) = (&sim.players[0], &sim.players[8]);
    assert_eq!((p.m_wMapIndex, q.m_wMapIndex), (1, 1));
    assert_ne!(p.m_wMapLayer, q.m_wMapLayer, "two guilds never share a room");
    assert_eq!(p.to_character_record(1, "a").map_index, 0, "the room is not saved");
    sim.players[0].m_bMapIn = true;
    let out = send(&mut sim, 0, 106, &guilds[0].to_le_bytes());
    assert_eq!(bodies(&out, 0, (27, 107))[0][0], 10);
    assert_eq!((sim.players[0].m_wMapIndex, sim.players[0].m_wMapLayer), (0, 0));
}

/// A world with a battle of tomorrow moved to the present.
fn battle_world() -> (CMainThread, [u32; 2], u32) {
    let mut sim = world();
    sim.maps[0].m_pBindDummy =
        vec![dummy("bd_sanr01", [-400.0, 0.0, 0.0]), dummy("bd_sanb01", [400.0, 0.0, 0.0])];
    sim.maps[0].m_pPortal = vec![
        portal("dp_zanr01", [-300.0, 0.0, 0.0]),
        portal("dp_zanb01", [300.0, 0.0, 0.0]),
        portal("dp_ganh01", [0.0, 0.0, 100.0]),
        portal("dp_ganh02", [0.0, 0.0, 200.0]),
        portal("dp_ganh03", [0.0, 0.0, 300.0]),
    ];
    let guilds = two_guilds(&mut sim);
    for guild in guilds {
        let g = sim.m_GuildMgr.m_Guilds.get_mut(&guild).expect("guild");
        (g.m_byGrade, g.m_dTotalGold) = (2, 20_000.0);
    }
    let mut ask = vec![0u8];
    for v in [guilds[1], 10, 0, 2] {
        ask.extend(v.to_le_bytes());
    }
    let out = send(&mut sim, 0, 123, &ask);
    assert_eq!(bodies(&out, 8, (27, 92)), vec![name("Alpha")]);
    assert_eq!(bodies(&out, 0, (27, 53))[0][0], 0);
    let mut accept = vec![5u8];
    for v in [1u32, 0, 0, 0] {
        accept.extend(v.to_le_bytes());
    }
    let out = send(&mut sim, 8, 123, &accept);
    assert_eq!(bodies(&out, 0, (27, 54))[0][0], 0);
    for guild in guilds {
        assert_eq!(sim.m_GuildMgr.m_Guilds[&guild].m_dTotalGold, 15_000.0);
    }

    let now = current_unix_u32();
    let today = LocalTime::at(now);
    let start = now - today.second_of_day() + 10 * 3_600;
    sim.m_GuildBattleMgr.m_Battles[0].m_iDay = today.day_number;
    (sim, guilds, start)
}

fn tick(sim: &mut CMainThread, at: u32) -> Vec<ClientGateCommand> {
    let mut out = Vec::new();
    sim.tick_guild_battles(at, &mut out);
    out
}

#[test]
fn a_guild_battle_runs_from_the_notice_to_the_reward() {
    let (mut sim, guilds, start) = battle_world();
    assert_eq!(bodies(&tick(&mut sim, start - 601), 3, (27, 88)).len(), 0);
    assert_eq!(bodies(&tick(&mut sim, start - 600), 3, (27, 88))[0].len(), 35);
    assert_eq!(bodies(&tick(&mut sim, start - 300), 9, (27, 55)), vec![name("Alpha")]);
    for slot in [0u16, 1, 8, 9] {
        let out = send(&mut sim, slot, 56, &[]);
        assert_eq!(bodies(&out, slot, (27, 57)), vec![vec![0]]);
    }
    let twice = send(&mut sim, 0, 56, &[]);
    assert_eq!(bodies(&twice, 0, (27, 57)), vec![vec![110u8.wrapping_neg()]]);
    assert_eq!(bodies(&tick(&mut sim, start - 60), 0, (27, 65)), vec![vec![1]]);

    let out = tick(&mut sim, start);
    assert_eq!(sim.m_GuildBattleMgr.m_Battles[0].m_Phase, BattlePhase::InBattle);
    assert_eq!(bodies(&out, 0, (4, 29))[0].len(), 15);
    assert!(sim.players[0].m_bInGuildBattle && !sim.players[2].m_bInGuildBattle);
    let color = sim.players[0].m_byBattleColor;
    assert_eq!(sim.players[8].m_byBattleColor, 1 - color);
    let home = if color == 0 { -400.0 } else { 400.0 };
    assert_eq!(sim.players[0].m_fCurPos[0], home);
    let mut info = Vec::new();
    sim.players[0].m_bMapIn = true;
    sim.guild_battle_map_in(0, &mut info);
    assert_eq!(bodies(&info, 0, (27, 68))[0].len(), 40);

    // The stone appears a minute later; Alpha takes it and scores in the zone of Beta.
    let out = tick(&mut sim, start + 60);
    let raw = &bodies(&out, 0, (27, 69))[0];
    let point = i32::from_le_bytes([raw[0], raw[1], raw[2], raw[3]]);
    let far = send(&mut sim, 0, 70, &point.to_le_bytes());
    assert_eq!(bodies(&far, 0, (27, 72))[0][0], 120u8.wrapping_neg());
    let place = |i: i32| sim.maps[0].m_pPortal[i as usize].dummy.clone().expect("dummy").m_fCenterPos;
    let goal = 1 - i32::from(color);
    let (stone_at, goal_at) = (place(point), place(goal));
    sim.players[0].m_fCurPos = stone_at;
    let out = send(&mut sim, 0, 70, &point.to_le_bytes());
    assert_eq!(bodies(&out, 8, (27, 72))[0][0], 0, "both sides hear who has it");
    assert_eq!(sim.players[0].move_speed(None), 3.0);
    sim.players[0].m_fCurPos = goal_at;
    let wrong = send(&mut sim, 0, 73, &(1 - goal).to_le_bytes());
    assert_eq!(bodies(&wrong, 0, (27, 74))[0][0], 118u8.wrapping_neg());
    let out = send(&mut sim, 0, 73, &goal.to_le_bytes());
    assert_eq!(bodies(&out, 9, (27, 74))[0][0], 0);
    assert!(!sim.players[0].m_bCarryingGravityStone);

    // A kill counts ten points.
    let mut out = Vec::new();
    sim.guild_battle_death(8, Some((0, 0)), &mut out);
    let score = &bodies(&out, 0, (27, 75))[0];
    let own = usize::from(color) * 4;
    assert_eq!(score[own..own + 4], 110u32.to_le_bytes());

    let out = tick(&mut sim, start + 1_800);
    assert_eq!(bodies(&out, 0, (27, 77)).len(), 1);
    assert_eq!(bodies(&out, 8, (27, 78)).len(), 1);
    let out = tick(&mut sim, start + 1_808);
    assert_eq!(bodies(&out, 0, (27, 79))[0][0], 1);
    assert_eq!(sim.players[0].m_dPvpPoint, 200.0);
    assert_eq!(sim.m_GuildMgr.m_Guilds[&guilds[0]].m_dTotalGold, 25_000.0);
    assert_eq!(sim.m_GuildMgr.m_Guilds[&guilds[0]].m_dwBattle, [1, 0, 0]);
    tick(&mut sim, start + 1_816);
    assert!(!sim.players[0].m_bInGuildBattle);
}

#[test]
fn only_the_other_colour_can_be_attacked() {
    let (mut sim, _, start) = battle_world();
    for before in [600, 300] {
        tick(&mut sim, start - before);
    }
    for slot in [0u16, 1, 8] {
        send(&mut sim, slot, 56, &[]);
    }
    tick(&mut sim, start - 60);
    tick(&mut sim, start);
    for slot in [0, 1, 8] {
        assert!(!sim.players[slot].m_bMapIn, "the client loads the map first");
        sim.players[slot].m_bMapIn = true;
    }
    let unit = |sim: &CMainThread, slot| sim.unit(0, slot).expect("unit");
    let side = |a, b| sim.side_of(&unit(&sim, a), &unit(&sim, b));
    assert_eq!(side(0, 8), Some(true));
    assert_eq!(side(0, 1), Some(false));
    assert_eq!(side(0, 3), None, "people outside take no part");
    assert_eq!(side(3, 4), Some(false));
}
