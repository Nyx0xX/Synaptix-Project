use zs_protocol::world_special_wire::{_cast_vote_request_clzo, _pt_request_punishment_clzo};
use zs_protocol::WireMode;

use super::*;
use crate::race_vote::{PUNISH_CHAT, PUNISH_PARTY};
use crate::test_support::{bodies, fighter, flat_world};

fn named(code: u8, name: &str) -> Vec<u8> {
    let mut body = vec![code];
    body.extend(name.as_bytes());
    body.resize(18, 0);
    body
}

/// Six Corites of the second class.
fn cora() -> CMainThread {
    let mut sim = flat_world(WireMode::Vanilla415, None);
    sim.cfg.release_service_mode = true;
    for slot in 0..6u16 {
        fighter(&mut sim, slot, 2, 1000 + u32::from(slot), [f32::from(slot) * 5.0, 0.0, 0.0]);
        let p = &mut sim.players[usize::from(slot)];
        p.m_dPvpPoint = 1000.0 - f64::from(slot);
        p.m_byPvpGrade = 3;
        p.m_byLastClassGrade = 2;
        p.m_dwPlayMinutes = 600;
        p.m_dwDalant = REGISTER_FEE;
    }
    sim.world_loaded(Some(Default::default()));
    for slot in 0..6 {
        sim.note_character(slot);
    }
    sim
}

#[test]
fn week_of_an_election() {
    use ElectStep::{Appoint, ChooseEight, Count, Register, TakeOffice, Vote};
    let days = [(2, 0, Register), (6, 17, ChooseEight), (6, 18, Vote), (0, 22, Count)];
    let mut step = ElectStep::None;
    for (weekday, hour, want) in days {
        assert_eq!(step.next(weekday, hour), Some(want));
        assert_eq!(want.next(weekday, hour), None);
        step = want;
    }
    assert_eq!(Vote.next(0, 12), None, "the vote goes on until Sunday evening");
    assert_eq!(Count.next(1, 0), Some(TakeOffice));
    assert_eq!(TakeOffice.next(1, 0), Some(Appoint));
    assert_eq!(Appoint.next(1, 5), None);
}

#[test]
fn from_the_registration_to_the_office() {
    let mut sim = cora();
    let mut out = Vec::new();
    sim.start_elect_step(ElectStep::Register, &mut out);
    // The first of the ranking takes part without registering.
    assert_eq!(sim.m_Patriarch.m_Candidates[0].dwSerial, 1000);
    sim.election_request(0, 3, &[], &mut out);
    assert_eq!(sim.players[0].m_dwDalant, REGISTER_FEE);
    sim.election_request(1, 3, &[], &mut out);
    assert_eq!(sim.players[1].m_dwDalant, 0);
    sim.players[5].m_byPvpGrade = 2;
    sim.election_request(5, 3, &[], &mut out);
    assert_eq!(sim.players[5].m_dwDalant, REGISTER_FEE, "grade 3 is needed");

    // Voting before the paper exists is refused.
    sim.election_request(3, 4, &named(0, "Fighter1"), &mut out);
    assert_eq!(sim.m_Patriarch.m_dwVotes[1], (0, 0, 0));
    sim.start_elect_step(ElectStep::ChooseEight, &mut out);
    sim.start_elect_step(ElectStep::Vote, &mut out);
    for slot in [2, 3, 3] {
        sim.election_request(slot, 4, &named(0, "Fighter1"), &mut out);
    }
    sim.players[4].m_dwPlayMinutes = 599;
    sim.election_request(4, 4, &named(0, "Fighter0"), &mut out);
    assert_eq!(sim.m_Patriarch.m_dwVotes[1], (2, 0, 0), "one vote each, ten hours of play");

    // The server was off on Sunday evening: the votes are counted all the same.
    out.clear();
    sim.start_elect_step(ElectStep::TakeOffice, &mut out);
    assert_eq!(sim.m_Patriarch.boss_serial(1, 0), Some(1001));
    assert_eq!(sim.m_Patriarch.boss_serial(1, 1), Some(1000));
    assert!(sim.is_race_boss(&sim.players[1]));
    assert_eq!(bodies(&out, 1, (13, 101)).last().map(Vec::len), Some(222));
    assert_eq!(sim.players[2].m_dwPlayMinutes, 0);

    // The council survives a restart.
    let mut next = flat_world(WireMode::Vanilla415, None);
    next.world_loaded(Some((sim.world_rows(), Vec::new())));
    assert_eq!(next.m_Patriarch.m_Council, sim.m_Patriarch.m_Council);
    assert_eq!(next.world_rows(), sim.world_rows());
}

#[test]
fn a_race_votes_on_a_chat_ban() {
    let mut sim = cora();
    let mut out = Vec::new();
    let ask = |byType| _pt_request_punishment_clzo {
        byType,
        wszCharName: "Fighter3".to_string(),
        wszContent: "spam".to_string(),
    };
    sim.pc_RequestPatriarchPunishment(0, &ask(PUNISH_CHAT), &mut out);
    assert!(!sim.m_VoteSys[1].m_bActive, "only the patriarch may ask");

    let boss = Councillor { m_dwSerial: 1000, ..Default::default() };
    sim.m_Patriarch.m_Council[1][0] = Some(boss);
    sim.pc_RequestPatriarchPunishment(0, &ask(PUNISH_PARTY), &mut out);
    assert!(!sim.m_VoteSys[1].m_bActive, "the original refuses the party ban");
    sim.pc_RequestPatriarchPunishment(0, &ask(PUNISH_CHAT), &mut out);
    let nVoteSerial = sim.m_VoteSys[1].m_nSerial;
    assert!(sim.m_VoteSys[1].m_bActive);
    for (slot, byCode) in [(1, 0), (1, 0), (2, 0), (3, 1)] {
        sim.pc_CastVoteRequest(slot, &_cast_vote_request_clzo { nVoteSerial, byCode }, &mut out);
    }
    assert_eq!(sim.m_VoteSys[1].m_dwPoint, [2, 1, 0]);
    sim.tick_count += 3_600_000;
    sim.tick_race_votes(&mut out);
    assert!(!sim.m_VoteSys[1].m_bActive);
    assert!(sim.is_punished(3, PUNISH_CHAT) && !sim.is_punished(2, PUNISH_CHAT));
}
