//! `SynaptixGuard` custom in-band game packets (`[17, 110]` right-click buff cancel) and
//! `StatUncapProtocol.h` (`WireMode::Vanilla415` vs `WireMode::StatUncap32`) vitals/damage encoders.
//!
//! Verified 1:1 against `SynaptixGuard/src/shared/protocol/{Protocol.h, StatUncapProtocol.h}`
//! and `SynaptixClient/docs/PROTOCOL_CONCORDANCE.md` §6.
//!
//! A message is wide in `stat_uncap32` only when `Synaptix.dll` patches the client function that
//! reads it (`SynaptixGuard/src/client/mods/StatUncap.cpp`). The hooks are `[5, 7/8/9/25]`,
//! `[11, 2/3/12/14/133]` and `[17, 13/14]`; every other message keeps the 16 bit native layout.

#![allow(non_snake_case, non_camel_case_types)]

use bytes::{BufMut, BytesMut};

use crate::frame::RfFrame;
use crate::{check_exact_len, ProtocolError, WireMode};

/// SynaptixGuard Extension: `struct _effect_cancel_request_zocl` (`[17, 110]` C→S, `8B`)
/// Reference: `SynaptixGuard/src/shared/protocol/Protocol.h:22-29`.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _effect_cancel_request_zocl {
    pub byContType: u8,
    pub byReserved: u8,
    pub wEffectCode: u16,
    pub dwRawCode: u32,
}

impl _effect_cancel_request_zocl {
    pub const TYPE0: u8 = 17;
    pub const TYPE1: u8 = 110;
    pub const PAYLOAD_LEN: usize = 8;

    pub fn decode(p: &[u8]) -> Result<Self, ProtocolError> {
        check_exact_len(Self::TYPE0, Self::TYPE1, p, Self::PAYLOAD_LEN)?;
        Ok(Self {
            byContType: p[0],
            byReserved: p[1],
            wEffectCode: u16::from_le_bytes([p[2], p[3]]),
            dwRawCode: u32::from_le_bytes([p[4], p[5], p[6], p[7]]),
        })
    }

    pub fn encode(self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::PAYLOAD_LEN);
        buf.put_u8(self.byContType);
        buf.put_u8(self.byReserved);
        buf.put_u16_le(self.wEffectCode);
        buf.put_u32_le(self.dwRawCode);
        RfFrame::new(Self::TYPE0, Self::TYPE1, buf.freeze())
    }
}

/// `[11, 2]` Vitals Recover (`8B` in `Vanilla415` vs `16B` `_recover_zocl_32` in `StatUncap32`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _recover_zocl_32 {
    pub dwHP: u32,
    pub dwFP: u32,
    pub dwST: u32,
    pub dwDP: u32,
}

impl _recover_zocl_32 {
    pub fn encode_for_mode(self, mode: WireMode) -> RfFrame {
        match mode {
            WireMode::Vanilla415 => {
                let mut buf = BytesMut::with_capacity(8);
                buf.put_u16_le(self.dwHP.min(u16::MAX as u32) as u16);
                buf.put_u16_le(self.dwFP.min(u16::MAX as u32) as u16);
                buf.put_u16_le(self.dwST.min(u16::MAX as u32) as u16);
                buf.put_u16_le(self.dwDP.min(u16::MAX as u32) as u16);
                RfFrame::new(11, 2, buf.freeze())
            }
            WireMode::StatUncap32 => {
                let mut buf = BytesMut::with_capacity(16);
                buf.put_u32_le(self.dwHP);
                buf.put_u32_le(self.dwFP);
                buf.put_u32_le(self.dwST);
                buf.put_u32_le(self.dwDP);
                RfFrame::new(11, 2, buf.freeze())
            }
        }
    }
}

/// `[11, 3]` Max HFSP (`6B` in `Vanilla415` vs `12B` `_max_hfsp_zocl_32` in `StatUncap32`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _max_hfsp_zocl_32 {
    pub dwMaxHP: u32,
    pub dwMaxFP: u32,
    pub dwMaxST: u32,
}

impl _max_hfsp_zocl_32 {
    pub fn encode_for_mode(self, mode: WireMode) -> RfFrame {
        match mode {
            WireMode::Vanilla415 => {
                let mut buf = BytesMut::with_capacity(6);
                buf.put_u16_le(self.dwMaxHP.min(u16::MAX as u32) as u16);
                buf.put_u16_le(self.dwMaxFP.min(u16::MAX as u32) as u16);
                buf.put_u16_le(self.dwMaxST.min(u16::MAX as u32) as u16);
                RfFrame::new(11, 3, buf.freeze())
            }
            WireMode::StatUncap32 => {
                let mut buf = BytesMut::with_capacity(12);
                buf.put_u32_le(self.dwMaxHP);
                buf.put_u32_le(self.dwMaxFP);
                buf.put_u32_le(self.dwMaxST);
                RfFrame::new(11, 3, buf.freeze())
            }
        }
    }
}

/// Shield block (`-2`) and counter (`-1`) results of native `m_nDamage`; the client reads them in
/// place of a damage number (client `.c:347914`, `.c:410587`).
pub const DAMAGE_BLOCKED: u32 = u32::MAX - 1;
pub const DAMAGE_COUNTERED: u32 = u32::MAX;

/// Damage for a 16-bit field: large values stay below the two result codes.
#[inline]
pub fn damage_to_u16(damage: u32) -> u16 {
    match damage {
        DAMAGE_BLOCKED | DAMAGE_COUNTERED => damage as u16,
        _ => damage.min(0xFFFD) as u16,
    }
}

/// Combat target damage entry (`10B` in `Vanilla415` vs `14B` `_attack_dam_list_t_32` in `StatUncap32`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct _attack_dam_list_t_32 {
    pub byDstID: u8,
    pub dwDstSerial: u32,
    pub dwDamage: u32,
    pub bActive: u8,
    pub dwActiveDamage: u32,
}

impl _attack_dam_list_t_32 {
    /// The 10 byte native entry, for the attack messages that stay narrow in both modes.
    pub fn write_native(self, dst: &mut BytesMut) {
        self.write_for_mode(WireMode::Vanilla415, dst);
    }

    pub fn write_for_mode(self, mode: WireMode, dst: &mut BytesMut) {
        dst.put_u8(self.byDstID);
        dst.put_u32_le(self.dwDstSerial);
        match mode {
            WireMode::Vanilla415 => {
                dst.put_u16_le(damage_to_u16(self.dwDamage));
                dst.put_u8(self.bActive);
                dst.put_u16_le(damage_to_u16(self.dwActiveDamage));
            }
            WireMode::StatUncap32 => {
                dst.put_u32_le(self.dwDamage);
                dst.put_u8(self.bActive);
                dst.put_u32_le(self.dwActiveDamage);
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn stat_uncap_sizes_match_protocol_header_static_asserts() {
        let rec = _recover_zocl_32 {
            dwHP: 120_000,
            dwFP: 45_000,
            dwST: 30_000,
            dwDP: 15_000,
        };
        assert_eq!(rec.encode_for_mode(WireMode::Vanilla415).payload.len(), 8);
        assert_eq!(rec.encode_for_mode(WireMode::StatUncap32).payload.len(), 16);

        let max = _max_hfsp_zocl_32 {
            dwMaxHP: 150_000,
            dwMaxFP: 50_000,
            dwMaxST: 35_000,
        };
        assert_eq!(max.encode_for_mode(WireMode::Vanilla415).payload.len(), 6);
        assert_eq!(max.encode_for_mode(WireMode::StatUncap32).payload.len(), 12);

        let dam = _attack_dam_list_t_32 {
            byDstID: 0,
            dwDstSerial: 999,
            dwDamage: 85_000,
            bActive: 1,
            dwActiveDamage: 5_000,
        };
        let mut b16 = BytesMut::new();
        dam.write_for_mode(WireMode::Vanilla415, &mut b16);
        assert_eq!(b16.len(), 10);

        let mut b32 = BytesMut::new();
        dam.write_for_mode(WireMode::StatUncap32, &mut b32);
        assert_eq!(b32.len(), 14);
    }
}
