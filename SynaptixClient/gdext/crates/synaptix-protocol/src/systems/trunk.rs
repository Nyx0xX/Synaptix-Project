//! Bank / Account Trunk `[34, 1..=26]` (server: `zs-sim/src/trunk.rs`, `zs-protocol/src/item_wire/bank_wire.rs`).
//!
//! Strictly server-authoritative:
//! - `[34, 4]` (`_trunk_download_result_zocl`) parses `ExtList[ext_n]` FIRST (`byClientIndex = 100..=139`,
//!   `storage = 7`), then `List[list_n]` (`byClientIndex = 0..=99`, `storage = 5`), preserving `ext_pack_num`,
//!   `byRace`, `byCsMethod`, and `dwT`.
//! - Move (`[34, 14]`), Swap (`[34, 15]`), Merge (`[34, 16]`), and Division (`[34, 10/12]`) preserve item
//!   serials verbatim and only mutate `ItemBook` + `Trunk.items` when `[34, 17]` / `[34, 11/13]` succeeds.
//! - Passwords and hint answers are redacted in `Debug` output so secrets never reach logs.

use std::fmt;

use crate::frame::WireMessage;
use crate::items::{ItemBook, STORAGE_BAG};
use crate::packets::msg_type;
use serde::{Deserialize, Serialize};
use serde_json::Value;

pub const NAME: &str = "trunk";
pub const MSG_TYPE: u8 = msg_type::TRUNK;
pub const STORAGE_TRUNK: u8 = 5;
pub const STORAGE_EXT_TRUNK: u8 = 7;
pub const MAX_MAIN_SLOTS: usize = 100;
pub const MAX_EXT_SLOTS: usize = 40;
pub const PASSWORD_WIRE_LEN: usize = 13;
pub const HINT_ANSWER_WIRE_LEN: usize = 17;

#[derive(Clone, PartialEq, Eq, Serialize, Deserialize)]
#[serde(tag = "op", rename_all = "snake_case")]
pub enum TrunkRequest {
    QueryCost,
    Establish {
        password: String,
        hint_index: u8,
        hint_answer: String,
    },
    Open {
        password: String,
    },
    ChangePassword {
        prev: String,
        next: String,
        hint_index: u8,
        hint_answer: String,
    },
    Extend,
    AlterSlot {
        storage: u8,
        serial: u32,
        slot: u8,
    },
    Move {
        src_storage: u8,
        dst_storage: u8,
        serial: u16,
        dst_slot: u8,
    },
    Swap {
        src_storage: u8,
        dst_storage: u8,
        src_serial: u16,
        dst_serial: u16,
    },
    Merge {
        src_storage: u8,
        dst_storage: u8,
        src_serial: u16,
        dst_serial: u16,
        amount: u16,
    },
    Divide {
        #[serde(default)]
        potion: bool,
        storage: u8,
        src_serial: u16,
        dst_serial: u16,
        amount: u16,
    },
    Money {
        deposit: bool,
        dalant: u32,
        gold: u32,
    },
    QueryHint,
    AnswerHint {
        answer: String,
    },
}

impl fmt::Debug for TrunkRequest {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            Self::QueryCost => f.write_str("TrunkRequest::QueryCost"),
            Self::Establish { hint_index, .. } => f
                .debug_struct("TrunkRequest::Establish")
                .field("password", &"<redacted>")
                .field("hint_index", hint_index)
                .field("hint_answer", &"<redacted>")
                .finish(),
            Self::Open { .. } => f
                .debug_struct("TrunkRequest::Open")
                .field("password", &"<redacted>")
                .finish(),
            Self::ChangePassword { hint_index, .. } => f
                .debug_struct("TrunkRequest::ChangePassword")
                .field("prev", &"<redacted>")
                .field("next", &"<redacted>")
                .field("hint_index", hint_index)
                .field("hint_answer", &"<redacted>")
                .finish(),
            Self::Extend => f.write_str("TrunkRequest::Extend"),
            Self::AlterSlot { storage, serial, slot } => f
                .debug_struct("TrunkRequest::AlterSlot")
                .field("storage", storage)
                .field("serial", serial)
                .field("slot", slot)
                .finish(),
            Self::Move {
                src_storage,
                dst_storage,
                serial,
                dst_slot,
            } => f
                .debug_struct("TrunkRequest::Move")
                .field("src_storage", src_storage)
                .field("dst_storage", dst_storage)
                .field("serial", serial)
                .field("dst_slot", dst_slot)
                .finish(),
            Self::Swap {
                src_storage,
                dst_storage,
                src_serial,
                dst_serial,
            } => f
                .debug_struct("TrunkRequest::Swap")
                .field("src_storage", src_storage)
                .field("dst_storage", dst_storage)
                .field("src_serial", src_serial)
                .field("dst_serial", dst_serial)
                .finish(),
            Self::Merge {
                src_storage,
                dst_storage,
                src_serial,
                dst_serial,
                amount,
            } => f
                .debug_struct("TrunkRequest::Merge")
                .field("src_storage", src_storage)
                .field("dst_storage", dst_storage)
                .field("src_serial", src_serial)
                .field("dst_serial", dst_serial)
                .field("amount", amount)
                .finish(),
            Self::Divide {
                potion,
                storage,
                src_serial,
                dst_serial,
                amount,
            } => f
                .debug_struct("TrunkRequest::Divide")
                .field("potion", potion)
                .field("storage", storage)
                .field("src_serial", src_serial)
                .field("dst_serial", dst_serial)
                .field("amount", amount)
                .finish(),
            Self::Money { deposit, dalant, gold } => f
                .debug_struct("TrunkRequest::Money")
                .field("deposit", deposit)
                .field("dalant", dalant)
                .field("gold", gold)
                .finish(),
            Self::QueryHint => f.write_str("TrunkRequest::QueryHint"),
            Self::AnswerHint { .. } => f
                .debug_struct("TrunkRequest::AnswerHint")
                .field("answer", &"<redacted>")
                .finish(),
        }
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub struct TrunkItem {
    pub storage: u8,
    pub place: u8,
    pub client_index: u8,
    pub serial: u16,
    pub table_code: u8,
    pub item_index: u16,
    pub amount: u64,
    pub upgrade: u32,
    pub race: u8,
    pub cs_method: u8,
    pub expire_t: u32,
}

#[derive(Clone, PartialEq, Serialize, Deserialize)]
pub enum TrunkEvent {
    CostState {
        state: u8,
    },
    EstablishResult {
        ret: u8,
        left_dalant: u32,
    },
    Downloaded {
        ret: u8,
        dalant: f64,
        gold: f64,
        main_packs: u8,
        ext_packs: u8,
        items: Vec<TrunkItem>,
    },
    Items {
        items: Vec<TrunkItem>,
    },
    ChangePasswordResult {
        ret: u8,
    },
    ExtendResult {
        ret: u8,
        main_packs: u8,
        left_dalant: u32,
        consumed_dalant: u32,
    },
    PotionExtendResult {
        ret: u8,
        ext_pack_num: u8,
        added_main_pack_num: u8,
    },
    IoResult {
        case: u8,
        ret: u8,
        left_dalant: u32,
        consumed_dalant: u32,
    },
    DivideResult {
        potion: bool,
        err: i8,
        parent_serial: u16,
        parent_amount: u16,
        child_serial: u16,
        child_amount: u16,
    },
    MoneyResult {
        ret: u8,
        trunk_dalant: f64,
        trunk_gold: f64,
        char_dalant: u32,
        char_gold: u32,
        fee_dalant: u32,
    },
    HintIndexResult {
        ret: u8,
        hint_index: u8,
    },
    HintAnswerResult {
        ret: u8,
        password: String,
    },
}

impl fmt::Debug for TrunkEvent {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            Self::CostState { state } => f.debug_struct("CostState").field("state", state).finish(),
            Self::EstablishResult { ret, left_dalant } => f
                .debug_struct("EstablishResult")
                .field("ret", ret)
                .field("left_dalant", left_dalant)
                .finish(),
            Self::Downloaded {
                ret,
                dalant,
                gold,
                main_packs,
                ext_packs,
                items,
            } => f
                .debug_struct("Downloaded")
                .field("ret", ret)
                .field("dalant", dalant)
                .field("gold", gold)
                .field("main_packs", main_packs)
                .field("ext_packs", ext_packs)
                .field("items_len", &items.len())
                .finish(),
            Self::Items { items } => f.debug_struct("Items").field("len", &items.len()).finish(),
            Self::ChangePasswordResult { ret } => f.debug_struct("ChangePasswordResult").field("ret", ret).finish(),
            Self::ExtendResult {
                ret,
                main_packs,
                left_dalant,
                consumed_dalant,
            } => f
                .debug_struct("ExtendResult")
                .field("ret", ret)
                .field("main_packs", main_packs)
                .field("left_dalant", left_dalant)
                .field("consumed_dalant", consumed_dalant)
                .finish(),
            Self::PotionExtendResult {
                ret,
                ext_pack_num,
                added_main_pack_num,
            } => f
                .debug_struct("PotionExtendResult")
                .field("ret", ret)
                .field("ext_pack_num", ext_pack_num)
                .field("added_main_pack_num", added_main_pack_num)
                .finish(),
            Self::IoResult {
                case,
                ret,
                left_dalant,
                consumed_dalant,
            } => f
                .debug_struct("IoResult")
                .field("case", case)
                .field("ret", ret)
                .field("left_dalant", left_dalant)
                .field("consumed_dalant", consumed_dalant)
                .finish(),
            Self::DivideResult {
                potion,
                err,
                parent_serial,
                parent_amount,
                child_serial,
                child_amount,
            } => f
                .debug_struct("DivideResult")
                .field("potion", potion)
                .field("err", err)
                .field("parent_serial", parent_serial)
                .field("parent_amount", parent_amount)
                .field("child_serial", child_serial)
                .field("child_amount", child_amount)
                .finish(),
            Self::MoneyResult {
                ret,
                trunk_dalant,
                trunk_gold,
                char_dalant,
                char_gold,
                fee_dalant,
            } => f
                .debug_struct("MoneyResult")
                .field("ret", ret)
                .field("trunk_dalant", trunk_dalant)
                .field("trunk_gold", trunk_gold)
                .field("char_dalant", char_dalant)
                .field("char_gold", char_gold)
                .field("fee_dalant", fee_dalant)
                .finish(),
            Self::HintIndexResult { ret, hint_index } => f
                .debug_struct("HintIndexResult")
                .field("ret", ret)
                .field("hint_index", hint_index)
                .finish(),
            Self::HintAnswerResult { ret, .. } => f
                .debug_struct("HintAnswerResult")
                .field("ret", ret)
                .field("password", &"<redacted>")
                .finish(),
        }
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
enum PendingIo {
    Move {
        src_storage: u8,
        dst_storage: u8,
        serial: u16,
        dst_slot: u8,
    },
    Swap {
        src_storage: u8,
        dst_storage: u8,
        src_serial: u16,
        dst_serial: u16,
    },
    Merge {
        src_storage: u8,
        dst_storage: u8,
        src_serial: u16,
        dst_serial: u16,
        amount: u16,
    },
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
struct PendingDivide {
    storage: u8,
    src_serial: u16,
    dst_serial: u16,
}

#[derive(Debug, Default)]
pub struct Trunk {
    items: Vec<TrunkItem>,
    pending_io: Option<PendingIo>,
    pending_divide: Option<PendingDivide>,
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
fn f64_at(p: &[u8], o: usize) -> f64 {
    f64::from_le_bytes([p[o], p[o + 1], p[o + 2], p[o + 3], p[o + 4], p[o + 5], p[o + 6], p[o + 7]])
}

fn encode_fixed_cstr<const N: usize>(s: &str) -> [u8; N] {
    let mut out = [0u8; N];
    let bytes = s.as_bytes();
    let max_copy = N.saturating_sub(1);
    let n = bytes.len().min(max_copy);
    out[..n].copy_from_slice(&bytes[..n]);
    out
}

fn decode_cstr(bytes: &[u8]) -> String {
    let end = bytes.iter().position(|&b| b == 0).unwrap_or(bytes.len());
    String::from_utf8_lossy(&bytes[..end]).into_owned()
}

fn is_bank_storage(storage: u8) -> bool {
    storage == STORAGE_TRUNK || storage == STORAGE_EXT_TRUNK
}

fn is_valid_storage(storage: u8) -> bool {
    storage == STORAGE_BAG || is_bank_storage(storage)
}

fn to_client_index(storage: u8, place: u8) -> u8 {
    if storage == STORAGE_EXT_TRUNK {
        place.saturating_add(100)
    } else {
        place
    }
}

impl Trunk {
    pub fn request(&mut self, data: &Value, _items: &ItemBook) -> Option<WireMessage> {
        let req = TrunkRequest::deserialize(data).ok()?;
        match req {
            TrunkRequest::QueryCost => Some(WireMessage {
                msg_type: MSG_TYPE,
                sub_type: 24,
                payload: Vec::new(),
            }),
            TrunkRequest::Establish {
                password,
                hint_index,
                hint_answer,
            } => {
                let mut payload = Vec::with_capacity(31);
                payload.extend_from_slice(&encode_fixed_cstr::<PASSWORD_WIRE_LEN>(&password));
                payload.push(hint_index);
                payload.extend_from_slice(&encode_fixed_cstr::<HINT_ANSWER_WIRE_LEN>(&hint_answer));
                Some(WireMessage {
                    msg_type: MSG_TYPE,
                    sub_type: 1,
                    payload,
                })
            }
            TrunkRequest::Open { password } => Some(WireMessage {
                msg_type: MSG_TYPE,
                sub_type: 3,
                payload: encode_fixed_cstr::<PASSWORD_WIRE_LEN>(&password).to_vec(),
            }),
            TrunkRequest::ChangePassword {
                prev,
                next,
                hint_index,
                hint_answer,
            } => {
                let mut payload = Vec::with_capacity(44);
                payload.extend_from_slice(&encode_fixed_cstr::<PASSWORD_WIRE_LEN>(&prev));
                payload.extend_from_slice(&encode_fixed_cstr::<PASSWORD_WIRE_LEN>(&next));
                payload.push(hint_index);
                payload.extend_from_slice(&encode_fixed_cstr::<HINT_ANSWER_WIRE_LEN>(&hint_answer));
                Some(WireMessage {
                    msg_type: MSG_TYPE,
                    sub_type: 5,
                    payload,
                })
            }
            TrunkRequest::Extend => Some(WireMessage {
                msg_type: MSG_TYPE,
                sub_type: 7,
                payload: vec![0u8],
            }),
            TrunkRequest::AlterSlot { storage, serial, slot } => {
                if !is_valid_storage(storage) {
                    return None;
                }
                if is_bank_storage(storage) {
                    if let Some(it) = self
                        .items
                        .iter_mut()
                        .find(|i| i.storage == storage && u32::from(i.serial) == serial)
                    {
                        it.place = slot;
                        it.client_index = to_client_index(storage, slot);
                    }
                }
                let mut payload = Vec::with_capacity(6);
                payload.extend_from_slice(&serial.to_le_bytes());
                payload.push(slot);
                payload.push(storage);
                Some(WireMessage {
                    msg_type: MSG_TYPE,
                    sub_type: 9,
                    payload,
                })
            }
            TrunkRequest::Move {
                src_storage,
                dst_storage,
                serial,
                dst_slot,
            } => {
                if !is_valid_storage(src_storage) || !is_valid_storage(dst_storage) {
                    return None;
                }
                let mut payload = Vec::with_capacity(5);
                payload.push(src_storage);
                payload.push(dst_storage);
                payload.extend_from_slice(&serial.to_le_bytes());
                payload.push(dst_slot);
                self.pending_io = Some(PendingIo::Move {
                    src_storage,
                    dst_storage,
                    serial,
                    dst_slot,
                });
                Some(WireMessage {
                    msg_type: MSG_TYPE,
                    sub_type: 14,
                    payload,
                })
            }
            TrunkRequest::Swap {
                src_storage,
                dst_storage,
                src_serial,
                dst_serial,
            } => {
                if !is_valid_storage(src_storage) || !is_valid_storage(dst_storage) {
                    return None;
                }
                let mut payload = Vec::with_capacity(6);
                payload.push(src_storage);
                payload.push(dst_storage);
                payload.extend_from_slice(&src_serial.to_le_bytes());
                payload.extend_from_slice(&dst_serial.to_le_bytes());
                self.pending_io = Some(PendingIo::Swap {
                    src_storage,
                    dst_storage,
                    src_serial,
                    dst_serial,
                });
                Some(WireMessage {
                    msg_type: MSG_TYPE,
                    sub_type: 15,
                    payload,
                })
            }
            TrunkRequest::Merge {
                src_storage,
                dst_storage,
                src_serial,
                dst_serial,
                amount,
            } => {
                if !is_valid_storage(src_storage)
                    || !is_valid_storage(dst_storage)
                    || amount == 0
                    || amount > 98
                {
                    return None;
                }
                let mut payload = Vec::with_capacity(8);
                payload.push(src_storage);
                payload.push(dst_storage);
                payload.extend_from_slice(&src_serial.to_le_bytes());
                payload.extend_from_slice(&dst_serial.to_le_bytes());
                payload.extend_from_slice(&amount.to_le_bytes());
                self.pending_io = Some(PendingIo::Merge {
                    src_storage,
                    dst_storage,
                    src_serial,
                    dst_serial,
                    amount,
                });
                Some(WireMessage {
                    msg_type: MSG_TYPE,
                    sub_type: 16,
                    payload,
                })
            }
            TrunkRequest::Divide {
                potion,
                storage,
                src_serial,
                dst_serial,
                amount,
            } => {
                if !is_valid_storage(storage) || amount == 0 || amount > 98 {
                    return None;
                }
                let mut payload = Vec::with_capacity(7);
                payload.extend_from_slice(&src_serial.to_le_bytes());
                payload.extend_from_slice(&dst_serial.to_le_bytes());
                payload.extend_from_slice(&amount.to_le_bytes());
                payload.push(storage);
                self.pending_divide = Some(PendingDivide {
                    storage,
                    src_serial,
                    dst_serial,
                });
                Some(WireMessage {
                    msg_type: MSG_TYPE,
                    sub_type: if potion { 12 } else { 10 },
                    payload,
                })
            }
            TrunkRequest::Money { deposit, dalant, gold } => {
                let mut payload = Vec::with_capacity(9);
                payload.push(if deposit { 0u8 } else { 1u8 });
                payload.extend_from_slice(&dalant.to_le_bytes());
                payload.extend_from_slice(&gold.to_le_bytes());
                Some(WireMessage {
                    msg_type: MSG_TYPE,
                    sub_type: 18,
                    payload,
                })
            }
            TrunkRequest::QueryHint => Some(WireMessage {
                msg_type: MSG_TYPE,
                sub_type: 20,
                payload: Vec::new(),
            }),
            TrunkRequest::AnswerHint { answer } => Some(WireMessage {
                msg_type: MSG_TYPE,
                sub_type: 22,
                payload: encode_fixed_cstr::<HINT_ANSWER_WIRE_LEN>(&answer).to_vec(),
            }),
        }
    }

    pub fn event(&mut self, sub: u8, p: &[u8], items: &mut ItemBook) -> (Vec<TrunkEvent>, bool) {
        match sub {
            // [34, 2] _trunk_est_result_zocl (21B; accept >= 5B)
            2 if p.len() >= 5 => (
                vec![TrunkEvent::EstablishResult {
                    ret: p[0],
                    left_dalant: u32_at(p, 1),
                }],
                false,
            ),
            // [34, 4] _trunk_download_result_zocl (21 + 24*(ext_n + list_n) B)
            // CRITICAL: ExtList[ext_n] comes FIRST, then List[list_n].
            4 if p.len() >= 21 => {
                let ret = p[0];
                let dalant = f64_at(p, 1);
                let gold = f64_at(p, 9);
                let list_n = usize::from(p[17]).min(MAX_MAIN_SLOTS);
                let main_packs = p[18];
                let ext_n = usize::from(p[19]).min(MAX_EXT_SLOTS);
                let ext_packs = p[20];
                let mut parsed = Vec::with_capacity(ext_n + list_n);
                for i in 0..ext_n {
                    let o = 21 + i * 24;
                    if o + 24 > p.len() {
                        break;
                    }
                    let client_index = p[o + 13];
                    parsed.push(TrunkItem {
                        storage: STORAGE_EXT_TRUNK,
                        place: client_index.saturating_sub(100),
                        client_index,
                        serial: u16_at(p, o),
                        table_code: p[o + 2],
                        item_index: u16_at(p, o + 3),
                        amount: u64_at(p, o + 5),
                        upgrade: u32_at(p, o + 14),
                        race: p[o + 18],
                        cs_method: p[o + 19],
                        expire_t: u32_at(p, o + 20),
                    });
                }
                let main_base = 21 + ext_n * 24;
                for i in 0..list_n {
                    let o = main_base + i * 24;
                    if o + 24 > p.len() {
                        break;
                    }
                    let client_index = p[o + 13];
                    parsed.push(TrunkItem {
                        storage: STORAGE_TRUNK,
                        place: client_index,
                        client_index,
                        serial: u16_at(p, o),
                        table_code: p[o + 2],
                        item_index: u16_at(p, o + 3),
                        amount: u64_at(p, o + 5),
                        upgrade: u32_at(p, o + 14),
                        race: p[o + 18],
                        cs_method: p[o + 19],
                        expire_t: u32_at(p, o + 20),
                    });
                }
                if ret == 0 {
                    self.items = parsed.clone();
                }
                (
                    vec![TrunkEvent::Downloaded {
                        ret,
                        dalant,
                        gold,
                        main_packs,
                        ext_packs,
                        items: parsed,
                    }],
                    false,
                )
            }
            // [34, 6] _trunk_change_passwd_result_zocl (1B)
            6 if !p.is_empty() => (vec![TrunkEvent::ChangePasswordResult { ret: p[0] }], false),
            // [34, 8] _trunk_extend_result_zocl (10B)
            8 if p.len() >= 10 => (
                vec![TrunkEvent::ExtendResult {
                    ret: p[0],
                    main_packs: p[1],
                    left_dalant: u32_at(p, 2),
                    consumed_dalant: u32_at(p, 6),
                }],
                false,
            ),
            // [34, 11] / [34, 13] _trunk_division_result_zocl (9B)
            // [34, 13] negates error codes < 13 as signed i8.
            11 | 13 if p.len() >= 9 => {
                let potion = sub == 13;
                let err = p[0] as i8;
                let parent_serial = u16_at(p, 1);
                let parent_amount = u16_at(p, 3);
                let child_serial = u16_at(p, 5);
                let child_amount = u16_at(p, 7);
                let pending = self.pending_divide.take();
                let mut bag_changed = false;
                let mut trunk_changed = false;
                if err == 0 {
                    if let Some(pd) = pending {
                        if pd.storage == STORAGE_BAG {
                            bag_changed = self.apply_divide_bag(
                                items,
                                parent_serial,
                                parent_amount,
                                child_serial,
                                child_amount,
                            );
                        } else if is_bank_storage(pd.storage) {
                            trunk_changed = self.apply_divide_trunk(
                                pd.storage,
                                pd.src_serial,
                                pd.dst_serial,
                                parent_serial,
                                parent_amount,
                                child_serial,
                                child_amount,
                            );
                        }
                    }
                }
                let mut out = vec![TrunkEvent::DivideResult {
                    potion,
                    err,
                    parent_serial,
                    parent_amount,
                    child_serial,
                    child_amount,
                }];
                if trunk_changed {
                    out.push(TrunkEvent::Items {
                        items: self.items.clone(),
                    });
                }
                (out, bag_changed)
            }
            // [34, 17] _trunk_io_result_zocl (10B, reply to 14/15/16)
            17 if p.len() >= 10 => {
                let case = p[0];
                let ret = p[1];
                let left_dalant = u32_at(p, 2);
                let consumed_dalant = u32_at(p, 6);
                let pending = self.pending_io.take();
                let mut bag_changed = false;
                let mut trunk_changed = false;
                if ret == 0 {
                    if let Some(op) = pending {
                        let (bc, tc) = self.apply_io(op, items);
                        bag_changed = bc;
                        trunk_changed = tc;
                    }
                }
                let mut out = vec![TrunkEvent::IoResult {
                    case,
                    ret,
                    left_dalant,
                    consumed_dalant,
                }];
                if trunk_changed {
                    out.push(TrunkEvent::Items {
                        items: self.items.clone(),
                    });
                }
                (out, bag_changed)
            }
            // [34, 19] _trunk_io_money_result_zocl (29B)
            19 if p.len() >= 29 => (
                vec![TrunkEvent::MoneyResult {
                    ret: p[0],
                    trunk_dalant: f64_at(p, 1),
                    trunk_gold: f64_at(p, 9),
                    char_dalant: u32_at(p, 17),
                    char_gold: u32_at(p, 21),
                    fee_dalant: u32_at(p, 25),
                }],
                false,
            ),
            // [34, 21] hint index result (2B)
            21 if p.len() >= 2 => (
                vec![TrunkEvent::HintIndexResult {
                    ret: p[0],
                    hint_index: p[1],
                }],
                false,
            ),
            // [34, 23] hint answer result (14B)
            23 if p.len() >= 14 => (
                vec![TrunkEvent::HintAnswerResult {
                    ret: p[0],
                    password: decode_cstr(&p[1..14]),
                }],
                false,
            ),
            // [34, 25] create cost state (1B: 0=free, 1=paid 100k, 2=exists)
            25 if !p.is_empty() => (vec![TrunkEvent::CostState { state: p[0] }], false),
            // [34, 26] potion extend result (3B)
            26 if p.len() >= 3 => (
                vec![TrunkEvent::PotionExtendResult {
                    ret: p[0],
                    ext_pack_num: p[1],
                    added_main_pack_num: p[2],
                }],
                false,
            ),
            _ => (Vec::new(), false),
        }
    }

    fn apply_io(&mut self, op: PendingIo, items: &mut ItemBook) -> (bool, bool) {
        match op {
            PendingIo::Move {
                src_storage,
                dst_storage,
                serial,
                dst_slot,
            } => {
                if src_storage == STORAGE_BAG && is_bank_storage(dst_storage) {
                    let Some(bag_item) = items.bag.iter().find(|i| i.serial == serial).copied() else {
                        return (false, false);
                    };
                    items.give(STORAGE_BAG, serial, bag_item.amount, false);
                    self.items.retain(|i| i.serial != serial);
                    self.items.push(TrunkItem {
                        storage: dst_storage,
                        place: dst_slot,
                        client_index: to_client_index(dst_storage, dst_slot),
                        serial: bag_item.serial,
                        table_code: bag_item.table_code,
                        item_index: bag_item.item_index,
                        amount: bag_item.amount,
                        upgrade: bag_item.upgrade,
                        race: 0xFF,
                        cs_method: 0,
                        expire_t: 0,
                    });
                    (true, true)
                } else if is_bank_storage(src_storage) && dst_storage == STORAGE_BAG {
                    let Some(pos) = self
                        .items
                        .iter()
                        .position(|i| i.storage == src_storage && i.serial == serial)
                    else {
                        return (false, false);
                    };
                    let ti = self.items.remove(pos);
                    items.receive(ti.serial, ti.table_code, ti.item_index, ti.amount, ti.upgrade);
                    if let Some(bi) = items.bag.iter_mut().find(|i| i.serial == ti.serial) {
                        bi.slot = dst_slot;
                    }
                    (true, true)
                } else if is_bank_storage(src_storage) && is_bank_storage(dst_storage) {
                    if let Some(ti) = self
                        .items
                        .iter_mut()
                        .find(|i| i.storage == src_storage && i.serial == serial)
                    {
                        ti.storage = dst_storage;
                        ti.place = dst_slot;
                        ti.client_index = to_client_index(dst_storage, dst_slot);
                        return (false, true);
                    }
                    (false, false)
                } else {
                    (false, false)
                }
            }
            PendingIo::Swap {
                src_storage,
                dst_storage,
                src_serial,
                dst_serial,
            } => {
                if src_storage == STORAGE_BAG && is_bank_storage(dst_storage) {
                    self.swap_bag_and_bank(items, src_serial, dst_storage, dst_serial)
                } else if is_bank_storage(src_storage) && dst_storage == STORAGE_BAG {
                    self.swap_bag_and_bank(items, dst_serial, src_storage, src_serial)
                } else if is_bank_storage(src_storage) && is_bank_storage(dst_storage) {
                    let Some(a) = self
                        .items
                        .iter()
                        .position(|i| i.storage == src_storage && i.serial == src_serial)
                    else {
                        return (false, false);
                    };
                    let Some(b) = self
                        .items
                        .iter()
                        .position(|i| i.storage == dst_storage && i.serial == dst_serial)
                    else {
                        return (false, false);
                    };
                    if a == b {
                        return (false, false);
                    }
                    let (a_st, a_pl, a_ci) = (self.items[a].storage, self.items[a].place, self.items[a].client_index);
                    let (b_st, b_pl, b_ci) = (self.items[b].storage, self.items[b].place, self.items[b].client_index);
                    self.items[a].storage = b_st;
                    self.items[a].place = b_pl;
                    self.items[a].client_index = b_ci;
                    self.items[b].storage = a_st;
                    self.items[b].place = a_pl;
                    self.items[b].client_index = a_ci;
                    (false, true)
                } else {
                    (false, false)
                }
            }
            PendingIo::Merge {
                src_storage,
                dst_storage,
                src_serial,
                dst_serial,
                amount,
            } => {
                let delta = u64::from(amount);
                let mut bag_changed = false;
                let mut trunk_changed = false;

                if src_storage == STORAGE_BAG {
                    if let Some(bi) = items.bag.iter().find(|i| i.serial == src_serial).copied() {
                        items.give(STORAGE_BAG, src_serial, delta, true);
                        let _ = bi;
                        bag_changed = true;
                    }
                } else if is_bank_storage(src_storage) {
                    if let Some(pos) = self
                        .items
                        .iter()
                        .position(|i| i.storage == src_storage && i.serial == src_serial)
                    {
                        if self.items[pos].amount <= delta {
                            self.items.remove(pos);
                        } else {
                            self.items[pos].amount -= delta;
                        }
                        trunk_changed = true;
                    }
                }

                if dst_storage == STORAGE_BAG {
                    if let Some(bi) = items.bag.iter_mut().find(|i| i.serial == dst_serial) {
                        bi.amount = bi.amount.saturating_add(delta);
                        bag_changed = true;
                    }
                } else if is_bank_storage(dst_storage) {
                    if let Some(ti) = self
                        .items
                        .iter_mut()
                        .find(|i| i.storage == dst_storage && i.serial == dst_serial)
                    {
                        ti.amount = ti.amount.saturating_add(delta);
                        trunk_changed = true;
                    }
                }

                (bag_changed, trunk_changed)
            }
        }
    }

    fn swap_bag_and_bank(
        &mut self,
        items: &mut ItemBook,
        bag_serial: u16,
        bank_storage: u8,
        bank_serial: u16,
    ) -> (bool, bool) {
        let Some(bag_item) = items.bag.iter().find(|i| i.serial == bag_serial).copied() else {
            return (false, false);
        };
        let Some(bank_pos) = self
            .items
            .iter()
            .position(|i| i.storage == bank_storage && i.serial == bank_serial)
        else {
            return (false, false);
        };
        let bank_item = self.items.remove(bank_pos);
        items.give(STORAGE_BAG, bag_serial, bag_item.amount, false);
        items.receive(
            bank_item.serial,
            bank_item.table_code,
            bank_item.item_index,
            bank_item.amount,
            bank_item.upgrade,
        );
        if let Some(bi) = items.bag.iter_mut().find(|i| i.serial == bank_item.serial) {
            bi.slot = bag_item.slot;
        }
        self.items.push(TrunkItem {
            storage: bank_item.storage,
            place: bank_item.place,
            client_index: bank_item.client_index,
            serial: bag_item.serial,
            table_code: bag_item.table_code,
            item_index: bag_item.item_index,
            amount: bag_item.amount,
            upgrade: bag_item.upgrade,
            race: 0xFF,
            cs_method: 0,
            expire_t: 0,
        });
        (true, true)
    }

    fn apply_divide_bag(
        &self,
        items: &mut ItemBook,
        parent_serial: u16,
        parent_amount: u16,
        child_serial: u16,
        child_amount: u16,
    ) -> bool {
        let template = items.bag.iter().find(|i| i.serial == parent_serial).copied();
        let mut changed = false;
        if parent_amount == 0 {
            if let Some(p) = template {
                items.give(STORAGE_BAG, parent_serial, p.amount, false);
                changed = true;
            }
        } else if let Some(bi) = items.bag.iter_mut().find(|i| i.serial == parent_serial) {
            bi.amount = u64::from(parent_amount);
            changed = true;
        }
        if child_amount > 0 {
            if let Some(ci) = items.bag.iter_mut().find(|i| i.serial == child_serial) {
                ci.amount = u64::from(child_amount);
                changed = true;
            } else if let Some(t) = template {
                items.receive(child_serial, t.table_code, t.item_index, u64::from(child_amount), t.upgrade);
                changed = true;
            }
        }
        changed
    }

    #[allow(clippy::too_many_arguments)]
    fn apply_divide_trunk(
        &mut self,
        storage: u8,
        _src_serial: u16,
        _dst_serial: u16,
        parent_serial: u16,
        parent_amount: u16,
        child_serial: u16,
        child_amount: u16,
    ) -> bool {
        let template = self
            .items
            .iter()
            .find(|i| i.storage == storage && i.serial == parent_serial)
            .copied();
        let mut changed = false;
        if parent_amount == 0 {
            let before = self.items.len();
            self.items.retain(|i| !(i.storage == storage && i.serial == parent_serial));
            changed |= self.items.len() != before;
        } else if let Some(ti) = self
            .items
            .iter_mut()
            .find(|i| i.storage == storage && i.serial == parent_serial)
        {
            ti.amount = u64::from(parent_amount);
            changed = true;
        }
        if child_amount > 0 {
            if let Some(ci) = self
                .items
                .iter_mut()
                .find(|i| i.storage == storage && i.serial == child_serial)
            {
                ci.amount = u64::from(child_amount);
                changed = true;
            } else if let Some(t) = template {
                let cap: u8 = if storage == STORAGE_EXT_TRUNK { 40 } else { 100 };
                let free_place = (0..cap)
                    .find(|p| !self.items.iter().any(|i| i.storage == storage && i.place == *p))
                    .unwrap_or(0);
                self.items.push(TrunkItem {
                    storage,
                    place: free_place,
                    client_index: to_client_index(storage, free_place),
                    serial: child_serial,
                    table_code: t.table_code,
                    item_index: t.item_index,
                    amount: u64::from(child_amount),
                    upgrade: t.upgrade,
                    race: t.race,
                    cs_method: t.cs_method,
                    expire_t: t.expire_t,
                });
                changed = true;
            }
        }
        changed
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use serde_json::json;

    fn pack_trunk_entry(
        serial: u16,
        table_code: u8,
        item_index: u16,
        dur: u64,
        client_index: u8,
        upt: u32,
        race: u8,
        cs_method: u8,
        expire_t: u32,
    ) -> [u8; 24] {
        let mut b = [0u8; 24];
        b[0..2].copy_from_slice(&serial.to_le_bytes());
        b[2] = table_code;
        b[3..5].copy_from_slice(&item_index.to_le_bytes());
        b[5..13].copy_from_slice(&dur.to_le_bytes());
        b[13] = client_index;
        b[14..18].copy_from_slice(&upt.to_le_bytes());
        b[18] = race;
        b[19] = cs_method;
        b[20..24].copy_from_slice(&expire_t.to_le_bytes());
        b
    }

    #[test]
    fn encodes_all_c2s_layouts_exact_bytes() {
        let mut tr = Trunk::default();
        let items = ItemBook::default();

        let q = tr.request(&json!({"op": "query_cost"}), &items).unwrap();
        assert_eq!((q.msg_type, q.sub_type, q.payload.len()), (34, 24, 0));

        let est = tr
            .request(
                &json!({"op": "establish", "password": "abcd", "hint_index": 2, "hint_answer": "cat"}),
                &items,
            )
            .unwrap();
        assert_eq!((est.msg_type, est.sub_type, est.payload.len()), (34, 1, 31));
        assert_eq!(&est.payload[0..5], b"abcd\0");
        assert_eq!(est.payload[13], 2);
        assert_eq!(&est.payload[14..18], b"cat\0");

        let open = tr.request(&json!({"op": "open", "password": "abcd"}), &items).unwrap();
        assert_eq!((open.msg_type, open.sub_type, open.payload.len()), (34, 3, 13));
        assert_eq!(&open.payload[0..5], b"abcd\0");

        let chg = tr
            .request(
                &json!({"op": "change_password", "prev": "abcd", "next": "efgh", "hint_index": 1, "hint_answer": "dog"}),
                &items,
            )
            .unwrap();
        assert_eq!((chg.msg_type, chg.sub_type, chg.payload.len()), (34, 5, 44));
        assert_eq!(&chg.payload[0..5], b"abcd\0");
        assert_eq!(&chg.payload[13..18], b"efgh\0");
        assert_eq!(chg.payload[26], 1);
        assert_eq!(&chg.payload[27..31], b"dog\0");

        let ext = tr.request(&json!({"op": "extend"}), &items).unwrap();
        assert_eq!((ext.msg_type, ext.sub_type, ext.payload), (34, 7, vec![0]));

        let alt = tr
            .request(&json!({"op": "alter_slot", "storage": 5, "serial": 42, "slot": 7}), &items)
            .unwrap();
        assert_eq!((alt.msg_type, alt.sub_type, alt.payload.len()), (34, 9, 6));
        assert_eq!(u32_at(&alt.payload, 0), 42);
        assert_eq!(alt.payload[4], 7);
        assert_eq!(alt.payload[5], 5);

        let mv = tr
            .request(
                &json!({"op": "move", "src_storage": 0, "dst_storage": 7, "serial": 55, "dst_slot": 3}),
                &items,
            )
            .unwrap();
        assert_eq!((mv.msg_type, mv.sub_type, mv.payload), (34, 14, vec![0, 7, 55, 0, 3]));

        let sw = tr
            .request(
                &json!({"op": "swap", "src_storage": 0, "dst_storage": 5, "src_serial": 10, "dst_serial": 20}),
                &items,
            )
            .unwrap();
        assert_eq!((sw.msg_type, sw.sub_type, sw.payload), (34, 15, vec![0, 5, 10, 0, 20, 0]));

        let mg = tr
            .request(
                &json!({"op": "merge", "src_storage": 0, "dst_storage": 5, "src_serial": 10, "dst_serial": 20, "amount": 5}),
                &items,
            )
            .unwrap();
        assert_eq!((mg.msg_type, mg.sub_type, mg.payload), (34, 16, vec![0, 5, 10, 0, 20, 0, 5, 0]));

        let dr = tr
            .request(
                &json!({"op": "divide", "potion": false, "storage": 5, "src_serial": 10, "dst_serial": 11, "amount": 3}),
                &items,
            )
            .unwrap();
        assert_eq!((dr.msg_type, dr.sub_type, dr.payload), (34, 10, vec![10, 0, 11, 0, 3, 0, 5]));

        let dp = tr
            .request(
                &json!({"op": "divide", "potion": true, "storage": 5, "src_serial": 10, "dst_serial": 11, "amount": 3}),
                &items,
            )
            .unwrap();
        assert_eq!((dp.msg_type, dp.sub_type, dp.payload), (34, 12, vec![10, 0, 11, 0, 3, 0, 5]));

        let mo = tr
            .request(&json!({"op": "money", "deposit": false, "dalant": 1000, "gold": 5}), &items)
            .unwrap();
        assert_eq!((mo.msg_type, mo.sub_type, mo.payload.len()), (34, 18, 9));
        assert_eq!(mo.payload[0], 1);
        assert_eq!(u32_at(&mo.payload, 1), 1000);
        assert_eq!(u32_at(&mo.payload, 5), 5);

        let qh = tr.request(&json!({"op": "query_hint"}), &items).unwrap();
        assert_eq!((qh.msg_type, qh.sub_type, qh.payload.len()), (34, 20, 0));

        let ah = tr.request(&json!({"op": "answer_hint", "answer": "cat"}), &items).unwrap();
        assert_eq!((ah.msg_type, ah.sub_type, ah.payload.len()), (34, 22, 17));
        assert_eq!(&ah.payload[0..4], b"cat\0");
    }

    #[test]
    fn download_parses_ext_list_before_main_list_with_all_fields() {
        let mut p = Vec::new();
        p.push(0); // ret
        p.extend_from_slice(&12345.0f64.to_le_bytes());
        p.extend_from_slice(&67.0f64.to_le_bytes());
        p.push(1); // list_n (main)
        p.push(2); // main_packs (40 slots)
        p.push(1); // ext_n
        p.push(1); // ext_packs (20 slots)
        // ExtList FIRST (client_index = 103 -> place = 3, storage = 7)
        p.extend_from_slice(&pack_trunk_entry(700, 14, 12, 25, 103, 0x0FFF_FFFF, 0, 2, 9999));
        // List SECOND (client_index = 5 -> place = 5, storage = 5)
        p.extend_from_slice(&pack_trunk_entry(500, 6, 88, 1, 5, 0x1FFF_FFFF, 0xFF, 0, 0));

        let mut tr = Trunk::default();
        let mut items = ItemBook::default();
        let (evs, changed) = tr.event(4, &p, &mut items);
        assert!(!changed);
        assert_eq!(evs.len(), 1);
        match &evs[0] {
            TrunkEvent::Downloaded {
                ret,
                dalant,
                gold,
                main_packs,
                ext_packs,
                items: bank_items,
            } => {
                assert_eq!((*ret, *dalant, *gold, *main_packs, *ext_packs), (0, 12345.0, 67.0, 2, 1));
                assert_eq!(bank_items.len(), 2);
                assert_eq!(bank_items[0].storage, STORAGE_EXT_TRUNK);
                assert_eq!(bank_items[0].place, 3);
                assert_eq!(bank_items[0].client_index, 103);
                assert_eq!(bank_items[0].serial, 700);
                assert_eq!(bank_items[0].race, 0);
                assert_eq!(bank_items[0].cs_method, 2);
                assert_eq!(bank_items[0].expire_t, 9999);

                assert_eq!(bank_items[1].storage, STORAGE_TRUNK);
                assert_eq!(bank_items[1].place, 5);
                assert_eq!(bank_items[1].serial, 500);
                assert_eq!(bank_items[1].race, 0xFF);
            }
            other => panic!("unexpected event: {other:?}"),
        }
    }

    #[test]
    fn move_swap_merge_divide_preserve_serials_and_sync_itembook() {
        let mut tr = Trunk::default();
        let mut items = ItemBook::default();
        items.receive(101, 14, 1, 20, 0x0FFF_FFFF); // potion stack of 20 in bag
        items.receive(102, 6, 5, 1, 0x1FFF_FFFF); // weapon in bag

        // Deposit 101 into main bank slot 4
        assert!(tr
            .request(&json!({"op": "move", "src_storage": 0, "dst_storage": 5, "serial": 101, "dst_slot": 4}), &items)
            .is_some());
        let io_ok = [0u8, 0, 100, 0, 0, 0, 0, 0, 0, 0];
        let (evs, bag_changed) = tr.event(17, &io_ok, &mut items);
        assert!(bag_changed);
        assert_eq!(evs.len(), 2);
        assert!(items.bag.iter().all(|i| i.serial != 101));
        assert_eq!(tr.items.len(), 1);
        assert_eq!(tr.items[0].serial, 101);
        assert_eq!(tr.items[0].place, 4);

        // Swap bag 102 with bank 101 -> serials preserved
        assert!(tr
            .request(&json!({"op": "swap", "src_storage": 0, "dst_storage": 5, "src_serial": 102, "dst_serial": 101}), &items)
            .is_some());
        let swap_ok = [1u8, 0, 100, 0, 0, 0, 0, 0, 0, 0];
        let (_, bag_changed) = tr.event(17, &swap_ok, &mut items);
        assert!(bag_changed);
        assert!(items.bag.iter().any(|i| i.serial == 101));
        assert!(tr.items.iter().any(|i| i.serial == 102 && i.place == 4));

        // Divide potion in bag (server negates error code on [34, 13])
        assert!(tr
            .request(&json!({"op": "divide", "potion": true, "storage": 0, "src_serial": 101, "dst_serial": 103, "amount": 5}), &items)
            .is_some());
        let neg_err = [(-7i8) as u8, 101, 0, 20, 0, 103, 0, 0, 0];
        let (evs, bag_changed) = tr.event(13, &neg_err, &mut items);
        assert!(!bag_changed);
        assert!(matches!(evs[0], TrunkEvent::DivideResult { potion: true, err: -7, .. }));
    }

    #[test]
    fn debug_redacts_passwords_and_hint_answers() {
        let req = TrunkRequest::Establish {
            password: "SuperSecret99".to_string(),
            hint_index: 1,
            hint_answer: "MySecretPet".to_string(),
        };
        let dbg_req = format!("{req:?}");
        assert!(!dbg_req.contains("SuperSecret99"));
        assert!(!dbg_req.contains("MySecretPet"));

        let ev = TrunkEvent::HintAnswerResult {
            ret: 0,
            password: "RecoveredPW1".to_string(),
        };
        let dbg_ev = format!("{ev:?}");
        assert!(!dbg_ev.contains("RecoveredPW1"));
    }
}
