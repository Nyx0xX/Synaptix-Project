//! Packets of the play time limit, `[13, 143..147]`.

use crate::frame::RfFrame;
use crate::guild_wire::{packed, packet, Wire};
use crate::Result;

packet! {
    /// `[13, 143]`: at login. Times in seconds.
    (13, 143) _tl_status_info_zocl {
        dwFatigue: u32, wStatus: u16, dwRemainTime: u32, dwAccumPlayTime: u32,
    }
}
packet! {
    /// `[13, 146]`: whether the pause was long enough.
    (13, 146) _tl_logout_time_zocl { bEnable: i32, dwAccumLogoutTime: u32 }
}
packet! {
    /// `[13, 147]`.
    (13, 147) _tl_status_penalty_zocl { byRetCode: u8 }
}

impl _tl_status_info_zocl {
    /// `[13, 144]`: the same after a change.
    pub fn encode_update(&self) -> RfFrame {
        let mut frame = self.encode();
        frame.type1 = 144;
        frame
    }
}
