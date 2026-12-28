//! One round trip of the transport ship on the real maps and `schedule.dat`.

use std::path::Path;

use zs_data::CaseSafeFs;
use zs_protocol::WireMode;
use zs_world::CMapOperation;

use crate::crafting_tests::{give, item};
use crate::test_support::{bodies, fighter, live_tables};
use crate::transport_ship::{NO_SHIP_TICKET, OTHER_PORT, SAILING, WRONG_LEVEL};
use crate::{CMainThread, SimConfig};

const ME: u16 = 0;

fn map(sim: &CMainThread, code: &str) -> u16 {
    sim.maps.iter().position(|m| m.m_pMapSet.m_strCode == code).unwrap() as u16
}

fn harbour() -> Option<CMainThread> {
    let tables = live_tables()?;
    let rf_bin = Path::new(env!("CARGO_MANIFEST_DIR"))
        .join("../../../RFO_AoP_415/Server/Zoneserver/RF_Bin");
    let vfs = CaseSafeFs::build(&rf_bin).unwrap();
    let wanted = ["NeutralB", "NeutralC", "NeutralA", "Platform01", "Transport01"];
    let maps = CMapOperation::LoadMaps_Where(&vfs, None, |fld| {
        wanted.iter().any(|w| w.eq_ignore_ascii_case(&fld.m_strCode))
    });
    let maps = maps.unwrap().0.m_Maps;
    let cfg = SimConfig { wire_mode: WireMode::Vanilla415, ..Default::default() };
    let mut sim = CMainThread::new(cfg, maps).with_data_tables(Some(tables));
    sim.load_ships();
    fighter(&mut sim, ME, 0, 900, [0.0; 3]);
    let base = map(&sim, "NeutralB");
    let p = &mut sim.players[0];
    (p.m_wMapIndex, p.m_byBagNum, p.m_byLevel) = (base, 5, 40);
    Some(sim)
}

fn at(sim: &mut CMainThread, minute: u32) -> Vec<crate::ClientGateCommand> {
    let mut out = Vec::new();
    sim.tick_ships(minute, &mut out);
    out
}

/// Loads the new map, as the client does with `[3, 1]`.
fn map_in(sim: &mut CMainThread) {
    sim.players[0].m_bMapIn = true;
    sim.ship_entered(ME, &mut Vec::new());
}

#[test]
fn a_ticket_takes_a_player_to_the_platform_and_no_further() {
    let Some(mut sim) = harbour() else { return };
    let (ship, platform) = (map(&sim, "Transport01"), map(&sim, "Platform01"));
    let tables = sim.data_tables.clone().unwrap();

    // 00:20 it lies at the base, 00:30 it leaves for the platform and 00:35 it lands.
    let out = at(&mut sim, 20);
    assert_eq!(bodies(&out, ME, (33, 1)), [[1, 0, 0, 0, 0, 0, 0]]);
    assert_eq!(sim.ship_portal(ME, ship, 0), Err(NO_SHIP_TICKET));
    let back = give(&mut sim, item(&tables, "tipbb01", 1, 0));
    assert_eq!(sim.ship_portal(ME, ship, 0), Err(NO_SHIP_TICKET), "a ticket for the way back");
    let there = give(&mut sim, item(&tables, "tibpb01", 1, 0));
    assert_eq!(sim.ship_portal(ME, ship, 0), Ok(0));
    sim.players[0].m_byLevel = 34;
    assert_eq!(sim.ship_portal(ME, ship, 0), Err(WRONG_LEVEL));
    sim.players[0].m_byLevel = 40;

    sim.change_map(ME, ship, 0, [0.0; 3], 0, &mut Vec::new());
    map_in(&mut sim);
    let out = at(&mut sim, 30);
    let mut pass = vec![1];
    pass.extend(there.to_le_bytes());
    assert_eq!(bodies(&out, ME, (33, 3)), [pass]);
    assert!(sim.players[0].m_dbInven.GetPtrFromSerial(there).is_none());
    assert_eq!(sim.players[0].m_SavedPlace.unwrap().0, platform, "saved at the other side");
    assert_eq!(sim.ship_portal(ME, platform, 3), Err(SAILING));

    // Who leaves the game at sea comes back aboard.
    sim.ship_left(ME, true);
    sim.players[0].m_wMapIndex = platform;
    sim.board_again(ME);
    assert_eq!(sim.players[0].m_wMapIndex, ship);
    let mut out = Vec::new();
    sim.ship_login(ME, &mut out);
    assert_eq!(bodies(&out, ME, (33, 1)).len(), 1);

    at(&mut sim, 35);
    assert_eq!(sim.ship_portal(ME, platform, 3), Ok(0));
    assert_eq!(sim.ship_portal(ME, map(&sim, "NeutralB"), 0), Err(OTHER_PORT));

    // After five minutes who has not renewed the ticket is put ashore.
    let mut out = Vec::new();
    sim.pc_TransShipRenewTicketRequest(ME, &there.to_le_bytes(), &mut out);
    assert_eq!(bodies(&out, ME, (33, 6)), [[1]]);
    sim.tick_count += 300_000 / sim.cfg.tick_interval_ms;
    let out = at(&mut sim, 40);
    assert_eq!(bodies(&out, ME, (33, 2)).len(), 1);
    assert_eq!(bodies(&out, ME, (4, 29)).len(), 1);
    assert_eq!(sim.players[0].m_wMapIndex, platform);
    assert!(sim.players[0].m_dbInven.GetPtrFromSerial(back).is_some());
}

#[test]
fn a_renewed_ticket_pays_for_the_way_back() {
    let Some(mut sim) = harbour() else { return };
    let ship = map(&sim, "Transport01");
    let tables = sim.data_tables.clone().unwrap();
    give(&mut sim, item(&tables, "tibpb01", 1, 0));
    let back = give(&mut sim, item(&tables, "tipbb01", 1, 0));
    at(&mut sim, 20);
    sim.change_map(ME, ship, 0, [0.0; 3], 0, &mut Vec::new());
    map_in(&mut sim);
    at(&mut sim, 30);
    at(&mut sim, 35);
    let mut out = Vec::new();
    sim.pc_TransShipRenewTicketRequest(ME, &back.to_le_bytes(), &mut out);
    assert_eq!(bodies(&out, ME, (33, 6)), [[0]]);
    sim.tick_count += 300_000 / sim.cfg.tick_interval_ms;
    assert!(bodies(&at(&mut sim, 40), ME, (33, 2)).is_empty());
    let out = at(&mut sim, 45);
    assert_eq!(bodies(&out, ME, (33, 3))[0][0], 1);
    assert_eq!(sim.players[0].m_wMapIndex, ship);
}

#[test]
fn a_ship_has_a_hundred_tickets_for_its_own_race() {
    let Some(mut sim) = harbour() else { return };
    let tables = sim.data_tables.clone().unwrap();
    let ticket = |code: &str| tables.item_index_by_code(28, code).unwrap();
    at(&mut sim, 20);
    assert!(!sim.can_buy_tickets(ME, &[ticket("ticpb01")]), "for Cora");
    let mine = ticket("tibpb01");
    assert!(sim.can_buy_tickets(ME, &[mine; 100]) && !sim.can_buy_tickets(ME, &[mine; 101]));
    for _ in 0..100 {
        sim.ticket_bought(ME, 28, mine);
    }
    assert!(!sim.can_buy_tickets(ME, &[mine]));
    at(&mut sim, 30);
    assert!(sim.can_buy_tickets(ME, &[mine]), "new ones when it leaves");
}
