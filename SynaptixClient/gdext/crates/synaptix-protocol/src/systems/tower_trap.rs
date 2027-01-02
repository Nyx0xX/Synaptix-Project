//! Guard Towers & Stealth Traps `[17, 18..=23 | 27..=29 | 38..=39 | 231]` + world spawns `[3, 19/27/208/213]`
//! (server: `zs-sim/src/tower_trap.rs`, `zs-protocol/src/summon_wire.rs`).

use crate::frame::WireMessage;
use crate::items::ItemBook;
use serde::{Deserialize, Serialize};
use serde_json::Value;

pub const NAME: &str = "tower_trap";
pub const MSG_TYPE: u8 = 17;

pub fn handles(sub: u8) -> bool {
    matches!(sub, 19 | 21 | 22 | 23 | 28 | 29 | 39 | 231)
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub struct TowerMaterial {
    pub item_serial: u16,
    pub slot_index: u8,
    pub amount: u8,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[serde(tag = "op", rename_all = "snake_case")]
pub enum TowerTrapRequest {
    MakeTower {
        skill_index: u16,
        pos: [i16; 3],
        tower_item_serial: u16,
        #[serde(default = "no_consume")]
        consume_serials: [u16; 3],
        #[serde(default)]
        materials: Vec<TowerMaterial>,
    },
    BackTower {
        tower_obj_serial: u32,
    },
    MakeTrap {
        skill_index: u16,
        pos: [i16; 3],
        trap_item_serial: u16,
        #[serde(default = "no_consume")]
        consume_serials: [u16; 3],
    },
    BackTrap {
        trap_obj_serial: u32,
        #[serde(default = "no_u16")]
        add_serial: u16,
    },
}

fn no_consume() -> [u16; 3] {
    [0xFFFF; 3]
}
fn no_u16() -> u16 {
    0xFFFF
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub enum TowerTrapEvent {
    MakeTowerResult {
        err: u8,
        tower_serial: u32,
        left_fp: u16,
    },
    BackTowerResult {
        err: u8,
        item_serial: u16,
        left_hp: u16,
    },
    TowerHp {
        item_serial: u16,
        left_hp: u16,
    },
    TowerComplete {
        tower_serial: u32,
        master_serial: u32,
    },
    MakeTrapResult {
        err: u8,
        trap_serial: u32,
        left_fp: u16,
    },
    TrapCount {
        count: u8,
    },
    BackTrapResult {
        err: u8,
    },
    TrapComplete {
        trap_serial: u32,
    },
    TowerSpawned {
        obj_index: u16,
        rec_index: u16,
        serial: u32,
        pos: [i16; 3],
        master_serial: u32,
    },
    TowerGone {
        serial: u32,
        destroy_code: u8,
        master_serial: u32,
    },
    TrapSpawned {
        rec_index: u16,
        obj_index: u16,
        serial: u32,
        pos: [i16; 3],
        master_serial: u32,
        race_code: u8,
    },
    TrapGone {
        serial: u32,
        destroy_code: u8,
    },
}

#[derive(Debug, Default)]
pub struct TowerTrap;

fn u16_at(p: &[u8], o: usize) -> u16 {
    u16::from_le_bytes([p[o], p[o + 1]])
}
fn i16_at(p: &[u8], o: usize) -> i16 {
    i16::from_le_bytes([p[o], p[o + 1]])
}
fn u32_at(p: &[u8], o: usize) -> u32 {
    u32::from_le_bytes([p[o], p[o + 1], p[o + 2], p[o + 3]])
}
fn push_i16_3(out: &mut Vec<u8>, pos: [i16; 3]) {
    for c in pos {
        out.extend_from_slice(&c.to_le_bytes());
    }
}

impl TowerTrap {
    pub fn request(&mut self, data: &Value, _items: &ItemBook) -> Option<WireMessage> {
        let req = TowerTrapRequest::deserialize(data).ok()?;
        match req {
            TowerTrapRequest::MakeTower {
                skill_index,
                pos,
                tower_item_serial,
                consume_serials,
                materials,
            } => {
                let n = materials.len().min(30);
                let mut p = Vec::with_capacity(17 + n * 4);
                p.extend_from_slice(&skill_index.to_le_bytes());
                push_i16_3(&mut p, pos);
                p.extend_from_slice(&tower_item_serial.to_le_bytes());
                for s in consume_serials {
                    p.extend_from_slice(&s.to_le_bytes());
                }
                p.push(n as u8);
                for m in materials.iter().take(n) {
                    p.extend_from_slice(&m.item_serial.to_le_bytes());
                    p.push(m.slot_index);
                    p.push(m.amount);
                }
                Some(WireMessage {
                    msg_type: MSG_TYPE,
                    sub_type: 18,
                    payload: p,
                })
            }
            TowerTrapRequest::BackTower { tower_obj_serial } => Some(WireMessage {
                msg_type: MSG_TYPE,
                sub_type: 20,
                payload: tower_obj_serial.to_le_bytes().to_vec(),
            }),
            TowerTrapRequest::MakeTrap {
                skill_index,
                pos,
                trap_item_serial,
                consume_serials,
            } => {
                let mut p = Vec::with_capacity(16);
                p.extend_from_slice(&skill_index.to_le_bytes());
                push_i16_3(&mut p, pos);
                p.extend_from_slice(&trap_item_serial.to_le_bytes());
                for s in consume_serials {
                    p.extend_from_slice(&s.to_le_bytes());
                }
                Some(WireMessage {
                    msg_type: MSG_TYPE,
                    sub_type: 27,
                    payload: p,
                })
            }
            TowerTrapRequest::BackTrap {
                trap_obj_serial,
                add_serial,
            } => {
                let mut p = Vec::with_capacity(6);
                p.extend_from_slice(&trap_obj_serial.to_le_bytes());
                p.extend_from_slice(&add_serial.to_le_bytes());
                Some(WireMessage {
                    msg_type: MSG_TYPE,
                    sub_type: 38,
                    payload: p,
                })
            }
        }
    }

    /// World spawn/destroy events from `MSG_TYPE = 3`: `[3, 19/27]` (tower), `[3, 213/208]` (trap).
    pub fn init_event(&mut self, sub: u8, p: &[u8]) -> Option<TowerTrapEvent> {
        match sub {
            19 if p.len() >= 18 => Some(TowerTrapEvent::TowerSpawned {
                obj_index: u16_at(p, 0),
                rec_index: u16_at(p, 2),
                serial: u32_at(p, 4),
                pos: [i16_at(p, 8), i16_at(p, 10), i16_at(p, 12)],
                master_serial: u32_at(p, 14),
            }),
            27 if p.len() >= 11 => Some(TowerTrapEvent::TowerGone {
                serial: u32_at(p, 2),
                destroy_code: p[6],
                master_serial: u32_at(p, 7),
            }),
            213 if p.len() >= 19 => Some(TowerTrapEvent::TrapSpawned {
                rec_index: u16_at(p, 0),
                obj_index: u16_at(p, 2),
                serial: u32_at(p, 4),
                pos: [i16_at(p, 8), i16_at(p, 10), i16_at(p, 12)],
                master_serial: u32_at(p, 14),
                race_code: p[18],
            }),
            208 if p.len() >= 5 => Some(TowerTrapEvent::TrapGone {
                serial: u32_at(p, 0),
                destroy_code: p[4],
            }),
            _ => None,
        }
    }

    pub fn event(&mut self, sub: u8, p: &[u8], _items: &mut ItemBook) -> (Vec<TowerTrapEvent>, bool) {
        match sub {
            19 if p.len() >= 7 => (
                vec![TowerTrapEvent::MakeTowerResult {
                    err: p[0],
                    tower_serial: u32_at(p, 1),
                    left_fp: u16_at(p, 5),
                }],
                false,
            ),
            21 if p.len() >= 5 => (
                vec![TowerTrapEvent::BackTowerResult {
                    err: p[0],
                    item_serial: u16_at(p, 1),
                    left_hp: u16_at(p, 3),
                }],
                false,
            ),
            22 if p.len() >= 4 => (
                vec![TowerTrapEvent::TowerHp {
                    item_serial: u16_at(p, 0),
                    left_hp: u16_at(p, 2),
                }],
                false,
            ),
            23 if p.len() >= 8 => (
                vec![TowerTrapEvent::TowerComplete {
                    tower_serial: u32_at(p, 0),
                    master_serial: u32_at(p, 4),
                }],
                false,
            ),
            28 if p.len() >= 7 => (
                vec![TowerTrapEvent::MakeTrapResult {
                    err: p[0],
                    trap_serial: u32_at(p, 1),
                    left_fp: u16_at(p, 5),
                }],
                false,
            ),
            29 if !p.is_empty() => (vec![TowerTrapEvent::TrapCount { count: p[0] }], false),
            39 if !p.is_empty() => (vec![TowerTrapEvent::BackTrapResult { err: p[0] }], false),
            231 if p.len() >= 4 => (
                vec![TowerTrapEvent::TrapComplete {
                    trap_serial: u32_at(p, 0),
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
    fn tower_and_trap_requests_match_wire_spec() {
        let mut tt = TowerTrap;
        let items = ItemBook::default();

        let mt = tt
            .request(&json!({"op": "make_tower", "skill_index": 1, "pos": [10, 20, 30], "tower_item_serial": 5}), &items)
            .unwrap();
        assert_eq!((mt.msg_type, mt.sub_type, mt.payload.len()), (17, 18, 17));

        let bt = tt.request(&json!({"op": "back_tower", "tower_obj_serial": 99}), &items).unwrap();
        assert_eq!((bt.msg_type, bt.sub_type, bt.payload.len()), (17, 20, 4));

        let mtr = tt
            .request(&json!({"op": "make_trap", "skill_index": 2, "pos": [1, 2, 3], "trap_item_serial": 7}), &items)
            .unwrap();
        assert_eq!((mtr.msg_type, mtr.sub_type, mtr.payload.len()), (17, 27, 16));

        let btr = tt.request(&json!({"op": "back_trap", "trap_obj_serial": 88}), &items).unwrap();
        assert_eq!((btr.msg_type, btr.sub_type, btr.payload.len()), (17, 38, 6));
    }
}
