//! Cora Animus System `[22, 1..=11]` + login download `[3, 15]` + world spawns `[3, 18/26]`
//! (server: `zs-sim/src/animus.rs`, `zs-protocol/src/summon_wire.rs`, `init_wire.rs`).

use crate::frame::WireMessage;
use crate::items::ItemBook;
use crate::packets::msg_type;
use serde::{Deserialize, Serialize};
use serde_json::Value;

pub const NAME: &str = "animus";
pub const MSG_TYPE: u8 = msg_type::ANIMUS;

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[serde(tag = "op", rename_all = "snake_case")]
pub enum AnimusRequest {
    Recall {
        item_serial: u32,
        #[serde(default)]
        client_hp: u16,
        #[serde(default)]
        client_fp: u16,
    },
    Return,
    Command {
        code: u8,
    },
    Target {
        object_id: u8,
        object_index: u16,
        object_serial: u32,
    },
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub struct AnimusCharm {
    pub slot: u8,
    pub item_index: i8,
    pub exp: u64,
    pub hp: u16,
    pub fp: u16,
    pub cs_method: u8,
    pub expire_t: u32,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub enum AnimusEvent {
    Downloaded {
        charms: Vec<AnimusCharm>,
    },
    RecallResult {
        ret: u8,
        serial: u32,
        hp: u16,
        fp: u16,
        exp: u64,
        left_fp: u16,
    },
    ReturnResult {
        ret: u8,
        item_serial: u16,
        return_type: u8,
    },
    CommandInform {
        state_code: u8,
    },
    TargetResult {
        ret: u8,
    },
    HpInform {
        item_serial: u16,
        hp: u16,
    },
    FpInform {
        item_serial: u16,
        fp: u16,
    },
    ExpInform {
        item_serial: u16,
        exp: u64,
    },
    WorldSpawned {
        obj_index: u16,
        rec_index: u16,
        serial: u32,
        pos: [i16; 3],
        level: u8,
        master_serial: u32,
    },
    WorldGone {
        serial: u32,
        destroy_code: u8,
    },
}

#[derive(Debug, Default)]
pub struct Animus;

fn u16_at(p: &[u8], o: usize) -> u16 {
    u16::from_le_bytes([p[o], p[o + 1]])
}
fn i16_at(p: &[u8], o: usize) -> i16 {
    i16::from_le_bytes([p[o], p[o + 1]])
}
fn u32_at(p: &[u8], o: usize) -> u32 {
    u32::from_le_bytes([p[o], p[o + 1], p[o + 2], p[o + 3]])
}
fn u64_at(p: &[u8], o: usize) -> u64 {
    u64::from_le_bytes([p[o], p[o + 1], p[o + 2], p[o + 3], p[o + 4], p[o + 5], p[o + 6], p[o + 7]])
}

impl Animus {
    pub fn request(&mut self, data: &Value, _items: &ItemBook) -> Option<WireMessage> {
        let req = AnimusRequest::deserialize(data).ok()?;
        match req {
            AnimusRequest::Recall {
                item_serial,
                client_hp,
                client_fp,
            } => {
                let mut p = Vec::with_capacity(8);
                p.extend_from_slice(&item_serial.to_le_bytes());
                p.extend_from_slice(&client_hp.to_le_bytes());
                p.extend_from_slice(&client_fp.to_le_bytes());
                Some(WireMessage {
                    msg_type: MSG_TYPE,
                    sub_type: 1,
                    payload: p,
                })
            }
            AnimusRequest::Return => Some(WireMessage {
                msg_type: MSG_TYPE,
                sub_type: 3,
                payload: Vec::new(),
            }),
            AnimusRequest::Command { code } => Some(WireMessage {
                msg_type: MSG_TYPE,
                sub_type: 5,
                payload: vec![code],
            }),
            AnimusRequest::Target {
                object_id,
                object_index,
                object_serial,
            } => {
                let mut p = Vec::with_capacity(7);
                p.push(object_id);
                p.extend_from_slice(&object_index.to_le_bytes());
                p.extend_from_slice(&object_serial.to_le_bytes());
                Some(WireMessage {
                    msg_type: MSG_TYPE,
                    sub_type: 7,
                    payload: p,
                })
            }
        }
    }

    /// Login `[3, 15]` charm download + world `[3, 18]` create / `[3, 26]` destroy.
    pub fn init_event(&mut self, sub: u8, p: &[u8]) -> Option<AnimusEvent> {
        match sub {
            15 if !p.is_empty() => {
                let count = usize::from(p[0]).min(4);
                let mut charms = Vec::with_capacity(count);
                for i in 0..count {
                    let o = 1 + i * 18;
                    if o + 18 > p.len() {
                        break;
                    }
                    let param = u32_at(p, o + 9);
                    charms.push(AnimusCharm {
                        slot: i as u8,
                        item_index: p[o] as i8,
                        exp: u64_at(p, o + 1),
                        hp: (param & 0xFFFF) as u16,
                        fp: ((param >> 16) & 0xFFFF) as u16,
                        cs_method: p[o + 13],
                        expire_t: u32_at(p, o + 14),
                    });
                }
                Some(AnimusEvent::Downloaded { charms })
            }
            18 if p.len() >= 19 => Some(AnimusEvent::WorldSpawned {
                obj_index: u16_at(p, 0),
                rec_index: u16_at(p, 2),
                serial: u32_at(p, 4),
                pos: [i16_at(p, 8), i16_at(p, 10), i16_at(p, 12)],
                level: p[14],
                master_serial: u32_at(p, 15),
            }),
            26 if p.len() >= 7 => Some(AnimusEvent::WorldGone {
                serial: u32_at(p, 2),
                destroy_code: p[6],
            }),
            _ => None,
        }
    }

    pub fn event(&mut self, sub: u8, p: &[u8], _items: &mut ItemBook) -> (Vec<AnimusEvent>, bool) {
        match sub {
            2 if p.len() >= 19 => (
                vec![AnimusEvent::RecallResult {
                    ret: p[0],
                    serial: u32_at(p, 1),
                    hp: u16_at(p, 5),
                    fp: u16_at(p, 7),
                    exp: u64_at(p, 9),
                    left_fp: u16_at(p, 17),
                }],
                false,
            ),
            4 if p.len() >= 4 => (
                vec![AnimusEvent::ReturnResult {
                    ret: p[0],
                    item_serial: u16_at(p, 1),
                    return_type: p[3],
                }],
                false,
            ),
            6 if !p.is_empty() => (vec![AnimusEvent::CommandInform { state_code: p[0] }], false),
            8 if !p.is_empty() => (vec![AnimusEvent::TargetResult { ret: p[0] }], false),
            9 if p.len() >= 4 => (
                vec![AnimusEvent::HpInform {
                    item_serial: u16_at(p, 0),
                    hp: u16_at(p, 2),
                }],
                false,
            ),
            10 if p.len() >= 4 => (
                vec![AnimusEvent::FpInform {
                    item_serial: u16_at(p, 0),
                    fp: u16_at(p, 2),
                }],
                false,
            ),
            11 if p.len() >= 10 => (
                vec![AnimusEvent::ExpInform {
                    item_serial: u16_at(p, 0),
                    exp: u64_at(p, 2),
                }],
                false,
            ),
            _ => (Vec::new(), false),
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use serde_json::json;

    #[test]
    fn animus_requests_and_events_match_wire_spec() {
        let mut an = Animus;
        let mut items = ItemBook::default();

        let rec = an
            .request(&json!({"op": "recall", "item_serial": 10, "client_hp": 500, "client_fp": 200}), &items)
            .unwrap();
        assert_eq!((rec.msg_type, rec.sub_type, rec.payload.len()), (22, 1, 8));
        assert_eq!(u32_at(&rec.payload, 0), 10);

        let cmd = an.request(&json!({"op": "command", "code": 1}), &items).unwrap();
        assert_eq!((cmd.msg_type, cmd.sub_type, cmd.payload), (22, 5, vec![1]));

        let mut rr = vec![0u8; 19];
        rr[0] = 0;
        rr[1..5].copy_from_slice(&77u32.to_le_bytes());
        rr[5..7].copy_from_slice(&800u16.to_le_bytes());
        rr[7..9].copy_from_slice(&300u16.to_le_bytes());
        rr[9..17].copy_from_slice(&9999u64.to_le_bytes());
        rr[17..19].copy_from_slice(&450u16.to_le_bytes());
        let (evs, _) = an.event(2, &rr, &mut items);
        assert_eq!(
            evs[0],
            AnimusEvent::RecallResult {
                ret: 0,
                serial: 77,
                hp: 800,
                fp: 300,
                exp: 9999,
                left_fp: 450,
            }
        );
    }
}
