use zs_protocol::frame::RfFrame;
use zs_protocol::WireMode;

use super::*;
use crate::inventory::_STORAGE_LIST_db_con;
use crate::test_support::{bodies, fighter, flat_world, live_tables};

fn send(sim: &mut CMainThread, slot: u16, kind: (u8, u8), body: Vec<u8>) -> Vec<ClientGateCommand> {
    let (mut out, mut auth, mut dqs) = (Vec::new(), Vec::new(), Vec::new());
    let ip = [127, 0, 0, 1];
    sim.ClientLineAnalysis(slot, ip, &RfFrame::new(kind.0, kind.1, body), &mut out, &mut auth, &mut dqs);
    out
}

fn give(sim: &mut CMainThread, slot: u16, code: &str, amount: u64) -> u16 {
    let proto = sim.data_tables.as_ref().unwrap().get_item_proto_by_code(code).expect(code);
    let p = &mut sim.players[usize::from(slot)];
    let at = p
        .Emb_AddInven(_STORAGE_LIST_db_con {
            m_bLoad: true,
            m_byTableCode: proto.table_code,
            m_wItemIndex: proto.item_index,
            m_dwDur: amount,
            m_wSerial: u16::MAX,
            ..Default::default()
        })
        .unwrap();
    p.m_dbInven.m_pStorageList[usize::from(at)].m_wSerial
}

fn use_item(serial: u16) -> Vec<u8> {
    let mut b = vec![0];
    b.extend(serial.to_le_bytes());
    b.extend([1, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF]);
    b
}

fn three(tables: bool) -> Option<CMainThread> {
    let tables = if tables { Some(live_tables()?) } else { None };
    let mut sim = flat_world(WireMode::Vanilla415, tables);
    fighter(&mut sim, 0, 0, 100, [0.0; 3]);
    fighter(&mut sim, 1, 0, 101, [10.0, 0.0, 20.0]);
    fighter(&mut sim, 2, 4, 102, [30.0, 0.0, 40.0]);
    Some(sim)
}

#[test]
fn radar_needs_a_detector_and_shows_only_its_kinds() {
    let Some(mut sim) = three(true) else { return };
    assert!(send(&mut sim, 0, (7, 51), vec![]).is_empty(), "nothing without a detector");
    // rdaaa01 shows the own race (and elite monsters); 100 of 100 in rdetw00, so try until it works.
    let mut list = None;
    for _ in 0..50 {
        let serial = give(&mut sim, 0, "rdaaa01", 1);
        let out = send(&mut sim, 0, (7, 49), use_item(serial));
        let answer = bodies(&out, 0, (7, 50)).pop().unwrap();
        assert_eq!(answer.len(), 7);
        if answer[0] == 0 {
            list = bodies(&out, 0, (7, 52)).pop();
            break;
        }
        assert_eq!(answer[0], 9, "only bad luck may refuse");
    }
    let list = list.expect("works within 50 tries");
    assert_eq!((list[0], list[1], list.len()), (1, 1, 2 + 9), "one Bellato");
    assert_eq!(list[2], 0);
    assert_eq!(list[3..7], 10.0f32.to_le_bytes());
    assert_eq!(list[7..11], 20.0f32.to_le_bytes());

    let serial = give(&mut sim, 0, "rdaaa01", 1);
    let out = send(&mut sim, 0, (7, 49), use_item(serial));
    assert_eq!(bodies(&out, 0, (7, 50))[0][0], 8, "still running");
    let extra = sim.players[0].extra_for_db();
    assert!((295..=300).contains(&extra.radar_wait), "{}", extra.radar_wait);
}

#[test]
fn talics_become_a_crystal_and_rests_stay() {
    let Some(mut sim) = three(true) else { return };
    let (a, b) = (give(&mut sim, 0, "irtal01", 15), give(&mut sim, 0, "irtal02", 12));
    let mut body = vec![2];
    for (serial, n) in [(a, 15u8), (b, 12)] {
        body.extend(serial.to_le_bytes());
        body.push(n);
    }
    body.resize(73, 0);
    let out = send(&mut sim, 0, (7, 75), body);
    let answer = bodies(&out, 0, (7, 76)).pop().unwrap();
    assert_eq!((answer.len(), answer[0], answer[1], answer[2]), (25, 0, 0, 7));
    let crystal = sim.data_tables.as_ref().unwrap().get_item_proto_by_code("ircry01").unwrap();
    let bag = &sim.players[0].m_dbInven.m_pStorageList;
    let made = bag.iter().find(|i| i.m_bLoad && i.m_wItemIndex == crystal.item_index).unwrap();
    assert_eq!(made.m_dwDur, 1);
    assert_eq!(sim.players[0].m_dbInven.GetPtrFromSerial(b).unwrap().m_dwDur, 7);
    assert!(sim.players[0].m_dbInven.GetPtrFromSerial(a).is_none());
}

#[test]
fn npc_item_opens_a_shop_once_and_names_its_record() {
    let Some(mut sim) = three(true) else { return };
    let serial = give(&mut sim, 0, "lknpc00", 1);
    let index = sim.players[0].m_dbInven.GetPtrFromSerial(serial).unwrap().m_wItemIndex;
    let out = send(&mut sim, 0, (7, 59), use_item(serial)[..4].to_vec());
    let answer = bodies(&out, 0, (7, 60)).pop().unwrap();
    assert_eq!((answer.len(), answer[0]), (5, 0));
    assert_eq!(answer[2..4], index.to_le_bytes());
    let out = send(&mut sim, 0, (7, 59), use_item(serial)[..4].to_vec());
    assert_eq!(bodies(&out, 0, (7, 60))[0][0], 1, "used up");
}

#[test]
fn map_marks_reach_the_party_and_have_to_wait() {
    let Some(mut sim) = three(false) else { return };
    let mut body = vec![0];
    body.extend(5.0f32.to_le_bytes());
    body.extend(6.0f32.to_le_bytes());
    let out = send(&mut sim, 0, (13, 113), body.clone());
    assert_eq!(bodies(&out, 0, (13, 114))[0][0], 1, "no party");
    assert!(sim.party_join(0, 1, &mut Vec::new()));
    let out = send(&mut sim, 0, (13, 113), body.clone());
    let mark = &bodies(&out, 1, (13, 114))[0];
    assert_eq!((mark.len(), mark[0], mark[11]), (12, 0, 60));
    assert!(bodies(&out, 2, (13, 114)).is_empty());
    let out = send(&mut sim, 0, (13, 113), body);
    assert_eq!(bodies(&out, 0, (13, 114))[0][0], 2, "too early");
}

#[test]
fn war_cries_are_kept_and_object_places_are_for_operators() {
    let Some(mut sim) = three(false) else { return };
    let mut body = vec![3];
    body.extend(b"For the race!\0");
    send(&mut sim, 0, (13, 103), body);
    let out = send(&mut sim, 0, (13, 104), vec![0]);
    let cries = &bodies(&out, 0, (13, 105))[0];
    assert_eq!(cries.len(), 650);
    assert_eq!(&cries[3 * 65..3 * 65 + 13], b"For the race!");
    let extra = sim.players[0].extra_for_db();
    sim.players[1].load_extra(&extra);
    assert_eq!(sim.players[1].m_CryMsg[3], "For the race!");

    let mut body = vec![0, 0, 1, 0];
    body.extend(101u32.to_le_bytes());
    assert!(send(&mut sim, 0, (20, 1), body.clone()).is_empty());
    sim.users[0].m_byUserDgr = 2;
    let out = send(&mut sim, 0, (20, 1), body);
    let place = &bodies(&out, 0, (20, 2))[0];
    assert_eq!((place.len(), place[0]), (21, 0));
    assert_eq!(place[9..13], 10.0f32.to_le_bytes());
}

#[test]
fn the_target_bar_follows_the_health_of_every_kind_of_object() {
    let Some(mut sim) = three(true) else { return };
    sim.players[2].m_byPvpGrade = 4;
    let select = |id: u8, index: u16, serial: u32| {
        let mut b = vec![0, id];
        b.extend(index.to_le_bytes());
        b.extend(serial.to_le_bytes());
        b
    };
    let out = send(&mut sim, 0, (13, 26), select(0, 2, 102));
    let answer = &bodies(&out, 0, (13, 27))[0];
    assert_eq!((answer[0], answer[9]), (0, 4), "PvP grade, not the level");
    assert_eq!(bodies(&out, 0, (13, 112))[0][..], [102, 0, 0, 0, 0], "no effects");

    let mut out = Vec::new();
    sim.players[2].m_dwHP -= 500;
    sim.tick_targets(&mut out);
    assert!(out.is_empty(), "half a percent is not told");
    sim.players[2].m_dwHP -= 49_500;
    sim.tick_targets(&mut out);
    let told = &bodies(&out, 0, (13, 29))[0];
    assert_eq!(told.len(), 8);
    assert_eq!(told[6..8], 5_000u16.to_le_bytes());

    sim.m_HolySys.m_wMapIndex = 0;
    let stone = &mut sim.m_HolySys.m_Stones[1];
    (stone.m_bLive, stone.m_dwHP, stone.m_dwMaxHP) = (true, 25, 100);
    let serial = stone.m_dwObjSerial;
    let out = send(&mut sim, 0, (13, 26), select(5, 1, serial));
    let answer = &bodies(&out, 0, (13, 27))[0];
    assert_eq!((answer[0], &answer[7..9]), (0, &2_500u16.to_le_bytes()[..]));
    let out = send(&mut sim, 0, (13, 26), select(5, 1, serial + 9));
    assert_eq!(bodies(&out, 0, (13, 27))[0][0], 3);
    send(&mut sim, 0, (13, 28), vec![0]);
    assert!(sim.players[0].m_Target.is_none());
}

#[test]
fn a_ban_goes_to_the_account_server_and_a_mute_survives_a_new_login() {
    let Some(mut sim) = three(false) else { return };
    sim.users[0].m_byUserDgr = 2;
    sim.users[1].m_dwAccountSerial = 77;
    let mut out = Vec::new();
    assert!(sim.ProcessCheatCommand(0, "mute Fighter1 5", &mut out));
    sim.players[1] = CPlayer::new(1);
    fighter(&mut sim, 1, 0, 101, [10.0, 0.0, 20.0]);
    out.clear();
    sim.dispatch_chat_packet(1, 2, b"\x05hello", &mut out);
    assert!(bodies(&out, 0, (2, 10)).is_empty(), "still muted");

    assert!(sim.ProcessCheatCommand(0, "ban Fighter1 48 cheating a lot", &mut out));
    let Some(zs_auth_link::AccountLineOutbound::SendFrame(frame)) = sim.pending_auth.pop() else {
        panic!("no message to the account server");
    };
    assert_eq!((frame.type0, frame.type1, frame.payload.len()), (50, 110, 87));
    assert_eq!(frame.payload[..5], [0, 48, 0, 0, 0]);
    assert_eq!(&frame.payload[19..33], b"cheating a lot");
    assert_eq!(&frame.payload[51..59], b"Fighter0");
    assert_eq!(frame.payload[83..87], 77u32.to_le_bytes());

    sim.users[2].m_byUserDgr = 2;
    assert!(!sim.ProcessCheatCommand(0, "ban Fighter2", &mut out), "same degree");
}

#[test]
fn a_trader_and_a_dead_player_cannot_do_everything() {
    let Some(mut sim) = three(true) else { return };
    let page = |sim: &mut CMainThread| {
        let out = send(sim, 0, (30, 23), vec![0, 0, 0, 0]);
        !out.is_empty()
    };
    assert!(page(&mut sim));
    sim.players[0].m_DTrade.m_bTrading = true;
    assert!(!page(&mut sim), "trading");
    sim.players[0].m_DTrade.m_bTrading = false;
    sim.players[0].m_bLive = false;
    assert!(!page(&mut sim), "dead");
}

#[test]
fn who_jumps_too_far_between_two_recoveries_goes_back() {
    let Some(mut sim) = three(true) else { return };
    let mut out = Vec::new();
    let recover = |sim: &mut CMainThread, out: &mut Vec<ClientGateCommand>| {
        let step = sim.cfg.tick_interval_ms.max(1);
        for _ in 0..=2000 / step {
            sim.tick_player_growth(out);
            sim.tick_count += 1;
        }
    };
    recover(&mut sim, &mut out);
    let home = sim.players[0].m_fCurPos;
    sim.players[0].m_fCurPos[0] += 399.0;
    recover(&mut sim, &mut out);
    assert!(bodies(&out, 0, (4, 29)).is_empty());
    let last = sim.players[0].m_fCurPos;
    sim.players[0].m_fCurPos[0] = home[0] - 401.0;
    recover(&mut sim, &mut out);
    let back = &bodies(&out, 0, (4, 29))[0];
    assert_eq!((back[0], back[14]), (0, 4));
    assert_eq!(sim.players[0].m_fCurPos, last);
}
