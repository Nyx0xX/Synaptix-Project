//! Small informs and answers that belong to no larger system.

use crate::frame::RfFrame;
use crate::guild_wire::{packed, packet, Wire};
use crate::Result;

packet! {
    /// `[1, 16]`: why the server closes the line (`.c:124196`).
    (1, 16) _server_notify_inform_zone { wMsgCode: u16, dwPushIP: u32 }
}
packet! {
    /// `[3, 39]`: a player leaves the map, told to who saw it (`.c:52258`).
    (3, 39) _player_map_out_zocl { byMapOutType: u8, dwSerial: u32, byNextMap: u8 }
}
packet! {
    /// `[4, 41]`: weapons of a player that shine because of their upgrades (`.c:54985`).
    (4, 41) _state_inform_ex_zocl { dwSerial: u32, dwStateFlagEx: [u32; 2] }
}
packet! {
    /// `[5, 5]`.
    (5, 5) _attack_test_request_clzo {
        byEffectCode: u8, byEffectIndex: u8, wBulletSerial: u16, byWeaponPart: u8, zTar: [i16; 2],
    }
}
packet! {
    /// `[5, 12]`: a shot at nothing (`.c:101642`).
    (5, 12) _attack_test_inform_zocl {
        dwAtterSerial: u32, wBulletIndex: u16, byEffectCode: u8, byEffectIndex: u8,
        byEffectLv: u8, byWeaponPart: u8, zTar: [i16; 2],
    }
}
packet! {
    /// `[7, 47]`: answer to the soccer ball request.
    (7, 47) _use_soccer_ball_result_zocl { byRet: u8, wSerial: u16 }
}
packet! {
    /// `[7, 48]`: a player takes the ball or puts it away, told to who sees it.
    (7, 48) _use_soccer_ball_inform_zocl { dwObjSerial: u32, wItemIndex: u16, bTake: bool }
}
packet! {
    /// `[8, 6]`: the region of the map the player stands in (`.c:96977`).
    (8, 6) _alter_region_inform_zocl { wRegionIndex: u16 }
}
packet! {
    /// `[11, 30]`: EXP for the kill of a party member (`.c:56501`).
    (11, 30) _alter_exp_party_inform_zocl { fExp: f32 }
}
packet! {
    /// `[11, 33]`: gifts chosen in a PC room.
    (11, 33) _pc_room_reward_info_clzo { dwPcRoomIndex: u32, bySelect_ItemIndex: [u8; 5] }
}
packet! {
    /// `[13, 110]`: place of a group target that the player cannot see (`.c:118185`).
    (13, 110) _refresh_group_target_position_inform_zocl {
        byGroupType: u8, byMapCode: u8, byID: u8, dwSerial: u32, fPos: [f32; 3],
    }
}
packet! {
    /// `[13, 123]`: battles of the race leaders and of the own one in all terms (`.c:248300`).
    (13, 123) _race_boss_win_rate_zocl {
        byTotalCnt: u8, byCurWinCnt: u8, dwAccTotalCnt: u32, dwAccWinCnt: u32,
    }
}
packet! {
    /// `[23, 25]`.
    (23, 25) _unit_booster_inform_zocl { bySlotIndex: u8, wBoosterGauge: u16 }
}
packet! {
    /// `[56, 13]`: who takes a seat of the council, for the patriarch (`.c:296700`).
    (56, 13) _appoint_accept_patriarch_zocl {
        byLevel: u8, byClassType: u8, dPvpPoint: f64, wszName: String,
    }
}
packet! {
    /// `[56, 14]`: the same for the race.
    (56, 14) _appoint_accept_race_zocl { byClassType: u8, wszName: String }
}

/// `[13, 111]`: name of the target of the race leader, 65 bytes with the zero.
pub fn group_target_inform(group: u8, name: &str) -> RfFrame {
    let mut body = vec![group];
    body.extend(name.bytes().take(64));
    body.resize(66, 0);
    RfFrame::new(13, 111, body)
}

/// `[2, 15]`: a line of chat for the operator who listens (`.c:448500`).
pub struct StolenChat<'a> {
    pub kind: u8,
    pub serial: u32,
    pub name: &'a str,
    pub race: u8,
    pub grade: u8,
    pub text: &'a str,
}

impl StolenChat<'_> {
    pub fn encode(&self) -> RfFrame {
        let mut body = vec![self.kind];
        self.serial.put(&mut body);
        self.name.to_string().put(&mut body);
        let text = &self.text.as_bytes()[..self.text.len().min(255)];
        body.extend([self.race, 0, self.grade, text.len() as u8]);
        body.extend(text);
        body.push(0);
        RfFrame::new(2, 15, body)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn sizes_are_those_of_the_original() {
        let size = |f: RfFrame| f.payload.len();
        assert_eq!(size(_player_map_out_zocl::default().encode()), 6);
        assert_eq!(size(_state_inform_ex_zocl::default().encode()), 12);
        assert_eq!(size(_attack_test_inform_zocl::default().encode()), 14);
        assert_eq!(size(_use_soccer_ball_inform_zocl::default().encode()), 7);
        assert_eq!(size(_refresh_group_target_position_inform_zocl::default().encode()), 19);
        assert_eq!(size(_race_boss_win_rate_zocl::default().encode()), 10);
        assert_eq!(size(_appoint_accept_patriarch_zocl::default().encode()), 27);
        assert_eq!(size(_appoint_accept_race_zocl::default().encode()), 18);
        assert_eq!(size(group_target_inform(2, "x")), 66);
    }
}
