//! Mining machines of guilds and players, the play time limit, PC rooms and the rename potion.

use zs_data::{_dummy_position, _EXT_DUMMY};
use zs_db::{DqsRequest, DB_RET_OK};
use zs_world::mine::_res_dummy;

use crate::crafting_tests::{give, item, workshop};
use crate::growth::ExpSource;
use crate::personal_automine::OBJ_ID_AUTOMINE;
use crate::test_support::bodies;
use crate::time_limit::{Enabled, TIME_OVER};
use crate::{CMainThread, ClientGateCommand};

const ME: u16 = 0;

fn vein(sim: &mut CMainThread, quality: u8) {
    let unit = std::array::from_fn(|i| std::array::from_fn(|j| if i == j { 1.0 } else { 0.0 }));
    sim.maps[0].m_Dummy.mDummy.push(_EXT_DUMMY {
        mBBmin: [-60.0, -100.0, -60.0],
        mBBmax: [60.0, 100.0, 60.0],
        mMat: unit,
        mInvMat: unit,
        ..Default::default()
    });
    sim.maps[0].m_pResDummy.push(_res_dummy {
        dummy: _dummy_position {
            m_zLocalMin: [-60, -100, -60],
            m_zLocalMax: [60, 100, 60],
            ..Default::default()
        },
        m_byQualityGrade: quality,
        m_byGrade: [0, 1, 2],
    });
}

fn ask(sim: &mut CMainThread, minor: u8, body: &[u8]) -> Vec<ClientGateCommand> {
    let mut out = Vec::new();
    sim.personal_automine_request(ME, minor, body, &mut out);
    out
}

fn serial_and(serial: u32, rest: &[u8]) -> Vec<u8> {
    [&serial.to_le_bytes()[..], rest].concat()
}

#[test]
fn a_personal_machine_mines_until_it_is_destroyed() {
    let Some((mut sim, tables)) = workshop() else { return };
    vein(&mut sim, 0);
    sim.m_OreAmount.m_dwRemain = 1_000;
    let code = (0..50).find_map(|i| tables.unmanned_miner_row(i).map(|r| (i, r))).expect("a machine");
    let (index, row) = code;
    sim.players[0].m_byLevel = 60;
    let name = tables.item_code(33, index).unwrap();
    let machine = give(&mut sim, item(&tables, &name, row.m_nMaxHP as u64, 0));
    let put = [&[0u8][..], &machine.to_le_bytes()].concat();

    assert_eq!(bodies(&ask(&mut sim, 44, &put), ME, (14, 62)), [[20]], "no storage bag");
    let out = ask(&mut sim, 42, &900u32.to_le_bytes());
    assert_eq!(bodies(&out, ME, (14, 43)).len(), 1);
    assert_eq!(sim.players[0].m_dwGold, 750);

    let out = ask(&mut sim, 44, &put);
    assert_eq!(bodies(&out, ME, (14, 45)).len(), 1, "{out:?}");
    let serial = sim.personal_machine(ME).unwrap().serial;
    assert!(sim.players[0].m_dbInven.GetPtrFromSerial(machine).unwrap().m_bLock);
    ask(&mut sim, 48, &serial_and(serial, &[1]));

    let wrong = give(&mut sim, item(&tables, "itttt00", 100, 0));
    let insert = |battery: u16| {
        let mut body = vec![0u8];
        body.splice(0..0, serial.to_le_bytes());
        body.extend(battery.to_le_bytes());
        body
    };
    assert_eq!(bodies(&ask(&mut sim, 50, &insert(wrong)), ME, (14, 62)), [[24]]);
    let battery = give(&mut sim, item(&tables, "itcsa01", 1_000, 0));
    let out = ask(&mut sim, 50, &insert(battery));
    assert_eq!(bodies(&out, ME, (14, 51)).len(), 1, "{out:?}");
    assert!(sim.personal_machine(ME).unwrap().running);

    let mut out = Vec::new();
    for _ in 0..5 {
        sim.tick_count += 60_000 / sim.cfg.tick_interval_ms;
        sim.tick_personal_machines(&mut out);
    }
    let bag = &sim.players[0].m_dbAutomine.m_pStorageList;
    assert_eq!(bag.iter().map(|i| i.m_dwDur * u64::from(i.m_bLoad)).sum::<u64>(), 5);
    assert_eq!(sim.m_OreAmount.m_dwRemain, 995);
    let ore = bag.iter().find(|i| i.m_bLoad).unwrap().m_wSerial;
    assert_eq!(bodies(&ask(&mut sim, 61, &serial_and(serial, &[1])), ME, (14, 55)).len(), 1);

    let record = sim.players[0].to_character_record(1, "me");
    assert!(record.items.iter().any(|i| i.storage_code == 6) && record.extra.automine_bag);

    let mut take = ore.to_le_bytes().to_vec();
    take.extend([1, 0, 30]);
    assert_eq!(bodies(&ask(&mut sim, 56, &take), ME, (14, 57)).len(), 1);
    assert!(sim.players[0].m_dbInven.GetPtrFromSerial(ore).is_some());

    let unit = sim.unit(OBJ_ID_AUTOMINE, ME).expect("can be attacked");
    assert_eq!((unit.hp, unit.level), (row.m_nMaxHP as u32, 1));
    let mut out = Vec::new();
    sim.machine_set_damage(ME, 10, &mut out);
    assert_eq!(bodies(&out, ME, (14, 60)).len(), 1);
    sim.machine_set_damage(ME, row.m_nMaxHP, &mut out);
    assert!(sim.personal_machine(ME).is_none());
    assert!(sim.players[0].m_dbInven.GetPtrFromSerial(machine).is_none());
    assert!(sim.players[0].m_APM.has_bag, "the bag stays");
}

#[test]
fn a_machine_that_is_taken_back_returns_its_battery() {
    let Some((mut sim, tables)) = workshop() else { return };
    vein(&mut sim, 0);
    sim.m_OreAmount.m_dwRemain = 1_000;
    sim.players[0].m_byLevel = 60;
    sim.players[0].m_APM.has_bag = true;
    let row = tables.unmanned_miner_row(0).expect("a machine");
    let machine = give(&mut sim, item(&tables, &tables.item_code(33, 0).unwrap(), row.m_nMaxHP as u64, 0));
    ask(&mut sim, 44, &[&[0u8][..], &machine.to_le_bytes()].concat());
    let serial = sim.personal_machine(ME).expect("installed").serial;
    let battery = give(&mut sim, item(&tables, "itcsa01", 777, 0));
    let mut body = serial_and(serial, &[1]);
    body.extend(battery.to_le_bytes());
    ask(&mut sim, 50, &body);
    let batteries = |sim: &CMainThread| {
        sim.players[0].m_dbInven.m_pStorageList.iter().filter(|i| i.m_bLoad && i.m_dwDur == 777).count()
    };
    assert_eq!(batteries(&sim), 0);
    let mut out = Vec::new();
    sim.remove_machine(ME, crate::personal_automine::OWNER_LEFT, &mut out);
    assert_eq!(batteries(&sim), 1);
    assert!(!sim.players[0].m_dbInven.GetPtrFromSerial(machine).unwrap().m_bLock);
}

#[test]
fn the_machine_of_a_settlement_needs_its_guild_and_gold() {
    let Some(tables) = crate::test_support::live_tables() else { return };
    let mut sim = crate::guild_tests::world().with_data_tables(Some(tables));
    let [guild, _] = crate::guild_tests::two_guilds(&mut sim);
    let master = (0..8u16).find(|s| sim.is_guild_master(*s)).expect("a master");
    let race = usize::from(sim.players[usize::from(master)].race_index());
    let ask = |sim: &mut CMainThread, minor: u8, body: &[u8]| {
        let mut out = Vec::new();
        sim.automine_request(master, minor, body, &mut out);
        bodies(&out, master, (14, 27)).pop()
    };
    assert!(ask(&mut sim, 19, &[]).is_some(), "not the owner");
    sim.m_Settlement.machines[race][0].change_owner(guild);
    sim.m_GuildMgr.m_Guilds.get_mut(&guild).unwrap().m_dTotalGold = 100_000.0;
    let m = &mut sim.m_Settlement.machines[race][0];
    (m.gauge, m.running) = (90, true);
    let mut out = Vec::new();
    for _ in 0..4 {
        sim.tick_count += 3_600_000 / sim.cfg.tick_interval_ms;
        sim.tick_guild_machines(&mut out);
    }
    let m = &sim.m_Settlement.machines[race][0];
    assert_eq!(m.places.iter().map(|p| p.1).sum::<u32>(), 2, "90 units, 30 each, the last gives nothing");
    assert!(!m.running);
    let saved = sim.m_Settlement.for_db();
    let mut again = crate::settlement::Settlement::default();
    again.load(&saved);
    assert_eq!(again.machines[race][0].places, m.places);
}

#[test]
fn play_time_lowers_exp_and_ends_everything_at_100() {
    let Some((mut sim, _)) = workshop() else { return };
    sim.users[0].m_bAgeLimit = true;
    sim.players[0].m_byMaxLevel = 66;
    let mut out = Vec::new();
    let gain = |sim: &mut CMainThread| {
        let before = sim.players[0].m_dExp;
        sim.alter_exp(ME, 1_000.0, ExpSource::Quest, &mut Vec::new());
        sim.players[0].m_dExp - before
    };
    let full = gain(&mut sim);
    sim.set_fatigue(ME, 60, &mut out);
    assert_eq!(gain(&mut sim), full, "the limit is off");
    sim.m_TimeLimit.enabled = Enabled::On;
    assert_eq!(gain(&mut sim), full / 2.0, "after 300 of 500 minutes");
    sim.set_fatigue(ME, 100, &mut out);
    assert_eq!(gain(&mut sim), 0.0);
    assert!(sim.played_too_long(ME));
    assert_eq!(bodies(&out, ME, (13, 144)).len(), 2);

    // A pause of ten minutes is enough with the shipped file, a shorter one is not.
    let now = 1_000_000;
    sim.players[0].m_dwLastConnUnix = now - 500;
    sim.time_limit_login(ME, now, &mut out);
    assert_eq!(sim.players[0].m_Fatigue.status, TIME_OVER);
    sim.players[0].m_dwLastConnUnix = now - 700;
    sim.time_limit_login(ME, now, &mut out);
    assert_eq!(sim.players[0].m_Fatigue.fatigue, 0);
}

#[test]
fn a_pc_room_gives_its_own_rates() {
    let Some((mut sim, tables)) = workshop() else { return };
    let normal = tables.server_rate_ini.MasteryGetRate;
    assert_eq!(sim.room_rate(ME, |r| r.PremiumBasseMastery, normal), normal);
    sim.users[0].m_bPcBang = true;
    assert_eq!(sim.room_rate(ME, |r| r.PremiumBasseMastery, normal), 2.0);
    let room = tables.pvp_cash_ini.most(40, true);
    assert_eq!(room, 750.0);
}

#[test]
fn a_rename_potion_is_used_up_only_when_the_name_is_changed() {
    let Some((mut sim, tables)) = workshop() else { return };
    let rename = |index: u16| {
        let potion = tables.potion_row(index)?;
        let effect = tables.potion_effect_row(tables.potion_effect_index(&potion.m_strEffCode)?)?;
        (effect.m_nTempEffectType == 47).then_some(index)
    };
    let index = (0..5_000).find_map(rename).expect("a rename potion");
    let code = tables.item_code(13, index).unwrap();
    eprintln!("rename potion {code}");
    let potion = give(&mut sim, item(&tables, &code, 1, 0));
    let request = |change: u8, name: &str| {
        let mut body = vec![change, 0];
        body.extend(potion.to_le_bytes());
        body.extend(name.bytes());
        body.resize(21, 0);
        body
    };
    let mut out = Vec::new();
    sim.pc_CharacterRenameCash(ME, &request(0, "!bad"), &mut out);
    sim.pc_CharacterRenameCash(ME, &request(0, "NewName"), &mut out);
    assert_eq!(bodies(&out, ME, (7, 67)), [[0, 5], [0, 0]]);
    out.clear();
    sim.pc_CharacterRenameCash(ME, &request(1, "NewName"), &mut out);
    assert_eq!(bodies(&out, ME, (7, 67)).len(), 0, "{out:?}");
    let asked = sim.m_DqsQueue.iter().any(|q| matches!(q, DqsRequest::RenameAvator { name, .. } if name == "NewName"));
    assert!(asked && sim.players[0].m_wszAvatorName == "Fighter0");
    let id = sim.users[0].m_idWorld;
    sim.rename_done(id, 900, "NewName", DB_RET_OK, &mut out);
    assert_eq!(sim.players[0].m_wszAvatorName, "NewName");
    assert!(sim.players[0].m_dbInven.GetPtrFromSerial(potion).is_none());
}
