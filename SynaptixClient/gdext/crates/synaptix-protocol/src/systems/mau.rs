//! Bellato MAU / Unit System `[23, *]` + login download `[3, 14]` + world spawns `[3, 21/29/35]`
//! (server: `zs-sim/src/mau_unit.rs`, `zs-protocol/src/summon_wire.rs`, `init_wire.rs`).

use crate::frame::WireMessage;
use crate::items::ItemBook;
use crate::packets::msg_type;
use serde::{Deserialize, Serialize};
use serde_json::Value;

pub const NAME: &str = "mau";
pub const MSG_TYPE: u8 = msg_type::UNIT;
pub const MAX_UNIT_SLOTS: usize = 4;
pub const MAX_UNIT_PARTS: usize = 6;
pub const MAX_UNIT_SPARE_PACKS: usize = 8;

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub struct TuningPart {
    pub part_code: u8,
    pub part_index: u8,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub struct PackFillItem {
    pub spare_index: u8,
    pub bullet_index: u16,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[serde(tag = "op", rename_all = "snake_case")]
pub enum MauRequest {
    BuyFrame {
        frame_code: u8,
        #[serde(default)]
        use_npc_link: bool,
    },
    SellFrame {
        slot: u8,
        #[serde(default)]
        use_npc_link: bool,
    },
    TuneParts {
        slot: u8,
        #[serde(default)]
        use_npc_link: bool,
        parts: Vec<TuningPart>,
    },
    /// `[23, 7]`: `price_only = true` queries repair cost (`bUnitRepairOut = 1`), `false` performs repair.
    RepairFrame {
        slot: u8,
        #[serde(default)]
        price_only: bool,
        #[serde(default)]
        use_npc_link: bool,
    },
    FillBullet {
        slot: u8,
        bullet_indices: [u16; 2],
        #[serde(default)]
        use_npc_link: bool,
    },
    FillPack {
        slot: u8,
        #[serde(default)]
        use_npc_link: bool,
        packs: Vec<PackFillItem>,
    },
    Deliver {
        slot: u8,
        store_index: u32,
        pos: [i16; 3],
        #[serde(default)]
        use_npc_link: bool,
    },
    Return,
    Take,
    Leave {
        pos: [i16; 3],
    },
    ReplaceBullet {
        slot: u8,
        pack_index: u8,
        bullet_part: u8,
    },
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub struct MauSlot {
    pub slot: u8,
    pub frame: u8,
    pub gauge: u32,
    pub parts: [u8; MAX_UNIT_PARTS],
    pub bullets: [u32; 2],
    pub spares: [u32; MAX_UNIT_SPARE_PACKS],
    pub pulling_fee: i32,
    pub cut_time: u32,
    pub booster: u16,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub enum MauEvent {
    Downloaded {
        units: Vec<MauSlot>,
    },
    BuyResult {
        ret: u8,
        frame_code: u8,
        slot: u8,
        key_index: u8,
        key_serial: u16,
        left_dalant: u32,
        left_gold: u32,
    },
    SellResult {
        ret: u8,
        slot: u8,
        key_serial: u16,
        left_dalant: u32,
        left_gold: u32,
    },
    TuneResult {
        ret: u8,
        slot: u8,
        parts: [u8; MAX_UNIT_PARTS],
        bullets: [u32; 2],
        left_dalant: u32,
        left_gold: u32,
    },
    RepairResult {
        ret: u8,
        slot: u8,
        new_gauge: u32,
        consumed_dalant: u32,
        left_dalant: u32,
    },
    BulletFillResult {
        ret: u8,
        slot: u8,
        bullet_indices: [u16; 2],
        left_dalant: u32,
    },
    PackFillResult {
        ret: u8,
        slot: u8,
        left_dalant: u32,
        packs: Vec<PackFillItem>,
    },
    DeliveryResult {
        ret: u8,
        slot: u8,
        trans_dist_code: u8,
        parking_serial: u32,
        pay_dalant: u32,
        left_dalant: u32,
    },
    ReturnResult {
        ret: u8,
        pay_dalant: u32,
        left_dalant: u32,
    },
    TakeResult {
        ret: u8,
    },
    LeaveResult {
        ret: u8,
    },
    BulletReplaceResult {
        ret: u8,
    },
    Destroyed {
        slot: u8,
    },
    ParkingSpawned {
        obj_index: u16,
        obj_serial: u32,
        frame: u8,
        owner_serial: u32,
        pos: [i16; 3],
    },
    ParkingGone {
        obj_serial: u32,
        destroy_code: u8,
    },
    RideChanged {
        player_serial: u32,
        mounted: bool,
        unit_serial: u32,
        pos: [i16; 3],
    },
}

#[derive(Debug, Default)]
pub struct Mau;

fn u16_at(p: &[u8], o: usize) -> u16 {
    u16::from_le_bytes([p[o], p[o + 1]])
}
fn i16_at(p: &[u8], o: usize) -> i16 {
    i16::from_le_bytes([p[o], p[o + 1]])
}
fn u32_at(p: &[u8], o: usize) -> u32 {
    u32::from_le_bytes([p[o], p[o + 1], p[o + 2], p[o + 3]])
}
fn i32_at(p: &[u8], o: usize) -> i32 {
    i32::from_le_bytes([p[o], p[o + 1], p[o + 2], p[o + 3]])
}
fn push_i16_3(out: &mut Vec<u8>, pos: [i16; 3]) {
    for c in pos {
        out.extend_from_slice(&c.to_le_bytes());
    }
}

impl Mau {
    pub fn request(&mut self, data: &Value, _items: &ItemBook) -> Option<WireMessage> {
        let req = MauRequest::deserialize(data).ok()?;
        match req {
            MauRequest::BuyFrame {
                frame_code,
                use_npc_link,
            } => {
                let mut p = Vec::with_capacity(5);
                p.push(frame_code);
                p.extend_from_slice(&i32::from(use_npc_link).to_le_bytes());
                Some(WireMessage {
                    msg_type: MSG_TYPE,
                    sub_type: 1,
                    payload: p,
                })
            }
            MauRequest::SellFrame { slot, use_npc_link } => {
                let mut p = Vec::with_capacity(5);
                p.push(slot);
                p.extend_from_slice(&i32::from(use_npc_link).to_le_bytes());
                Some(WireMessage {
                    msg_type: MSG_TYPE,
                    sub_type: 3,
                    payload: p,
                })
            }
            MauRequest::TuneParts {
                slot,
                use_npc_link,
                parts,
            } => {
                let n = parts.len().min(MAX_UNIT_PARTS);
                let mut p = Vec::with_capacity(6 + n * 2);
                p.push(slot);
                p.push(n as u8);
                p.extend_from_slice(&i32::from(use_npc_link).to_le_bytes());
                for t in parts.iter().take(n) {
                    p.push(t.part_code);
                    p.push(t.part_index);
                }
                Some(WireMessage {
                    msg_type: MSG_TYPE,
                    sub_type: 5,
                    payload: p,
                })
            }
            MauRequest::RepairFrame {
                slot,
                price_only,
                use_npc_link,
            } => {
                let mut p = Vec::with_capacity(9);
                p.push(slot);
                p.extend_from_slice(&i32::from(use_npc_link).to_le_bytes());
                p.extend_from_slice(&i32::from(price_only).to_le_bytes());
                Some(WireMessage {
                    msg_type: MSG_TYPE,
                    sub_type: 7,
                    payload: p,
                })
            }
            MauRequest::FillBullet {
                slot,
                bullet_indices,
                use_npc_link,
            } => {
                let mut p = Vec::with_capacity(9);
                p.push(slot);
                p.extend_from_slice(&i32::from(use_npc_link).to_le_bytes());
                p.extend_from_slice(&bullet_indices[0].to_le_bytes());
                p.extend_from_slice(&bullet_indices[1].to_le_bytes());
                Some(WireMessage {
                    msg_type: MSG_TYPE,
                    sub_type: 9,
                    payload: p,
                })
            }
            MauRequest::FillPack {
                slot,
                use_npc_link,
                packs,
            } => {
                let n = packs.len().min(MAX_UNIT_SPARE_PACKS);
                let mut p = Vec::with_capacity(6 + n * 3);
                p.push(slot);
                p.push(n as u8);
                p.extend_from_slice(&i32::from(use_npc_link).to_le_bytes());
                for item in packs.iter().take(n) {
                    p.push(item.spare_index);
                    p.extend_from_slice(&item.bullet_index.to_le_bytes());
                }
                Some(WireMessage {
                    msg_type: MSG_TYPE,
                    sub_type: 11,
                    payload: p,
                })
            }
            MauRequest::Deliver {
                slot,
                store_index,
                pos,
                use_npc_link,
            } => {
                let mut p = Vec::with_capacity(15);
                p.push(slot);
                p.extend_from_slice(&store_index.to_le_bytes());
                push_i16_3(&mut p, pos);
                p.extend_from_slice(&i32::from(use_npc_link).to_le_bytes());
                Some(WireMessage {
                    msg_type: MSG_TYPE,
                    sub_type: 13,
                    payload: p,
                })
            }
            MauRequest::Return => Some(WireMessage {
                msg_type: MSG_TYPE,
                sub_type: 15,
                payload: Vec::new(),
            }),
            MauRequest::Take => Some(WireMessage {
                msg_type: MSG_TYPE,
                sub_type: 17,
                payload: Vec::new(),
            }),
            MauRequest::Leave { pos } => {
                let mut p = Vec::with_capacity(6);
                push_i16_3(&mut p, pos);
                Some(WireMessage {
                    msg_type: MSG_TYPE,
                    sub_type: 19,
                    payload: p,
                })
            }
            MauRequest::ReplaceBullet {
                slot,
                pack_index,
                bullet_part,
            } => Some(WireMessage {
                msg_type: MSG_TYPE,
                sub_type: 23,
                payload: vec![slot, pack_index, bullet_part],
            }),
        }
    }

    /// Login `[3, 14]` download & world parking unit / ride events `[3, 21/29/35]`.
    pub fn init_event(&mut self, sub: u8, p: &[u8]) -> Option<MauEvent> {
        match sub {
            14 if !p.is_empty() => {
                let count = usize::from(p[0]).min(MAX_UNIT_SLOTS);
                let mut units = Vec::with_capacity(count);
                for i in 0..count {
                    let o = 1 + i * 63;
                    if o + 63 > p.len() {
                        break;
                    }
                    let slot = p[o];
                    let b = &p[o + 1..o + 63];
                    let mut parts = [0xFFu8; MAX_UNIT_PARTS];
                    parts.copy_from_slice(&b[6..12]);
                    let mut spares = [0u32; MAX_UNIT_SPARE_PACKS];
                    for (k, s) in spares.iter_mut().enumerate() {
                        *s = u32_at(b, 20 + k * 4);
                    }
                    units.push(MauSlot {
                        slot,
                        frame: b[1],
                        gauge: u32_at(b, 2),
                        parts,
                        bullets: [u32_at(b, 12), u32_at(b, 16)],
                        spares,
                        pulling_fee: i32_at(b, 52),
                        cut_time: u32_at(b, 56),
                        booster: u16_at(b, 60),
                    });
                }
                Some(MauEvent::Downloaded { units })
            }
            21 if p.len() >= 25 => Some(MauEvent::ParkingSpawned {
                obj_index: u16_at(p, 0),
                obj_serial: u32_at(p, 2),
                frame: p[7],
                owner_serial: u32_at(p, 14),
                pos: [i16_at(p, 18), i16_at(p, 20), i16_at(p, 22)],
            }),
            29 if p.len() >= 7 => Some(MauEvent::ParkingGone {
                obj_serial: u32_at(p, 2),
                destroy_code: p[6],
            }),
            35 if p.len() >= 19 => Some(MauEvent::RideChanged {
                player_serial: u32_at(p, 2),
                mounted: p[8] != 0,
                unit_serial: u32_at(p, 9),
                pos: [i16_at(p, 13), i16_at(p, 15), i16_at(p, 17)],
            }),
            _ => None,
        }
    }

    pub fn event(&mut self, sub: u8, p: &[u8], _items: &mut ItemBook) -> (Vec<MauEvent>, bool) {
        match sub {
            2 if p.len() >= 62 => (
                vec![MauEvent::BuyResult {
                    ret: p[0],
                    frame_code: p[1],
                    slot: p[2],
                    key_index: p[3],
                    key_serial: u16_at(p, 4),
                    left_dalant: u32_at(p, 6),
                    left_gold: u32_at(p, 10),
                }],
                false,
            ),
            4 if p.len() >= 64 => (
                vec![MauEvent::SellResult {
                    ret: p[0],
                    slot: p[1],
                    key_serial: u16_at(p, 2),
                    left_dalant: u32_at(p, 36),
                    left_gold: u32_at(p, 40),
                }],
                false,
            ),
            6 if p.len() >= 72 => {
                let mut parts = [0xFFu8; MAX_UNIT_PARTS];
                parts.copy_from_slice(&p[2..8]);
                (
                    vec![MauEvent::TuneResult {
                        ret: p[0],
                        slot: p[1],
                        parts,
                        bullets: [u32_at(p, 8), u32_at(p, 12)],
                        left_dalant: u32_at(p, 44),
                        left_gold: u32_at(p, 48),
                    }],
                    false,
                )
            }
            8 if p.len() >= 14 => (
                vec![MauEvent::RepairResult {
                    ret: p[0],
                    slot: p[1],
                    new_gauge: u32_at(p, 2),
                    consumed_dalant: u32_at(p, 6),
                    left_dalant: u32_at(p, 10),
                }],
                false,
            ),
            10 if p.len() >= 62 => (
                vec![MauEvent::BulletFillResult {
                    ret: p[0],
                    slot: p[1],
                    bullet_indices: [u16_at(p, 2), u16_at(p, 4)],
                    left_dalant: u32_at(p, 34),
                }],
                false,
            ),
            12 if p.len() >= 59 => {
                let count = usize::from(p[58]).min(MAX_UNIT_SPARE_PACKS);
                let mut packs = Vec::with_capacity(count);
                for i in 0..count {
                    let o = 59 + i * 3;
                    if o + 3 > p.len() {
                        break;
                    }
                    packs.push(PackFillItem {
                        spare_index: p[o],
                        bullet_index: u16_at(p, o + 1),
                    });
                }
                (
                    vec![MauEvent::PackFillResult {
                        ret: p[0],
                        slot: p[1],
                        left_dalant: u32_at(p, 30),
                        packs,
                    }],
                    false,
                )
            }
            14 if p.len() >= 15 => (
                vec![MauEvent::DeliveryResult {
                    ret: p[0],
                    slot: p[1],
                    trans_dist_code: p[2],
                    parking_serial: u32_at(p, 3),
                    pay_dalant: u32_at(p, 7),
                    left_dalant: u32_at(p, 11),
                }],
                false,
            ),
            16 if p.len() >= 9 => (
                vec![MauEvent::ReturnResult {
                    ret: p[0],
                    pay_dalant: u32_at(p, 1),
                    left_dalant: u32_at(p, 5),
                }],
                false,
            ),
            18 if !p.is_empty() => (vec![MauEvent::TakeResult { ret: p[0] }], false),
            20 if !p.is_empty() => (vec![MauEvent::LeaveResult { ret: p[0] }], false),
            24 if !p.is_empty() => (vec![MauEvent::BulletReplaceResult { ret: p[0] }], false),
            26 if !p.is_empty() => (vec![MauEvent::Destroyed { slot: p[0] }], false),
            _ => (Vec::new(), false),
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use serde_json::json;

    #[test]
    fn mau_repair_and_lifecycle_wire_layouts_match_server() {
        let mut mau = Mau;
        let mut items = ItemBook::default();

        let rep = mau
            .request(&json!({"op": "repair_frame", "slot": 0, "price_only": true}), &items)
            .unwrap();
        assert_eq!((rep.msg_type, rep.sub_type, rep.payload.len()), (23, 7, 9));
        assert_eq!(rep.payload[0], 0);
        assert_eq!(i32_at(&rep.payload, 5), 1);

        let buy = mau.request(&json!({"op": "buy_frame", "frame_code": 1}), &items).unwrap();
        assert_eq!((buy.msg_type, buy.sub_type, buy.payload.len()), (23, 1, 5));

        let mut res = vec![0u8; 14];
        res[0] = 0;
        res[1] = 0;
        res[2..6].copy_from_slice(&50000u32.to_le_bytes());
        res[6..10].copy_from_slice(&1200u32.to_le_bytes());
        res[10..14].copy_from_slice(&98800u32.to_le_bytes());
        let (evs, _) = mau.event(8, &res, &mut items);
        assert_eq!(
            evs[0],
            MauEvent::RepairResult {
                ret: 0,
                slot: 0,
                new_gauge: 50000,
                consumed_dalant: 1200,
                left_dalant: 98800,
            }
        );
    }
}
