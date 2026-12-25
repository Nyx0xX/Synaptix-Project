//! Milestone 8 (`M8`) Patriarch Election (`PatriarchElectProcessor`), Race Tax Rate
//! (`pc_RequestTaxRate` / `pc_RequestChangeTaxRate`), and Nuclear Bomb Launcher (`CNuclearBombMgr`).
//!
//! Native provenance (`ZoneServer_Regular_1_0_x64 (Default).exe`, `ImageBase = 0x140000000`):
//! - `PatriarchElectProcessor::Initialize` @ `0x140230A00` (`[56, 1/3/4/8/10]`)
//! - `Voter::_SendVotePaper` @ `0x140235C10` (`[56, 2]`)
//! - `CPlayer::pc_RequestTaxRate` @ `0x1400BCB60` (`[13, 118]`)
//! - `CPlayer::pc_RequestChangeTaxRate` @ `0x1400BCC10` -> `SendMsg_ResultChangeTaxRate` @ `0x1400AAE00` (`[13, 120]` -> `[13, 121]`)
//! - `CNuclearBombMgr::Request_EnableNuclearControl` @ `0x1400EBE70` (`[60, 1]`),
//!   `Request_SelectDropPosition` @ `0x1400EC190` (`[60, 2]`),
//!   `SendMsg_Result` @ `0x1400EC8C0` (`[60, 3]`), `Loop` @ `0x1400EC960`
//! - `CNuclearBomb::NuclearDamege` @ `0x1400ED920`, `SendMsg_NuclearFind` @ `0x1400EDDB0` (`[60, 4]`),
//!   `SendMsg_DropMissile` @ `0x1400EDFD0` (`[60, 5]`), `SendMsg_AddEffect` @ `0x1400EE0C0` (`[60, 6]`),
//!   `SendMsg_InformDropPos` @ `0x1400EDE50` (`[60, 7]`), `SendMsg_InformAttack` @ `0x1400EE230` (`[60, 8]`)

#![allow(non_snake_case, non_camel_case_types)]

use std::collections::{HashMap, HashSet};

use zs_protocol::chipwar_wire::{
    _enable_nuclear_control_request_clzo, _nuclear_bomb_drop_result_zocl,
    _nuclear_bomb_explosion_result_zocl, _nuclear_bomb_position_inform_zocl,
    _nuclear_explosion_success_zocl, _nuclear_find_rader_result_zocl, _nuclear_result_code_zocl,
    _pt_request_change_tax_rate_clzo, _pt_request_vote_clzo, _pt_result_change_tax_rate_zocl,
    _pt_result_code_zocl, _pt_trans_votepaper_zocl, _pt_trans_votepaper_zocl_body,
    _select_nuclear_pos_request_clzo,
};
use zs_protocol::MAX_PLAYER;

use crate::{CMainThread, ClientGateCommand};

/// Allowed race tax rate bounds (`5%..=20%`).
pub const MIN_RACE_TAX_PCT: u8 = 5;
pub const MAX_RACE_TAX_PCT: u8 = 20;
/// Nuclear missile flight time before detonation (`200` ticks = `10.0 s` @ 20 Hz).
pub const NUCLEAR_FLIGHT_TICKS: u64 = 200;
/// Nuclear blast radius in RF units.
pub const NUCLEAR_BLAST_RADIUS: f32 = 300.0;
/// Nuclear base AoE damage to enemy players/monsters in blast radius.
pub const NUCLEAR_BLAST_DAMAGE: u32 = 25_000;
/// Nuclear per-race launch cooldown (`72,000` ticks = 1 hour @ 20 Hz).
pub const NUCLEAR_COOLDOWN_TICKS: u64 = 72_000;

/// Election candidate record inside `PatriarchElectProcessor`.
#[derive(Debug, Clone)]
pub struct PatriarchCandidate {
    pub char_serial: u32,
    pub char_name: String,
    pub guild_name: String,
    pub votes: u32,
}

/// Native: `class PatriarchElectProcessor` (`0x140230770`).
#[derive(Debug, Clone)]
pub struct PatriarchElectProcessor {
    pub m_dwElectionCycle: u32,
    pub m_bVotingOpen: bool,
    /// Per-race (`0=Bellato`, `1=Cora`, `2=Accretia`) candidate list (max 8).
    pub m_Candidates: [Vec<PatriarchCandidate>; 3],
    /// Per-race voter serials who already cast a vote in `m_dwElectionCycle`.
    pub m_VotedSerials: [HashSet<u32>; 3],
    /// Per-race elected Archon/Patriarch character serial (`0` = none).
    pub m_dwPatriarchSerial: [u32; 3],
    pub m_wszPatriarchName: [String; 3],
    /// Per-race tax rates (`current_pct`, `next_pct`).
    pub m_byTaxRate: [u8; 3],
    pub m_byNextTaxRate: [u8; 3],
    pub m_u64TreasuryDalant: [u64; 3],
}

impl Default for PatriarchElectProcessor {
    fn default() -> Self {
        Self {
            m_dwElectionCycle: 1,
            m_bVotingOpen: true,
            m_Candidates: [Vec::new(), Vec::new(), Vec::new()],
            m_VotedSerials: [HashSet::new(), HashSet::new(), HashSet::new()],
            m_dwPatriarchSerial: [0; 3],
            m_wszPatriarchName: [String::new(), String::new(), String::new()],
            m_byTaxRate: [MIN_RACE_TAX_PCT; 3],
            m_byNextTaxRate: [MIN_RACE_TAX_PCT; 3],
            m_u64TreasuryDalant: [0; 3],
        }
    }
}

/// Active in-flight nuclear missile (`class CNuclearBomb`, `Create` @ `0x1400ED210`).
#[derive(Debug, Clone)]
pub struct CNuclearBomb {
    pub m_bLive: bool,
    pub m_byRaceCode: u8,
    pub m_byUseClass: u8,
    pub m_wLauncherSlot: u16,
    pub m_wMapIndex: u16,
    pub m_fDropPos: [f32; 3],
    pub m_u64ExplodeTick: u64,
}

/// Native: `class CNuclearBombMgr` (`0x1400EB540`).
#[derive(Debug, Clone, Default)]
pub struct CNuclearBombMgr {
    /// Players currently holding an armed nuclear control console (`slot -> nuclear_item_serial`).
    pub m_ArmedControllers: HashMap<u16, u16>,
    /// Per-race cooldown ready tick (`tick_count` before which another nuke cannot fire).
    pub m_u64CooldownReadyTick: [u64; 3],
    /// Active in-flight missiles.
    pub m_ActiveBombs: Vec<CNuclearBomb>,
}

impl CMainThread {
    /// Registers a Patriarch candidate for `race` (`0..=2`).
    pub fn register_patriarch_candidate(
        &mut self,
        race: u8,
        char_serial: u32,
        char_name: String,
        guild_name: String,
    ) -> bool {
        let r = usize::from(race);
        if r >= 3 || self.m_Patriarch.m_Candidates[r].len() >= 8 {
            return false;
        }
        if self.m_Patriarch.m_Candidates[r]
            .iter()
            .any(|c| c.char_serial == char_serial || c.char_name == char_name)
        {
            return false;
        }
        self.m_Patriarch.m_Candidates[r].push(PatriarchCandidate {
            char_serial,
            char_name,
            guild_name,
            votes: 0,
        });
        true
    }

    /// Native: `Voter::_SendVotePaper` @ `0x140235C10` (`[56, 1]` -> `[56, 2]`).
    pub fn pc_RequestCandidateList(&self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bMapIn {
            return;
        }
        let r = usize::from(self.players[idx].race_index());
        if r >= 3 {
            return;
        }
        let body = self.m_Patriarch.m_Candidates[r]
            .iter()
            .enumerate()
            .map(|(i, c)| _pt_trans_votepaper_zocl_body {
                byRank: i as u8,
                wszAvatorName: c.char_name.clone(),
                wszGuildName: c.guild_name.clone(),
                dwWinCnt: c.votes,
            })
            .collect();
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _pt_trans_votepaper_zocl { body }.encode(),
        });
    }

    /// Native: `PatriarchElectProcessor::Doit(_eVote)` (`[56, 4]` -> `[56, 5]`).
    pub fn pc_PatriarchVoteRequest(
        &mut self,
        slot: u16,
        req: &_pt_request_vote_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bMapIn || !self.m_Patriarch.m_bVotingOpen {
            return;
        }
        let r = usize::from(self.players[idx].race_index());
        let voter_serial = self.players[idx].m_dwAvatorSerial;
        if r >= 3 || self.m_Patriarch.m_VotedSerials[r].contains(&voter_serial) {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _pt_result_code_zocl { byRetCode: 1 }.encode(5),
            });
            return;
        }
        let Some(cand) = self.m_Patriarch.m_Candidates[r]
            .iter_mut()
            .find(|c| c.char_name == req.wszAvatorName)
        else {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _pt_result_code_zocl { byRetCode: 2 }.encode(5),
            });
            return;
        };
        cand.votes = cand.votes.saturating_add(1);
        self.m_Patriarch.m_VotedSerials[r].insert(voter_serial);
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _pt_result_code_zocl { byRetCode: 0 }.encode(5),
        });
    }

    /// Finalizes the active election cycle for `race` (`0..=2`), crowning the top-voted candidate
    /// as Archon/Patriarch and opening the next cycle.
    pub fn finalize_patriarch_election(&mut self, race: u8) -> Option<(u32, String)> {
        let r = usize::from(race);
        if r >= 3 {
            return None;
        }
        let winner = self.m_Patriarch.m_Candidates[r]
            .iter()
            .max_by_key(|c| c.votes)
            .cloned()?;
        self.m_Patriarch.m_dwPatriarchSerial[r] = winner.char_serial;
        self.m_Patriarch.m_wszPatriarchName[r] = winner.char_name.clone();
        self.m_Patriarch.m_byTaxRate[r] = self.m_Patriarch.m_byNextTaxRate[r];
        Some((winner.char_serial, winner.char_name))
    }

    /// Native: `CPlayer::pc_RequestTaxRate` @ `0x1400BCB60` (`[13, 118]` -> `[13, 121]`).
    pub fn pc_RequestTaxRate(&self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bMapIn {
            return;
        }
        let r = usize::from(self.players[idx].race_index());
        if r >= 3 {
            return;
        }
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _pt_result_change_tax_rate_zocl {
                byRet: 0,
                byNextTax: self.m_Patriarch.m_byTaxRate[r],
            }
            .encode(),
        });
    }

    /// Native: `CPlayer::pc_RequestChangeTaxRate` @ `0x1400BCC10` (`[13, 120]` -> `[13, 121]`).
    /// Only the elected race Patriarch (or GM) may adjust tax within `5..=20%`.
    pub fn pc_RequestChangeTaxRate(
        &mut self,
        slot: u16,
        req: &_pt_request_change_tax_rate_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bMapIn {
            return;
        }
        let r = usize::from(self.players[idx].race_index());
        if r >= 3 {
            return;
        }
        let is_patriarch =
            self.m_Patriarch.m_dwPatriarchSerial[r] == self.players[idx].m_dwAvatorSerial;
        let is_gm = self.users[idx].m_byUserDgr > 0;
        if !is_patriarch && !is_gm {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _pt_result_change_tax_rate_zocl {
                    byRet: 1,
                    byNextTax: self.m_Patriarch.m_byTaxRate[r],
                }
                .encode(),
            });
            return;
        }
        if req.byNextTax < MIN_RACE_TAX_PCT || req.byNextTax > MAX_RACE_TAX_PCT {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _pt_result_change_tax_rate_zocl {
                    byRet: 2,
                    byNextTax: self.m_Patriarch.m_byTaxRate[r],
                }
                .encode(),
            });
            return;
        }
        self.m_Patriarch.m_byTaxRate[r] = req.byNextTax;
        self.m_Patriarch.m_byNextTaxRate[r] = req.byNextTax;
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _pt_result_change_tax_rate_zocl {
                byRet: 0,
                byNextTax: req.byNextTax,
            }
            .encode(),
        });
    }

    /// Native: `CNuclearBombMgr::Request_EnableNuclearControl` @ `0x1400EBE70` (`[60, 1]` -> `[60, 3]`).
    pub fn Request_EnableNuclearControl(
        &mut self,
        slot: u16,
        req: &_enable_nuclear_control_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bMapIn || !self.players[idx].m_bLive {
            return;
        }
        let r = usize::from(self.players[idx].race_index());
        if r >= 3 {
            return;
        }
        let is_patriarch =
            self.m_Patriarch.m_dwPatriarchSerial[r] == self.players[idx].m_dwAvatorSerial;
        let is_gm = self.users[idx].m_byUserDgr > 0;
        if !is_patriarch && !is_gm {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _nuclear_result_code_zocl { byRetCode: 1 }.encode(),
            });
            return;
        }
        if self.tick_count < self.m_NuclearMgr.m_u64CooldownReadyTick[r] {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _nuclear_result_code_zocl { byRetCode: 2 }.encode(),
            });
            return;
        }
        self.m_NuclearMgr
            .m_ArmedControllers
            .insert(slot, req.wNuclearSerial);
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _nuclear_result_code_zocl { byRetCode: 0 }.encode(),
        });
    }

    /// Native: `CNuclearBombMgr::Request_SelectDropPosition` @ `0x1400EC190` (`[60, 2]` -> `[60, 3/4/5/7]`).
    pub fn Request_SelectDropPosition(
        &mut self,
        slot: u16,
        req: &_select_nuclear_pos_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bMapIn || !self.players[idx].m_bLive {
            return;
        }
        if self.m_NuclearMgr.m_ArmedControllers.remove(&slot).is_none() {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _nuclear_result_code_zocl { byRetCode: 3 }.encode(),
            });
            return;
        }
        let race = self.players[idx].race_index();
        let r = usize::from(race);
        let map_idx = self.players[idx].m_wMapIndex;

        self.m_NuclearMgr.m_u64CooldownReadyTick[r] =
            self.tick_count.saturating_add(NUCLEAR_COOLDOWN_TICKS);
        self.m_NuclearMgr.m_ActiveBombs.push(CNuclearBomb {
            m_bLive: true,
            m_byRaceCode: race,
            m_byUseClass: 0,
            m_wLauncherSlot: slot,
            m_wMapIndex: map_idx,
            m_fDropPos: req.zPos,
            m_u64ExplodeTick: self.tick_count.saturating_add(NUCLEAR_FLIGHT_TICKS),
        });

        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _nuclear_result_code_zocl { byRetCode: 0 }.encode(),
        });
        self.broadcast_all_online(
            _nuclear_find_rader_result_zocl {
                byRaceCode: race,
                byUseClass: 0,
            }
            .encode(),
            gate_out,
        );
        self.broadcast_all_online(
            _nuclear_bomb_position_inform_zocl {
                byRaceCode: race,
                byUseClass: 0,
                zPos: req.zPos,
            }
            .encode(),
            gate_out,
        );
        self.broadcast_all_online(
            _nuclear_bomb_drop_result_zocl {
                byRaceCode: race,
                byItemTableCode: 20,
                wItemRecIndex: 0,
                byUseClass: 0,
            }
            .encode(),
            gate_out,
        );
    }

    /// Native: `CNuclearBombMgr::Loop` @ `0x1400EC960` + `CNuclearBomb::NuclearDamege` @ `0x1400ED920`.
    pub fn tick_nuclear_bombs(&mut self, gate_out: &mut Vec<ClientGateCommand>) {
        if self.m_NuclearMgr.m_ActiveBombs.is_empty() {
            return;
        }
        let now = self.tick_count;
        let mut detonated = Vec::new();
        self.m_NuclearMgr.m_ActiveBombs.retain(|b| {
            if b.m_bLive && now >= b.m_u64ExplodeTick {
                detonated.push(b.clone());
                false
            } else {
                b.m_bLive
            }
        });

        for bomb in detonated {
            self.broadcast_all_online(
                _nuclear_bomb_explosion_result_zocl {
                    byRaceCode: bomb.m_byRaceCode,
                    byUseClass: bomb.m_byUseClass,
                }
                .encode(),
                gate_out,
            );
            // Apply AoE blast damage to all enemy players in blast radius on same map
            let mut victims = Vec::new();
            for p_slot in 0..MAX_PLAYER as u16 {
                let p = &self.players[usize::from(p_slot)];
                if !p.m_bMapIn || !p.m_bLive || p.m_bNeverDie {
                    continue;
                }
                if p.m_wMapIndex != bomb.m_wMapIndex || p.race_index() == bomb.m_byRaceCode {
                    continue;
                }
                let dx = p.m_fCurPos[0] - bomb.m_fDropPos[0];
                let dz = p.m_fCurPos[2] - bomb.m_fDropPos[2];
                if (dx * dx + dz * dz).sqrt() <= NUCLEAR_BLAST_RADIUS {
                    victims.push(p_slot);
                }
            }
            for v_slot in victims {
                self.apply_player_damage(v_slot, NUCLEAR_BLAST_DAMAGE, gate_out);
            }
            self.broadcast_all_online(
                _nuclear_explosion_success_zocl {
                    byRaceCode: bomb.m_byRaceCode,
                    byUseClass: bomb.m_byUseClass,
                }
                .encode(),
                gate_out,
            );
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::SimConfig;

    #[test]
    fn patriarch_election_tax_rate_and_nuclear_detonation_lifecycle() {
        let mut sim = CMainThread::new(SimConfig::default(), Vec::new());

        // Slot 0: Bellato Patriarch candidate; Slot 1: Bellato voter; Slot 2: Cora enemy in blast zone
        for (slot, race, serial, name, pos) in [
            (0u16, 0u8, 1001u32, "BellArchon", [0.0, 0.0, 0.0]),
            (1u16, 0u8, 1002u32, "BellVoter", [10.0, 0.0, 0.0]),
            (2u16, 2u8, 2001u32, "CoraTarget", [100.0, 0.0, 100.0]),
        ] {
            let p = &mut sim.players[usize::from(slot)];
            p.m_bLoad = true;
            p.m_bLive = true;
            p.m_bMapIn = true;
            p.m_byRaceCode = race;
            p.m_dwAvatorSerial = serial;
            p.m_wszAvatorName = name.to_string();
            p.m_fCurPos = pos;
            p.m_dwHP = 10_000;
            p.m_dwMaxHP = 10_000;
        }

        assert!(sim.register_patriarch_candidate(
            0,
            1001,
            "BellArchon".to_string(),
            "GuildBell".to_string()
        ));

        let mut out = Vec::new();
        sim.pc_PatriarchVoteRequest(
            1,
            &_pt_request_vote_clzo {
                byRank: 0,
                wszAvatorName: "BellArchon".to_string(),
            },
            &mut out,
        );
        assert_eq!(out[0].frame_for_slot(1).unwrap().payload[0], 0);
        // Duplicate vote rejected
        out.clear();
        sim.pc_PatriarchVoteRequest(
            1,
            &_pt_request_vote_clzo {
                byRank: 0,
                wszAvatorName: "BellArchon".to_string(),
            },
            &mut out,
        );
        assert_eq!(out[0].frame_for_slot(1).unwrap().payload[0], 1);

        // Finalize election -> BellArchon becomes Patriarch
        let winner = sim.finalize_patriarch_election(0).unwrap();
        assert_eq!(winner.0, 1001);

        // Wire dispatch via ClientLineAnalysis: [13, 120] ChangeTaxRate + [13, 118] RequestTaxRate
        sim.users[0].m_bActive = true;
        sim.users[1].m_bActive = true;
        let mut auth_out = Vec::new();
        let mut dqs_out = Vec::new();

        // Non-Patriarch rejected from tax change; Patriarch succeeds via [13, 120]
        out.clear();
        let non_pt_frame = _pt_request_change_tax_rate_clzo { byNextTax: 12 }.encode();
        assert_eq!((non_pt_frame.type0, non_pt_frame.type1), (13, 120));
        sim.ClientLineAnalysis(1, [127, 0, 0, 1], &non_pt_frame, &mut out, &mut auth_out, &mut dqs_out);
        assert_eq!(out[0].frame_for_slot(1).unwrap().payload[0], 1);

        out.clear();
        sim.ClientLineAnalysis(0, [127, 0, 0, 1], &non_pt_frame, &mut out, &mut auth_out, &mut dqs_out);
        assert_eq!(out[0].frame_for_slot(0).unwrap().payload, vec![0, 12]);
        assert_eq!(sim.m_Patriarch.m_byTaxRate[0], 12);

        // Query current tax rate via native [13, 118]
        out.clear();
        let query_frame = zs_protocol::frame::RfFrame::new(13, 118, Vec::new());
        sim.ClientLineAnalysis(1, [127, 0, 0, 1], &query_frame, &mut out, &mut auth_out, &mut dqs_out);
        let query_resp = out[0].frame_for_slot(1).unwrap();
        assert_eq!((query_resp.type0, query_resp.type1), (13, 121));
        assert_eq!(query_resp.payload, vec![0, 12]);

        // Patriarch arms & launches Nuclear Bomb onto CoraTarget's position
        out.clear();
        sim.Request_EnableNuclearControl(
            0,
            &_enable_nuclear_control_request_clzo { wNuclearSerial: 55 },
            &mut out,
        );
        assert_eq!(out[0].frame_for_slot(0).unwrap().payload[0], 0);

        out.clear();
        sim.Request_SelectDropPosition(
            0,
            &_select_nuclear_pos_request_clzo {
                zPos: [100.0, 0.0, 100.0],
            },
            &mut out,
        );
        assert_eq!(sim.m_NuclearMgr.m_ActiveBombs.len(), 1);

        // Advance ticks to detonation -> CoraTarget dies, Bellato allies untouched
        sim.tick_count = NUCLEAR_FLIGHT_TICKS;
        out.clear();
        sim.tick_nuclear_bombs(&mut out);
        assert!(!sim.players[2].m_bLive);
        assert!(sim.players[0].m_bLive);
        assert!(sim.players[1].m_bLive);
        assert!(out
            .iter()
            .filter_map(|c| c.frame_for_slot(0))
            .any(|f| (f.type0, f.type1) == (60, 6)));
    }
}
