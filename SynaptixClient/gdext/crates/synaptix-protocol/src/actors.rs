//! Monsters and NPCs around the player: create, "already here" and destroy messages of the ZoneServer.
//! Layouts: `_monster_create_zocl` `[3,16]`, `_npc_create_zocl` `[3,17]`, `_monster_fixpositon_zocl` `[4,11]`,
//! `_npc_fixpositon_zocl` `[4,12]`, `_monster_real_move_zocl` `[4,22]`, destroy `[3,24]` and `[3,25]`.
//! Positions are RF units, as sent (`short[3]`).

use serde::{Deserialize, Serialize};

use crate::frame::WireMessage;

#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
pub struct ActorAppeared {
    pub npc: bool,
    /// Row number in the monster or NPC table.
    pub rec_index: u16,
    pub net_index: u16,
    pub serial: u32,
    pub pos: [f32; 3],
    pub yaw: Option<u8>,
    pub target_xz: Option<[f32; 2]>,
    /// True for a spawn that just happened, false for an actor that was already there.
    pub fresh: bool,
}

#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
pub struct ActorGone {
    pub npc: bool,
    pub net_index: u16,
    pub serial: u32,
    /// Monster destroy code (0 died, 1 left view). Always 1 for an NPC.
    pub reason: u8,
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

fn short3(p: &[u8], o: usize) -> [f32; 3] {
    [short_at(p, o), short_at(p, o + 2), short_at(p, o + 4)]
}

/// `None` for any other message or a payload that is too short.
pub fn decode_actor_appeared(msg: &WireMessage) -> Option<ActorAppeared> {
    let p = msg.payload.as_slice();
    let (npc, len, fresh) = match (msg.msg_type, msg.sub_type) {
        (3, 16) => (false, 17, true),
        (3, 17) => (true, 14, true),
        (4, 11) => (false, 19, false),
        (4, 12) => (true, 16, false),
        (4, 22) => (false, 22, false),
        _ => return None,
    };
    if p.len() < len {
        return None;
    }
    let (pos, yaw, target_xz) = match (msg.msg_type, msg.sub_type) {
        (3, 16) => (short3(p, 8), Some(p[14]), None),
        (3, 17) => (short3(p, 8), None, None),
        (4, 11) => (short3(p, 10), Some(p[16]), None),
        (4, 12) => (short3(p, 10), None, None),
        _ => (short3(p, 10), None, Some([short_at(p, 16), short_at(p, 18)])),
    };
    Some(ActorAppeared {
        npc,
        rec_index: u16_at(p, 0),
        net_index: u16_at(p, 2),
        serial: u32_at(p, 4),
        pos,
        yaw,
        target_xz,
        fresh,
    })
}

pub fn decode_actor_gone(msg: &WireMessage) -> Option<ActorGone> {
    let p = msg.payload.as_slice();
    let (npc, len) = match (msg.msg_type, msg.sub_type) {
        (3, 24) => (false, 7),
        (3, 25) => (true, 6),
        _ => return None,
    };
    if p.len() < len {
        return None;
    }
    Some(ActorGone {
        npc,
        net_index: u16_at(p, 0),
        serial: u32_at(p, 2),
        reason: if npc { 1 } else { p[6] },
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    fn le(parts: &[&[u8]]) -> Vec<u8> {
        parts.concat()
    }

    #[test]
    fn monster_already_there_standing() {
        let p = le(&[
            &7u16.to_le_bytes(), &42u16.to_le_bytes(), &0x1000_0005u32.to_le_bytes(), &0u16.to_le_bytes(),
            &(-5260i16).to_le_bytes(), &551i16.to_le_bytes(), &5244i16.to_le_bytes(), &[128], &0u16.to_le_bytes(),
        ]);
        let a = decode_actor_appeared(&WireMessage::new(4, 11, p)).expect("decodes");
        assert!(!a.npc && !a.fresh);
        assert_eq!((a.rec_index, a.net_index, a.serial), (7, 42, 0x1000_0005));
        assert_eq!(a.pos, [-5260.0, 551.0, 5244.0]);
        assert_eq!(a.yaw, Some(128));
    }

    #[test]
    fn monster_already_there_moving() {
        let p = le(&[
            &7u16.to_le_bytes(), &1u16.to_le_bytes(), &9u32.to_le_bytes(), &0u16.to_le_bytes(),
            &1i16.to_le_bytes(), &2i16.to_le_bytes(), &3i16.to_le_bytes(),
            &(-4i16).to_le_bytes(), &5i16.to_le_bytes(), &0u16.to_le_bytes(),
        ]);
        let a = decode_actor_appeared(&WireMessage::new(4, 22, p)).expect("decodes");
        assert_eq!(a.pos, [1.0, 2.0, 3.0]);
        assert_eq!(a.target_xz, Some([-4.0, 5.0]));
    }

    #[test]
    fn npc_and_destroy() {
        let p = le(&[
            &3u16.to_le_bytes(), &2u16.to_le_bytes(), &0x0200_0001u32.to_le_bytes(), &0u16.to_le_bytes(),
            &10i16.to_le_bytes(), &20i16.to_le_bytes(), &30i16.to_le_bytes(),
        ]);
        let a = decode_actor_appeared(&WireMessage::new(4, 12, p)).expect("decodes");
        assert!(a.npc);
        assert_eq!(a.pos, [10.0, 20.0, 30.0]);
        let g = le(&[&42u16.to_le_bytes(), &0x1000_0005u32.to_le_bytes(), &[0]]);
        let gone = decode_actor_gone(&WireMessage::new(3, 24, g)).expect("decodes");
        assert_eq!((gone.net_index, gone.serial, gone.reason), (42, 0x1000_0005, 0));
    }

    #[test]
    fn short_or_foreign_is_none() {
        assert!(decode_actor_appeared(&WireMessage::new(4, 11, vec![0; 18])).is_none());
        assert!(decode_actor_appeared(&WireMessage::new(4, 5, vec![0; 40])).is_none());
        assert!(decode_actor_gone(&WireMessage::new(3, 25, vec![0; 5])).is_none());
    }
}
