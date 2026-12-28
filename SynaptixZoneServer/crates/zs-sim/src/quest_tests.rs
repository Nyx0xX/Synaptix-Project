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
    assert_eq!(running(&sim), [quest]);
    assert_eq!(bodies(&out, 0, (24, 1)).len() + bodies(&out, 0, (24, 2)).len(), 1);

    let row = tables.quests.quest(quest).expect("row");
    for goal in row.m_ActionNode.iter().filter(|g| g.m_nActType >= 0) {
        sim.quest_act(0, goal.m_nActType, &goal.m_strActSub, 1, false, &mut out);
    }
    assert!(running(&sim).is_empty());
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
