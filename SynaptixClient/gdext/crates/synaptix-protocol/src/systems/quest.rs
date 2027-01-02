//! Quest / Journal System `[24, *]` + login downloads `[3, 12]` & `[3, 57]`
//! (server: `zs-sim/src/quest.rs`, `zs-protocol/src/quest_wire.rs`, `init_wire.rs`).

use crate::frame::WireMessage;
use crate::items::ItemBook;
use crate::packets::msg_type;
use serde::{Deserialize, Serialize};
use serde_json::Value;

pub const NAME: &str = "quest";
pub const MSG_TYPE: u8 = msg_type::QUEST;
pub const MAX_ACTIVE_QUESTS: usize = 30;

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[serde(tag = "op", rename_all = "snake_case")]
pub enum QuestRequest {
    SelectWaited { index: u8 },
    SelectReward { slot: u8, item_index: u8, #[serde(default)] link_index: u8 },
    NpcDialog { store_index: u32 },
    NpcWatching { store_index: u32 },
    BriefPass { slot: u8 },
    AcceptNpcQuest { store_index: u32, quest_index: u32 },
    NpcQuestList { store_index: u32 },
    GiveUp { slot: u8 },
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub struct ActiveQuest {
    pub slot: u8,
    pub quest_type: u8,
    pub index: u16,
    pub counts: [u16; 3],
    pub pass_sec: u32,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct QuestHistoryEntry {
    pub index: u8,
    pub code: String,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub enum QuestEvent {
    Downloaded {
        ret: u8,
        quests: Vec<ActiveQuest>,
    },
    HistoryDownloaded {
        history: Vec<QuestHistoryEntry>,
    },
    Inserted {
        quest: ActiveQuest,
        is_next: bool,
    },
    SelectWaitedPrompt {
        table: u8,
        row: u32,
        node: u8,
    },
    InsertFailure {
        table: u8,
        row: u32,
        node: u8,
    },
    Completed {
        slot: u8,
    },
    Progress {
        slot: u8,
        act_index: u8,
        count: u16,
    },
    Failed {
        code: u8,
        slot: u8,
    },
    SelectRewardPrompt {
        slot: u8,
    },
    NpcQuestResult {
        success: bool,
    },
    HistoryAdded {
        entry: QuestHistoryEntry,
    },
    NpcQuestList {
        quest_indices: Vec<u32>,
    },
    GiveUpResult {
        slot: u8,
    },
}

#[derive(Debug, Default)]
pub struct Quest;

fn u16_at(p: &[u8], o: usize) -> u16 {
    u16::from_le_bytes([p[o], p[o + 1]])
}
fn u32_at(p: &[u8], o: usize) -> u32 {
    u32::from_le_bytes([p[o], p[o + 1], p[o + 2], p[o + 3]])
}
fn decode_cstr(b: &[u8]) -> String {
    let end = b.iter().position(|&c| c == 0).unwrap_or(b.len());
    String::from_utf8_lossy(&b[..end]).into_owned()
}
fn parse_quest_entry(slot: u8, b: &[u8]) -> ActiveQuest {
    ActiveQuest {
        slot,
        quest_type: b[0],
        index: u16_at(b, 1),
        counts: [u16_at(b, 3), u16_at(b, 5), u16_at(b, 7)],
        pass_sec: u32_at(b, 9),
    }
}

impl Quest {
    pub fn request(&mut self, data: &Value, _items: &ItemBook) -> Option<WireMessage> {
        let req = QuestRequest::deserialize(data).ok()?;
        match req {
            QuestRequest::SelectWaited { index } => Some(WireMessage {
                msg_type: MSG_TYPE,
                sub_type: 3,
                payload: vec![index],
            }),
            QuestRequest::SelectReward {
                slot,
                item_index,
                link_index,
            } => Some(WireMessage {
                msg_type: MSG_TYPE,
                sub_type: 9,
                payload: vec![slot, item_index, link_index],
            }),
            QuestRequest::NpcDialog { store_index } => Some(WireMessage {
                msg_type: MSG_TYPE,
                sub_type: 10,
                payload: store_index.to_le_bytes().to_vec(),
            }),
            QuestRequest::NpcWatching { store_index } => Some(WireMessage {
                msg_type: MSG_TYPE,
                sub_type: 11,
                payload: store_index.to_le_bytes().to_vec(),
            }),
            QuestRequest::BriefPass { slot } => Some(WireMessage {
                msg_type: MSG_TYPE,
                sub_type: 14,
                payload: vec![slot],
            }),
            QuestRequest::AcceptNpcQuest {
                store_index,
                quest_index,
            } => {
                let mut p = Vec::with_capacity(8);
                p.extend_from_slice(&store_index.to_le_bytes());
                p.extend_from_slice(&quest_index.to_le_bytes());
                Some(WireMessage {
                    msg_type: MSG_TYPE,
                    sub_type: 17,
                    payload: p,
                })
            }
            QuestRequest::NpcQuestList { store_index } => Some(WireMessage {
                msg_type: MSG_TYPE,
                sub_type: 20,
                payload: store_index.to_le_bytes().to_vec(),
            }),
            QuestRequest::GiveUp { slot } => Some(WireMessage {
                msg_type: MSG_TYPE,
                sub_type: 49,
                payload: vec![slot],
            }),
        }
    }

    /// Login downloads from `MSG_TYPE = 3`: `[3, 12]` active quests, `[3, 57]` quest history.
    pub fn init_event(&mut self, sub: u8, p: &[u8]) -> Option<QuestEvent> {
        match sub {
            12 if !p.is_empty() => {
                let ret = p[0];
                if ret != 0 || p.len() < 2 {
                    return Some(QuestEvent::Downloaded {
                        ret,
                        quests: Vec::new(),
                    });
                }
                let count = usize::from(p[1]).min(MAX_ACTIVE_QUESTS);
                let mut quests = Vec::with_capacity(count);
                for i in 0..count {
                    let o = 2 + i * 14;
                    if o + 14 > p.len() {
                        break;
                    }
                    quests.push(parse_quest_entry(p[o], &p[o + 1..o + 14]));
                }
                Some(QuestEvent::Downloaded { ret, quests })
            }
            57 if !p.is_empty() => {
                let count = usize::from(p[0]).min(70);
                let mut history = Vec::with_capacity(count);
                for i in 0..count {
                    let o = 1 + i * 9;
                    if o + 9 > p.len() {
                        break;
                    }
                    history.push(QuestHistoryEntry {
                        index: p[o],
                        code: decode_cstr(&p[o + 1..o + 9]),
                    });
                }
                Some(QuestEvent::HistoryDownloaded { history })
            }
            _ => None,
        }
    }

    pub fn event(&mut self, sub: u8, p: &[u8], _items: &mut ItemBook) -> (Vec<QuestEvent>, bool) {
        match sub {
            1 | 111 if p.len() >= 14 => (
                vec![QuestEvent::Inserted {
                    quest: parse_quest_entry(p[0], &p[1..14]),
                    is_next: sub == 111,
                }],
                false,
            ),
            2 if p.len() >= 6 => (
                vec![QuestEvent::SelectWaitedPrompt {
                    table: p[0],
                    row: u32_at(p, 1),
                    node: p[5],
                }],
                false,
            ),
            4 if p.len() >= 6 => (
                vec![QuestEvent::InsertFailure {
                    table: p[0],
                    row: u32_at(p, 1),
                    node: p[5],
                }],
                false,
            ),
            5 if !p.is_empty() => (vec![QuestEvent::Completed { slot: p[0] }], false),
            6 if p.len() >= 4 => (
                vec![QuestEvent::Progress {
                    slot: p[0],
                    act_index: p[1],
                    count: u16_at(p, 2),
                }],
                false,
            ),
            7 if p.len() >= 2 => (vec![QuestEvent::Failed { code: p[0], slot: p[1] }], false),
            8 if !p.is_empty() => (vec![QuestEvent::SelectRewardPrompt { slot: p[0] }], false),
            18 if !p.is_empty() => (vec![QuestEvent::NpcQuestResult { success: p[0] != 0 }], false),
            19 if p.len() >= 9 => (
                vec![QuestEvent::HistoryAdded {
                    entry: QuestHistoryEntry {
                        index: p[0],
                        code: decode_cstr(&p[1..9]),
                    },
                }],
                false,
            ),
            21 if p.len() >= 121 => {
                let count = usize::from(p[0]).min(MAX_ACTIVE_QUESTS);
                let mut quest_indices = Vec::with_capacity(count);
                for i in 0..count {
                    quest_indices.push(u32_at(p, 1 + i * 4));
                }
                (vec![QuestEvent::NpcQuestList { quest_indices }], false)
            }
            50 if !p.is_empty() => (vec![QuestEvent::GiveUpResult { slot: p[0] }], false),
            _ => (Vec::new(), false),
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use serde_json::json;

    #[test]
    fn quest_requests_and_events_match_wire_spec() {
        let mut q = Quest;
        let mut items = ItemBook::default();

        let accept = q
            .request(&json!({"op": "accept_npc_quest", "store_index": 3, "quest_index": 12}), &items)
            .unwrap();
        assert_eq!((accept.msg_type, accept.sub_type, accept.payload.len()), (24, 17, 8));
        assert_eq!(u32_at(&accept.payload, 0), 3);
        assert_eq!(u32_at(&accept.payload, 4), 12);

        let gu = q.request(&json!({"op": "give_up", "slot": 2}), &items).unwrap();
        assert_eq!((gu.msg_type, gu.sub_type, gu.payload), (24, 49, vec![2]));

        // [3, 12] download 1 active quest
        let mut dl = vec![0u8, 1, 0, 1];
        dl.extend_from_slice(&42u16.to_le_bytes());
        dl.extend_from_slice(&3u16.to_le_bytes());
        dl.extend_from_slice(&0xFFFFu16.to_le_bytes());
        dl.extend_from_slice(&0xFFFFu16.to_le_bytes());
        dl.extend_from_slice(&120u32.to_le_bytes());
        let ev = q.init_event(12, &dl).unwrap();
        assert!(matches!(ev, QuestEvent::Downloaded { ret: 0, quests } if quests.len() == 1 && quests[0].index == 42));

        let (evs, _) = q.event(6, &[0, 0, 5, 0], &mut items);
        assert_eq!(evs[0], QuestEvent::Progress { slot: 0, act_index: 0, count: 5 });
    }
}
