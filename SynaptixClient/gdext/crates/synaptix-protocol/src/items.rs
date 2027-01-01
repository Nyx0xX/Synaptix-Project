//! What the character carries, kept from the list and change messages.
//!
//! Item serials are not in the lists: the server numbers the items at load in the order worn
//! equipment, jewels, bag, forces (`CPlayerDB::AppointSerialStorageItem`), and the client counts
//! the same way. Later items arrive with their serial.

use serde::{Deserialize, Serialize};

use crate::frame::WireMessage;

pub const STORAGE_BAG: u8 = 0;
pub const STORAGE_EQUIP: u8 = 1;
pub const STORAGE_EMBELLISH: u8 = 2;
pub const STORAGE_FORCE: u8 = 3;
/// First `part` number of jewels and ammunition.
pub const JEWEL_PART: u8 = 8;
/// `part` of the mount slot, beside the cloak (ZoneServer `zs-sim/src/mount.rs`).
pub const MOUNT_PART: u8 = 15;
/// Size of `[250, 16]`, the mount slot's state.
const MOUNT_STATE_LEN: usize = 29;

/// A mount is table 7 but never goes to the cloak slot. The rows the server's `is_mount_item` accepts in its
/// tables: cloak rows 2040 to 2070, and `MountItem.dat`, rows 2509 to 2615.
pub fn is_mount_item(table_code: u8, item_index: u16) -> bool {
    table_code == 7 && matches!(item_index, 2040..=2070 | 2509..=2615)
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub struct BagItem {
    pub serial: u16,
    pub table_code: u8,
    pub item_index: u16,
    pub slot: u8,
    pub amount: u64,
    pub upgrade: u32,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub struct WornItem {
    pub serial: u16,
    pub part: u8,
    pub table_code: u8,
    pub item_index: u16,
    pub upgrade: u32,
    pub amount: u64,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub struct ForceEntry {
    pub serial: u16,
    pub force_index: u16,
    pub exp: u32,
}

/// A request whose answer carries only a code.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum ItemRequest {
    Equip(u16),
    /// A jewel or ammunition goes on; the second number is the worn one it replaces.
    Embellish(u16, Option<u16>),
    Unequip(u16),
    Drop(u16, u8),
}

#[derive(Debug, Clone, Default)]
pub struct ItemBook {
    pub bag_count: u8,
    pub bag: Vec<BagItem>,
    pub equipment: Vec<WornItem>,
    pub forces: Vec<ForceEntry>,
    next_serial: u16,
    pending: Vec<ItemRequest>,
}

fn u16_at(p: &[u8], o: usize) -> u16 {
    u16::from_le_bytes([p[o], p[o + 1]])
}
fn u32_at(p: &[u8], o: usize) -> u32 {
    u32::from_le_bytes([p[o], p[o + 1], p[o + 2], p[o + 3]])
}
fn u64_at(p: &[u8], o: usize) -> u64 {
    u64::from(u32_at(p, o)) | (u64::from(u32_at(p, o + 4)) << 32)
}

impl ItemBook {
    pub fn clear(&mut self) {
        *self = Self::default();
    }

    pub fn expect(&mut self, request: ItemRequest) {
        self.pending.push(request);
    }

    /// Applies a server message. True when one of the lists changed.
    pub fn apply(&mut self, msg: &WireMessage) -> bool {
        let p = msg.payload.as_slice();
        match (msg.msg_type, msg.sub_type) {
            (3, 4) => self.base_lists(p),
            (3, 6) => self.bag_list(p),
            (3, 10) => self.force_list(p),
            // the mount slot, sent after the download at login and when a timed mount ends
            (250, 16) if p.len() >= MOUNT_STATE_LEN => self.mount_state(p),
            // picked up: new item / on a stack
            (7, 3) if p.len() >= 18 && p[0] == 0 => {
                self.add_to_bag(u16_at(p, 16), p[1], u16_at(p, 2), u64_at(p, 4), u32_at(p, 12))
            }
            (7, 4) if p.len() >= 4 && p[0] == 0 => self.set_amount(STORAGE_BAG, u16_at(p, 1), u64::from(p[3])),
            (7, 6) if !p.is_empty() => self.finish(p[0], |r| matches!(r, ItemRequest::Drop(..))),
            (7, 8) if p.len() >= 10 && p[0] == 0 => self.set_amount(STORAGE_BAG, u16_at(p, 1), u64::from(p[9])),
            (7, 10) if !p.is_empty() => self.finish(p[0], |r| matches!(r, ItemRequest::Equip(_))),
            (7, 12) if !p.is_empty() => self.finish(p[0], |r| matches!(r, ItemRequest::Embellish(..))),
            (7, 14) if !p.is_empty() => self.finish(p[0], |r| matches!(r, ItemRequest::Unequip(_))),
            (7, 23) if p.len() >= 3 => self.remove(p[0], u16_at(p, 1)),
            (7, 25) if p.len() >= 11 => self.set_amount(p[0], u16_at(p, 1), u64_at(p, 3)),
            (20, 3) if p.len() >= 7 => self.set_amount(p[0], u16_at(p, 1), u64::from(u32_at(p, 3))),
            // reward
            (11, 9) if p.len() >= 17 => {
                self.add_to_bag(u16_at(p, 15), p[0], u16_at(p, 1), u64_at(p, 3), u32_at(p, 11))
            }
            // item put in a storage
            (17, 15) if p.len() >= 14 => {
                let (serial, table, index) = (u16_at(p, 8), p[1], u16_at(p, 2));
                let (dur, upgrade) = (u32_at(p, 4), u32_at(p, 10));
                match p[0] {
                    STORAGE_BAG => self.add_to_bag(serial, table, index, u64::from(dur), upgrade),
                    STORAGE_FORCE => {
                        self.forces.retain(|f| f.serial != serial);
                        self.forces.push(ForceEntry { serial, force_index: index, exp: dur });
                        true
                    }
                    _ => false,
                }
            }
            _ => false,
        }
    }

    /// Worn equipment and jewels of `[3, 4]`; they take the first serials.
    fn base_lists(&mut self, p: &[u8]) -> bool {
        if p.len() < 256 || p[0] != 0 {
            return false;
        }
        self.clear();
        for part in 0..8u8 {
            let o = 83 + usize::from(part) * 12;
            if p[o] != 0xFF {
                let serial = self.take_serial();
                self.equipment.push(WornItem {
                    serial,
                    part,
                    table_code: p[o],
                    item_index: u16_at(p, o + 1),
                    upgrade: u32_at(p, o + 3),
                    amount: 0,
                });
            }
        }
        for i in 0..7u8 {
            let o = 179 + usize::from(i) * 11;
            if p[o] != 0xFF {
                let serial = self.take_serial();
                self.equipment.push(WornItem {
                    serial,
                    part: JEWEL_PART + i,
                    table_code: p[o],
                    item_index: u16_at(p, o + 1),
                    upgrade: 0,
                    amount: u64::from(u16_at(p, o + 3)),
                });
            }
        }
        true
    }

    /// `[250, 16]`: what the mount slot holds. Its serial comes with it: the server gives it after all the
    /// lists, so it takes no place in the client's own counting.
    fn mount_state(&mut self, p: &[u8]) -> bool {
        let before = self.equipment.len();
        self.equipment.retain(|w| w.part != MOUNT_PART);
        if p[6] == 0 {
            return before != self.equipment.len();
        }
        self.equipment.push(WornItem {
            serial: u16_at(p, 10),
            part: MOUNT_PART,
            table_code: p[7],
            item_index: u16_at(p, 8),
            upgrade: u32_at(p, 20),
            amount: 0,
        });
        true
    }

    fn bag_list(&mut self, p: &[u8]) -> bool {
        if p.len() < 3 || p[0] != 0 {
            return false;
        }
        let count = usize::from(p[2]).min(100);
        if p.len() < 3 + count * 21 {
            return false;
        }
        self.bag_count = p[1];
        self.bag.clear();
        for i in 0..count {
            let o = 3 + i * 21;
            let serial = self.take_serial();
            self.bag.push(BagItem {
                serial,
                table_code: p[o],
                item_index: u16_at(p, o + 1),
                amount: u64_at(p, o + 3),
                slot: p[o + 11],
                upgrade: u32_at(p, o + 12),
            });
        }
        true
    }

    fn force_list(&mut self, p: &[u8]) -> bool {
        if p.len() < 2 || p[0] != 0 {
            return false;
        }
        let count = usize::from(p[1]).min(88);
        if p.len() < 2 + count * 11 {
            return false;
        }
        self.forces.clear();
        for i in 0..count {
            let o = 2 + i * 11;
            let serial = self.take_serial();
            self.forces.push(ForceEntry { serial, force_index: u16_at(p, o), exp: u32_at(p, o + 2) });
        }
        true
    }

    fn take_serial(&mut self) -> u16 {
        let serial = self.next_serial;
        self.next_serial = self.next_serial.wrapping_add(1);
        serial
    }

    fn free_slot(&self) -> u8 {
        (0..=u8::MAX).find(|s| self.bag.iter().all(|i| i.slot != *s)).unwrap_or(u8::MAX)
    }

    fn add_to_bag(&mut self, serial: u16, table_code: u8, item_index: u16, amount: u64, upgrade: u32) -> bool {
        self.bag.retain(|i| i.serial != serial);
        let slot = self.free_slot();
        self.bag.push(BagItem { serial, table_code, item_index, slot, amount, upgrade });
        true
    }

    fn set_amount(&mut self, storage: u8, serial: u16, amount: u64) -> bool {
        if storage == STORAGE_BAG {
            if amount == 0 {
                return self.remove(storage, serial);
            }
            if let Some(item) = self.bag.iter_mut().find(|i| i.serial == serial) {
                item.amount = amount;
                return true;
            }
        } else if storage == STORAGE_EQUIP || storage == STORAGE_EMBELLISH {
            if let Some(item) = self.equipment.iter_mut().find(|i| i.serial == serial) {
                item.amount = amount;
                return true;
            }
        }
        false
    }

    fn remove(&mut self, storage: u8, serial: u16) -> bool {
        let before = (self.bag.len(), self.equipment.len(), self.forces.len());
        match storage {
            STORAGE_BAG => self.bag.retain(|i| i.serial != serial),
            STORAGE_EQUIP | STORAGE_EMBELLISH => self.equipment.retain(|i| i.serial != serial),
            STORAGE_FORCE => self.forces.retain(|i| i.serial != serial),
            _ => {}
        }
        before != (self.bag.len(), self.equipment.len(), self.forces.len())
    }

    fn finish(&mut self, code: u8, kind: impl Fn(&ItemRequest) -> bool) -> bool {
        let Some(at) = self.pending.iter().position(kind) else {
            return false;
        };
        let request = self.pending.remove(at);
        if code != 0 {
            return false;
        }
        match request {
            ItemRequest::Equip(serial) => self.wear(serial),
            ItemRequest::Embellish(serial, replaced) => self.wear_jewel(serial, replaced),
            ItemRequest::Unequip(serial) => self.take_off(serial),
            ItemRequest::Drop(serial, amount) => match self.bag.iter().find(|i| i.serial == serial) {
                Some(item) => {
                    let left = if item.amount > u64::from(amount) && amount > 0 && item.table_code > 7 {
                        item.amount - u64::from(amount)
                    } else {
                        0
                    };
                    self.set_amount(STORAGE_BAG, serial, left)
                }
                None => false,
            },
        }
    }

    /// Table codes 0..7 of equipment are their part; the old part goes to the freed bag place.
    fn wear(&mut self, serial: u16) -> bool {
        let Some(at) = self.bag.iter().position(|i| i.serial == serial && i.table_code < 8) else {
            return false;
        };
        let new = self.bag.remove(at);
        let part = if is_mount_item(new.table_code, new.item_index) { MOUNT_PART } else { new.table_code };
        if let Some(old_at) = self.equipment.iter().position(|w| w.part == part) {
            let old = self.equipment.remove(old_at);
            self.bag.push(BagItem {
                serial: old.serial,
                table_code: old.table_code,
                item_index: old.item_index,
                slot: new.slot,
                amount: old.amount,
                upgrade: old.upgrade,
            });
        }
        self.equipment.push(WornItem {
            serial,
            part,
            table_code: new.table_code,
            item_index: new.item_index,
            upgrade: new.upgrade,
            amount: new.amount,
        });
        true
    }

    /// Jewels and ammunition (tables 8..10): the new one takes the replaced one's part, else the
    /// first free of the seven; the replaced one goes back to the bag.
    fn wear_jewel(&mut self, serial: u16, replaced: Option<u16>) -> bool {
        let Some(at) = self.bag.iter().position(|i| i.serial == serial && (8..=10).contains(&i.table_code)) else {
            return false;
        };
        let new = self.bag.remove(at);
        let old = replaced
            .and_then(|s| self.equipment.iter().position(|w| w.serial == s && w.part >= JEWEL_PART))
            .map(|i| self.equipment.remove(i));
        let part = match &old {
            Some(old) => old.part,
            None => (JEWEL_PART..JEWEL_PART + 7)
                .find(|p| self.equipment.iter().all(|w| w.part != *p))
                .unwrap_or(JEWEL_PART + 6),
        };
        if let Some(old) = old {
            self.add_to_bag(old.serial, old.table_code, old.item_index, old.amount, old.upgrade);
        }
        self.equipment.push(WornItem {
            serial,
            part,
            table_code: new.table_code,
            item_index: new.item_index,
            upgrade: new.upgrade,
            amount: new.amount,
        });
        true
    }

    fn take_off(&mut self, serial: u16) -> bool {
        let Some(at) = self.equipment.iter().position(|w| w.serial == serial) else {
            return false;
        };
        let worn = self.equipment.remove(at);
        self.add_to_bag(worn.serial, worn.table_code, worn.item_index, worn.amount, worn.upgrade)
    }
}
