//! Packets of the transport ship, `[33, 1..6]`.

use crate::frame::RfFrame;
use crate::guild_wire::{packed, packet, Wire};
use crate::Result;

packet! {
    /// `[33, 1]`: `dwPassSec` holds milliseconds, despite its name.
    (33, 1) _trans_ship_state_inform_zocl {
        bAnchor: u8, bHurry: u8, byDirect: u8, dwPassSec: u32,
    }
}
packet! {
    /// `[33, 2]`.
    (33, 2) _trans_ship_kick_inform_zocl { sDum: u8 }
}
packet! {
    /// `[33, 3]`: whether the ticket was good; its serial or 0xFFFF.
    (33, 3) _trans_ship_ticket_pass_inform_zocl { bPass: u8, wTicketSerial: u16 }
}
packet! {
    /// `[33, 4]`: tickets that an NPC has left.
    (33, 4) _trans_ship_ticket_inform_zocl {
        dwNpcSerial: u32, byToBase: u8, wBaseTickets: u16, byToPlatform: u8, wPlatformTickets: u16,
    }
}
packet! {
    /// `[33, 5]`: another ride for who is still on the ship.
    (33, 5) _trans_ship_renew_ticket_request_clzo { wTicketItemSerial: u16 }
}
packet! {
    /// `[33, 6]`.
    (33, 6) _trans_ship_renew_ticket_result_zocl { byErrCode: u8 }
}
