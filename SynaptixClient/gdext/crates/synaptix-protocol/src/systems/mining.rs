//! Mining & Ore Processing System `[14, 1..=14, 68, 69]`
//! (server: `zs-sim/src/mining.rs`, `zs-protocol/src/chipwar_wire.rs`).

use crate::frame::WireMessage;
use crate::items::ItemBook;
use crate::packets::msg_type;
use serde::{Deserialize, Serialize};
use serde_json::Value;

pub const NAME: &str = "mining";
pub const MSG_TYPE: u8 = msg_type::MINING;

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[serde(tag = "op", rename_all = "snake_case")]
pub enum MiningRequest {
    Start {
        mine_index: u8,
        ore_index: u8,
        battery_serial: u16,
    },
    Cancel,
    CutOre {
        cutting_house: u8,
        ore_serial: u16,
        process_num: u8,
    },
    OreIntoBag {
        res_index: u16,
        serial: u16,
        amount: u8,
    },
    CuttingComplete {
        npc_race: u8,
    },
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub struct CutResourceEntry {
    pub res_index: u16,
    pub amount: u8,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub enum MiningEvent {
    StartResult {
        err: u8,
    },
    CancelResult {
        code: i8,
    },
    Complete {
        err: u8,
        equip_left_dur: u16,
        battery_left_dur: u16,
        ore_index: u8,
        ore_serial: u16,
        ore_dur: u8,
    },
    CutResult {
        err: u8,
        left_num: u8,
        left_dalant: u32,
        consumed_dalant: u32,
        resources: Vec<CutResourceEntry>,
    },
    OreIntoBagResult {
        err: u8,
        new_serial: u16,
        cs_method: u8,
        expire_t: u32,
    },
    CuttingCompleteResult {
        left_gold: u32,
        ret: u8,
    },
    RemainOreRate {
        percent: u8,
    },
    TransferCount {
        count: u8,
    },
}

#[derive(Debug, Default)]
pub struct Mining;

fn u16_at(p: &[u8], o: usize) -> u16 {
    u16::from_le_bytes([p[o], p[o + 1]])
}
fn u32_at(p: &[u8], o: usize) -> u32 {
    u32::from_le_bytes([p[o], p[o + 1], p[o + 2], p[o + 3]])
}

impl Mining {
    pub fn request(&mut self, data: &Value, _items: &ItemBook) -> Option<WireMessage> {
        let req = MiningRequest::deserialize(data).ok()?;
        match req {
            MiningRequest::Start {
                mine_index,
                ore_index,
                battery_serial,
            } => {
                let mut p = Vec::with_capacity(4);
                p.push(mine_index);
                p.push(ore_index);
                p.extend_from_slice(&battery_serial.to_le_bytes());
                Some(WireMessage {
                    msg_type: MSG_TYPE,
                    sub_type: 1,
                    payload: p,
                })
            }
            MiningRequest::Cancel => Some(WireMessage {
                msg_type: MSG_TYPE,
                sub_type: 3,
                payload: vec![0u8],
            }),
            MiningRequest::CutOre {
                cutting_house,
                ore_serial,
                process_num,
            } => {
                let mut p = Vec::with_capacity(4);
                p.push(cutting_house);
                p.extend_from_slice(&ore_serial.to_le_bytes());
                p.push(process_num);
                Some(WireMessage {
                    msg_type: MSG_TYPE,
                    sub_type: 9,
                    payload: p,
                })
            }
            MiningRequest::OreIntoBag {
                res_index,
                serial,
                amount,
            } => {
                let mut p = Vec::with_capacity(5);
                p.extend_from_slice(&res_index.to_le_bytes());
                p.extend_from_slice(&serial.to_le_bytes());
                p.push(amount);
                Some(WireMessage {
                    msg_type: MSG_TYPE,
                    sub_type: 11,
                    payload: p,
                })
            }
            MiningRequest::CuttingComplete { npc_race } => Some(WireMessage {
                msg_type: MSG_TYPE,
                sub_type: 13,
                payload: vec![npc_race],
            }),
        }
    }

    pub fn event(&mut self, sub: u8, p: &[u8], _items: &mut ItemBook) -> (Vec<MiningEvent>, bool) {
        match sub {
            2 if !p.is_empty() => (vec![MiningEvent::StartResult { err: p[0] }], false),
            4 if !p.is_empty() => (vec![MiningEvent::CancelResult { code: p[0] as i8 }], false),
            6 if p.len() >= 9 => (
                vec![MiningEvent::Complete {
                    err: p[0],
                    equip_left_dur: u16_at(p, 1),
                    battery_left_dur: u16_at(p, 3),
                    ore_index: p[5],
                    ore_serial: u16_at(p, 6),
                    ore_dur: p[8],
                }],
                false,
            ),
            10 if p.len() >= 11 => {
                let count = usize::from(p[10]).min(100);
                let mut resources = Vec::with_capacity(count);
                for i in 0..count {
                    let o = 11 + i * 3;
                    if o + 3 > p.len() {
                        break;
                    }
                    resources.push(CutResourceEntry {
                        res_index: u16_at(p, o),
                        amount: p[o + 2],
                    });
                }
                (
                    vec![MiningEvent::CutResult {
                        err: p[0],
                        left_num: p[1],
                        left_dalant: u32_at(p, 2),
                        consumed_dalant: u32_at(p, 6),
                        resources,
                    }],
                    false,
                )
            }
            12 if p.len() >= 8 => (
                vec![MiningEvent::OreIntoBagResult {
                    err: p[0],
                    new_serial: u16_at(p, 1),
                    cs_method: p[3],
                    expire_t: u32_at(p, 4),
                }],
                false,
            ),
            14 if p.len() >= 5 => (
                vec![MiningEvent::CuttingCompleteResult {
                    left_gold: u32_at(p, 0),
                    ret: p[4],
                }],
                false,
            ),
            68 if !p.is_empty() => (vec![MiningEvent::RemainOreRate { percent: p[0] }], false),
            69 if !p.is_empty() => (vec![MiningEvent::TransferCount { count: p[0] }], false),
            _ => (Vec::new(), false),
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use serde_json::json;

    #[test]
    fn mining_requests_and_events_match_wire_spec() {
        let mut m = Mining;
        let mut items = ItemBook::default();

        let st = m
            .request(&json!({"op": "start", "mine_index": 0, "ore_index": 2, "battery_serial": 15}), &items)
            .unwrap();
        assert_eq!((st.msg_type, st.sub_type, st.payload), (14, 1, vec![0, 2, 15, 0]));

        let cut = m
            .request(&json!({"op": "cut_ore", "cutting_house": 0, "ore_serial": 22, "process_num": 5}), &items)
            .unwrap();
        assert_eq!((cut.msg_type, cut.sub_type, cut.payload), (14, 9, vec![0, 22, 0, 5]));

        let mut cr = vec![0u8; 11 + 3];
        cr[0] = 0;
        cr[1] = 4;
        cr[2..6].copy_from_slice(&49000u32.to_le_bytes());
        cr[6..10].copy_from_slice(&1000u32.to_le_bytes());
        cr[10] = 1;
        cr[11..13].copy_from_slice(&20u16.to_le_bytes());
        cr[13] = 2;
        let (evs, _) = m.event(10, &cr, &mut items);
        assert!(matches!(&evs[0], MiningEvent::CutResult { err: 0, left_num: 4, resources, .. } if resources.len() == 1 && resources[0].res_index == 20));
    }
}
