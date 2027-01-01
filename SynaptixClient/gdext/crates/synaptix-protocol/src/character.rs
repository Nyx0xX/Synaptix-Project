//! The own character: mastery counters, potion delays, class change, single vitals, stacks.

use serde::{Deserialize, Serialize};

use crate::frame::WireMessage;

/// Counters of `[3, 8]` in their order: 2 weapon, defence, shield, 48 skill, 24 force, 3 make, special.
pub const STAT_COUNT: usize = 80;

#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
pub enum CharacterChange {
    Stats { values: Vec<u32> },
    Stat { index: u8, value: u32, reason: u8 },
    /// `(delay class, milliseconds left)`, only the running ones.
    PotionDelays { delays: Vec<(u8, u32)> },
    /// `[17, 8]` with a serial: somebody took a new class.
    Class { serial: u32, class_index: u16 },
    /// `[11, 5]`: the next class may be chosen.
    ClassOffered { current: u16 },
    /// 0 HP, 1 FP, 2 SP, 3 DP.
    Vital { kind: u8, value: u32 },
    /// An item came in; it is in the lists of the `ItemsChanged` just before.
    ItemGained { serial: u16, reason: i16 },
}

fn u16_at(p: &[u8], o: usize) -> u16 {
    u16::from_le_bytes([p[o], p[o + 1]])
}

fn u32_at(p: &[u8], o: usize) -> u32 {
    u32::from_le_bytes([p[o], p[o + 1], p[o + 2], p[o + 3]])
}

/// `None` for any other message, a refusal or a payload that is too short.
pub fn decode_character_change(msg: &WireMessage) -> Option<CharacterChange> {
    let p = msg.payload.as_slice();
    // HP is two bytes, or four in the wide wire mode.
    let number = || match p.len() {
        2 | 3 => Some(u32::from(u16_at(p, 0))),
        4 => Some(u32_at(p, 0)),
        _ => None,
    };
    Some(match (msg.msg_type, msg.sub_type) {
        (3, 8) if p.len() >= 1 + STAT_COUNT * 4 && p[0] == 0 => {
            CharacterChange::Stats { values: (0..STAT_COUNT).map(|i| u32_at(p, 1 + i * 4)).collect() }
        }
        (3, 43) if p.len() >= 6 => CharacterChange::Stat { index: p[0], value: u32_at(p, 1), reason: p[5] },
        (3, 60) if p.len() >= 4 => {
            let delays = p[4..]
                .chunks_exact(4)
                .enumerate()
                .map(|(i, c)| (i as u8, u32::from_le_bytes([c[0], c[1], c[2], c[3]])))
                .filter(|&(_, ms)| ms > 0)
                .collect();
            CharacterChange::PotionDelays { delays }
        }
        (17, 8) if p.len() >= 6 => CharacterChange::Class { serial: u32_at(p, 0), class_index: u16_at(p, 4) },
        (11, 5) if p.len() >= 2 => CharacterChange::ClassOffered { current: u16_at(p, 0) },
        (17, 12) => CharacterChange::Vital { kind: 1, value: number()? },
        (17, 13) => CharacterChange::Vital { kind: 0, value: number()? },
        (17, 14) | (11, 12) => CharacterChange::Vital { kind: 2, value: number()? },
        (17, 114) => CharacterChange::Vital { kind: 3, value: number()? },
        _ => return None,
    })
}

/// `(serial, reason)` of an item that comes in (`[7, 3]`, `[7, 4]`, `[11, 9]`, `[17, 15]`).
pub fn decode_item_gained(msg: &WireMessage) -> Option<CharacterChange> {
    let p = msg.payload.as_slice();
    let (serial, reason) = match (msg.msg_type, msg.sub_type) {
        (7, 3) if p.len() >= 18 && p[0] == 0 => (u16_at(p, 16), -1),
        (7, 4) if p.len() >= 4 && p[0] == 0 => (u16_at(p, 1), -1),
        (11, 9) if p.len() >= 18 => (u16_at(p, 15), i16::from(p[17])),
        (17, 15) if p.len() >= 14 && p[0] == 0 => (u16_at(p, 8), -1),
        _ => return None,
    };
    Some(CharacterChange::ItemGained { serial, reason })
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::items::{BagItem, ItemBook};

    #[test]
    fn counters_delays_and_vitals() {
        let mut p = vec![0u8; 362];
        p[1 + 4 * 2..1 + 4 * 3].copy_from_slice(&55u32.to_le_bytes());
        let Some(CharacterChange::Stats { values }) = decode_character_change(&WireMessage::new(3, 8, p)) else {
            panic!("stats");
        };
        assert_eq!((values.len(), values[2]), (80, 55));
        let mut d = 38u32.to_le_bytes().to_vec();
        d.extend([0u8; 38 * 4]);
        d[4 + 8..4 + 12].copy_from_slice(&1500u32.to_le_bytes());
        let delays = CharacterChange::PotionDelays { delays: vec![(2, 1500)] };
        assert_eq!(decode_character_change(&WireMessage::new(3, 60, d)), Some(delays));
        let hp = decode_character_change(&WireMessage::new(17, 13, 70_000u32.to_le_bytes().to_vec()));
        assert_eq!(hp, Some(CharacterChange::Vital { kind: 0, value: 70_000 }));
        // The two byte [17, 8] is the answer to a class skill, not a class change.
        assert_eq!(decode_character_change(&WireMessage::new(17, 8, vec![0, 1])), None);
    }

    #[test]
    fn a_split_stack_shows_twice() {
        let mut book = ItemBook::default();
        book.bag.push(BagItem { serial: 4, table_code: 18, item_index: 9, slot: 0, amount: 50, upgrade: 0 });
        let mut p = vec![0u8, 4, 0, 30, 9, 0, 20];
        assert!(book.apply(&WireMessage::new(13, 7, p.clone())));
        assert_eq!(book.bag.len(), 2);
        assert_eq!((book.bag[0].amount, book.bag[1].serial, book.bag[1].amount), (30, 9, 20));
        // All of the second one goes back: it is gone.
        p = vec![0, 9, 0, 0, 4, 0, 50];
        assert!(book.apply(&WireMessage::new(13, 9, p)));
        assert_eq!((book.bag.len(), book.bag[0].amount), (1, 50));
    }
}
