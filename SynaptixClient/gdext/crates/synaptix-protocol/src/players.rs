//! Other players: where they were seen (`[4, 9]`, `[4, 21]`, `[3, 36]`) and what they look like
//! (`[3, 31]`, `[3, 32]`, `[3, 34]`, `[3, 61]`), asked with `[3, 30]`.

use serde::{Deserialize, Serialize};

use crate::frame::WireMessage;

/// `[3, 30] byReqType`: everything, or only what is worn.
pub const SHAPE_ALL: u8 = 0;
pub const SHAPE_PART: u8 = 1;

#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
pub struct PlayerSighting {
    pub serial: u32,
    pub net_index: u16,
    pub equip_ver: u16,
    pub race_code: u8,
    /// `dwStateFlag`, bit for bit.
    pub state_bits: i64,
    pub color: u8,
    pub pos: [f32; 3],
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
pub struct PlayerPart {
    pub slot: u8,
    /// Row of the armour or weapon table; 65535 = nothing worn.
    pub part_index: u16,
    /// Upgrade level.
    pub level: u8,
}

/// One appearance message. A field that the message does not carry is `None`.
#[derive(Debug, Clone, Default, PartialEq, Serialize, Deserialize)]
pub struct PlayerShape {
    pub serial: u32,
    pub net_index: u16,
    pub equip_ver: Option<u16>,
    pub name: Option<String>,
    pub guild_serial: Option<u32>,
    pub record_index: Option<u8>,
    pub face: Option<u8>,
    pub hair: Option<u8>,
    pub user_grade: Option<u8>,
    pub color: Option<u8>,
    pub honor_rank: Option<u8>,
    pub parts: Vec<PlayerPart>,
    pub unit_parts: Option<[u8; 6]>,
}

fn u16_at(p: &[u8], o: usize) -> u16 {
    u16::from_le_bytes([p[o], p[o + 1]])
}

fn u32_at(p: &[u8], o: usize) -> u32 {
    u32::from_le_bytes([p[o], p[o + 1], p[o + 2], p[o + 3]])
}

fn short_at(p: &[u8], o: usize) -> f32 {
    f32::from(u16_at(p, o) as i16)
}

fn bits_at(p: &[u8], o: usize) -> i64 {
    i64::from(u32_at(p, o)) | (i64::from(u32_at(p, o + 4) as i32) << 32)
}

/// `[3, 30]`.
pub fn build_player_shape_request(net_index: u16, req_type: u8) -> WireMessage {
    let n = net_index.to_le_bytes();
    WireMessage::new(3, 30, vec![n[0], n[1], req_type, 0])
}

/// `None` for any other message or a payload that is too short.
pub fn decode_player_sighting(msg: &WireMessage) -> Option<PlayerSighting> {
    let p = msg.payload.as_slice();
    // (length, race, position, state bits, colour)
    let (len, race, pos, bits, color) = match (msg.msg_type, msg.sub_type) {
        (4, 9) => (34, 8, 9, 17, 33),
        (4, 21) => (41, 8, 9, 21, 40),
        (3, 36) => (35, 14, 8, 16, 34),
        _ => return None,
    };
    if p.len() < len {
        return None;
    }
    Some(PlayerSighting {
        net_index: u16_at(p, 0),
        serial: u32_at(p, 2),
        equip_ver: u16_at(p, 6),
        race_code: p[race],
        state_bits: bits_at(p, bits),
        color: p[color],
        pos: [short_at(p, pos), short_at(p, pos + 2), short_at(p, pos + 4)],
    })
}

fn parts_at(p: &[u8], o: usize) -> Vec<PlayerPart> {
    (0..8u8)
        .map(|slot| {
            let at = o + usize::from(slot) * 3;
            PlayerPart { slot, part_index: u16_at(p, at), level: p[at + 2] }
        })
        .collect()
}

fn units_at(p: &[u8], o: usize) -> Option<[u8; 6]> {
    p.get(o..o + 6).and_then(|s| s.try_into().ok())
}

/// `[3, 31]`, `[3, 32]`, `[3, 34]` and `[3, 61]`.
pub fn decode_player_shape(msg: &WireMessage) -> Option<PlayerShape> {
    let p = msg.payload.as_slice();
    let len = match (msg.msg_type, msg.sub_type) {
        (3, 31) => 68,
        (3, 32) => 42,
        (3, 34) => 12,
        (3, 61) => 23,
        _ => return None,
    };
    if p.len() < len {
        return None;
    }
    let mut shape = PlayerShape { net_index: u16_at(p, 0), serial: u32_at(p, 2), ..Default::default() };
    let text = |s: &[u8]| {
        let end = s.iter().position(|&b| b == 0).unwrap_or(s.len());
        String::from_utf8_lossy(&s[..end]).into_owned()
    };
    match msg.sub_type {
        31 => {
            shape.equip_ver = Some(u16_at(p, 6));
            shape.record_index = Some(p[9]);
            shape.face = Some(p[10]);
            shape.hair = Some(p[11]);
            shape.parts = parts_at(p, 12);
            shape.user_grade = Some(p[36]);
            shape.guild_serial = Some(u32_at(p, 37));
            shape.name = Some(text(&p[41..58]));
            shape.color = Some(p[58]);
            shape.honor_rank = Some(p[59]);
            shape.unit_parts = units_at(p, 62);
        }
        32 => {
            shape.equip_ver = Some(u16_at(p, 6));
            shape.parts = parts_at(p, 9);
            shape.honor_rank = Some(p[33]);
            shape.unit_parts = units_at(p, 36);
        }
        34 => {
            shape.equip_ver = Some(u16_at(p, 6));
            shape.parts = vec![PlayerPart { slot: p[8], part_index: u16_at(p, 9), level: p[11] }];
        }
        _ => shape.name = Some(text(&p[6..23])),
    }
    Some(shape)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn full_shape() {
        let mut p = vec![0u8; 68];
        p[0..2].copy_from_slice(&3u16.to_le_bytes());
        p[2..6].copy_from_slice(&77u32.to_le_bytes());
        p[6..8].copy_from_slice(&5u16.to_le_bytes());
        p[9] = 2;
        p[12 + 18..12 + 20].copy_from_slice(&1200u16.to_le_bytes());
        p[12 + 20] = 4;
        p[37..41].copy_from_slice(&u32::MAX.to_le_bytes());
        p[41..44].copy_from_slice(b"Ann");
        let s = decode_player_shape(&WireMessage::new(3, 31, p.clone())).unwrap();
        assert_eq!((s.net_index, s.serial, s.equip_ver), (3, 77, Some(5)));
        assert_eq!((s.name.as_deref(), s.record_index, s.guild_serial), (Some("Ann"), Some(2), Some(u32::MAX)));
        assert_eq!(s.parts[6], PlayerPart { slot: 6, part_index: 1200, level: 4 });
        p.pop();
        assert!(decode_player_shape(&WireMessage::new(3, 31, p)).is_none());
    }

    #[test]
    fn one_part_and_sighting() {
        let p = vec![3, 0, 9, 0, 0, 0, 6, 0, 4, 0xFF, 0xFF, 0];
        let s = decode_player_shape(&WireMessage::new(3, 34, p)).unwrap();
        assert_eq!(s.parts, vec![PlayerPart { slot: 4, part_index: 65535, level: 0 }]);
        assert!(s.name.is_none());
        let mut v = vec![0u8; 35];
        v[2] = 8;
        v[8..10].copy_from_slice(&(-100i16).to_le_bytes());
        v[14] = 3;
        v[23] = 0x80;
        let seen = decode_player_sighting(&WireMessage::new(3, 36, v)).unwrap();
        assert_eq!((seen.serial, seen.race_code, seen.pos[0]), (8, 3, -100.0));
        assert_eq!(seen.state_bits, i64::MIN);
        assert_eq!(build_player_shape_request(0x0102, SHAPE_PART).payload, vec![2, 1, 1, 0]);
    }
}
