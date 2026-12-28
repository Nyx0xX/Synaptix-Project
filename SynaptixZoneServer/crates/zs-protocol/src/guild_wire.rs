//! Guild, guild room and guild battle packets, major 27 (plus the gravity stone objects of major
//! 3 and 4). All layouts are the packed structs of the AoP 4.15 server; `.h` / `.c` numbers point
//! into its decompiled header and source.
//!
//! Lists are written with only the entries in use, like the native `size()` methods.

#![allow(non_snake_case, non_camel_case_types)]

use crate::economy_social_wire::{read_u16_le, read_u32_le, read_u8, write_cstr};
use crate::frame::RfFrame;
use crate::{ProtocolError, Result};

pub const MSG_TYPE_GUILD: u8 = 27;
pub const GUILD_NAME_LEN: usize = 17;
/// Longest comment of a vote, without the terminator (`.c:193250`).
pub const GUILD_COMMENT_LEN: usize = 64;

/// One field of a packed struct.
pub(crate) trait Wire: Sized {
    fn put(&self, out: &mut Vec<u8>);
    fn get(buf: &[u8], at: &mut usize) -> Result<Self>;
}

fn take<'a>(buf: &'a [u8], at: &mut usize, len: usize) -> Result<&'a [u8]> {
    let end = at.saturating_add(len);
    let part = buf.get(*at..end).ok_or(ProtocolError::TruncatedFrame {
        expected: end,
        actual: buf.len(),
    })?;
    *at = end;
    Ok(part)
}

macro_rules! wire_number {
    ($($ty:ty),+) => {
        $(impl Wire for $ty {
            fn put(&self, out: &mut Vec<u8>) {
                out.extend_from_slice(&self.to_le_bytes());
            }
            fn get(buf: &[u8], at: &mut usize) -> Result<Self> {
                let mut raw = [0u8; std::mem::size_of::<$ty>()];
                let len = raw.len();
                raw.copy_from_slice(take(buf, at, len)?);
                Ok(<$ty>::from_le_bytes(raw))
            }
        })+
    };
}
wire_number!(u8, u16, u32, i16, i32, f32, f64);

impl Wire for bool {
    fn put(&self, out: &mut Vec<u8>) {
        out.push(u8::from(*self));
    }
    fn get(buf: &[u8], at: &mut usize) -> Result<Self> {
        Ok(take(buf, at, 1)?[0] != 0)
    }
}

/// A character or guild name of 17 bytes, zero terminated.
impl Wire for String {
    fn put(&self, out: &mut Vec<u8>) {
        write_cstr(out, self, GUILD_NAME_LEN);
    }
    fn get(buf: &[u8], at: &mut usize) -> Result<Self> {
        let raw = take(buf, at, GUILD_NAME_LEN)?;
        let len = raw.iter().position(|b| *b == 0).unwrap_or(raw.len());
        Ok(String::from_utf8_lossy(&raw[..len]).into_owned())
    }
}

impl<T: Wire + Copy + Default, const N: usize> Wire for [T; N] {
    fn put(&self, out: &mut Vec<u8>) {
        self.iter().for_each(|v| v.put(out));
    }
    fn get(buf: &[u8], at: &mut usize) -> Result<Self> {
        let mut all = [T::default(); N];
        for v in &mut all {
            *v = T::get(buf, at)?;
        }
        Ok(all)
    }
}

macro_rules! packed {
    ($(#[$doc:meta])* $name:ident { $($field:ident: $ty:ty),* $(,)? }) => {
        $(#[$doc])*
        #[derive(Debug, Clone, PartialEq, Default)]
        pub struct $name { $(pub $field: $ty),* }

        impl Wire for $name {
            #[allow(unused_variables)]
            fn put(&self, out: &mut Vec<u8>) {
                $(self.$field.put(out);)*
            }
            #[allow(unused_variables)]
            fn get(buf: &[u8], at: &mut usize) -> Result<Self> {
                Ok(Self { $($field: Wire::get(buf, at)?),* })
            }
        }
    };
}

macro_rules! packet {
    ($(#[$doc:meta])* ($major:expr, $minor:expr) $name:ident { $($body:tt)* }) => {
        packed! { $(#[$doc])* $name { $($body)* } }

        impl $name {
            pub const TYPE: (u8, u8) = ($major, $minor);

            pub fn decode(buf: &[u8]) -> Result<Self> {
                Self::get(buf, &mut 0)
            }

            pub fn encode(&self) -> RfFrame {
                let mut out = Vec::new();
                self.put(&mut out);
                RfFrame::new($major, $minor, out)
            }
        }
    };
}

/// A packet with a fixed head and a list whose length is one byte of the head.
macro_rules! list_packet {
    ($(#[$doc:meta])* ($major:expr, $minor:expr) $name:ident [$count:ident] {
        $($field:ident: $ty:ty),* $(,)?
    } $list:ident: $entry:ty) => {
        $(#[$doc])*
        #[derive(Debug, Clone, PartialEq, Default)]
        pub struct $name { $(pub $field: $ty,)* pub $list: Vec<$entry> }

        impl $name {
            pub fn decode(buf: &[u8]) -> Result<Self> {
                let at = &mut 0;
                $(let $field = <$ty as Wire>::get(buf, at)?;)*
                let $count = u8::get(buf, at)?;
                let mut $list = Vec::with_capacity(usize::from($count));
                for _ in 0..$count {
                    $list.push(<$entry as Wire>::get(buf, at)?);
                }
                Ok(Self { $($field,)* $list })
            }

            pub fn encode(&self) -> RfFrame {
                let mut out = Vec::new();
                $(self.$field.put(&mut out);)*
                let $count = self.$list.len().min(usize::from(u8::MAX));
                ($count as u8).put(&mut out);
                self.$list.iter().take($count).for_each(|e| e.put(&mut out));
                RfFrame::new($major, $minor, out)
            }
        }
    };
}

pub(crate) use {list_packet, packed, packet};

// ---------------------------------------------------------------------------------------------
// Client to server
// ---------------------------------------------------------------------------------------------

packet! {
    /// `[27, 1]` found a guild.
    (27, 1) _guild_establish_request_clzo { wszGuildName: String }
}
packet! {
    /// `[27, 111]`: the honour guilds; the byte comes back in the answer.
    (27, 111) _guild_honor_list_request_clzo { byUI: u8 }
}
packet! {
    /// `[27, 115]`.
    (27, 115) _guild_list_request_clzo { byPage: u8 }
}
packet! {
    /// `[27, 6]` ask to join.
    (27, 6) _guild_join_apply_request_clzo { wszGuildName: String }
}
packet! {
    /// `[27, 13]` answer an applier.
    (27, 13) _guild_join_accept_request_clzo { bAccept: bool, dwApplierSerial: u32 }
}
packet! {
    /// `[27, 21]` the proposer stops the vote.
    (27, 21) _guild_cancel_suggest_request_clzo { dwMatterVoteSynKey: u32 }
}
packet! {
    /// `[27, 25]` vote: 0 yes, 1 no.
    (27, 25) _guild_vote_request_clzo { dwMatterVoteSynKey: u32, byVoteCode: u8 }
}
packet! {
    /// `[27, 33]`.
    (27, 33) _guild_query_info_request_clzo { dwGuildSerial: u32 }
}
packet! {
    /// `[27, 35]` (`.h:105138`): gold comes first.
    (27, 35) _guild_push_money_request_clzo { dwAddGold: u32, dwAddDalant: u32 }
}
packet! {
    /// `[27, 47]` (`.h:105145`).
    (27, 47) _possible_battle_guild_list_request_clzo { byPage: u8, dwVer: u32 }
}
packet! {
    /// `[27, 50]`.
    (27, 50) _guild_battle_rank_list_request_clzo { dwVer: u32, byRace: u8, byPage: u8 }
}
packet! {
    /// `[27, 58]`.
    (27, 58) _guild_battle_reserved_schedule_request_clzo { dwVer: u32, byDay: u8, byPage: u8 }
}
packet! {
    /// `[27, 70]` take the stone at the point where it appeared.
    (27, 70) _guild_battle_take_gravity_stone_request_clzo { iPortalInx: i32 }
}
packet! {
    /// `[27, 71]` pick up a dropped stone.
    (27, 71) _guild_battle_get_gravity_stone_request_clzo { wIndex: u16, dwObjSerial: u32 }
}
packet! {
    /// `[27, 73]`.
    (27, 73) _guild_battle_goal_request_clzo { iPortalInx: i32 }
}
packet! {
    /// `[27, 102]`.
    (27, 102) _guildroom_rent_request_clzo { dwGuildSerial: u32, byRoomType: u8 }
}
packet! {
    /// `[27, 104]` go into the room, `[27, 106]` go out.
    (27, 104) _guildroom_enter_request_clzo { dwGuildSerial: u32 }
}
packet! {
    /// `[27, 123]` (`.h:36241`): the orders of the guild master. 0 propose a battle {guild, start
    /// hour index, number index, map}, 1 expel, 2 pay out {member, Dalant, gold}, 3 emblem {-,
    /// back, mark}, 4 committee {member, appoint}, 5 answer a battle {accept}.
    (27, 123) _guild_manage_request_clzo {
        byType: u8, dwDst: u32, dwObj1: u32, dwObj2: u32, dwObj3: u32,
    }
}

/// `[27, 19]` (`.h:33958`, 83 B): put something to the vote. Only type 6, a new master, is open.
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _guild_offer_suggest_request_clzo {
    pub byMatterType: u8,
    pub dwMatterDst: u32,
    pub dwMatterObj: [u32; 3],
    pub wszComment: String,
}

impl _guild_offer_suggest_request_clzo {
    pub fn decode(buf: &[u8]) -> Result<Self> {
        let len = usize::from(read_u8(buf, 17)?);
        let at = &mut 18;
        let text = take(buf, at, len.min(GUILD_COMMENT_LEN))?;
        let text = text.split(|b| *b == 0).next().unwrap_or_default();
        Ok(Self {
            byMatterType: read_u8(buf, 0)?,
            dwMatterDst: read_u32_le(buf, 1)?,
            dwMatterObj: [read_u32_le(buf, 5)?, read_u32_le(buf, 9)?, read_u32_le(buf, 13)?],
            wszComment: String::from_utf8_lossy(text).into_owned(),
        })
    }

    pub fn encode(&self) -> RfFrame {
        let mut out = vec![self.byMatterType];
        self.dwMatterDst.put(&mut out);
        self.dwMatterObj.put(&mut out);
        out.push(self.wszComment.len().min(GUILD_COMMENT_LEN) as u8);
        write_cstr(&mut out, &self.wszComment, GUILD_COMMENT_LEN + 1);
        RfFrame::new(MSG_TYPE_GUILD, 19, out)
    }
}

packed! {
    /// One line of `[27, 113]`.
    _guild_honor_set_entry { wszGuildName: String, byTaxRate: u8 }
}
list_packet! {
    /// `[27, 113]` (`.h:40357`): the race leader names up to five honour guilds.
    (27, 113) _guild_honor_set_request_clzo [byListNum] {} GuildList: _guild_honor_set_entry
}

// ---------------------------------------------------------------------------------------------
// Membership
// ---------------------------------------------------------------------------------------------

/// A packet that is only one result byte: `[27, 2/11/12/17/20/22/57/63/65/66/85/103..126]`.
pub fn guild_byte(minor: u8, value: u8) -> RfFrame {
    RfFrame::new(MSG_TYPE_GUILD, minor, vec![value])
}

/// Kinds of `[27, 3]`.
pub const GUILD_DOWN_ESTABLISH: u8 = 0;
pub const GUILD_DOWN_LOGIN: u8 = 1;
pub const GUILD_DOWN_JOINED: u8 = 2;

fn short_name(out: &mut Vec<u8>, name: &str) {
    let raw = &name.as_bytes()[..name.len().min(GUILD_NAME_LEN - 1)];
    out.push(raw.len() as u8);
    out.extend_from_slice(raw);
}

/// `wDataSize` and the data, as all guild downloads end.
fn sized(minor: u8, mut head: Vec<u8>, data: &[u8]) -> RfFrame {
    head.extend_from_slice(&(data.len().min(usize::from(u16::MAX)) as u16).to_le_bytes());
    head.extend_from_slice(data);
    RfFrame::new(MSG_TYPE_GUILD, minor, head)
}

/// A member in `[27, 3]`.
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct GuildMemberLine {
    pub name: String,
    pub serial: u32,
    pub level: u8,
    pub pvp_point: u32,
    /// 0 member, 1 committee, 2 master.
    pub class: u8,
    pub rank: u8,
}

/// `[27, 3]` (`.h:20901`): the whole guild. Data: `.c:251559-251640`.
#[derive(Debug, Clone, PartialEq, Default)]
pub struct _guild_member_download_zocl {
    pub byDownType: u8,
    pub dwGuildSerial: u32,
    pub byGuildGrade: u8,
    pub dwEmblemBack: u32,
    pub dwEmblemMark: u32,
    pub dDalant: f64,
    pub dGold: f64,
    /// 2: no room.
    pub byGuildRoomType: u8,
    pub GuildRoomRestTime: i32,
    /// 0xFF unless the guild owns the market tax.
    pub byCurTax: u8,
    pub dwTotWin: u32,
    pub dwTotDraw: u32,
    pub dwTotLose: u32,
    pub bPossibleElectMaster: bool,
    pub wszGuildName: String,
    pub Members: Vec<GuildMemberLine>,
}

impl _guild_member_download_zocl {
    pub fn encode(&self) -> RfFrame {
        let mut head = vec![self.byDownType];
        self.dwGuildSerial.put(&mut head);
        self.byGuildGrade.put(&mut head);
        self.dwEmblemBack.put(&mut head);
        self.dwEmblemMark.put(&mut head);
        self.dDalant.put(&mut head);
        self.dGold.put(&mut head);
        self.byGuildRoomType.put(&mut head);
        self.GuildRoomRestTime.put(&mut head);
        self.byCurTax.put(&mut head);
        self.dwTotWin.put(&mut head);
        self.dwTotDraw.put(&mut head);
        self.dwTotLose.put(&mut head);
        self.bPossibleElectMaster.put(&mut head);
        let mut data = Vec::new();
        short_name(&mut data, &self.wszGuildName);
        data.push(self.Members.len() as u8);
        for m in &self.Members {
            short_name(&mut data, &m.name);
            m.serial.put(&mut data);
            m.level.put(&mut data);
            m.pvp_point.put(&mut data);
            m.class.put(&mut data);
            m.rank.put(&mut data);
        }
        sized(3, head, &data)
    }
}

packet! {
    /// `[27, 8]` an applier, to the master and the committee.
    (27, 8) _guild_add_join_applier_inform_zocl {
        dwApplierSerial: u32, wszName: String, byLv: u8, dwPvpPoint: u32, dwApplyTime: u32,
    }
}

/// `[27, 4]` all appliers, for the master and the committee.
pub fn guild_applier_download(appliers: &[_guild_add_join_applier_inform_zocl]) -> RfFrame {
    let mut data = vec![appliers.len() as u8];
    for a in appliers {
        short_name(&mut data, &a.wszName);
        a.dwApplierSerial.put(&mut data);
        a.byLv.put(&mut data);
        a.dwPvpPoint.put(&mut data);
        a.dwApplyTime.put(&mut data);
    }
    sized(4, Vec::new(), &data)
}

/// One line of the money history: positive amounts went in, negative ones out.
#[derive(Debug, Clone, PartialEq, Default)]
pub struct GuildMoneyLine {
    pub name: String,
    pub dalant: f64,
    pub gold: f64,
    pub left_dalant: f64,
    pub left_gold: f64,
    /// Month, day, hour, minute.
    pub date: [u8; 4],
}

/// `[27, 41]` the money history, newest first.
pub fn guild_money_download<'a>(
    lines: impl ExactSizeIterator<Item = &'a GuildMoneyLine>,
) -> RfFrame {
    let mut data = vec![lines.len() as u8];
    for l in lines {
        short_name(&mut data, &l.name);
        [l.dalant, l.gold, l.left_dalant, l.left_gold].put(&mut data);
        l.date.put(&mut data);
    }
    sized(41, Vec::new(), &data)
}

packet! {
    /// `[27, 44]` a member came in; `[27, 46]` has the same layout for a new region.
    (27, 44) _guild_member_login_inform_zocl { dwSerial: u32, wMapCode: u16, byRegionIndex: u8 }
}
packet! {
    /// `[27, 46]`.
    (27, 46) _guild_member_pos_inform_zocl { dwSerial: u32, wMapCode: u16, byRegionIndex: u8 }
}
packet! {
    /// `[27, 45]`.
    (27, 45) _guild_member_logoff_inform_zocl { dwSerial: u32 }
}

/// `[27, 43]` the members who are in the world.
pub fn guild_buddy_download(members: &[_guild_member_login_inform_zocl]) -> RfFrame {
    let mut data = vec![members.len() as u8];
    members.iter().for_each(|m| m.put(&mut data));
    sized(43, Vec::new(), &data)
}

packet! {
    /// `[27, 7]` (`.h:107871`).
    (27, 7) _guild_join_apply_result_zocl {
        byRetCode: u8, dwRemainingTime: u32, dwGuildSerial: u32, wszGuildName: String,
    }
}
packet! {
    /// `[27, 9]`: 0 joined, 1 refused, 2 took the request back.
    (27, 9) _guild_del_join_applier_inform_zocl { dwApplierSerial: u32, byDelCode: u8 }
}
packet! {
    /// `[27, 14]`, only when it failed.
    (27, 14) _guild_join_accept_fail_zocl { byRetCode: u8, dwApplierSerial: u32 }
}
packet! {
    /// `[27, 15]` a new member, to the others.
    (27, 15) _guild_join_accept_inform_zocl {
        dwAccepterSerial: u32, dwApplierSerial: u32, wszName: String, byClassInGuild: u8,
        byLv: u8, dwPvpPoint: u32, byGuildRank: u8,
    }
}
packet! {
    /// `[27, 18]` (`.h:89219`) someone left.
    (27, 18) _guild_leave_inform_zocl { bSelf: bool, bPunised: bool, dwMemberSerial: u32 }
}
packet! {
    /// `[27, 39]` the guild of a character changed, to everybody around; `u32::MAX`: none.
    (27, 39) _guild_join_other_inform_zocl {
        dwAvatorSerial: u32, dwGuildSerial: u32, wVisualVersion: u16,
    }
}
packet! {
    /// `[27, 42]` the guild is gone, to its appliers.
    (27, 42) _guild_disjoint_inform_zocl { dwGuildSerial: u32 }
}

// ---------------------------------------------------------------------------------------------
// Votes, ranks, money, information
// ---------------------------------------------------------------------------------------------

/// `[27, 24]` (`.h:38103`): a vote started, or is still running.
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _guild_vote_process_inform_zocl {
    pub bStart: bool,
    pub byMatterType: u8,
    pub dwMatterDst: u32,
    pub dwMatterObj: [u32; 3],
    pub dwMatterVoteSynKey: u32,
    pub dwSuggesterSerial: u32,
    pub byLoginSeniorNum: u8,
    pub byTotalSeniorNum: u8,
    pub bActed: bool,
    pub byApprPoint: u8,
    pub byOppoPoint: u8,
    /// Only for guild battles.
    pub DestGuild: (String, u8, u8),
    pub wszComment: String,
}

impl _guild_vote_process_inform_zocl {
    pub fn encode(&self) -> RfFrame {
        let mut out = vec![u8::from(self.bStart), self.byMatterType];
        self.dwMatterDst.put(&mut out);
        self.dwMatterObj.put(&mut out);
        self.dwMatterVoteSynKey.put(&mut out);
        self.dwSuggesterSerial.put(&mut out);
        out.extend([self.byLoginSeniorNum, self.byTotalSeniorNum, u8::from(self.bActed)]);
        out.extend([self.byApprPoint, self.byOppoPoint]);
        self.DestGuild.0.put(&mut out);
        out.extend([self.DestGuild.1, self.DestGuild.2]);
        let text = &self.wszComment.as_bytes()[..self.wszComment.len().min(GUILD_COMMENT_LEN)];
        out.push(text.len() as u8);
        out.extend_from_slice(text);
        RfFrame::new(MSG_TYPE_GUILD, 24, out)
    }
}

packet! {
    /// `[27, 23]` the vote was taken back.
    (27, 23) _guild_cancel_suggest_inform_zocl { dwMatterVoteSynKey: u32 }
}
packet! {
    /// `[27, 26]`.
    (27, 26) _guild_vote_result_zocl { dwMatterVoteSynKey: u32, byRetCode: u8 }
}
packet! {
    /// `[27, 27]` (`.h:89227`).
    (27, 27) _guild_vote_state_zocl {
        dwMatterVoteSynKey: u32, byApprPoint: u8, byOppoPoint: u8, byLoginSeniorNum: u8,
        byTotalSeniorNum: u8,
    }
}
packet! {
    /// `[27, 28]`.
    (27, 28) _guild_vote_stop_zocl { dwMatterVoteSynKey: u32 }
}
packet! {
    /// `[27, 29]` (`.h:89249`).
    (27, 29) _guild_vote_complete_zocl {
        dwMatterVoteSynKey: u32, byApprPoint: u8, byOppoPoint: u8, bPassed: bool,
    }
}
packed! {
    /// One line of `[27, 31]`.
    _guild_member_state { dwMemberSerial: u32, byLv: u8, dwPvpPoint: u32 }
}
list_packet! {
    /// `[27, 31]` new levels and PvP points.
    (27, 31) _guild_alter_member_state_inform_zocl [byAlterMemberNum] {}
    MemberList: _guild_member_state
}
packed! {
    /// One line of `[27, 32]`; `byGrade` is the class in the guild.
    _guild_member_grade { dwMemberSerial: u32, byRank: u8, byGrade: u8 }
}
list_packet! {
    /// `[27, 32]` new ranks and classes.
    (27, 32) _guild_alter_member_grade_inform_zocl [byAlterMemberNum] {}
    MemberList: _guild_member_grade
}
packet! {
    /// `[27, 34]` (`.h:20929`, 43 B).
    (27, 34) _guild_query_info_result_zocl {
        dwGuildSerial: u32, wszGuildName: String, byGuildGrade: u8, dwEmblemBack: u32,
        dwEmblemMark: u32, dwTotWin: u32, dwTotDraw: u32, dwTotLose: u32, byCurTax: u8,
    }
}
packet! {
    /// `[27, 36]`.
    (27, 36) _guild_push_money_result_zocl { byRetCode: u8, dwLeftDalant: u32, dwLeftGold: u32 }
}
/// Kinds of `[27, 37]`.
pub const GUILD_IO_NORMAL: u8 = 0;
pub const GUILD_IO_EMBLEM: u8 = 1;
pub const GUILD_IO_TRADER_TAX: u8 = 6;
packet! {
    /// `[27, 37]` (`.h:89287`) money moved.
    (27, 37) _guild_io_money_inform_zocl {
        dwIOerSerial: u32, byKind: u8, bInPut: bool, dIODalant: f64, dIOGold: f64,
        dTotalDalant: f64, dTotalGold: f64, byDate: [u8; 4],
    }
}
packet! {
    /// `[27, 40]` grade, emblem or record of a guild changed.
    (27, 40) _guild_info_update_inform_zocl {
        dwGuildSerial: u32, byGrade: u8, dwEmblemBack: u32, dwEmblemMark: u32,
        dwTotWin: u32, dwTotDraw: u32, dwTotLose: u32,
    }
}
packet! {
    /// `[27, 120]` (`.c:110505`): the bonus of a guild master. State 0 on, 1 off, 2 new grade.
    (27, 120) _guild_master_info_zocl {
        byState: u8, byGrade: u8, byEffSubAttack: u8, byEffSubDefence: u8, byEffAddAttack: u8,
        byEffAddDefence: u8,
    }
}
packet! {
    /// `[27, 125]`.
    (27, 125) _guild_manage_committee_inform_zocl { bAppoint: bool, wszName: String }
}
packed! {
    /// One line of `[27, 116]` (`.h:28610`).
    _guild_list_line { byGrade: u8, wszGuildName: String, wszMasterName: String }
}
list_packet! {
    /// `[27, 116]` guilds of the race, four a page.
    (27, 116) _guild_list_result_zocl [byListCnt] { byPage: u8, byMaxPage: u8 }
    GuildList: _guild_list_line
}
packed! {
    /// One line of `[27, 112]`.
    _guild_honor_line {
        dwGuildSerial: u32, dwEmblemBack: u32, dwEmblemMark: u32, wszGuildName: String,
        wszMasterName: String, byTaxRate: u8,
    }
}

/// `[27, 112]` / `[27, 119]` (`.h:16692`): the honour guilds. The interface byte follows the
/// count.
pub fn guild_honor_list(minor: u8, ui: u8, list: &[_guild_honor_line]) -> RfFrame {
    let mut out = vec![list.len() as u8, ui];
    list.iter().for_each(|l| l.put(&mut out));
    RfFrame::new(MSG_TYPE_GUILD, minor, out)
}

// ---------------------------------------------------------------------------------------------
// Guild room
// ---------------------------------------------------------------------------------------------

packet! {
    /// `[27, 103]`.
    (27, 103) _guildroom_rent_result_zocl { byRetCode: u8, bySubRetCode: u8, byRoomType: u8 }
}
packet! {
    /// `[27, 105]`.
    (27, 105) _guildroom_enter_result_zocl {
        byRetCode: u8, byRetSubCode: u8, byMapIndex: u8, wMapLayerIndex: u16, sNewPos: [i16; 3],
        restTime: i32,
    }
}
packet! {
    /// `[27, 107]`.
    (27, 107) _guildroom_out_result_zocl {
        byRetCode: u8, byMapIndex: u8, wMapLayerIndex: u16, sNewPos: [i16; 3],
    }
}

// ---------------------------------------------------------------------------------------------
// Guild battle
// ---------------------------------------------------------------------------------------------

packed! {
    /// One line of `[27, 49]`.
    _possible_battle_guild { wszName: String, byGrade: u8, byRace: u8, dwGuildSerial: u32 }
}
/// `[27, 49]` guilds that can be challenged.
#[derive(Debug, Clone, PartialEq, Default)]
pub struct _possible_battle_guild_list_result_zocl {
    pub byPage: u8,
    pub byMaxPage: u8,
    pub dwCurVer: u32,
    pub dwBattleCost: u32,
    pub MapInx: Vec<u8>,
    pub DestGuild: Vec<_possible_battle_guild>,
}

impl _possible_battle_guild_list_result_zocl {
    /// The map array always has 100 bytes; the guild lines are cut to the number in use.
    pub fn encode(&self) -> RfFrame {
        let mut out = vec![self.byPage, self.byMaxPage];
        self.dwCurVer.put(&mut out);
        self.dwBattleCost.put(&mut out);
        out.push(self.MapInx.len().min(100) as u8);
        let mut maps = [0u8; 100];
        maps.iter_mut().zip(&self.MapInx).for_each(|(to, from)| *to = *from);
        out.extend_from_slice(&maps);
        out.push(self.DestGuild.len() as u8);
        self.DestGuild.iter().for_each(|g| g.put(&mut out));
        RfFrame::new(MSG_TYPE_GUILD, 49, out)
    }
}

packed! {
    /// One line of `[27, 52]`.
    _guild_battle_rank_line {
        iRank: i32, byGrade: u8, wszName: String, dwWin: u32, dwLose: u32, dwDraw: u32,
        dwScore: u32,
    }
}
list_packet! {
    /// `[27, 52]`: ten lines a page, then the own guild when `byExistSelfRankInfo` is 1.
    (27, 52) _guild_battle_rank_list_result_zocl [byCnt] {
        dwVer: u32, byRace: u8, byCurPage: u8, byMaxPage: u8, byExistSelfRankInfo: u8,
    }
    List: _guild_battle_rank_line
}
packet! {
    /// `[27, 90]` no ranking yet.
    (27, 90) _guild_battle_rank_empty_zocl { byRace: u8, dwVer: u32 }
}
/// `[27, 53]` answer to a proposal, `[27, 54]` answer of the other guild.
pub fn guild_battle_result(minor: u8, ret: u8, guild_name: &str) -> RfFrame {
    let mut out = vec![ret];
    write_cstr(&mut out, guild_name, GUILD_NAME_LEN);
    RfFrame::new(MSG_TYPE_GUILD, minor, out)
}

/// `[27, 55]` come to the battle, `[27, 92]` a challenge, `[27, 93]` the challenge is refused.
pub fn guild_battle_name(minor: u8, guild_name: &str) -> RfFrame {
    let mut out = Vec::new();
    write_cstr(&mut out, guild_name, GUILD_NAME_LEN);
    RfFrame::new(MSG_TYPE_GUILD, minor, out)
}

/// `[27, 76]` draw, `[27, 77]` won {winner, loser}, `[27, 78]` lost.
pub fn guild_battle_names(minor: u8, first: &str, second: &str) -> RfFrame {
    let mut out = Vec::new();
    write_cstr(&mut out, first, GUILD_NAME_LEN);
    write_cstr(&mut out, second, GUILD_NAME_LEN);
    RfFrame::new(MSG_TYPE_GUILD, minor, out)
}

/// `[27, 88]` a battle starts in some minutes, `[27, 89]` how it ended.
pub fn guild_battle_notice(minor: u8, value: u8, red: &str, blue: &str) -> RfFrame {
    let mut out = vec![value];
    write_cstr(&mut out, red, GUILD_NAME_LEN);
    write_cstr(&mut out, blue, GUILD_NAME_LEN);
    RfFrame::new(MSG_TYPE_GUILD, minor, out)
}

packed! {
    /// One line of `[27, 61]`.
    _guild_battle_schedule_line {
        wsz1PName: String, by1PRace: u8, wsz2PName: String, by2PRace: u8, byStartHour: u8,
        byStartMin: u8, byEndHour: u8, byEndMin: u8,
    }
}
list_packet! {
    /// `[27, 61]`: four lines a page, then the own battle when `bySelfScheduleInx` is 1.
    (27, 61) _guild_battle_reserved_schedule_result_zocl [byCnt] {
        dwVer: u32, byToday: u8, byTomorrow: u8, byDate: u8, byPage: u8, byMaxPage: u8,
        bySelfScheduleInx: u8,
    }
    List: _guild_battle_schedule_line
}
packet! {
    /// `[27, 59]` the list of the client is up to date.
    (27, 59) _guild_battle_schedule_same_zocl { dwVer: u32 }
}
packet! {
    /// `[27, 60]` no battles on that day.
    (27, 60) _guild_battle_schedule_empty_zocl { byToday: u8, byTomorrow: u8, byDate: u8 }
}
packet! {
    /// `[27, 64]` the battle that is running.
    (27, 64) _guild_battle_current_info_zocl {
        wszRedName: String, wszBlueName: String, dwRedScore: u32, dwBlueScore: u32,
        dwRedGoalCnt: u32, dwBlueGoalCnt: u32, byLeftHour: u8, byLeftMin: u8, byLeftSec: u8,
    }
}
packed! {
    /// Body of `[27, 68]` (start) and `[27, 84]` (next round).
    _guild_battle_start_info {
        byColorInx: u8, dwRedScore: u32, dwBlueScore: u32, dwRedGoalCnt: u32, dwBlueGoalCnt: u32,
        byLeftHour: u8, byLeftMin: u8, byLeftSec: u8, iRedPortalInx: i32, iBluePortalInx: i32,
        iRegenPortalInx: [i32; 3],
    }
}

impl _guild_battle_start_info {
    pub fn frame(&self, minor: u8) -> RfFrame {
        let mut out = Vec::new();
        self.put(&mut out);
        RfFrame::new(MSG_TYPE_GUILD, minor, out)
    }
}

packet! {
    /// `[27, 69]` the stone appeared.
    (27, 69) _guild_battle_regen_gravity_stone_inform_zocl { iPortalInx: i32 }
}
packet! {
    /// `[27, 72]` someone took the stone; portal -1 when it lay on the ground.
    (27, 72) _guild_battle_get_gravity_stone_result_zocl {
        byRet: u8, wszGuildName: String, wszCharName: String, iTakePortalInx: i32, byColorInx: u8,
    }
}
packet! {
    /// `[27, 74]` a goal.
    (27, 74) _guild_battle_goal_result_zocl {
        byRet: u8, wszGuildName: String, dwCharSerial: u32, wszCharName: String, dwRedScore: u32,
        dwBlueScore: u32, dwRedGoalCnt: u32, dwBlueGoalCnt: u32, byLeftHour: u8, byLeftMin: u8,
        byLeftSec: u8,
    }
}
packet! {
    /// `[27, 75]` the score after a kill.
    (27, 75) _guild_battle_score_inform_zocl {
        dwRedScore: u32, dwBlueScore: u32, byLeftHour: u8, byLeftMin: u8, byLeftSec: u8,
    }
}
packet! {
    /// `[27, 79]` 1 won, 0 lost, 2 draw.
    (27, 79) _guild_battle_pvp_point_inform_zocl { byWin: u8, dPvpPoint: f64 }
}
packet! {
    /// `[27, 80]` where the carrier of the stone is.
    (27, 80) _guild_battle_ball_position_zocl {
        sX: i16, sZ: i16, byColorInx: u8, dwOwnerSerial: u32,
    }
}
packet! {
    /// `[27, 81]` the stone fell.
    (27, 81) _guild_battle_drop_gravity_stone_zocl { dwOwnerSerial: u32 }
}
packet! {
    /// `[27, 82]` where the master and the committee are.
    (27, 82) _guild_battle_notify_committee_member_position_zocl {
        sX: i16, sZ: i16, byColorInx: u8, dwObjSerial: u32,
    }
}
packet! {
    /// `[27, 83]`.
    (27, 83) _guild_battle_notify_position_member_delete_zocl { dwObjSerial: u32 }
}

/// Record of the stone in the item tables, as the server sends it.
pub const GRAVITY_STONE_RECORD: u16 = 89;
packet! {
    /// `[3, 51]` the dropped stone appears.
    (3, 51) _gravitystone_create_zocl {
        wIndex: u16, wRecIndex: u16, dwObjSerial: u32, sPos: [i16; 3],
    }
}
packet! {
    /// `[3, 52]`.
    (3, 52) _gravitystone_destroy_zocl { wIndex: u16, dwObjSerial: u32 }
}
packet! {
    /// `[3, 53]` a goal zone.
    (3, 53) _circlezone_create_zocl { iPortalInx: i32, byColorInx: u8 }
}
packet! {
    /// `[4, 171]` the dropped stone, for someone who comes near.
    (4, 171) _gravitystone_fixpositon_zocl {
        wIndex: u16, wRecIndex: u16, dwObjSerial: u32, sPos: [i16; 3],
    }
}
packet! {
    /// `[4, 172]` a point where the stone appears.
    (4, 172) _gravitystone_regener_fixposition_zocl { iPortalInx: i32, byState: u8 }
}
packet! {
    /// `[4, 173]`.
    (4, 173) _gravitystone_regener_alter_state_zocl { iPortalInx: i32, byState: u8 }
}
packet! {
    /// `[4, 174]`.
    (4, 174) _circlezone_goal_zocl { iPortalInx: i32 }
}
packet! {
    /// `[4, 175]` a goal zone, for someone who comes near.
    (4, 175) _circlezone_fixposition_zocl { iPortalInx: i32, byColorInx: u8 }
}

/// `wDataSize` of a guild download, for tests and tools.
pub fn guild_download_size(minor: u8, body: &[u8]) -> Result<u16> {
    read_u16_le(body, if minor == 3 { 49 } else { 0 })
}

packet! {
    /// `[13, 37]` all time or `[13, 39]` this week (`.h:104314`).
    (13, 37) _guild_rank_request_clzo { dwVer: u32, byRace: u8 }
}
packet! {
    /// `[13, 41]`: nobody has points this week (`.c:303628` area).
    (13, 41) _weekly_guild_rank_empty_zocl { dwVer: u32, byRace: u8 }
}

/// A line of the two ranking lists; each list uses only one of the last two fields.
#[derive(Debug, Clone, PartialEq, Default)]
pub struct _guild_rank_line {
    pub byRank: u8,
    pub wszGuildName: String,
    pub byGrade: u8,
    pub dwPvpPoint: u32,
    pub wszMasterName: String,
}

/// `[13, 38]` (403 bytes, `.h:41846`) or for the week `[13, 40]` (260 bytes, `.h:36851`): always 11
/// lines, the last one is the own guild.
pub fn guild_rank_result(
    weekly: bool,
    ver: u32,
    race: u8,
    lines: &[_guild_rank_line],
    own: Option<_guild_rank_line>,
) -> RfFrame {
    let mut out = Vec::with_capacity(403);
    ver.put(&mut out);
    out.extend([race, u8::from(own.is_some()), lines.len().min(10) as u8]);
    let empty = _guild_rank_line::default();
    let ten = (0..10).map(|i| lines.get(i).unwrap_or(&empty));
    for line in ten.chain([own.as_ref().unwrap_or(&empty)]) {
        out.push(line.byRank);
        line.wszGuildName.put(&mut out);
        out.push(line.byGrade);
        if weekly {
            line.dwPvpPoint.put(&mut out);
        } else {
            line.wszMasterName.put(&mut out);
        }
    }
    RfFrame::new(13, if weekly { 40 } else { 38 }, out)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn fixed_packets_have_the_native_sizes() {
        let len = |f: RfFrame| f.payload.len();
        assert_eq!(len(_guild_offer_suggest_request_clzo::default().encode()), 83);
        assert_eq!(len(_guild_manage_request_clzo::default().encode()), 17);
        assert_eq!(len(_guild_join_apply_result_zocl::default().encode()), 26);
        assert_eq!(len(_guild_add_join_applier_inform_zocl::default().encode()), 30);
        assert_eq!(len(_guild_join_accept_inform_zocl::default().encode()), 32);
        assert_eq!(len(_guild_leave_inform_zocl::default().encode()), 6);
        assert_eq!(len(_guild_vote_state_zocl::default().encode()), 8);
        assert_eq!(len(_guild_query_info_result_zocl::default().encode()), 43);
        assert_eq!(len(_guild_io_money_inform_zocl::default().encode()), 42);
        assert_eq!(len(_guild_info_update_inform_zocl::default().encode()), 25);
        assert_eq!(len(_guildroom_enter_result_zocl::default().encode()), 15);
        assert_eq!(len(_guildroom_out_result_zocl::default().encode()), 10);
        assert_eq!(len(_guild_battle_current_info_zocl::default().encode()), 53);
        assert_eq!(len(_guild_battle_start_info::default().frame(68)), 40);
        assert_eq!(len(_guild_battle_get_gravity_stone_result_zocl::default().encode()), 40);
        assert_eq!(len(_guild_battle_goal_result_zocl::default().encode()), 58);
        assert_eq!(len(_guild_battle_score_inform_zocl::default().encode()), 11);
        assert_eq!(len(_gravitystone_create_zocl::default().encode()), 14);
    }

    #[test]
    fn the_member_download_is_packed_and_sized() {
        let down = _guild_member_download_zocl {
            dwGuildSerial: 7,
            byGuildRoomType: 2,
            wszGuildName: "Nova".into(),
            Members: vec![GuildMemberLine {
                name: "Ada".into(),
                serial: 9,
                level: 50,
                pvp_point: 3,
                class: 2,
                rank: 0,
            }],
            ..Default::default()
        };
        let body = down.encode().payload;
        // Name 5, count 1, member 4 + 4 + 1 + 4 + 1 + 1.
        assert_eq!(guild_download_size(3, &body).unwrap(), 21);
        assert_eq!(body.len(), 49 + 2 + 21);
        assert_eq!(&body[51..56], b"\x04Nova");
    }

    #[test]
    fn a_request_reads_back_what_was_written() {
        let push = _guild_push_money_request_clzo { dwAddGold: 5, dwAddDalant: 9 };
        let frame = push.encode();
        assert_eq!(&frame.payload[..], [5, 0, 0, 0, 9, 0, 0, 0]);
        assert_eq!(_guild_push_money_request_clzo::decode(&frame.payload).unwrap(), push);
        let offer = _guild_offer_suggest_request_clzo {
            byMatterType: 6,
            dwMatterDst: 3,
            wszComment: "vote".into(),
            ..Default::default()
        };
        let frame = offer.encode();
        assert_eq!(_guild_offer_suggest_request_clzo::decode(&frame.payload).unwrap(), offer);
        assert!(_guild_vote_request_clzo::decode(&[1, 2]).is_err());
    }
}
