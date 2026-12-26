//! Milestone 9 (`M9`) GuildBattle (GvG) Simulation (`GUILD_BATTLE::CCurrentGuildBattleInfoManager`
//! @ `0x140322700..0x140322E80`, `GUILD_BATTLE::CGuildBattle` @ `0x140339190`, Major `27`).

#![allow(non_snake_case, non_camel_case_types)]

use zs_protocol::social_wire::{
    _guild_battle_goal_request_clzo, _guild_battle_score_inform_zocl,
    _guild_battle_suggest_request_clzo,
};
use zs_protocol::MAX_PLAYER;

use crate::{CMainThread, ClientGateCommand};

/// Default GvG match duration (`1,800` ticks = 3 minutes in unit/fast mode; configurable).
pub const DEFAULT_GVG_DURATION_TICKS: u64 = 1_800;
/// Points awarded for scoring a Gravity Stone goal (`CNetworkEX::GuildBattleGoalRequest` @ `0x14015F9D0`).
pub const GVG_GOAL_POINTS: u32 = 100;
/// Points awarded per enemy guild kill.
pub const GVG_KILL_POINTS: u32 = 10;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum GuildBattleState {
    Idle = 0,
    InProgress = 1,
    Finished = 2,
}

#[derive(Debug, Clone)]
pub struct CGuildBattleMatch {
    pub m_dwBattleID: u32,
    pub m_dwRedGuildSerial: u32,
    pub m_dwBlueGuildSerial: u32,
    pub m_byMapIdx: u8,
    pub m_dwRedScore: u32,
    pub m_dwBlueScore: u32,
    pub m_u64EndTick: u64,
    pub m_State: GuildBattleState,
}

/// Native: `GUILD_BATTLE::CCurrentGuildBattleInfoManager` (`0x140322700`).
#[derive(Debug, Clone, Default)]
pub struct CCurrentGuildBattleInfoManager {
    pub m_Matches: Vec<CGuildBattleMatch>,
    pub m_NextBattleID: u32,
}

impl CCurrentGuildBattleInfoManager {
    pub fn new() -> Self {
        Self {
            m_Matches: Vec::new(),
            m_NextBattleID: 1,
        }
    }

    pub fn find_active_for_guild(&self, guild_serial: u32) -> Option<usize> {
        self.m_Matches.iter().position(|m| {
            m.m_State == GuildBattleState::InProgress
                && (m.m_dwRedGuildSerial == guild_serial || m.m_dwBlueGuildSerial == guild_serial)
        })
    }
}

impl CMainThread {
    fn broadcast_gvg_score(&self, match_idx: usize, gate_out: &mut Vec<ClientGateCommand>) {
        let Some(m) = self.m_GuildBattleMgr.m_Matches.get(match_idx) else {
            return;
        };
        let frame = _guild_battle_score_inform_zocl {
            dwBattleID: m.m_dwBattleID,
            dwRedGuildSerial: m.m_dwRedGuildSerial,
            dwBlueGuildSerial: m.m_dwBlueGuildSerial,
            dwRedScore: m.m_dwRedScore,
            dwBlueScore: m.m_dwBlueScore,
            byState: m.m_State as u8,
        }
        .encode();
        for slot in 0..MAX_PLAYER as u16 {
            let p = &self.players[usize::from(slot)];
            if p.m_bMapIn
                && (p.m_dwGuildSerial == m.m_dwRedGuildSerial
                    || p.m_dwGuildSerial == m.m_dwBlueGuildSerial)
            {
                gate_out.push(ClientGateCommand::SendFrame {
                    slot,
                    frame: frame.clone(),
                });
            }
        }
    }

    /// Native: `CNetworkEX::GuildBattleJoinGuildBattleRequest` (`0x14015F810`, `[27, 56]` -> `[27, 63]`).
    pub fn pc_GuildBattleSuggestRequest(
        &mut self,
        slot: u16,
        req: &_guild_battle_suggest_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER {
            return;
        }
        let red_gid = self.players[idx].m_dwGuildSerial;
        let blue_gid = req.dwDestGuildSerial;
        if red_gid == 0 || blue_gid == 0 || red_gid == blue_gid {
            return;
        }
        if !self.m_GuildMgr.m_Guilds.contains_key(&red_gid)
            || !self.m_GuildMgr.m_Guilds.contains_key(&blue_gid)
        {
            return;
        }
        if self.m_GuildBattleMgr.find_active_for_guild(red_gid).is_some()
            || self.m_GuildBattleMgr.find_active_for_guild(blue_gid).is_some()
        {
            return;
        }
        let id = self.m_GuildBattleMgr.m_NextBattleID.max(1);
        self.m_GuildBattleMgr.m_NextBattleID = id.saturating_add(1);
        self.m_GuildBattleMgr.m_Matches.push(CGuildBattleMatch {
            m_dwBattleID: id,
            m_dwRedGuildSerial: red_gid,
            m_dwBlueGuildSerial: blue_gid,
            m_byMapIdx: req.byMapIdx,
            m_dwRedScore: 0,
            m_dwBlueScore: 0,
            m_u64EndTick: self.tick_count.saturating_add(DEFAULT_GVG_DURATION_TICKS),
            m_State: GuildBattleState::InProgress,
        });
        let match_idx = self.m_GuildBattleMgr.m_Matches.len().saturating_sub(1);
        self.broadcast_gvg_score(match_idx, gate_out);
    }

    /// Native: `CNetworkEX::GuildBattleCurrentBattleInfoRequest` (`0x14015F760`, `[27, 62]` -> `[27, 63]`).
    pub fn pc_GuildBattleCurrentInfoRequest(
        &self,
        slot: u16,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER {
            return;
        }
        let gid = self.players[idx].m_dwGuildSerial;
        let Some(m_idx) = self.m_GuildBattleMgr.find_active_for_guild(gid) else {
            return;
        };
        let m = &self.m_GuildBattleMgr.m_Matches[m_idx];
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _guild_battle_score_inform_zocl {
                dwBattleID: m.m_dwBattleID,
                dwRedGuildSerial: m.m_dwRedGuildSerial,
                dwBlueGuildSerial: m.m_dwBlueGuildSerial,
                dwRedScore: m.m_dwRedScore,
                dwBlueScore: m.m_dwBlueScore,
                byState: m.m_State as u8,
            }
            .encode(),
        });
    }

    /// Native: `CNetworkEX::GuildBattleGoalRequest` (`0x14015F9D0`) -> `UpdateGoalCnt` (`0x140322C00`).
    pub fn pc_GuildBattleGoalRequest(
        &mut self,
        slot: u16,
        _req: &_guild_battle_goal_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER {
            return;
        }
        let gid = self.players[idx].m_dwGuildSerial;
        let Some(m_idx) = self.m_GuildBattleMgr.find_active_for_guild(gid) else {
            return;
        };
        if self.m_GuildBattleMgr.m_Matches[m_idx].m_dwRedGuildSerial == gid {
            self.m_GuildBattleMgr.m_Matches[m_idx].m_dwRedScore = self.m_GuildBattleMgr.m_Matches
                [m_idx]
                .m_dwRedScore
                .saturating_add(GVG_GOAL_POINTS);
        } else {
            self.m_GuildBattleMgr.m_Matches[m_idx].m_dwBlueScore = self.m_GuildBattleMgr.m_Matches
                [m_idx]
                .m_dwBlueScore
                .saturating_add(GVG_GOAL_POINTS);
        }
        self.broadcast_gvg_score(m_idx, gate_out);
    }

    /// Native: `GUILD_BATTLE::CCurrentGuildBattleInfoManager::UpdateScore` (`0x140322B70`).
    pub fn record_guild_battle_kill(
        &mut self,
        killer_guild: u32,
        victim_guild: u32,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        if killer_guild == 0 || victim_guild == 0 || killer_guild == victim_guild {
            return;
        }
        let Some(m_idx) = self.m_GuildBattleMgr.find_active_for_guild(killer_guild) else {
            return;
        };
        let m = &mut self.m_GuildBattleMgr.m_Matches[m_idx];
        if m.m_dwRedGuildSerial == killer_guild && m.m_dwBlueGuildSerial == victim_guild {
            m.m_dwRedScore = m.m_dwRedScore.saturating_add(GVG_KILL_POINTS);
            self.broadcast_gvg_score(m_idx, gate_out);
        } else if m.m_dwBlueGuildSerial == killer_guild && m.m_dwRedGuildSerial == victim_guild {
            m.m_dwBlueScore = m.m_dwBlueScore.saturating_add(GVG_KILL_POINTS);
            self.broadcast_gvg_score(m_idx, gate_out);
        }
    }

    /// Non-blocking per-tick GvG match timer sweep.
    pub fn tick_guild_battles(&mut self, gate_out: &mut Vec<ClientGateCommand>) {
        let now = self.tick_count;
        let mut finished = Vec::new();
        for (idx, m) in self.m_GuildBattleMgr.m_Matches.iter_mut().enumerate() {
            if m.m_State == GuildBattleState::InProgress && now >= m.m_u64EndTick {
                m.m_State = GuildBattleState::Finished;
                finished.push((
                    idx,
                    m.m_dwRedGuildSerial,
                    m.m_dwBlueGuildSerial,
                    m.m_dwRedScore,
                    m.m_dwBlueScore,
                ));
            }
        }
        for (idx, red, blue, red_s, blue_s) in finished {
            if red_s > blue_s {
                if let Some(g) = self.m_GuildMgr.m_Guilds.get_mut(&red) {
                    g.m_dwBattleWins = g.m_dwBattleWins.saturating_add(1);
                }
                if let Some(g) = self.m_GuildMgr.m_Guilds.get_mut(&blue) {
                    g.m_dwBattleLosses = g.m_dwBattleLosses.saturating_add(1);
                }
            } else if blue_s > red_s {
                if let Some(g) = self.m_GuildMgr.m_Guilds.get_mut(&blue) {
                    g.m_dwBattleWins = g.m_dwBattleWins.saturating_add(1);
                }
                if let Some(g) = self.m_GuildMgr.m_Guilds.get_mut(&red) {
                    g.m_dwBattleLosses = g.m_dwBattleLosses.saturating_add(1);
                }
            }
            self.broadcast_gvg_score(idx, gate_out);
        }
    }

    /// Native: `[27, 47/50/58]` guild battle possible list / rank list / reserved schedule queries.
    pub fn pc_GuildBattleListAck(
        &self,
        slot: u16,
        reply_sub: u8,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let count = self.m_GuildBattleMgr.m_Matches.len().min(255) as u8;
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: zs_protocol::frame::RfFrame::new(27, reply_sub, vec![0u8, count]),
        });
    }

    /// Native: `GuildBattleTakeGravityStoneRequest` (`[27, 70]`) & `GuildBattleGetGravityStoneRequest` (`[27, 71]`) -> `[27, 72]`.
    pub fn pc_GuildBattleGravityStoneRequest(
        &mut self,
        slot: u16,
        portal_inx: i32,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bLoad {
            return;
        }
        let gid = self.players[idx].m_dwGuildSerial;
        let has_match = gid != 0 && self.m_GuildBattleMgr.find_active_for_guild(gid).is_some();
        if has_match {
            self.players[idx].m_bCarryingGravityStone = true;
        }
        let guild_name = self
            .m_GuildMgr
            .m_Guilds
            .get(&gid)
            .map(|g| g.m_wszName.clone())
            .unwrap_or_default();
        let char_name = self.players[idx].m_wszAvatorName.clone();
        let mut out = vec![0u8; 40];
        out[0] = if has_match { 0 } else { 1 };
        let gb = guild_name.as_bytes();
        let gn = gb.len().min(16);
        out[1..1 + gn].copy_from_slice(&gb[..gn]);
        let cb = char_name.as_bytes();
        let cn = cb.len().min(16);
        out[18..18 + cn].copy_from_slice(&cb[..cn]);
        out[35..39].copy_from_slice(&portal_inx.to_le_bytes());
        out[39] = 0;
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: zs_protocol::frame::RfFrame::new(27, 72, out),
        });
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::SimConfig;
    use zs_protocol::social_wire::_guild_establish_request_clzo;

    #[test]
    fn guild_battle_challenge_goal_kill_and_timer_finish() {
        let mut sim = CMainThread::new(SimConfig::default(), Vec::new());
        for (slot, serial, name, gname) in [
            (0u16, 20u32, "RedLead", "RedHawks"),
            (1u16, 21u32, "BlueLead", "BlueWolves"),
        ] {
            let p = &mut sim.players[usize::from(slot)];
            p.m_bLoad = true;
            p.m_bLive = true;
            p.m_bMapIn = true;
            p.m_dwAvatorSerial = serial;
            p.m_wszAvatorName = name.to_string();
            p.m_dwDalant = 2_000_000;
            let mut tmp = Vec::new();
            sim.pc_GuildEstablishRequest(
                slot,
                &_guild_establish_request_clzo {
                    wszGuildName: gname.to_string(),
                },
                &mut tmp,
            );
        }
        let red_gid = sim.players[0].m_dwGuildSerial;
        let blue_gid = sim.players[1].m_dwGuildSerial;

        let mut out = Vec::new();
        sim.pc_GuildBattleSuggestRequest(
            0,
            &_guild_battle_suggest_request_clzo {
                dwDestGuildSerial: blue_gid,
                byMapIdx: 1,
            },
            &mut out,
        );
        assert_eq!(sim.m_GuildBattleMgr.m_Matches.len(), 1);

        sim.pc_GuildBattleGoalRequest(0, &_guild_battle_goal_request_clzo { zPos: [0, 0, 0] }, &mut out);
        sim.record_guild_battle_kill(red_gid, blue_gid, &mut out);
        assert_eq!(sim.m_GuildBattleMgr.m_Matches[0].m_dwRedScore, 110);

        sim.tick_count = DEFAULT_GVG_DURATION_TICKS + 1;
        sim.tick_guild_battles(&mut out);
        assert_eq!(
            sim.m_GuildBattleMgr.m_Matches[0].m_State,
            GuildBattleState::Finished
        );
        assert_eq!(sim.m_GuildMgr.m_Guilds[&red_gid].m_dwBattleWins, 1);
        assert_eq!(sim.m_GuildMgr.m_Guilds[&blue_gid].m_dwBattleLosses, 1);
    }
}
