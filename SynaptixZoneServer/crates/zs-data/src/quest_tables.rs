//! `Quest.dat` and the nine event tables that offer quests (`CQuestMgr::LoadQuestData`,
//! `.c:270355`). Row sizes 2,408 and 2,184 bytes.

use std::collections::HashMap;

use crate::{CRecordData, CaseSafeFs};

/// `QUEST_HAPPEN`: the index of an event table.
pub const EVENT_NPC: usize = 1;
pub const EVENT_KILL_OTHER_RACE: usize = 2;
pub const EVENT_LEVEL_UP: usize = 3;
pub const EVENT_PROMOTE: usize = 4;
pub const EVENT_LEVEL_LIMIT: usize = 8;

const EVENT_FILES: [&str; 9] = [
    "script/QuestDummyEvent.dat",
    "script/QuestNPCEvent.dat",
    "script/QuestKillOtherRaceEvent.dat",
    "script/QuestLvUpEvent.dat",
    "script/QuestPromoteEvent.dat",
    "script/QuestGradeEvent.dat",
    "script/QuestGainItemEvent.dat",
    "script/QuestMasteryEvent.dat",
    "script/QuestLvLimitEvent.dat",
];

/// `_action_node`: one goal of a quest.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct QuestAction {
    pub m_nActType: i32,
    pub m_strActSub: String,
    pub m_strActSub2: String,
    pub m_strActArea: String,
    pub m_nReqAct: i32,
    pub m_nSetCntPro_100: i32,
    pub m_nOrder: i32,
}

/// `_Quest_fld`, without the texts and the fields no row of 4.15 uses.
#[derive(Debug, Clone, PartialEq)]
pub struct QuestRow {
    pub m_strCode: String,
    pub m_nLimLv: i32,
    pub m_nQuestType: i32,
    pub m_bQuestRepeat: bool,
    /// Seconds until the quest can be done again.
    pub m_dRepeatTime: f64,
    pub m_nDifficultyLevel: i32,
    pub m_bSelectQuestMenual: bool,
    /// One finished goal is enough.
    pub m_bCompQuestType: bool,
    pub m_ActionNode: [QuestAction; 3],
    pub m_nMaxLevel: i32,
    pub m_dConsExp: f64,
    pub m_nConsContribution: i32,
    pub m_nConsDalant: i32,
    pub m_nConspvppoint: i32,
    pub m_nConsGold: i32,
    pub m_bSelectConsITMenual: bool,
    /// Item code, amount, linked quest.
    pub m_RewardItem: Vec<(String, i32, i32)>,
    /// Mastery class, index, amount.
    pub m_RewardMastery: Vec<[i32; 3]>,
    pub m_strLinkQuest: Vec<String>,
    pub m_nLinkQuestGroupID: i32,
    /// Minutes after which the quest fails.
    pub fail_minutes: Option<u32>,
    pub m_strFailLinkQuest: String,
}

/// `_happen_event_condition_node`.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct QuestCondition {
    pub m_nCondType: i32,
    pub m_nCondSubType: i32,
    pub m_sCondVal: String,
}

/// `_happen_event_node`: the offer for one race.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct QuestOffer {
    pub m_bUse: bool,
    pub m_bQuestRepeat: bool,
    pub m_nQuestType: i32,
    pub m_bSelectQuestManual: bool,
    pub m_nAcepProNum: i32,
    pub m_nAcepProDen: i32,
    pub m_CondNode: Vec<QuestCondition>,
    pub m_strLinkQuest: Vec<String>,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct QuestEvent {
    pub m_strCode: String,
    pub m_Node: [QuestOffer; 3],
}

#[derive(Debug, Clone, Default)]
pub struct QuestTables {
    pub quests: Vec<QuestRow>,
    pub events: [Vec<QuestEvent>; 9],
    by_code: HashMap<String, u16>,
}

pub(crate) fn i32_at(row: &[u8], at: usize) -> i32 {
    row.get(at..at + 4).map_or(0, |b| i32::from_le_bytes([b[0], b[1], b[2], b[3]]))
}

fn f64_at(row: &[u8], at: usize) -> f64 {
    row.get(at..at + 8)
        .and_then(|b| b.try_into().ok())
        .map_or(0.0, f64::from_le_bytes)
}

pub(crate) fn text(row: &[u8], at: usize) -> String {
    let raw = row.get(at..at + 64).unwrap_or_default();
    let end = raw.iter().position(|b| *b == 0).unwrap_or(raw.len());
    String::from_utf8_lossy(&raw[..end]).into_owned()
}

fn codes(row: &[u8], at: usize, count: usize) -> Vec<String> {
    (0..count).map(|i| text(row, at + i * 64)).take_while(|c| !c.starts_with("-1")).collect()
}

pub(crate) fn quest_row(row: &[u8]) -> QuestRow {
    let number = |at| i32_at(row, at);
    let fail_minutes = (number(1868) != 0)
        .then(|| (0..3).map(|i| 1872 + i * 68).find(|at| number(*at) == 0))
        .flatten()
        .and_then(|at| text(row, at + 4).trim().parse().ok());
    QuestRow {
        m_strCode: text(row, 4),
        m_nLimLv: number(68),
        m_nQuestType: number(72),
        m_bQuestRepeat: number(76) != 0,
        m_dRepeatTime: f64_at(row, 80),
        m_nDifficultyLevel: number(88),
        m_bSelectQuestMenual: number(96) != 0,
        m_bCompQuestType: number(100) != 0,
        m_ActionNode: std::array::from_fn(|i| {
            let at = 104 + i * 272;
            QuestAction {
                m_nActType: number(at),
                m_strActSub: text(row, at + 4),
                m_strActSub2: text(row, at + 68),
                m_strActArea: text(row, at + 132),
                m_nReqAct: number(at + 196),
                m_nSetCntPro_100: number(at + 200),
                m_nOrder: number(at + 268),
            }
        }),
        m_nMaxLevel: number(920),
        m_dConsExp: f64_at(row, 924),
        m_nConsContribution: number(932),
        m_nConsDalant: number(936),
        m_nConspvppoint: number(940),
        m_nConsGold: number(944),
        m_bSelectConsITMenual: number(948) != 0,
        m_RewardItem: (0..6)
            .map(|i| 952 + i * 72)
            .map(|at| (text(row, at), number(at + 64), number(at + 68)))
            .take_while(|(code, ..)| !code.starts_with("-1"))
            .collect(),
        m_RewardMastery: (0..2)
            .map(|i| 1384 + i * 12)
            .map(|at| [number(at), number(at + 4), number(at + 8)])
            .take_while(|m| m[0] != -1)
            .collect(),
        m_strLinkQuest: codes(row, 1544, 5),
        m_nLinkQuestGroupID: number(1864),
        fail_minutes,
        m_strFailLinkQuest: text(row, 2208),
    }
}

fn event_row(row: &[u8]) -> QuestEvent {
    QuestEvent {
        m_strCode: text(row, 4),
        m_Node: std::array::from_fn(|race| {
            let at = 72 + race * 704;
            let number = |offset| i32_at(row, at + offset);
            QuestOffer {
                m_bUse: number(0) != 0,
                m_bQuestRepeat: number(4) != 0,
                m_nQuestType: number(8),
                m_bSelectQuestManual: number(12) != 0,
                m_nAcepProNum: number(16),
                m_nAcepProDen: number(20),
                m_CondNode: (0..5)
                    .map(|i| 24 + i * 72)
                    .take_while(|c| number(*c) != -1)
                    .map(|c| QuestCondition {
                        m_nCondType: number(c),
                        m_nCondSubType: number(c + 4),
                        m_sCondVal: text(row, at + c + 8),
                    })
                    .collect(),
                m_strLinkQuest: codes(row, at + 384, 5),
            }
        }),
    }
}

/// All rows of a table; none when the file is missing or has another row size.
pub(crate) fn rows<T>(vfs: &CaseSafeFs, file: &str, size: usize, map: fn(&[u8]) -> T) -> Vec<T> {
    let table = vfs
        .read_bytes(file)
        .ok()
        .and_then(|raw| CRecordData::LoadRecordData_FromBytes(file, &raw, Some(size)).ok());
    table.map_or_else(Vec::new, |t| {
        (0..t.record_count()).filter_map(|i| t.GetRecord(i)).map(map).collect()
    })
}

impl QuestTables {
    /// Missing files leave their table empty; the caller logs that.
    pub fn load(vfs: &CaseSafeFs) -> Self {
        let quests = rows(vfs, "script/Quest.dat", 2408, quest_row);
        let mut by_code = HashMap::with_capacity(quests.len());
        for (i, quest) in quests.iter().enumerate() {
            by_code.entry(quest.m_strCode.clone()).or_insert(i as u16);
        }
        Self {
            quests,
            events: EVENT_FILES.map(|file| rows(vfs, file, 2184, event_row)),
            by_code,
        }
    }

    /// No row of `QuestLvUpEvent.dat` has a plain level number, only "00001": a damaged export.
    pub fn level_rows_damaged(&self) -> bool {
        let rows = &self.events[EVENT_LEVEL_UP];
        !rows.is_empty() && rows.iter().all(|e| e.m_strCode.starts_with('0'))
    }

    pub fn quest(&self, index: u16) -> Option<&QuestRow> {
        self.quests.get(usize::from(index))
    }

    pub fn quest_index(&self, code: &str) -> Option<u16> {
        self.by_code.get(code).copied()
    }
}
