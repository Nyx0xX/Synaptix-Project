//! Post / Mail System `[58, 1..=15]` (server: `zs-sim/src/post.rs`, `zs-protocol/src/economy_social_wire.rs`).
//!
//! Strictly server-authoritative:
//! - Each character has a 50-slot mailbox (`0..=49`). Mail carries one optional bag item and Gold
//!   (`POST_SEND_FEE_GOLD = 5` Gold; there is no Dalant in 4.15 mail packets).
//! - Sending (`[58, 1]` -> `[58, 2]`) caches the pending bag item attachment so `ItemBook.bag` is
//!   updated ONLY when `[58, 2]` returns `err == 0`.

use crate::frame::WireMessage;
use crate::items::{ItemBook, STORAGE_BAG};
use crate::packets::msg_type;
use serde::{Deserialize, Serialize};
use serde_json::Value;

pub const NAME: &str = "post";
pub const MSG_TYPE: u8 = msg_type::POST;
pub const MAX_POST_STORAGE: usize = 50;
pub const POST_SEND_FEE_GOLD: u32 = 5;
pub const MAX_NAME_LEN: usize = 17;
pub const MAX_TITLE_LEN: usize = 21;
pub const MAX_CONTENT_LEN: usize = 201;

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
#[serde(tag = "op", rename_all = "snake_case")]
pub enum PostRequest {
    Send {
        receiver: String,
        title: String,
        content: String,
        #[serde(default)]
        storage: u8,
        #[serde(default = "no_item_serial")]
        item_serial: u16,
        #[serde(default)]
        amount: u8,
        #[serde(default)]
        gold: u32,
    },
    List,
    Read {
        place: u32,
    },
    Claim {
        place: u32,
    },
    Delete {
        place: u32,
    },
    ReturnConfirm {
        serial: u32,
    },
}

fn no_item_serial() -> u16 {
    0xFFFF
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub struct PostItemPart {
    pub table_code: u8,
    pub item_index: u16,
    pub amount: u64,
    pub upgrade: u32,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub enum PostEvent {
    SendReply {
        err: u8,
        gold: u32,
    },
    Delivery {
        index: u8,
        place: u32,
        sender: String,
        title: String,
        has_item: bool,
        has_gold: bool,
        state: u8,
    },
    Content {
        err: u8,
        place: u32,
        content: String,
        item: Option<PostItemPart>,
        gold: u32,
    },
    ClaimResult {
        err: u8,
    },
    DeleteResult {
        place: u32,
        err: u8,
    },
    ReturnConfirmResult {
        err: u8,
        serial: u32,
    },
}

#[derive(Debug, Clone, Copy)]
struct PendingSend {
    storage: u8,
    item_serial: u16,
    amount: u8,
}

#[derive(Debug, Default)]
pub struct Post {
    pending_send: Option<PendingSend>,
}

fn u16_at(p: &[u8], o: usize) -> u16 {
    u16::from_le_bytes([p[o], p[o + 1]])
}
fn u32_at(p: &[u8], o: usize) -> u32 {
    u32::from_le_bytes([p[o], p[o + 1], p[o + 2], p[o + 3]])
}
fn u64_at(p: &[u8], o: usize) -> u64 {
    u64::from_le_bytes([p[o], p[o + 1], p[o + 2], p[o + 3], p[o + 4], p[o + 5], p[o + 6], p[o + 7]])
}
fn encode_cstr<const N: usize>(s: &str) -> [u8; N] {
    let mut out = [0u8; N];
    let b = s.as_bytes();
    let n = b.len().min(N.saturating_sub(1));
    out[..n].copy_from_slice(&b[..n]);
    out
}
fn decode_cstr(b: &[u8]) -> String {
    let end = b.iter().position(|&c| c == 0).unwrap_or(b.len());
    String::from_utf8_lossy(&b[..end]).into_owned()
}

impl Post {
    pub fn request(&mut self, data: &Value, _items: &ItemBook) -> Option<WireMessage> {
        let req = PostRequest::deserialize(data).ok()?;
        match req {
            PostRequest::Send {
                receiver,
                title,
                content,
                storage,
                item_serial,
                amount,
                gold,
            } => {
                if receiver.trim().is_empty() {
                    return None;
                }
                let mut payload = Vec::with_capacity(247);
                payload.extend_from_slice(&encode_cstr::<MAX_NAME_LEN>(&receiver));
                payload.extend_from_slice(&encode_cstr::<MAX_TITLE_LEN>(&title));
                payload.extend_from_slice(&encode_cstr::<MAX_CONTENT_LEN>(&content));
                payload.push(storage);
                payload.extend_from_slice(&item_serial.to_le_bytes());
                payload.push(amount);
                payload.extend_from_slice(&gold.to_le_bytes());
                self.pending_send = if item_serial != 0xFFFF {
                    Some(PendingSend {
                        storage,
                        item_serial,
                        amount,
                    })
                } else {
                    None
                };
                Some(WireMessage {
                    msg_type: MSG_TYPE,
                    sub_type: 1,
                    payload,
                })
            }
            PostRequest::List => Some(WireMessage {
                msg_type: MSG_TYPE,
                sub_type: 3,
                payload: Vec::new(),
            }),
            PostRequest::Read { place } => Some(WireMessage {
                msg_type: MSG_TYPE,
                sub_type: 5,
                payload: place.to_le_bytes().to_vec(),
            }),
            PostRequest::Claim { place } => Some(WireMessage {
                msg_type: MSG_TYPE,
                sub_type: 9,
                payload: place.to_le_bytes().to_vec(),
            }),
            PostRequest::Delete { place } => Some(WireMessage {
                msg_type: MSG_TYPE,
                sub_type: 11,
                payload: place.to_le_bytes().to_vec(),
            }),
            PostRequest::ReturnConfirm { serial } => Some(WireMessage {
                msg_type: MSG_TYPE,
                sub_type: 14,
                payload: serial.to_le_bytes().to_vec(),
            }),
        }
    }

    pub fn event(&mut self, sub: u8, p: &[u8], items: &mut ItemBook) -> (Vec<PostEvent>, bool) {
        match sub {
            // [58, 2] _post_send_reply_zocl (5B)
            2 if p.len() >= 5 => {
                let err = p[0];
                let gold = u32_at(p, 1);
                let pending = self.pending_send.take();
                let mut bag_changed = false;
                if err == 0 {
                    if let Some(ps) = pending {
                        if ps.storage == STORAGE_BAG {
                            if let Some(bi) = items.bag.iter().find(|i| i.serial == ps.item_serial).copied() {
                                let stack = bi.table_code > 7 && ps.amount > 0 && u64::from(ps.amount) < bi.amount;
                                let give_amt = if ps.amount == 0 { bi.amount } else { u64::from(ps.amount) };
                                items.give(STORAGE_BAG, ps.item_serial, give_amt, stack);
                                bag_changed = true;
                            }
                        }
                    }
                }
                (vec![PostEvent::SendReply { err, gold }], bag_changed)
            }
            // [58, 4] _post_delivery_zocl (46B)
            4 if p.len() >= 46 => (
                vec![PostEvent::Delivery {
                    index: p[0],
                    place: u32_at(p, 1),
                    sender: decode_cstr(&p[5..22]),
                    title: decode_cstr(&p[22..43]),
                    has_item: p[43] != 0,
                    has_gold: p[44] != 0,
                    state: p[45],
                }],
                false,
            ),
            // [58, 6] _post_content_zocl (225B)
            6 if p.len() >= 225 => {
                let table_code = p[206];
                let item_index = u16_at(p, 207);
                let item = if table_code != 0xFF && item_index != 0xFFFF {
                    Some(PostItemPart {
                        table_code,
                        item_index,
                        amount: u64_at(p, 209),
                        upgrade: u32_at(p, 217),
                    })
                } else {
                    None
                };
                (
                    vec![PostEvent::Content {
                        err: p[0],
                        place: u32_at(p, 1),
                        content: decode_cstr(&p[5..206]),
                        item,
                        gold: u32_at(p, 221),
                    }],
                    false,
                )
            }
            // [58, 10] _post_item_gold_zocl (1B)
            10 if !p.is_empty() => (vec![PostEvent::ClaimResult { err: p[0] }], false),
            // [58, 12] _post_delete_zocl (5B: dwPostSerial@0, byErrCode@4)
            12 if p.len() >= 5 => (
                vec![PostEvent::DeleteResult {
                    place: u32_at(p, 0),
                    err: p[4],
                }],
                false,
            ),
            // [58, 15] _post_return_confirm_zocl (5B: byErrCode@0, dwPostSerial@1)
            15 if p.len() >= 5 => (
                vec![PostEvent::ReturnConfirmResult {
                    err: p[0],
                    serial: u32_at(p, 1),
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
    fn post_requests_and_replies_match_server_wire_layouts() {
        let mut post = Post::default();
        let mut items = ItemBook::default();
        items.receive(42, 6, 55, 1, 0x0FFF_FFFF);

        let send = post
            .request(
                &json!({"op": "send", "receiver": "Testtwo", "title": "Hello", "content": "Enjoy", "storage": 0, "item_serial": 42, "amount": 1, "gold": 10}),
                &items,
            )
            .unwrap();
        assert_eq!((send.msg_type, send.sub_type, send.payload.len()), (58, 1, 247));
        assert_eq!(&send.payload[0..8], b"Testtwo\0");
        assert_eq!(u16_at(&send.payload, 240), 42);
        assert_eq!(u32_at(&send.payload, 243), 10);

        // [58, 2] ok removes item 42 from bag
        let reply_ok = [0u8, 85, 0, 0, 0];
        let (evs, changed) = post.event(2, &reply_ok, &mut items);
        assert!(changed);
        assert_eq!(evs[0], PostEvent::SendReply { err: 0, gold: 85 });
        assert!(items.bag.iter().all(|i| i.serial != 42));

        // [58, 4] delivery row (46B)
        let mut del = vec![0u8; 46];
        del[0] = 0;
        del[1..5].copy_from_slice(&3u32.to_le_bytes());
        del[5..12].copy_from_slice(b"Testone");
        del[22..27].copy_from_slice(b"Hello");
        del[43] = 1;
        del[44] = 1;
        del[45] = 0;
        let (evs, _) = post.event(4, &del, &mut items);
        assert!(matches!(&evs[0], PostEvent::Delivery { place: 3, sender, title, has_item: true, has_gold: true, .. } if sender == "Testone" && title == "Hello"));

        // [58, 12] delete (serial first, err second!)
        let del_res = [3u8, 0, 0, 0, 0];
        let (evs, _) = post.event(12, &del_res, &mut items);
        assert_eq!(evs[0], PostEvent::DeleteResult { place: 3, err: 0 });
    }
}
