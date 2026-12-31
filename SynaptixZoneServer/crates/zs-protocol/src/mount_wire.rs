//! The mount slot state, an extension of SynaptixGuard (`shared/protocol/MountSystemProtocol.h`).

#![allow(non_snake_case, non_camel_case_types)]

use bytes::{BufMut, BytesMut};

use crate::frame::RfFrame;

/// `[250, 16]`. The equip and unequip requests are the native `[7, 9]` and `[7, 13]`.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _mount_state_zocl {
    pub dwCharacterSerial: u32,
    pub wZoneIndex: u16,
    pub bEquipped: bool,
    pub byTableCode: u8,
    pub wItemIndex: u16,
    pub wItemSerial: u16,
    pub u64Durability: u64,
    pub dwUptInfo: u32,
    pub byCsMethod: u8,
    pub dwT: u32,
}

impl _mount_state_zocl {
    pub const TYPE0: u8 = 250;
    pub const TYPE1: u8 = 16;
    pub const SIZE: usize = 29;

    pub fn encode(&self) -> RfFrame {
        let mut b = BytesMut::with_capacity(Self::SIZE);
        b.put_u32_le(self.dwCharacterSerial);
        b.put_u16_le(self.wZoneIndex);
        b.put_u8(u8::from(self.bEquipped));
        b.put_u8(self.byTableCode);
        b.put_u16_le(self.wItemIndex);
        b.put_u16_le(self.wItemSerial);
        b.put_u64_le(self.u64Durability);
        b.put_u32_le(self.dwUptInfo);
        b.put_u8(self.byCsMethod);
        b.put_u32_le(self.dwT);
        RfFrame::new(Self::TYPE0, Self::TYPE1, b.freeze())
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    /// The example of `docs/contract/MOUNT_PACKETS.md`.
    #[test]
    fn mount_state_has_the_documented_bytes() {
        let frame = _mount_state_zocl {
            dwCharacterSerial: 1001,
            wZoneIndex: 0,
            bEquipped: true,
            byTableCode: 7,
            wItemIndex: 2509,
            wItemSerial: 42,
            u64Durability: 1,
            dwUptInfo: 0x0FFF_FFFF,
            byCsMethod: 0,
            dwT: 0,
        }
        .encode();
        let hex: Vec<String> = frame.payload.iter().map(|b| format!("{b:02X}")).collect();
        assert_eq!(frame.payload.len(), _mount_state_zocl::SIZE);
        assert_eq!(
            hex.join(" "),
            "E9 03 00 00 00 00 01 07 CD 09 2A 00 01 00 00 00 00 00 00 00 FF FF FF 0F 00 00 00 00 00"
        );
    }
}
