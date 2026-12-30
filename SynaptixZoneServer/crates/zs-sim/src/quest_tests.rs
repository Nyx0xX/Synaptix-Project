use zs_protocol::WireMode;

use super::*;
use crate::store_and_trunk::{CItemStore, CMerchant};
use crate::test_support::{bodies, fighter, flat_world, live_tables};

/// A level 50 Corite in front of one NPC.
fn at_npc(code: &str) -> Option<CMainThread> {
    let mut sim = flat_world(WireMode::Vanilla415, Some(live_tables()?));
    fighter(&mut sim, 0, 2, 1001, [0.0; 3]);
    let p = &mut sim.players[0];
    p.m_byMaxLevel = 50;
    p.m_byLastClassGrade = 2;
    sim.m_Stores = vec![CItemStore {
        m_dwStoreIndex: 42,
        m_strStoreCode: String::new(),
        m_wMapIndex: 0,
        m_byNpcRaceCode: 0xFF,
        m_fCenterPos: [0.0; 3],
        m_nStoreTrade: 0,
        m_items: Vec::new(),
        ..Default::default()
    }];
    sim.m_Npcs = vec![CMerchant {
        m_wSlotIndex: 0,
        m_dwSerial: 1,
        m_wRecIndex: 0,
        m_dwStoreIndex: 42,
        m_wMapIndex: 0,
        m_fCurPos: [0.0; 3],
        m_strNpcCode: code.to_string(),
        m_bLive: true,
    }];
    Some(sim)
}

fn running(sim: &CMainThread) -> Vec<u16> {
    let list = &sim.players[0].m_QuestMgr.m_List;
    list.iter().filter(|q| q.byQuestType != EMPTY).map(|q| q.wIndex).collect()
}

/// The level limit of 50 is lifted by a quest that exists in the shipped tables.
#[test]
fn the_limit_quest_opens_the_next_levels() {
    let Some(mut sim) = at_npc("040F0") else { return };
    let tables = sim.data_tables.clone().expect("tables");
    let mut out = Vec::new();
    sim.quest_level_up(0, &mut out);
    let quest = tables.quests.quest_index("Q034502").expect("Q034502");
    // A good `QuestLvUpEvent.dat` also has a common quest for level 50.
    let started = if tables.quests.level_rows_damaged() { 1 } else { 2 };
    assert_eq!(running(&sim).len(), started);
    assert_eq!(running(&sim).last(), Some(&quest));
    assert_eq!(bodies(&out, 0, (24, 1)).len() + bodies(&out, 0, (24, 2)).len(), started);

    let row = tables.quests.quest(quest).expect("row");
    for goal in row.m_ActionNode.iter().filter(|g| g.m_nActType >= 0) {
        sim.quest_act(0, goal.m_nActType, &goal.m_strActSub, 1, false, &mut out);
    }
    assert!(!running(&sim).contains(&quest));
    assert_eq!(sim.players[0].m_byMaxLevel, 56);
}

/// Takes a quest from the list of an NPC, gives it up and finds it in the database row.
#[test]
fn an_npc_quest_is_listed_taken_and_stored() {
    let Some(tables) = live_tables() else { return };
    let mut npcs: Vec<_> = tables.quests.events[EVENT_NPC].iter().map(|e| &e.m_strCode).collect();
    npcs.dedup();
    let mut taken = 0;
    for npc in npcs {
        let Some(mut sim) = at_npc(npc) else { return };
        let mut out = Vec::new();
        let ask = _npc_quest_list_request_clzo { dwStoreIndex: 42 };
        sim.pc_RequestQuestListFromNPC(0, &ask, &mut out);
        assert_eq!(bodies(&out, 0, (24, 21)).len(), 1, "{npc}");
        let Some(&(quest, _)) = sim.players[0].m_QuestMgr.m_LastList.first() else { continue };
        let req = _npc_quest_request_clzo { dwStoreIndex: 42, dwNPCQuestIndex: u32::from(quest) };
        sim.pc_NPCQuestRequest(0, &req, &mut out);
        if running(&sim) != [quest] {
            continue;
        }
        taken += 1;
        let log = sim.players[0].m_QuestMgr.to_log();
        let again = CQuestMgr::from_log(&log);
        assert_eq!(again.m_List, sim.players[0].m_QuestMgr.m_List);
        assert_eq!(again.to_log(), log);
    }
    assert!(taken > 10, "{taken} NPCs gave a quest");
}

/// `FirstSettingData`: the start items of `Class.dat`. `.c:50610` also starts the quest of level 1
/// for the class: `Q083000` for "CSB0". With the damaged `QuestLvUpEvent.dat` there is none.
#[test]
fn a_new_character_gets_its_start_items_once() {
    let Some(tables) = live_tables() else { return };
    let item = |code: &str| tables.resolve_item_code(code).expect("start item");
    let good = !tables.quests.level_rows_damaged();
    let quest = |code: &str| tables.quests.quest_index(code).expect("quest");
    {
        let mut sim = flat_world(WireMode::Vanilla415, Some(tables.clone()));
        fighter(&mut sim, 0, 2, 1001, [0.0; 3]);
        let (class, _) = tables.m_tblClass.GetRecordByCode("CSB0").expect("CSB0");
        let p = &mut sim.players[0];
        (p.m_byLevel, p.m_byMaxLevel, p.m_bMapIn) = (1, 50, false);
        (p.m_szClassCode, p.m_wClassRecordIndex) = ("CSB0".to_string(), class as u16);
        let mut rec = p.to_character_record(7, "new");
        assert!(!rec.extra.started && rec.items.is_empty());
        sim.players[0].Load(&rec, Some(&tables), &sim.maps);

        let bag = |sim: &CMainThread| -> Vec<((u8, u16), u64)> {
            let list = &sim.players[0].m_dbInven.m_pStorageList;
            list.iter()
                .filter(|i| i.m_bLoad)
                .map(|i| ((i.m_byTableCode, i.m_wItemIndex), i.m_dwDur))
                .collect()
        };
        let want = [
            (item("iqccc00"), 10),
            (item("iwmtc00"), 1),
            (item("itttt00"), 1800),
            (item("ipchp00"), 50),
            (item("ipcfp00"), 99),
            (item("ipcsp00"), 50),
            (item("ipchx00"), 50),
        ];
        assert_eq!(bag(&sim), want);

        let mut out = Vec::new();
        sim.pc_NewPosStart(0, &[0], &mut out);
        let first = if good { vec![quest("Q083000")] } else { vec![] };
        assert_eq!(running(&sim), first);
        assert!(sim.players[0].m_bStarted);

        // The second time nothing is given again.
        sim.players[0].m_dbInven.m_pStorageList[1] = Default::default();
        rec = sim.players[0].to_character_record(7, "new");
        assert!(rec.extra.started);
        sim.players[0].Load(&rec, Some(&tables), &sim.maps);
        assert_eq!(bag(&sim).len(), want.len() - 1);

        // Level 4 has a quest for every class.
        sim.players[0].m_byLevel = 4;
        sim.players[0].m_bMapIn = true;
        sim.quest_level_up(0, &mut out);
        let mut both = first;
        both.extend(good.then(|| quest("Q034040")));
        assert_eq!(running(&sim), both);
    }
}
