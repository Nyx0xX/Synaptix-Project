//! The automatic miners: the two machines of the guilds that own a settlement (`[14, 14..28]`) and
//! the machine a player puts on a vein (`[14, 42..67]`). All layouts are the packed structs of the
//! AoP 4.15 server (`.h`: `_pt_automine_*`, `_personal_automine_*`, `_personal_amine_*`).

#![allow(non_snake_case, non_camel_case_types)]

use crate::frame::RfFrame;
use crate::guild_wire::{list_packet, packed, packet, Wire};
use crate::Result;

packed! {
    /// `_INVENKEY`: place, item table and row.
    _INVENKEY { bySlotIndex: u8, byTableCode: u8, wItemIndex: u16 }
}
packed! {
    /// `_AUTOMINE_SLOT`, 12 B.
    _automine_slot { nLumpIndex: i32, item: _INVENKEY, nOverlapNum: i32 }
}

// The machine of a guild ---------------------------------------------------------------------

packet! {
    /// `[14, 20]`.
    (14, 20) _pt_automine_selectore_clzo { bySelected: u8 }
}
packet! {
    /// `[14, 21]`: `dwSrcK` and `dwDstKey` are item keys. The original does not use the target.
    (14, 21) _pt_automine_getoutore_clzo {
        bySrcPage: u8, dwSrcK: _INVENKEY, byDstBag: u8, dwDstKey: u32, byOverlapNum: u8,
    }
}
packet! {
    /// `[14, 23]`.
    (14, 23) _pt_automine_moveore_clzo { bySrcPage: u8, bySrcSlot: u8, byDstPage: u8, byDstSlot: u8 }
}
packet! {
    /// `[14, 24]`.
    (14, 24) _pt_automine_charge_clzo { nCharge: i32, nGold: i32 }
}
packet! {
    /// `[14, 26]`.
    (14, 26) _pt_automine_merge_clzo { byPage: u8, item: _INVENKEY, byOverlapNum: u8 }
}
list_packet! {
    /// `[14, 16]`.
    (14, 16) _pt_automine_info_zocl [bySlotCnt] {
        byCollisionType: u8, byRace: u8, dwGuildSerial: u32, dwGMasterSerial: u32, bWorking: u8,
        bySelectedOre: u8, dwBatteryGage: u32,
    } slot: _automine_slot
}
packet! {
    /// `[14, 22]`.
    (14, 22) _pt_automine_getoutore_zocl { byRetCode: u8, wItemSerial: u16 }
}
packet! {
    /// `[14, 25]`: one more ore, only while the window is open.
    (14, 25) _pt_automine_state_zocl { bySelectOre: u8, dwGage: u32, byPage: u8, item: _INVENKEY }
}
packet! {
    /// `[14, 27]`: `byType` is the minor number of the request.
    (14, 27) _pt_automine_result_zocl { byType: u8, byRetCode: u8 }
}

// The machine of a player --------------------------------------------------------------------

packet! {
    /// `[14, 42]`.
    (14, 42) _personal_amine_make_storage_clzo { dwAvatorSerial: u32 }
}
packet! {
    /// `[14, 43]`.
    (14, 43) _personal_amine_make_storage_zocl { dwAvatorSerial: u32, dwTotGold: u32 }
}
packet! {
    /// `[14, 44]`.
    (14, 44) _personal_automine_install_clzo { byMineDummyIndex: u8, wItemSerial: u16 }
}
packet! {
    /// `[14, 45]`.
    (14, 45) _personal_automine_install_zocl {
        dwObjSerial: u32, wObjIndex: u16, dwOwnerSerial: u32, wItemTblIndex: u16, wItemSerial: u16,
        fPos: [f32; 3], byFilledSlotCnt: u8,
    }
}
packet! {
    /// `[14, 46]`.
    (14, 46) _personal_automine_uninstall_clzo { dwObjSerial: u32, wItemSerial: u16 }
}
packed! {
    _personal_automine_battery { dwDur: u32, wSerial: u16 }
}
list_packet! {
    /// `[14, 47]` to the owner: the batteries that are back in the bag.
    (14, 47) _personal_automine_uninstall_zocl [byCnt] {
        dwObjSerial: u32, byActType: u8, dwOwnerSerial: u32, wItemSerial: u16,
    } battery: _personal_automine_battery
}
packet! {
    /// `[14, 48]`.
    (14, 48) _personal_automine_selore_clzo { dwObjSerial: u32, bySelectOre: u8 }
}
packet! {
    /// `[14, 49]`.
    (14, 49) _personal_automine_selore_zocl { dwObjSerial: u32, bySelectOre: u8 }
}
packet! {
    /// `[14, 50]`.
    (14, 50) _personal_automine_battery_insert_clzo { dwObjSerial: u32, byInPos: u8, wItemSerial: u16 }
}
packet! {
    /// `[14, 51]`.
    (14, 51) _personal_automine_battery_insert_zocl { dwObjSerial: u32, dwOwnerSerial: u32, wItemSerial: u16 }
}
packet! {
    /// `[14, 52]`.
    (14, 52) _personal_automine_battery_extract_clzo { dwObjSerial: u32, byPos: u8, bySlotIdx: u8 }
}
packet! {
    /// `[14, 53]`.
    (14, 53) _personal_automine_battery_extract_zocl {
        dwObjSerial: u32, wSerial: u16, dwDur: u32, byRetCode: u8,
    }
}
packet! {
    /// `[14, 54]`: a battery is empty and gone.
    (14, 54) _personal_automine_delbattery_zocl { dwObjSerial: u32, bySlot: u8 }
}
packed! {
    _personal_amine_change { wItemIndex: u16, dwDur: u32, wItemSerial: u16 }
}
list_packet! {
    /// `[14, 55]`: the ore of the storage bag that changed.
    (14, 55) _personal_amine_mineore_zocl [byChangedNum] {
        dwObjSerial: u32, m_byUseBattery: u8, dwBattery: u32,
    } change: _personal_amine_change
}
packet! {
    /// `[14, 56]`.
    (14, 56) _personal_automine_popore_clzo {
        wItemSerial: u16, byNum: u8, byStorageIndex_L: u8, byStorageIndex_R: u8,
    }
}
packet! {
    /// `[14, 57]`.
    (14, 57) _personal_automine_popore_zocl { wItemSerial: u16, byNum: u8 }
}
packet! {
    /// `[14, 58]`: 0 no room, 1 no battery, 2 no ore left in the world.
    (14, 58) _personal_automine_stop_zocl {
        dwObjSerial: u32, dwOwnerSerial: u32, byStopType: u8, wItemSerial: u16,
    }
}
packet! {
    /// `[14, 59]` for someone who comes near.
    (14, 59) _personal_amine_fixpos_zocl {
        dwObjSerial: u32, wObjIndex: u16, fFixPos: [f32; 3], byAct: u8, wItemTblIndex: u16,
        wItemSerial: u16, dwOwnerSeiral: u32,
    }
}
packet! {
    /// `[14, 60]`: HP in 1/10000.
    (14, 60) _personal_automine_alter_dur_zocl { dwObjSerial: u32, wHPRate: u16 }
}
packet! {
    /// `[14, 61]` and, with the same body, `[14, 63]`.
    (14, 61) _personal_automine_ui_open_clzo { bIsOpen: u8 }
}
packet! {
    /// `[14, 62]`.
    (14, 62) _personal_amine_errmsg_zocl { byErrCode: u8 }
}
packet! {
    /// `[14, 64]`.
    (14, 64) _personal_amine_infoui_open_zocl { dwObjSerial: u32, dwBattery: [u32; 2] }
}
packet! {
    /// `[14, 65]` to everybody around: 0 taken back, 1 destroyed, 2 the owner left.
    (14, 65) _personal_automine_uninstall_circle_zocl { dwObjSerial: u32, byActType: u8 }
}
packet! {
    /// `[14, 66]` to the owner: the machine is under attack.
    (14, 66) _personal_automine_attacked_zocl { wItemSerial: u16 }
}
packet! {
    /// `[14, 67]` to the owner, at changes and once a minute.
    (14, 67) _personal_automine_current_state_zocl {
        wItemSerial: u16, byFilledSlotCnt: u8, dwBatteryGage: u32,
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    /// The sizes of the native `size()` methods (`.c:307230-307330`, `.c:311370-311560`).
    #[test]
    fn packets_have_the_native_sizes() {
        let size = |frame: RfFrame| frame.payload.len();
        assert_eq!(size(_pt_automine_info_zocl::default().encode()), 17);
        let slot = vec![_automine_slot::default(); 80];
        assert_eq!(size(_pt_automine_info_zocl { slot, ..Default::default() }.encode()), 977);
        assert_eq!(size(_pt_automine_state_zocl::default().encode()), 10);
        assert_eq!(size(_personal_automine_install_zocl::default().encode()), 27);
        assert_eq!(size(_personal_amine_fixpos_zocl::default().encode()), 27);
        assert_eq!(size(_personal_automine_uninstall_zocl::default().encode()), 12);
        let battery = vec![_personal_automine_battery::default(); 2];
        assert_eq!(size(_personal_automine_uninstall_zocl { battery, ..Default::default() }.encode()), 24);
        assert_eq!(size(_personal_automine_battery_extract_zocl::default().encode()), 11);
        assert_eq!(size(_personal_automine_stop_zocl::default().encode()), 11);
        assert_eq!(size(_personal_automine_current_state_zocl::default().encode()), 7);
    }
}
