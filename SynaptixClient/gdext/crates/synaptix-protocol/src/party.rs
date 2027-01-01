//! Party messages `[16, *]`: decoding and the requests the session builds from a sub type and payload.
//! Refused results carry the serial `0xFFFF_FFFF` or the byte `0xFF`.

use serde::{Deserialize, Serialize};

const NAME_LEN: usize = 17;

#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
pub struct PartyListed {
    pub serial: u32,
    pub net_index: u16,
    pub name: String,
}

#[derive(Debug, Clone, PartialEq, Serialize, Deserialize)]
pub enum PartyEvent {
    /// `[16, 2]`, and `[16, 33]` with the leader's name.
    Invited { leader_index: u16, leader_serial: u32, leader_name: String, by_name: bool },
    /// `[16, 5]`: somebody asks to join the own party.
    Applied { applicant_index: u16, applicant_serial: u32 },
    /// `[16, 7]`: the others, leader first.
    List { loot_mode: u8, members: Vec<PartyListed> },
    /// `[16, 8]`
    Joined { member: PartyListed, loot_mode: u8 },
    /// `[16, 10]`
    Left { serial: u32, world_exit: bool },
    /// `[16, 12]`
    Kicked { serial: u32 },
    /// `[16, 14]`
    Disbanded { ok: bool },
    /// `[16, 16]`
    Leader { serial: u32 },
    /// `[16, 18]`: `None` when refused.
    Lock { locked: Option<bool> },
    /// `[16, 29]`: `None` when refused.
    LootMode { mode: Option<u8> },
    /// `[16, 19]`
    State {
        serial: u32,
        hp_ratio: f32,
        fp_ratio: f32,
        sp_ratio: f32,
        level: u8,
        map_index: u8,
        x: i16,
        z: i16,
        effects: Vec<(u16, u8)>,
    },
    /// `[16, 20]`, `[16, 21]`, `[16, 22]`: 0 HP, 1 FP, 2 SP.
    Vital { serial: u32, kind: u8, ratio: f32 },
    /// `[16, 23]`
    Level { serial: u32, level: u8 },
    /// `[16, 24]`
    Place { serial: u32, map_index: u8, x: i16, z: i16 },
    /// `[16, 26]`
    Effect { serial: u32, added: bool, code: u16, level: u8 },
    /// `[16, 30]`: a member picked an item up.
    LootTaken { serial: u32, table_code: u8, item_index: u16, amount: u8 },
    /// `[16, 32]`: an invitation by name was refused.
    Refused { code: u8 },
    /// `[16, 66]`
    LevelGap,
}

struct Reader<'a>(&'a [u8], usize);

impl Reader<'_> {
    fn u8(&mut self) -> Option<u8> {
        let v = *self.0.get(self.1)?;
        self.1 += 1;
        Some(v)
    }
    fn u16(&mut self) -> Option<u16> {
        Some(u16::from_le_bytes([self.u8()?, self.u8()?]))
    }
    fn u32(&mut self) -> Option<u32> {
        Some(u32::from(self.u16()?) | (u32::from(self.u16()?) << 16))
    }
    fn name(&mut self) -> Option<String> {
        let bytes = self.0.get(self.1..self.1 + NAME_LEN)?;
        self.1 += NAME_LEN;
        let end = bytes.iter().position(|&b| b == 0).unwrap_or(NAME_LEN);
        Some(String::from_utf8_lossy(&bytes[..end]).into_owned())
    }
    fn ratio(&mut self) -> Option<f32> {
        Some((f32::from(self.u16()?) / 10000.0).clamp(0.0, 1.0))
    }
}

/// `None` for a sub type that is not handled or a payload that is too short.
pub fn decode_party(sub_type: u8, payload: &[u8]) -> Option<PartyEvent> {
    let mut r = Reader(payload, 0);
    Some(match sub_type {
        2 => PartyEvent::Invited {
            leader_index: r.u16()?,
            leader_serial: r.u32()?,
            leader_name: String::new(),
            by_name: false,
        },
        33 => PartyEvent::Invited {
            leader_index: r.u16()?,
            leader_serial: r.u32()?,
            leader_name: r.name()?,
            by_name: true,
        },
        5 => PartyEvent::Applied { applicant_index: r.u16()?, applicant_serial: r.u32()? },
        7 => {
            let loot_mode = r.u8()?;
            let count = r.u8()?;
            let mut members = Vec::with_capacity(usize::from(count));
            for _ in 0..count {
                let serial = r.u32()?;
                let name = r.name()?;
                members.push(PartyListed { serial, net_index: r.u16()?, name });
            }
            PartyEvent::List { loot_mode, members }
        }
        8 => {
            let serial = r.u32()?;
            let name = r.name()?;
            let loot_mode = r.u8()?;
            PartyEvent::Joined { member: PartyListed { serial, net_index: r.u16()?, name }, loot_mode }
        }
        10 => PartyEvent::Left { serial: r.u32()?, world_exit: r.u8()? != 0 },
        12 => PartyEvent::Kicked { serial: r.u32()? },
        14 => PartyEvent::Disbanded { ok: r.u8()? != 0 },
        16 => PartyEvent::Leader { serial: r.u32()? },
        18 => PartyEvent::Lock { locked: Some(r.u8()?).filter(|&v| v != 0xFF).map(|v| v != 0) },
        19 => {
            let serial = r.u32()?;
            let (hp_ratio, fp_ratio, sp_ratio) = (r.ratio()?, r.ratio()?, r.ratio()?);
            let (level, map_index) = (r.u8()?, r.u8()?);
            let (x, z) = (r.u16()? as i16, r.u16()? as i16);
            let count = r.u8()?;
            let mut effects = Vec::new();
            for _ in 0..count {
                // The list may be cut short; what arrived is used.
                let (Some(code), Some(level)) = (r.u16(), r.u8()) else { break };
                effects.push((code, level));
            }
            PartyEvent::State { serial, hp_ratio, fp_ratio, sp_ratio, level, map_index, x, z, effects }
        }
        20..=22 => PartyEvent::Vital { serial: r.u32()?, kind: sub_type - 20, ratio: r.ratio()? },
        23 => PartyEvent::Level { serial: r.u32()?, level: r.u8()? },
        24 => PartyEvent::Place {
            serial: r.u32()?,
            map_index: r.u8()?,
            x: r.u16()? as i16,
            z: r.u16()? as i16,
        },
        26 => PartyEvent::Effect {
            serial: r.u32()?,
            added: r.u8()? == 0,
            code: r.u16()?,
            level: r.u8()?,
        },
        29 => PartyEvent::LootMode { mode: Some(r.u8()?).filter(|&v| v != 0xFF) },
        30 => PartyEvent::LootTaken {
            serial: r.u32()?,
            table_code: r.u8()?,
            item_index: r.u16()?,
            amount: r.u8()?,
        },
        32 => PartyEvent::Refused { code: r.u8()? },
        66 => PartyEvent::LevelGap,
        _ => return None,
    })
}

/// `[16, 4]`: ask the leader at `leader_index` to be taken in.
pub fn apply_payload(leader_index: u16) -> (u8, Vec<u8>) {
    (4, leader_index.to_le_bytes().to_vec())
}

/// `[16, 6]`: the leader takes an applicant. There is no refusal message.
pub fn accept_applicant_payload(applicant_index: u16, applicant_serial: u32) -> (u8, Vec<u8>) {
    let mut p = applicant_index.to_le_bytes().to_vec();
    p.extend_from_slice(&applicant_serial.to_le_bytes());
    (6, p)
}

/// `[16, 34]`: answer to an invitation by name. A code other than 0 refuses.
pub fn away_answer_payload(accept: bool, leader_index: u16, leader_serial: u32) -> (u8, Vec<u8>) {
    let mut p = vec![u8::from(!accept)];
    p.extend_from_slice(&leader_index.to_le_bytes());
    p.extend_from_slice(&leader_serial.to_le_bytes());
    (34, p)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn named(name: &str) -> Vec<u8> {
        let mut v = name.as_bytes().to_vec();
        v.resize(NAME_LEN, 0);
        v
    }

    #[test]
    fn list_of_eleven_others_is_read_whole() {
        let mut p = vec![2u8, 11];
        for i in 0..11u16 {
            p.extend_from_slice(&(100 + u32::from(i)).to_le_bytes());
            p.extend(named(&format!("M{i}")));
            p.extend_from_slice(&i.to_le_bytes());
        }
        let Some(PartyEvent::List { loot_mode, members }) = decode_party(7, &p) else { panic!() };
        assert_eq!((loot_mode, members.len()), (2, 11));
        assert_eq!(members[10], PartyListed { serial: 110, net_index: 10, name: "M10".into() });
        assert_eq!(decode_party(7, &p[..p.len() - 1]), None);
    }

    #[test]
    fn state_effects_refusals_and_requests() {
        let mut p = 7u32.to_le_bytes().to_vec();
        for v in [5000u16, 10000, 12000] {
            p.extend_from_slice(&v.to_le_bytes());
        }
        p.extend([30, 1]);
        p.extend_from_slice(&(-200i16).to_le_bytes());
        p.extend_from_slice(&300i16.to_le_bytes());
        p.extend([1, 5, 16, 2]);
        let Some(PartyEvent::State { hp_ratio, sp_ratio, x, z, effects, .. }) = decode_party(19, &p) else { panic!() };
        assert_eq!((hp_ratio, sp_ratio, x, z, effects), (0.5, 1.0, -200, 300, vec![(0x1005, 2)]));
        assert_eq!(decode_party(18, &[0xFF]), Some(PartyEvent::Lock { locked: None }));
        assert_eq!(decode_party(29, &[1]), Some(PartyEvent::LootMode { mode: Some(1) }));
        assert_eq!(decode_party(25, &[0; 8]), None);
        assert_eq!(accept_applicant_payload(3, 9), (6, vec![3, 0, 9, 0, 0, 0]));
        assert_eq!(away_answer_payload(false, 1, 2), (34, vec![1, 1, 0, 2, 0, 0, 0]));
    }
}
