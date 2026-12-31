//! Quests (`CQuestMgr`, `.c:269235-271300`, and the quest part of `CPlayer`, `.c:97708-99010`),
//! major 24. The rows come from `Quest.dat` and the event tables.
//!
//! Notes on the original:
//! - A quest that cannot be repeated can be started **once**; giving it up does not bring it back
//!   (`m_StartHistory`, `.c:98185`).
//! - The level-up and the kill events are looked up with the plain number ("12"; `cvt_string`,
//!   `.c:270337`). A good `QuestLvUpEvent.dat` has "1" to "70" and the class ("CWB0") of each row.
//!   A damaged export of 2025-12-25 has "00001" and "0000C" instead: nothing matches and no level
//!   gives a quest (`QuestTables::level_rows_damaged`). `QuestKillOtherRaceEvent.dat` has "00100"
//!   in every copy we know, so those quests do not start in the original either.

#![allow(non_snake_case, non_camel_case_types)]

use std::sync::Arc;

use zs_data::m4_tables::{GetItemTableCode, IsOverLapItem};
use zs_data::quest_tables::*;
use zs_data::GameDataTables;
use zs_db::{current_unix_u32, PersistedQuest, PersistedQuestDone, PersistedQuestLog};
use zs_protocol::init_wire::{
    _quest_download_result_zocl, _quest_download_result_zocl_list,
    _quest_history_download_result_zocl, _quest_history_download_result_zocl_list,
};
use zs_protocol::quest_wire::*;

use crate::crafting::{FANFARE_QUEST, REWARD_REASON_QUEST};
use crate::growth::StatReason;
use crate::growth::MAX_PLAYER_LEVEL;
use crate::store_and_trunk::{MAX_DALANT, MAX_GOLD};
use crate::{CMainThread, CPlayer, ClientGateCommand};

/// What a quest can ask for (`_action_node::m_nActType`).
pub const ACT_TALK: i32 = 1;
pub const ACT_KILL_PLAYER: i32 = 2;
pub const ACT_HUNT: i32 = 3;
pub const ACT_GET_ITEM: i32 = 4;
pub const ACT_MAKE: i32 = 5;
pub const ACT_LEVEL: i32 = 6;
pub const ACT_UPGRADE: i32 = 10;
pub const ACT_MINE: i32 = 12;
pub const ACT_ORE_INTO_BAG: i32 = 13;
pub const ACT_GIVE_ITEM: i32 = 14;
pub const ACT_BRIEFING: i32 = 15;
pub const ACT_BUILD: i32 = 16;
pub const ACT_WATCH: i32 = 17;

/// `byQuestType` of the event quests and of the quests an NPC offers.
const TYPE_EVENT: u8 = 0;
const TYPE_NPC: u8 = 1;
const EMPTY: u8 = 0xFF;
/// `wNum` of a goal that is done or does not exist.
const DONE: u16 = u16::MAX;
/// `dwPassSec` of a finished quest that waits for the choice of the reward.
const FINISHED: u32 = u32::MAX;

const MAX_HISTORY: usize = 70;
const MAX_EVENT_QUESTS: usize = 20;
const MAX_NPC_QUESTS: usize = 5;
const MAX_WAITING: usize = 3;
const TALK_RANGE: f32 = 60.0;
const QUEST_RANGE: f32 = 80.0;

const FAIL_TIME: u8 = 0;
const FAIL_PUSHED_OUT: u8 = 5;
const FAIL_LEVEL: u8 = 6;

const NO_QUEST: _QUEST_DB_BASE_LIST =
    _QUEST_DB_BASE_LIST { byQuestType: EMPTY, wIndex: 0xFFFF, wNum: [DONE; 3], dwPassSec: 0 };

/// A finished quest of an NPC (`_NPC_QUEST_HISTORY`).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct QuestDone {
    pub code: String,
    pub level: u8,
    /// Unix second until which a repeatable quest is closed.
    pub until: u32,
}

/// An offer that passed its conditions (`_happen_event_cont`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
struct Offer {
    table: usize,
    row: usize,
    race: u8,
}

#[derive(Debug, Clone)]
pub struct CQuestMgr {
    pub m_List: [_QUEST_DB_BASE_LIST; MAX_ACTIVE_QUESTS],
    /// The place in the list is known to the client.
    pub m_History: [Option<QuestDone>; MAX_HISTORY],
    /// Quests without repetition that were started at some time.
    pub m_StartHistory: Vec<String>,
    /// The offers of the last quest list: quest and event row.
    m_LastList: Vec<(u16, usize)>,
    /// An offer the player has to choose from.
    m_LastHappenEvent: Option<Offer>,
    /// Offers that found no free place.
    m_Waiting: Vec<Offer>,
}

impl Default for CQuestMgr {
    fn default() -> Self {
        Self {
            m_List: [NO_QUEST; MAX_ACTIVE_QUESTS],
            m_History: std::array::from_fn(|_| None),
            m_StartHistory: Vec::new(),
            m_LastList: Vec::new(),
            m_LastHappenEvent: None,
            m_Waiting: Vec::new(),
        }
    }
}

impl CQuestMgr {
    pub(crate) fn from_log(log: &PersistedQuestLog) -> Self {
        let mut mgr = Self { m_StartHistory: log.started.clone(), ..Self::default() };
        for q in &log.running {
            if let Some(cell) = mgr.m_List.get_mut(usize::from(q.db_slot)) {
                *cell = _QUEST_DB_BASE_LIST {
                    byQuestType: q.quest_type,
                    wIndex: q.quest_index,
                    wNum: q.act_counts,
                    dwPassSec: q.pass_sec,
                };
            }
        }
        for d in &log.done {
            if let Some(cell) = mgr.m_History.get_mut(usize::from(d.place)) {
                *cell = Some(QuestDone { code: d.code.clone(), level: d.level, until: d.until });
            }
        }
        mgr
    }

    pub(crate) fn to_log(&self) -> PersistedQuestLog {
        PersistedQuestLog {
            running: (0u8..)
                .zip(&self.m_List)
                .filter(|(_, q)| q.byQuestType != EMPTY)
                .map(|(db_slot, q)| PersistedQuest {
                    db_slot,
                    quest_type: q.byQuestType,
                    quest_index: q.wIndex,
                    act_counts: q.wNum,
                    pass_sec: q.dwPassSec,
                })
                .collect(),
            done: (0u8..)
                .zip(&self.m_History)
                .filter_map(|(place, d)| {
                    let d = d.as_ref()?;
                    let code = d.code.clone();
                    Some(PersistedQuestDone { place, code, level: d.level, until: d.until })
                })
                .collect(),
            started: self.m_StartHistory.clone(),
        }
    }

    fn running(&self) -> impl Iterator<Item = &_QUEST_DB_BASE_LIST> {
        self.m_List.iter().filter(|q| q.byQuestType != EMPTY)
    }

    fn count_type(&self, quest_type: u8) -> usize {
        self.running().filter(|q| q.byQuestType == quest_type).count()
    }

    /// Native: `IsCompleteNpcQuest`, `IsProcNpcQuest`, `IsProcLinkNpcQuest` and
    /// `IsPossibleRepeatNpcQuest` (`.c:270790-270910`).
    fn may_offer(&self, quests: &QuestTables, quest: &QuestRow) -> bool {
        let npc = || {
            self.running()
                .filter(|q| q.byQuestType == TYPE_NPC)
                .filter_map(|q| quests.quest(q.wIndex))
        };
        if npc().any(|q| q.m_strCode == quest.m_strCode) {
            return false;
        }
        if !quest.m_bQuestRepeat {
            return !self.is_done(quest);
        }
        !npc().any(|q| q.m_nLinkQuestGroupID == quest.m_nLinkQuestGroupID)
            && self.repeat_time_over(quests, quest)
    }

    fn is_done(&self, quest: &QuestRow) -> bool {
        !quest.m_bQuestRepeat && self.m_History.iter().flatten().any(|d| d.code == quest.m_strCode)
    }

    /// Quests of one group share the waiting time.
    fn repeat_time_over(&self, quests: &QuestTables, quest: &QuestRow) -> bool {
        let now = current_unix_u32();
        let group = |code: &str| {
            quests.quest_index(code).and_then(|i| quests.quest(i)).map(|q| q.m_nLinkQuestGroupID)
        };
        !self
            .m_History
            .iter()
            .flatten()
            .any(|d| d.until >= now && group(&d.code) == Some(quest.m_nLinkQuestGroupID))
    }

    /// Native: `InsertNpcQuestHistory` (`.c:271123`): an old entry of the same quest, a free place
    /// or the entry with the lowest level.
    fn insert_history(&mut self, quest: &QuestRow) -> u8 {
        let entry = QuestDone {
            code: quest.m_strCode.clone(),
            // The difficulty of the quest, not the level of the player (`.c:97996`).
            level: quest.m_nDifficultyLevel as u8,
            until: current_unix_u32().saturating_add(quest.m_dRepeatTime.max(0.0) as u32),
        };
        let same = |d: &Option<QuestDone>| d.as_ref().is_some_and(|d| d.code == entry.code);
        let place = self
            .m_History
            .iter()
            .position(same)
            .or_else(|| self.m_History.iter().position(Option::is_none))
            .or_else(|| {
                (0..MAX_HISTORY).min_by_key(|&i| self.m_History[i].as_ref().map_or(0, |d| d.level))
            })
            .unwrap_or(0);
        self.m_History[place] = Some(entry);
        place as u8
    }
}

/// The goals of a fresh quest (`.c:98375-98385`).
fn fresh(quest_type: u8, index: u16, quest: &QuestRow) -> _QUEST_DB_BASE_LIST {
    _QUEST_DB_BASE_LIST {
        byQuestType: quest_type,
        wIndex: index,
        wNum: std::array::from_fn(|i| {
            let node = &quest.m_ActionNode[i];
            if node.m_nActType == -1 || node.m_nReqAct == -1 { DONE } else { 0 }
        }),
        dwPassSec: 0,
    }
}

fn number(text: &str) -> i64 {
    let text = text.trim();
    let digits = text.trim_start_matches('-');
    let end = digits.find(|c: char| !c.is_ascii_digit()).unwrap_or(digits.len());
    let value = digits[..end].parse().unwrap_or(0);
    if text.starts_with('-') { -value } else { value }
}

/// 0 equal, 1 below, 2 above.
fn compare(how: i32, have: i64, want: i64) -> bool {
    match how {
        0 => have == want,
        1 => have < want,
        2 => have > want,
        _ => false,
    }
}

impl CPlayer {
    /// Bag places that hold an item, and how much there is.
    fn quest_item_places(&self, tables: &GameDataTables, code: &str) -> Vec<(u8, u64)> {
        let Some(table) = GetItemTableCode(code) else { return Vec::new() };
        let Some(index) = tables.item_index_by_code(table, code) else { return Vec::new() };
        let count = |dur| if IsOverLapItem(table) { dur } else { 1 };
        self.m_dbInven
            .m_pStorageList
            .iter()
            .take(self.active_inven_capacity())
            .filter(|i| i.m_bLoad && (i.m_byTableCode, i.m_wItemIndex) == (table, index))
            .map(|i| (i.m_byStorageIndex, count(i.m_dwDur)))
            .collect()
    }

    fn has_quest_item(&self, tables: &GameDataTables, code: &str, amount: i32) -> bool {
        let places = self.quest_item_places(tables, code);
        !places.is_empty() && places.iter().map(|p| p.1 as i64).sum::<i64>() >= i64::from(amount)
    }

    /// Native: `CQuestMgr::_CheckCondition` (`.c:269693`).
    fn quest_condition(&self, tables: &GameDataTables, cond: &QuestCondition) -> bool {
        let (how, value) = (cond.m_nCondSubType, cond.m_sCondVal.as_str());
        match cond.m_nCondType {
            0 => compare(how, self.m_byLevel.into(), number(value)),
            1 => compare(how, self.m_byPvpGrade.into(), number(value)),
            2 => compare(how, self.m_dwDalant.into(), number(value)),
            3 => compare(how, self.m_dwGold.into(), number(value)),
            4 => (how != 0) == self.m_wPartyIndex.is_some(),
            5 => (how != 0) == (self.m_dwGuildSerial != 0),
            7 => GetItemTableCode(value).is_some_and(|table| {
                let worn = self.m_dbEquip.m_pStorageList.get(usize::from(table));
                worn.filter(|i| i.m_bLoad)
                    .and_then(|i| tables.item_code(table, i.m_wItemIndex))
                    .is_some_and(|code| code.get(..7) == value.get(..7))
            }),
            8 => self.has_quest_item(tables, value, how),
            9 => {
                let part = |range| value.get(range).map_or(0, number);
                let (class, index, least) = (part(0..1), part(1..3), part(3..5));
                i64::from(self.m_pmMst.level(class as u8, index as usize)) >= least
            }
            10 => true,
            11 => value.as_bytes().get(usize::from(self.m_byRaceCode)) == Some(&b'1'),
            12 => self.class_chain().filter_map(|c| tables.class_code(c)).any(|c| c == value),
            // 6 (nation) is not used by any row.
            _ => false,
        }
    }

    fn offer_open(&self, tables: &GameDataTables, offer: &QuestOffer) -> bool {
        offer.m_bUse && offer.m_CondNode.iter().all(|c| self.quest_condition(tables, c))
    }

    /// The level limit of the quest itself.
    fn quest_level_ok(&self, quest: &QuestRow) -> bool {
        quest.m_nLimLv == -1 || quest.m_nLimLv >= i32::from(self.m_byLevel)
    }
}

impl CMainThread {
    fn quest_player(&self, slot: u16) -> Option<(Arc<GameDataTables>, &CPlayer)> {
        let p = self.players.get(usize::from(slot)).filter(|p| p.m_bLoad && p.m_bMapIn)?;
        Some((self.data_tables.clone()?, p))
    }

    /// The code of the NPC, when it is close enough and talks to this race.
    fn quest_npc(&self, p: &CPlayer, store: u32, range: f32) -> Option<&str> {
        self.m_Stores
            .iter()
            .find(|s| s.m_dwStoreIndex == store && s.m_wMapIndex == p.m_wMapIndex)
            .filter(|s| crate::battle::dist_3d(s.m_fCenterPos, p.m_fCurPos) <= range)
            .filter(|s| [0xFF, p.race_index()].contains(&s.m_byNpcRaceCode))?;
        let npc = self.m_Npcs.iter().find(|n| n.m_dwStoreIndex == store)?;
        Some(&npc.m_strNpcCode)
    }

    fn quest_send(slot: u16, frame: zs_protocol::frame::RfFrame, out: &mut Vec<ClientGateCommand>) {
        out.push(Self::frame_for_slot(slot, frame));
    }

    /// `[24, 20]` -> `[24, 21]`, `CheckNPCQuestList` (`.c:269539`).
    pub fn pc_RequestQuestListFromNPC(
        &mut self,
        slot: u16,
        req: &_npc_quest_list_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let Some((tables, p)) = self.quest_player(slot).filter(|(_, p)| p.is_free_to_act()) else {
            return;
        };
        let Some(npc) = self.quest_npc(p, req.dwStoreIndex, QUEST_RANGE) else { return };
        let events = &tables.quests.events[EVENT_NPC];
        let first = events.iter().position(|e| e.m_strCode == npc).unwrap_or(events.len());
        let list: Vec<(u16, usize)> = events
            .iter()
            .enumerate()
            .skip(first)
            .take(MAX_ACTIVE_QUESTS)
            .take_while(|(_, e)| e.m_strCode == npc)
            .filter_map(|(row, e)| {
                let offer = &e.m_Node[usize::from(p.race_index())];
                let index = tables.quests.quest_index(offer.m_strLinkQuest.first()?)?;
                let quest = tables.quests.quest(index)?;
                (p.offer_open(&tables, offer)
                    && p.quest_level_ok(quest)
                    && p.m_QuestMgr.may_offer(&tables.quests, quest))
                .then_some((index, row))
            })
            .collect();
        let answer = _npc_quest_list_result_zocl {
            QuestIndexList: list.iter().map(|q| u32::from(q.0)).collect(),
        };
        self.players[usize::from(slot)].m_QuestMgr.m_LastList = list;
        Self::quest_send(slot, answer.encode(), out);
    }

    /// `[24, 17]` -> `[24, 1]` and `[24, 18]`, `Emb_CreateNPCQuest` (`.c:98148`). Only a quest of
    /// the last list can be taken.
    pub fn pc_NPCQuestRequest(
        &mut self,
        slot: u16,
        req: &_npc_quest_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let Some((tables, p)) = self.quest_player(slot).filter(|(_, p)| p.is_free_to_act()) else {
            return;
        };
        let Some(npc) = self.quest_npc(p, req.dwStoreIndex, QUEST_RANGE) else { return };
        let race = p.race_index();
        let offer = p
            .m_QuestMgr
            .m_LastList
            .iter()
            .find(|(index, _)| u32::from(*index) == req.dwNPCQuestIndex)
            .and_then(|&(index, row)| {
                let event = tables.quests.events[EVENT_NPC].get(row)?;
                let quest = tables.quests.quest(index)?;
                let fresh = quest.m_bQuestRepeat
                    || !p.m_QuestMgr.m_StartHistory.contains(&quest.m_strCode);
                let open = fresh
                    && event.m_strCode == npc
                    && p.offer_open(&tables, &event.m_Node[usize::from(race)]);
                open.then_some((Offer { table: EVENT_NPC, row, race }, quest))
            });
        let bSuccess = match offer {
            Some((offer, quest)) => {
                let started = self.start_quest(slot, offer, None, out);
                if started && !quest.m_bQuestRepeat {
                    let mgr = &mut self.players[usize::from(slot)].m_QuestMgr;
                    mgr.m_StartHistory.push(quest.m_strCode.clone());
                }
                started
            }
            None => false,
        };
        Self::quest_send(slot, _npc_quest_result_zocl { bSuccess }.encode(), out);
    }

    /// Native: `Emb_CreateQuestEvent` with `CheckQuestHappenEvent` (`.c:97708`, `.c:269443`).
    pub(crate) fn quest_event(
        &mut self,
        slot: u16,
        table: usize,
        code: &str,
        out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        let Some((tables, p)) = self.quest_player(slot) else { return false };
        let race = p.race_index();
        let events = &tables.quests.events[table];
        // The original compares the text (`strcmp`, `.c:48479`).
        let Some(first) = events.iter().position(|e| e.m_strCode == code) else { return false };
        let mut found = None;
        for (row, event) in events.iter().enumerate().skip(first) {
            let node = &event.m_Node[usize::from(race)];
            if event.m_strCode != code || !node.m_bUse {
                break;
            }
            let quest_type = node.m_nQuestType as u8;
            if quest_type != TYPE_EVENT && p.m_QuestMgr.count_type(quest_type) >= MAX_NPC_QUESTS {
                return false;
            }
            if !p.offer_open(&tables, node) {
                continue;
            }
            if quest_type == TYPE_NPC {
                let quest = node.m_strLinkQuest.first().and_then(|c| tables.quests.quest_index(c));
                let Some(quest) = quest.and_then(|i| tables.quests.quest(i)) else { return false };
                if !p.quest_level_ok(quest) {
                    return false;
                }
                if !p.m_QuestMgr.may_offer(&tables.quests, quest) {
                    continue;
                }
            }
            found = Some((Offer { table, row, race }, node));
            break;
        }
        let Some((offer, node)) = found else { return false };
        if node.m_nAcepProDen != node.m_nAcepProNum
            && self.m_CombatRng.next_range_u32(node.m_nAcepProDen.max(1) as u32) as i32
                >= node.m_nAcepProNum
        {
            return false;
        }
        if node.m_bSelectQuestManual {
            let ask = select_waited_quest(table as u8, offer.row as u32, race);
            Self::quest_send(slot, ask, out);
            self.players[usize::from(slot)].m_QuestMgr.m_LastHappenEvent = Some(offer);
            return true;
        }
        if self.start_quest(slot, offer, None, out) {
            return true;
        }
        let waiting = &mut self.players[usize::from(slot)].m_QuestMgr.m_Waiting;
        if waiting.len() < MAX_WAITING {
            waiting.push(offer);
        }
        false
    }

    /// `[24, 3]`: the player chose one of the quests of `[24, 2]` (`.c:97754`).
    pub fn pc_SelectQuestAfterHappenEvent(
        &mut self,
        slot: u16,
        select: u8,
        out: &mut Vec<ClientGateCommand>,
    ) {
        if self.quest_player(slot).is_none() || select >= 5 {
            return;
        }
        let last = self.players[usize::from(slot)].m_QuestMgr.m_LastHappenEvent.take();
        if let Some(offer) = last {
            if !self.start_quest(slot, offer, Some(select), out) {
                let failed = insert_quest_failure(offer.table as u8, offer.row as u32, offer.race);
                Self::quest_send(slot, failed, out);
            }
        }
    }

    /// Native: `Emb_StartQuest` (`.c:98307`): at most 20 event quests (the oldest unfinished one
    /// makes room) and 5 of an NPC.
    fn start_quest(
        &mut self,
        slot: u16,
        offer: Offer,
        select: Option<u8>,
        out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        let Some(tables) = self.data_tables.clone() else { return false };
        let quests = &tables.quests;
        let Some(event) = quests.events[offer.table].get(offer.row) else { return false };
        let node = &event.m_Node[usize::from(offer.race)];
        let pick = match (node.m_bSelectQuestManual, select) {
            (true, Some(select)) => usize::from(select),
            (true, None) => return false,
            (false, _) if node.m_strLinkQuest.is_empty() => return false,
            (false, _) => {
                self.m_CombatRng.next_range_u32(node.m_strLinkQuest.len() as u32) as usize
            }
        };
        let index = node.m_strLinkQuest.get(pick).and_then(|c| quests.quest_index(c));
        let Some((index, quest)) = index.and_then(|i| Some((i, quests.quest(i)?))) else {
            return false;
        };
        let quest_type = node.m_nQuestType as u8;
        let mgr = &self.players[usize::from(slot)].m_QuestMgr;
        let running = mgr.running().any(|q| q.wIndex == index);
        if (node.m_bQuestRepeat || quest_type == TYPE_NPC) && running {
            return false;
        }
        let count = mgr.count_type(quest_type);
        let place = if quest_type == TYPE_EVENT && count >= MAX_EVENT_QUESTS {
            let mut same = (0..MAX_ACTIVE_QUESTS)
                .filter(|&i| mgr.m_List[i].byQuestType == quest_type)
                .collect::<Vec<_>>();
            if same.iter().any(|&i| mgr.m_List[i].dwPassSec == FINISHED) {
                return false;
            }
            same.sort_by_key(|&i| mgr.m_List[i].dwPassSec);
            same.pop()
        } else if count >= MAX_NPC_QUESTS && quest_type != TYPE_EVENT {
            None
        } else {
            mgr.m_List.iter().position(|q| q.byQuestType == EMPTY)
        };
        let Some(place) = place else { return false };
        if mgr.m_List[place].byQuestType != EMPTY {
            self.fail_quest(slot, place, FAIL_PUSHED_OUT, out);
        }
        let new = fresh(quest_type, index, quest);
        self.players[usize::from(slot)].m_QuestMgr.m_List[place] = new;
        let inform = _insert_new_quest_inform_zocl { byQuestDBSlot: place as u8, NewQuestData: new };
        Self::quest_send(slot, inform.encode(), out);
        if quest_type == TYPE_NPC {
            // One of each item that the offer asked for (`.c:98395-98425`).
            for cond in node.m_CondNode.iter().filter(|c| c.m_nCondType == 8) {
                self.take_quest_item(slot, &tables, &cond.m_sCondVal, 1, out);
            }
        }
        true
    }

    fn fail_quest(&mut self, slot: u16, place: usize, code: u8, out: &mut Vec<ClientGateCommand>) {
        self.players[usize::from(slot)].m_QuestMgr.m_List[place] = NO_QUEST;
        Self::quest_send(slot, quest_failure(code, place as u8), out);
    }

    fn take_quest_item(
        &mut self,
        slot: u16,
        tables: &GameDataTables,
        code: &str,
        mut amount: u32,
        out: &mut Vec<ClientGateCommand>,
    ) {
        for (at, there) in self.players[usize::from(slot)].quest_item_places(tables, code) {
            let take = amount.min(u32::try_from(there).unwrap_or(u32::MAX));
            if take > 0 {
                self.spend_from_bag(slot, at, take, out);
                amount -= take;
            }
        }
    }

    /// Native: `Emb_CheckActForQuest` with `CheckReqAct` (`.c:97783`, `.c:270126`). `party` is set
    /// for the act of another party member, which only counts for the quests of an NPC.
    pub(crate) fn quest_act(
        &mut self,
        slot: u16,
        act: i32,
        code: &str,
        amount: u16,
        party: bool,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let Some((tables, p)) = self.quest_player(slot) else { return };
        let quests = &tables.quests;
        let npc_event = quests.events[EVENT_NPC].iter().any(|e| e.m_strCode == code);
        // Place, goal, new count, items to hand over.
        let mut steps: Vec<(usize, usize, u16)> = Vec::new();
        for (place, run) in p.m_QuestMgr.m_List.iter().enumerate() {
            let Some(quest) = quests.quest(run.wIndex).filter(|_| run.byQuestType != EMPTY) else {
                continue;
            };
            if party && quest.m_nQuestType != i32::from(TYPE_NPC) {
                continue;
            }
            let goal = (0..3)
                .filter(|&n| run.wNum[n] != DONE)
                .take_while(|&n| quest.m_ActionNode[n].m_nActType != -1)
                .find(|&n| {
                    let node = &quest.m_ActionNode[n];
                    node.m_nActType == act
                        && match act {
                            ACT_LEVEL => number(code) >= number(&node.m_strActSub),
                            ACT_GIVE_ITEM => {
                                node.m_strActSub.get(..5) == code.get(..5)
                                    && p.has_quest_item(&tables, &node.m_strActSub2, node.m_nReqAct)
                            }
                            _ => node.m_strActSub == code,
                        }
                        // No row of 4.15 names an area.
                        && node.m_strActArea.starts_with("-1")
                });
            let Some(goal) = goal else { continue };
            let node = &quest.m_ActionNode[goal];
            if npc_event
                && (p.m_QuestMgr.is_done(quest)
                    || (quest.m_bQuestRepeat && !p.m_QuestMgr.repeat_time_over(quests, quest)))
            {
                continue;
            }
            let earlier_open = (0..3).any(|n| {
                quest.m_ActionNode[n].m_nOrder < node.m_nOrder && run.wNum[n] != DONE
            });
            if node.m_nOrder > 0 && earlier_open {
                continue;
            }
            let amount = if act == ACT_GIVE_ITEM { node.m_nReqAct } else { amount.into() };
            let reached = amount + i32::from(run.wNum[goal]) >= node.m_nReqAct;
            // The original always counts one step, whatever the amount (`.c:270233`).
            steps.push((place, goal, if reached { DONE } else { run.wNum[goal] + 1 }));
        }
        for (place, goal, count) in steps {
            let run = self.players[usize::from(slot)].m_QuestMgr.m_List[place];
            let Some(quest) = quests.quest(run.wIndex) else { continue };
            let node = &quest.m_ActionNode[goal];
            if self.m_CombatRng.next_range_u32(100) as i32 >= node.m_nSetCntPro_100 {
                continue;
            }
            if act == ACT_GIVE_ITEM {
                let amount = node.m_nReqAct.max(0) as u32;
                self.take_quest_item(slot, &tables, &node.m_strActSub2, amount, out);
            }
            let run = &mut self.players[usize::from(slot)].m_QuestMgr.m_List[place];
            run.wNum[goal] = count;
            if count == DONE && quest.m_bCompQuestType {
                run.wNum = [DONE; 3];
            }
            let complete = run.wNum == [DONE; 3];
            if complete {
                run.dwPassSec = FINISHED;
            }
            let inform = _quest_process_inform_zocl {
                byQuestDBSlot: place as u8,
                byActIndex: goal as u8,
                wCount: count,
            };
            Self::quest_send(slot, inform.encode(), out);
            if complete {
                if quest.m_bSelectConsITMenual || quest.m_bSelectQuestMenual {
                    Self::quest_send(slot, select_quest_reward(place as u8), out);
                } else {
                    self.complete_quest(slot, place, None, None, out);
                }
            }
        }
    }

    /// An act that also counts for the party around (`Emb_CheckActForQuestParty`, `.c:97858`).
    pub(crate) fn quest_act_with_party(
        &mut self,
        slot: u16,
        act: i32,
        code: &str,
        out: &mut Vec<ClientGateCommand>,
    ) {
        self.quest_act(slot, act, code, 1, false, out);
        for member in self.party_in_circle(slot) {
            if member != slot {
                self.quest_act(member, act, code, 1, true, out);
            }
        }
    }

    /// `[24, 9]`: the player chose the reward or the next quest (`.c:98255`).
    pub fn pc_QuestSelectRewardReport(
        &mut self,
        slot: u16,
        req: &_quest_select_reward_repart_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let Some((tables, p)) = self.quest_player(slot) else { return };
        let place = usize::from(req.byQuestDBSlot);
        let choice = |index: u8, max: u8| (index != 0xFF).then_some(index).filter(|i| *i < max);
        let (item, link) = (choice(req.bySelectItemSlotIndex, 6), choice(req.byLinkQuestIndex, 5));
        let run = p.m_QuestMgr.m_List.get(place).filter(|q| q.byQuestType != EMPTY);
        let Some(quest) = run.and_then(|q| tables.quests.quest(q.wIndex)) else { return };
        let item_ok = item.map_or(!quest.m_bSelectConsITMenual, |i| {
            quest.m_bSelectConsITMenual && usize::from(i) < quest.m_RewardItem.len()
        });
        let link_ok = link.is_none_or(|i| usize::from(i) < quest.m_strLinkQuest.len());
        if (item.is_some() || link.is_some()) && item_ok && link_ok {
            self.complete_quest(slot, place, item, link, out);
        }
    }

    /// Native: `Emb_CompleteQuest` (`.c:97889`).
    fn complete_quest(
        &mut self,
        slot: u16,
        place: usize,
        item: Option<u8>,
        link: Option<u8>,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        let Some(tables) = self.data_tables.clone() else { return };
        let run = self.players[idx].m_QuestMgr.m_List[place];
        let Some(quest) = tables.quests.quest(run.wIndex) else { return };
        if run.byQuestType == EMPTY || run.wNum != [DONE; 3] {
            return;
        }
        // Closed first: a reward can raise the level, which looks at the quests again.
        let mgr = &mut self.players[idx].m_QuestMgr;
        mgr.m_List[place] = NO_QUEST;
        mgr.m_LastList.clear();
        self.reward_quest(slot, &tables, quest, item, out);
        let done = _quest_complete_inform_zocl { byQuestDBSlot: place as u8 };
        Self::quest_send(slot, done.encode(), out);
        let mgr = &mut self.players[idx].m_QuestMgr;
        if run.byQuestType == TYPE_NPC {
            let at = mgr.insert_history(quest);
            Self::quest_send(slot, npc_quest_history_inform(at, &quest.m_strCode), out);
        }
        // The chosen item can name the next quest, else the player or chance does.
        let by_item = item
            .and_then(|i| quest.m_RewardItem.get(usize::from(i)))
            .and_then(|(.., link)| usize::try_from(*link).ok());
        let next = match (by_item, link, quest.m_strLinkQuest.len()) {
            (.., 0) => None,
            (Some(i), ..) => Some(i),
            (None, Some(i), _) => Some(usize::from(i)),
            (None, None, n) => Some(self.m_CombatRng.next_range_u32(n as u32) as usize),
        };
        let next = next
            .and_then(|i| tables.quests.quest_index(quest.m_strLinkQuest.get(i)?))
            .and_then(|i| Some((i, tables.quests.quest(i)?)));
        if let Some((index, next)) = next {
            self.set_next_quest(slot, place, fresh(run.byQuestType, index, next), out);
        }
        // Offers that waited for a free place.
        for offer in std::mem::take(&mut self.players[idx].m_QuestMgr.m_Waiting) {
            self.start_quest(slot, offer, None, out);
        }
    }

    fn set_next_quest(
        &mut self,
        slot: u16,
        place: usize,
        next: _QUEST_DB_BASE_LIST,
        out: &mut Vec<ClientGateCommand>,
    ) {
        self.players[usize::from(slot)].m_QuestMgr.m_List[place] = next;
        Self::quest_send(slot, insert_next_quest(place as u8, &next), out);
    }

    /// Native: `_Reward_Quest` (`.c:98803`).
    pub(crate) fn reward_quest(
        &mut self,
        slot: u16,
        tables: &GameDataTables,
        quest: &QuestRow,
        choice: Option<u8>,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if let Ok(limit) = u8::try_from(quest.m_nMaxLevel) {
            let p = &mut self.players[idx];
            if limit > p.m_byLevel && limit > p.m_byMaxLevel && limit <= MAX_PLAYER_LEVEL {
                p.m_byMaxLevel = limit;
            }
        }
        if quest.m_dConsExp > 0.0 {
            self.alter_exp(slot, quest.m_dConsExp, crate::growth::ExpSource::Quest, out);
        }
        if quest.m_nConsContribution > 0 {
            self.alter_pvp_point(slot, quest.m_nConsContribution.into(), out);
        }
        if quest.m_nConspvppoint > 0 {
            let cash = f64::from(quest.m_nConspvppoint) * self.play_time_rate(slot);
            self.alter_pvp_cash(slot, cash.trunc(), crate::pvp::CASH_QUEST, out);
        }
        if quest.m_nConsDalant > 0 || quest.m_nConsGold > 0 {
            let dalant = self.earned(slot, quest.m_nConsDalant.max(0) as u32);
            let gold = self.earned(slot, quest.m_nConsGold.max(0) as u32);
            let p = &mut self.players[idx];
            p.m_dwDalant = (p.m_dwDalant + dalant).min(MAX_DALANT);
            p.m_dwGold = (p.m_dwGold + gold).min(MAX_GOLD);
            self.send_money(slot, out);
        }
        for (i, (code, amount, _)) in quest.m_RewardItem.iter().enumerate() {
            if self.played_too_long(slot) {
                break;
            }
            if choice.is_some_and(|c| usize::from(c) != i) {
                continue;
            }
            let Some((table, index)) = tables.resolve_item_code(code) else { continue };
            let amount = u64::try_from(*amount).unwrap_or(1).max(1);
            self.give_full_item(slot, (table, index, amount), REWARD_REASON_QUEST, FANFARE_QUEST, out);
        }
        for [class, index, amount] in &quest.m_RewardMastery {
            let place = (*class as u8, usize::try_from(*index).unwrap_or(0));
            self.alter_stat(slot, place.0, place.1, *amount, StatReason::Quest, out);
        }
    }

    /// `[24, 49]` -> `[24, 50]`: only quests of an NPC can be given up (`.c:98531`).
    pub fn pc_QuestGiveupRequest(
        &mut self,
        slot: u16,
        req: &_quest_give_up_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        let Some(p) = self.players.get_mut(usize::from(slot)).filter(|p| p.m_bMapIn) else { return };
        let Some(quest) = p.m_QuestMgr.m_List.get_mut(usize::from(req.byQuestDBSlot)) else {
            return;
        };
        let byQuestDBSlot = if quest.byQuestType == TYPE_NPC {
            *quest = NO_QUEST;
            req.byQuestDBSlot
        } else {
            0xFF
        };
        Self::quest_send(slot, _quest_give_up_result_zocl { byQuestDBSlot }.encode(), out);
    }

    /// `[24, 10]`: talking hands over items first, then counts as a talk (`.c:98499`).
    pub fn pc_RequestDialogWithNPC(
        &mut self,
        slot: u16,
        req: &_npc_dialog_request_clzo,
        out: &mut Vec<ClientGateCommand>,
    ) {
        if let Some(code) = self.quest_npc_code(slot, req.dwStoreIndex) {
            self.quest_act(slot, ACT_GIVE_ITEM, &code, 1, false, out);
            self.quest_act(slot, ACT_TALK, &code, 1, false, out);
        }
    }

    /// `[24, 11]` (`.c:98553`).
    pub fn pc_RequestWatchingWithNPC(&mut self, slot: u16, store: u32, out: &mut Vec<ClientGateCommand>) {
        if let Some(code) = self.quest_npc_code(slot, store) {
            self.quest_act(slot, ACT_WATCH, &code, 1, false, out);
        }
    }

    fn quest_npc_code(&self, slot: u16, store: u32) -> Option<String> {
        let (_, p) = self.quest_player(slot)?;
        self.quest_npc(p, store, TALK_RANGE).map(str::to_string)
    }

    /// `[24, 14]`: the player read the briefing (`.c:98506`).
    pub fn pc_BriefPass(&mut self, slot: u16, place: u8, out: &mut Vec<ClientGateCommand>) {
        let Some((tables, p)) = self.quest_player(slot) else { return };
        let run = p.m_QuestMgr.m_List.get(usize::from(place)).filter(|q| q.byQuestType != EMPTY);
        if let Some(quest) = run.and_then(|q| tables.quests.quest(q.wIndex)) {
            tracing::info!(slot, place, quest = %quest.m_strCode, "briefing read");
            self.quest_act(slot, ACT_BRIEFING, &quest.m_strCode, 1, false, out);
        }
    }

    /// A new level: the event quests, the level goals and the limits (`.c:54070-54115`).
    pub(crate) fn quest_level_up(&mut self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let p = &self.players[usize::from(slot)];
        let (level, at_limit) = (p.m_byLevel, p.m_byLevel == p.m_byMaxLevel);
        let code = level.to_string();
        if !self.quest_event(slot, EVENT_LEVEL_UP, &code, out) {
            self.quest_act(slot, ACT_LEVEL, &code, 1, false, out);
        }
        if at_limit {
            self.quest_event(slot, EVENT_LEVEL_LIMIT, &code, out);
        }
        let Some((tables, p)) = self.quest_player(slot) else { return };
        // The original only ends the first quest that is too low now.
        let too_low = p.m_QuestMgr.m_List.iter().position(|q| {
            q.byQuestType != EMPTY
                && tables.quests.quest(q.wIndex).is_some_and(|q| !p.quest_level_ok(q))
        });
        if let Some(place) = too_low {
            self.fail_quest(slot, place, FAIL_LEVEL, out);
        }
    }

    /// Native: `CQuestMgr::Loop` (`.c:269345`), every ten seconds: the time limits.
    pub(crate) fn tick_quests(&mut self, out: &mut Vec<ClientGateCommand>) {
        let Some(tables) = self.data_tables.clone() else { return };
        for slot in 0..self.players.len() as u16 {
            let idx = usize::from(slot);
            if !self.players[idx].m_bLoad || !self.players[idx].m_bMapIn {
                continue;
            }
            for place in 0..MAX_ACTIVE_QUESTS {
                let run = &mut self.players[idx].m_QuestMgr.m_List[place];
                if run.byQuestType == EMPTY {
                    continue;
                }
                let Some(quest) = tables.quests.quest(run.wIndex) else {
                    *run = NO_QUEST;
                    continue;
                };
                if run.dwPassSec == FINISHED {
                    continue;
                }
                run.dwPassSec += 10;
                let (quest_type, late) =
                    (run.byQuestType, quest.fail_minutes.is_some_and(|m| run.dwPassSec > 60 * m));
                if !late {
                    continue;
                }
                self.fail_quest(slot, place, FAIL_TIME, out);
                let next = tables.quests.quest_index(&quest.m_strFailLinkQuest);
                let next = next.and_then(|i| Some((i, tables.quests.quest(i)?))).filter(|(_, q)| {
                    let mgr = &self.players[idx].m_QuestMgr;
                    quest_type != TYPE_NPC
                        || !(mgr.is_done(q) || mgr.running().any(|r| {
                            tables.quests.quest(r.wIndex).is_some_and(|r| r.m_strCode == q.m_strCode)
                        }))
                });
                if let Some((index, next)) = next {
                    self.set_next_quest(slot, place, fresh(quest_type, index, next), out);
                }
            }
        }
    }

    /// `[3, 11]` -> `[3, 12]` and `[3, 57]` (`.c:103643`).
    pub fn SendMsg_QuestDownloadResult(&mut self, slot: u16, out: &mut Vec<ClientGateCommand>) {
        let p = &mut self.players[usize::from(slot)];
        if !p.m_bLoad {
            return;
        }
        p.m_dwDownloadMask |= 1 << 4;
        let list = _quest_download_result_zocl {
            byRetCode: 0,
            SlotInfo: (0u8..)
                .zip(&p.m_QuestMgr.m_List)
                .filter(|(_, q)| q.byQuestType != EMPTY)
                .map(|(byDBSlotIndex, q)| _quest_download_result_zocl_list {
                    byDBSlotIndex,
                    raw_cont: q.to_bytes(),
                })
                .collect(),
        };
        let history = _quest_history_download_result_zocl {
            SlotInfo: (0u8..)
                .zip(&p.m_QuestMgr.m_History)
                .filter_map(|(byIndex, d)| {
                    let szQuestCode = d.as_ref()?.code.clone();
                    Some(_quest_history_download_result_zocl_list { byIndex, szQuestCode })
                })
                .collect(),
        };
        Self::quest_send(slot, list.encode(), out);
        Self::quest_send(slot, history.encode(), out);
    }
}

#[cfg(test)]
#[path = "quest_tests.rs"]
mod tests;
