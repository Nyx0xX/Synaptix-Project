//! Council of a race: election and offices (major 56), tax and leader names (major 13), PvP ranking,
//! race votes (major 26) and punishments. All layouts are the packed structs of the AoP 4.15 server;
//! `.h` / `.c` numbers point into its decompiled header and source.

#![allow(non_snake_case, non_camel_case_types)]

use crate::economy_social_wire::write_cstr;
use crate::frame::RfFrame;
use crate::{ProtocolError, Result};

const NAME_LEN: usize = 17;
/// Seats of a council: patriarch, 4 elected and 4 appointed members.
pub const COUNCIL_SEATS: usize = 9;
/// What the server writes where there is no name (`GetNoneString`).
pub const NO_NAME: &str = "None";

fn need(p: &[u8], expected: usize) -> Result<()> {
    if p.len() < expected {
        return Err(ProtocolError::TruncatedFrame { expected, actual: p.len() });
    }
    Ok(())
}

fn name_at(p: &[u8], at: usize) -> String {
    let raw = &p[at..at + NAME_LEN];
    let end = raw.iter().position(|b| *b == 0).unwrap_or(NAME_LEN);
    String::from_utf8_lossy(&raw[..end]).into_owned()
}

fn points(out: &mut Vec<u8>, wPoint: [u16; 3]) {
    for p in wPoint {
        out.extend_from_slice(&p.to_le_bytes());
    }
}

/// `[56, 255]`, 1 B: the answer code of an election request (`.c:296249`).
pub fn elect_result(byRetCode: u8) -> RfFrame {
    RfFrame::new(56, 255, vec![byRetCode])
}

/// `_pt_result_fcandidacy_list_zocl` entry, 47 B.
#[derive(Debug, Clone, PartialEq, Default)]
pub struct first_candidate {
    pub byGrade: u8,
    pub dPvpPoint: f64,
    pub dwWinCnt: u32,
    pub wszAvatorName: String,
    pub wszGuildName: String,
}

/// `[56, 2]`: everybody who registered (`.c:294206`).
pub fn first_candidate_list(list: &[first_candidate]) -> RfFrame {
    let list = &list[..list.len().min(255)];
    let mut b = vec![list.len() as u8];
    for c in list {
        b.push(c.byGrade);
        b.extend_from_slice(&c.dPvpPoint.to_le_bytes());
        b.extend_from_slice(&c.dwWinCnt.to_le_bytes());
        write_cstr(&mut b, &c.wszAvatorName, NAME_LEN);
        write_cstr(&mut b, &c.wszGuildName, NAME_LEN);
    }
    RfFrame::new(56, 2, b)
}

/// `_pt_trans_votepaper_zocl` entry, 39 B.
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct vote_paper_line {
    pub byRank: u8,
    pub wszAvatorName: String,
    pub wszGuildName: String,
    pub dwWinCnt: u32,
}

/// `[56, 5]`: the vote paper with up to 8 names.
pub fn vote_paper(list: &[vote_paper_line]) -> RfFrame {
    let list = &list[..list.len().min(8)];
    let mut b = vec![list.len() as u8];
    for c in list {
        b.push(c.byRank);
        write_cstr(&mut b, &c.wszAvatorName, NAME_LEN);
        write_cstr(&mut b, &c.wszGuildName, NAME_LEN);
        b.extend_from_slice(&c.dwWinCnt.to_le_bytes());
    }
    RfFrame::new(56, 5, b)
}

/// `[56, 6]` `_pt_notify_vote_score_zocl`: all numbers are percentages.
pub fn vote_score(byRace: u8, byVoteRate: u8, byNonvoteRate: u8, list: &[(u8, String, u8)]) -> RfFrame {
    let list = &list[..list.len().min(8)];
    let mut b = vec![byRace, byVoteRate, byNonvoteRate, list.len() as u8];
    for (byRank, name, byScoreRate) in list {
        b.push(*byRank);
        write_cstr(&mut b, name, NAME_LEN);
        b.push(*byScoreRate);
    }
    RfFrame::new(56, 6, b)
}

/// `[56, 7]`, 85 B: names of the five winners.
pub fn final_decision(names: &[String; 5]) -> RfFrame {
    let mut b = Vec::with_capacity(5 * NAME_LEN);
    for name in names {
        write_cstr(&mut b, name, NAME_LEN);
    }
    RfFrame::new(56, 7, b)
}

/// `[56, 9]` `_pt_query_appoint_zocl`, 19 B.
pub fn query_appoint_result(byClassType: u8, byRet: u8, name: &str) -> RfFrame {
    let mut b = vec![byClassType, byRet];
    write_cstr(&mut b, name, NAME_LEN);
    RfFrame::new(56, 9, b)
}

/// `[56, 11]`, 1 B: the patriarch offers an office.
pub fn propose_appoint(byClassType: u8) -> RfFrame {
    RfFrame::new(56, 11, vec![byClassType])
}

/// `[56, 17]` `_pt_appoint_inform_request_zocl`, 4 entries of 27 B.
#[derive(Debug, Clone, PartialEq)]
pub struct appointed_member {
    /// 255: the seat was never given; 0: the member was discharged.
    pub byLevel: u8,
    pub byClassType: u8,
    pub dPvpPoint: f64,
    pub wszAvatorName: String,
}

pub fn appoint_inform(list: &[appointed_member; 4]) -> RfFrame {
    let mut b = Vec::with_capacity(108);
    for m in list {
        b.extend_from_slice(&[m.byLevel, m.byClassType]);
        b.extend_from_slice(&m.dPvpPoint.to_le_bytes());
        write_cstr(&mut b, &m.wszAvatorName, NAME_LEN);
    }
    RfFrame::new(56, 17, b)
}

/// A number and a name, 18 B: `[56, 4]` vote (rank), `[56, 8]` query, `[56, 10]` appoint and
/// `[56, 15]` discharge (class type 0-3).
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct _pt_named_request_clzo {
    pub byCode: u8,
    pub wszAvatorName: String,
}

impl _pt_named_request_clzo {
    pub fn decode(p: &[u8]) -> Result<Self> {
        need(p, 18)?;
        Ok(Self { byCode: p[0], wszAvatorName: name_at(p, 1) })
    }

    pub fn encode(&self, minor: u8) -> RfFrame {
        let mut b = vec![self.byCode];
        write_cstr(&mut b, &self.wszAvatorName, NAME_LEN);
        RfFrame::new(56, minor, b)
    }
}

/// `[13, 101]` `_notify_race_leader_s_owner_u_taxrate` (`.h:17513`), 222 B: the council, the guild and
/// master of both settlements, and the tax.
pub fn race_leader_inform(council: &[String; COUNCIL_SEATS], owners: &[String; 4], byTaxRate: u8) -> RfFrame {
    let mut b = Vec::with_capacity(222);
    for name in council.iter().chain(owners) {
        write_cstr(&mut b, if name.is_empty() { NO_NAME } else { name }, NAME_LEN);
    }
    b.push(byTaxRate);
    RfFrame::new(13, 101, b)
}

/// `[13, 119]`, 2 B: tax now and from tomorrow, in percent.
pub fn tax_rate_inform(byCurrTax: u8, byNextTax: u8) -> RfFrame {
    RfFrame::new(13, 119, vec![byCurrTax, byNextTax])
}

/// `[13, 122]` `_pt_inform_commission_income_zocl` (`.h:33246`), 7 B. `byRet` 1: too much money.
pub fn commission_income(byRet: u8, byMonth: u8, byDay: u8, dwCommission: u32) -> RfFrame {
    let mut b = vec![byRet, byMonth, byDay];
    b.extend_from_slice(&dwCommission.to_le_bytes());
    RfFrame::new(13, 122, b)
}

/// `[13, 117]` `_pt_inform_punishment_zocl`, 5 B.
pub fn punishment_inform(byType: u8, nRemainMin: i32) -> RfFrame {
    let mut b = vec![byType];
    b.extend_from_slice(&nRemainMin.to_le_bytes());
    RfFrame::new(13, 117, b)
}

/// `[17, 17]`, 1 B: the PvP grade of the character.
pub fn pvp_grade_inform(byGrade: u8) -> RfFrame {
    RfFrame::new(17, 17, vec![byGrade])
}

/// `[17, 18]`, 6 B: place in the race, as a share in 1/10000 and as a number.
pub fn pvp_rank_inform(wRankRate: u16, dwRank: u32) -> RfFrame {
    let mut b = wRankRate.to_le_bytes().to_vec();
    b.extend_from_slice(&dwRank.to_le_bytes());
    RfFrame::new(17, 18, b)
}

/// `[13, 24]`, 1 B: a new ranking is ready.
pub fn rank_list_version_up(byVersion: u8) -> RfFrame {
    RfFrame::new(13, 24, vec![byVersion])
}

/// `[13, 18]` `_pvp_rank_list_request_clzo`, 3 B (`.c:200453`).
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct _pvp_rank_list_request_clzo {
    pub byRace: u8,
    pub byVersion: u8,
    pub byPage: u8,
}

impl _pvp_rank_list_request_clzo {
    pub fn decode(p: &[u8]) -> Result<Self> {
        need(p, 3)?;
        Ok(Self { byRace: p[0], byVersion: p[1], byPage: p[2] })
    }
}

/// `[13, 19]`, 3 B: nothing newer (0) or an empty page (1).
pub fn rank_list_nodata(byRace: u8, byPage: u8, byRet: u8) -> RfFrame {
    RfFrame::new(13, 19, vec![byRace, byPage, byRet])
}

/// One packed line of `[13, 20]`; the names carry their length with the terminator.
#[derive(Debug, Clone, PartialEq, Eq, Default)]
pub struct rank_line {
    pub wszName: String,
    pub byRank: u8,
    pub byGrade: u8,
    pub wszGuildName: String,
    /// Seat in the council, 255 without one.
    pub byBossType: u8,
}

/// `[13, 20]` `_pvp_rank_list_result_data_zocl`: ten lines (`.c:347830`).
pub fn rank_list_page(byRace: u8, byVersion: u8, byPage: u8, lines: &[rank_line]) -> RfFrame {
    let mut data = Vec::new();
    let text = |out: &mut Vec<u8>, s: &str| {
        let raw = &s.as_bytes()[..s.len().min(NAME_LEN - 1)];
        out.push(raw.len() as u8 + 1);
        out.extend_from_slice(raw);
        out.push(0);
    };
    for l in lines.iter().take(10) {
        text(&mut data, &l.wszName);
        data.extend_from_slice(&[l.byRank, l.byGrade]);
        text(&mut data, &l.wszGuildName);
        data.push(l.byBossType);
    }
    let mut b = vec![byRace, byVersion, byPage];
    b.extend_from_slice(&(data.len() as u16).to_le_bytes());
    b.extend_from_slice(&data);
    RfFrame::new(13, 20, b)
}

/// `[26, 3]` `_starting_vote_inform_zocl` (`.c:291990`).
pub fn starting_vote(nVoteSerial: i32, byLimGrade: u8, wLeftSec: u16, content: &str) -> RfFrame {
    let mut b = nVoteSerial.to_le_bytes().to_vec();
    b.push(byLimGrade);
    b.extend_from_slice(&wLeftSec.to_le_bytes());
    vote_content(&mut b, content);
    RfFrame::new(26, 3, b)
}

/// `[26, 33]` `_started_vote_inform_zocl` (`.c:292240`): `bActed` says that the player cannot vote.
pub fn started_vote(
    nVoteSerial: i32,
    byLimGrade: u8,
    wLeftSec: u16,
    bActed: bool,
    wPoint: [u16; 3],
    bHurry: bool,
    content: &str,
) -> RfFrame {
    let mut b = nVoteSerial.to_le_bytes().to_vec();
    b.push(byLimGrade);
    b.extend_from_slice(&wLeftSec.to_le_bytes());
    b.push(u8::from(bActed));
    points(&mut b, wPoint);
    b.push(u8::from(bHurry));
    vote_content(&mut b, content);
    RfFrame::new(26, 33, b)
}

fn vote_content(b: &mut Vec<u8>, content: &str) {
    let raw = &content.as_bytes()[..content.len().min(1279)];
    b.extend_from_slice(&(raw.len() as u16 + 1).to_le_bytes());
    b.extend_from_slice(raw);
    b.push(0);
}

/// `[26, 4]`, 11 B: the count every ten seconds.
pub fn vote_process(nVoteSerial: i32, wPoint: [u16; 3], bHurry: bool) -> RfFrame {
    let mut b = nVoteSerial.to_le_bytes().to_vec();
    points(&mut b, wPoint);
    b.push(u8::from(bHurry));
    RfFrame::new(26, 4, b)
}

/// `[26, 7]`, 10 B: the vote is over.
pub fn vote_stop(nVoteSerial: i32, wPoint: [u16; 3]) -> RfFrame {
    let mut b = nVoteSerial.to_le_bytes().to_vec();
    points(&mut b, wPoint);
    RfFrame::new(26, 7, b)
}

/// `[60, 3]` `_nuclear_position_result_zocl`, 17 B: tells the leaders where the bomb will fall.
pub fn nuclear_position(dwMasterSerial: u32, zPos: [f32; 3], byUseClass: u8) -> RfFrame {
    let mut b = dwMasterSerial.to_le_bytes().to_vec();
    for v in zPos {
        b.extend_from_slice(&v.to_le_bytes());
    }
    b.push(byUseClass);
    RfFrame::new(60, 3, b)
}

/// `[60, 9]`, 2 B: the player who called the bomb died or left.
pub fn nuclear_master_died(byRaceCode: u8, byUseClass: u8) -> RfFrame {
    RfFrame::new(60, 9, vec![byRaceCode, byUseClass])
}

/// `[60, 10]` `_nuclear_bomb_current_state_zocl`: count (u8) and 14 B per bomb.
pub fn nuclear_state(bombs: &[(u8, u8, [f32; 3])]) -> RfFrame {
    let mut b = vec![bombs.len() as u8];
    for (race, class, pos) in bombs {
        b.extend_from_slice(&[*race, *class]);
        for v in pos {
            b.extend_from_slice(&v.to_le_bytes());
        }
    }
    RfFrame::new(60, 10, b)
}

/// Reads `[26, 3]` far enough for a client: serial and lowest grade.
pub fn decode_vote_head(p: &[u8]) -> Result<(i32, u8)> {
    need(p, 5)?;
    Ok((i32::from_le_bytes([p[0], p[1], p[2], p[3]]), p[4]))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn packets_have_the_native_sizes() {
        let none: [String; 9] = Default::default();
        let f = race_leader_inform(&none, &Default::default(), 5);
        assert_eq!((f.type0, f.type1, f.payload.len(), f.payload[221]), (13, 101, 222, 5));
        assert_eq!(&f.payload[..5], b"None\0");
        assert_eq!(first_candidate_list(&[Default::default()]).payload.len(), 48);
        assert_eq!(vote_paper(&[Default::default(), Default::default()]).payload.len(), 79);
        assert_eq!(vote_score(0, 80, 20, &[(1, "A".into(), 100)]).payload.len(), 4 + 19);
        assert_eq!(final_decision(&Default::default()).payload.len(), 85);
        assert_eq!(vote_process(1, [1, 2, 3], true).payload.len(), 11);
        assert_eq!(vote_stop(1, [1, 2, 3]).payload.len(), 10);
        assert_eq!(nuclear_position(1, [0.0; 3], 0).payload.len(), 17);
        assert_eq!(commission_income(0, 1, 2, 3).payload[..], [0, 1, 2, 3, 0, 0, 0]);
        let started = started_vote(1, 0, 300, true, [0; 3], false, "ab");
        assert_eq!(started.payload.len(), 4 + 1 + 2 + 1 + 6 + 1 + 2 + 3);
        assert_eq!(decode_vote_head(&starting_vote(7, 2, 300, "x").payload).unwrap(), (7, 2));
        let line = rank_line { wszName: "Ab".into(), byRank: 1, byGrade: 7, ..Default::default() };
        let page = rank_list_page(1, 2, 0, &[line]);
        assert_eq!(page.payload[..], [1, 2, 0, 9, 0, 3, b'A', b'b', 0, 1, 7, 1, 0, 0]);
    }
}
