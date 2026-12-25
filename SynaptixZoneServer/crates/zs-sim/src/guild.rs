//! Milestone 9 (`M9`) Guild & GuildRoom Simulation (`CGuild` @ `0x1401D1BA0..0x1401DA330`,
//! `CGuildRoomInfo` @ `0x140254130..0x140258DF0`, Major `27`).

#![allow(non_snake_case, non_camel_case_types)]

use std::collections::{HashMap, HashSet};

use zs_protocol::social_wire::{
    _guild_establish_request_clzo, _guild_establish_result_zocl, _guild_join_accept_request_clzo,
    _guild_join_accept_result_zocl, _guild_join_apply_request_clzo, _guild_join_apply_result_zocl,
    _guild_manage_request_clzo, _guild_manage_result_zocl, _guild_push_money_request_clzo,
    _guild_push_money_result_zocl, _guild_self_leave_result_zocl, _guildroom_enter_request_clzo,
    _guildroom_rent_request_clzo, _guildroom_result_zocl,
};
use zs_protocol::MAX_PLAYER;

use crate::{CMainThread, ClientGateCommand};

/// Native guild creation fee (`1,000,000` Dalant).
pub const GUILD_ESTABLISH_FEE_DALANT: u32 = 1_000_000;
/// Native guild room rent fee (`500,000` Dalant from guild bank).
pub const GUILD_ROOM_RENT_FEE_DALANT: u64 = 500_000;

#[derive(Debug, Clone)]
pub struct CGuildMember {
    pub m_dwCharSerial: u32,
    pub m_wszCharName: String,
    /// `2` = Master, `1` = Committee/Officer, `0` = Member.
    pub m_byGrade: u8,
}

/// Native: `class CGuildRoomInfo` (`0x140254130`).
#[derive(Debug, Clone, Default)]
pub struct CGuildRoomInfo {
    pub m_bRented: bool,
    pub m_byRoomType: u8,
    pub m_u64ExpireTick: u64,
    pub m_MembersInside: HashSet<u32>,
}

/// Native: `class CGuild` (`0x1401D1BA0`).
#[derive(Debug, Clone)]
pub struct CGuild {
    pub m_dwSerial: u32,
    pub m_wszName: String,
    pub m_byRaceCode: u8,
    pub m_byGrade: u8,
    pub m_dwMasterSerial: u32,
    pub m_dwEmblemCRC: u32,
    pub m_qwBankDalant: u64,
    pub m_qwBankGold: u64,
    pub m_Members: Vec<CGuildMember>,
    pub m_Appliers: Vec<(u32, String)>,
    pub m_Room: CGuildRoomInfo,
    pub m_dwBattleWins: u32,
    pub m_dwBattleLosses: u32,
}

#[derive(Debug, Clone, Default)]
pub struct GuildManager {
    pub m_Guilds: HashMap<u32, CGuild>,
    pub m_NextGuildSerial: u32,
}

impl GuildManager {
    pub fn new() -> Self {
        Self {
            m_Guilds: HashMap::new(),
            m_NextGuildSerial: 1,
        }
    }

    pub fn find_by_name(&self, name: &str) -> Option<u32> {
        self.m_Guilds
            .values()
            .find(|g| g.m_wszName.eq_ignore_ascii_case(name))
            .map(|g| g.m_dwSerial)
    }
}

impl CMainThread {
    /// Native: `CNetworkEX::GuildEstablishRequest` (`0x14015EC70`) -> `CGuild::EstGuild` (`0x1401D29E0`).
    pub fn pc_GuildEstablishRequest(
        &mut self,
        slot: u16,
        req: &_guild_establish_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bMapIn {
            return;
        }
        let name = req.wszGuildName.trim().to_string();
        if name.len() < 2 || self.players[idx].m_dwGuildSerial != 0 {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _guild_establish_result_zocl {
                    byRetCode: 1,
                    byGrade: 0,
                    dwGuildSerial: 0,
                }
                .encode(),
            });
            return;
        }
        if self.m_GuildMgr.find_by_name(&name).is_some() {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _guild_establish_result_zocl {
                    byRetCode: 2,
                    byGrade: 0,
                    dwGuildSerial: 0,
                }
                .encode(),
            });
            return;
        }
        if self.players[idx].m_dwDalant < GUILD_ESTABLISH_FEE_DALANT {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _guild_establish_result_zocl {
                    byRetCode: 3,
                    byGrade: 0,
                    dwGuildSerial: 0,
                }
                .encode(),
            });
            return;
        }

        self.players[idx].m_dwDalant = self.players[idx]
            .m_dwDalant
            .saturating_sub(GUILD_ESTABLISH_FEE_DALANT);
        let serial = self.m_GuildMgr.m_NextGuildSerial.max(1);
        self.m_GuildMgr.m_NextGuildSerial = serial.saturating_add(1);
        let master_serial = self.players[idx].m_dwAvatorSerial;
        let master_name = self.players[idx].m_wszAvatorName.clone();
        let race = self.players[idx].race_index();

        self.m_GuildMgr.m_Guilds.insert(
            serial,
            CGuild {
                m_dwSerial: serial,
                m_wszName: name,
                m_byRaceCode: race,
                m_byGrade: 1,
                m_dwMasterSerial: master_serial,
                m_dwEmblemCRC: 0,
                m_qwBankDalant: 0,
                m_qwBankGold: 0,
                m_Members: vec![CGuildMember {
                    m_dwCharSerial: master_serial,
                    m_wszCharName: master_name,
                    m_byGrade: 2,
                }],
                m_Appliers: Vec::new(),
                m_Room: CGuildRoomInfo::default(),
                m_dwBattleWins: 0,
                m_dwBattleLosses: 0,
            },
        );
        self.players[idx].m_dwGuildSerial = serial;

        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _guild_establish_result_zocl {
                byRetCode: 0,
                byGrade: 1,
                dwGuildSerial: serial,
            }
            .encode(),
        });
    }

    /// Native: `CNetworkEX::GuildJoinApplyRequest` @ `0x14015EE40` (`[27, 6]` -> `[27, 7]`).
    pub fn pc_GuildJoinApplyRequest(
        &mut self,
        slot: u16,
        req: &_guild_join_apply_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bMapIn || self.players[idx].m_dwGuildSerial != 0
        {
            return;
        }
        let Some(gid) = self.m_GuildMgr.find_by_name(req.wszGuildName.trim()) else {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _guild_join_apply_result_zocl { byRetCode: 1 }.encode(),
            });
            return;
        };
        let char_serial = self.players[idx].m_dwAvatorSerial;
        let char_name = self.players[idx].m_wszAvatorName.clone();
        let race = self.players[idx].race_index();
        if let Some(g) = self.m_GuildMgr.m_Guilds.get_mut(&gid) {
            if g.m_byRaceCode != race {
                gate_out.push(ClientGateCommand::SendFrame {
                    slot,
                    frame: _guild_join_apply_result_zocl { byRetCode: 2 }.encode(),
                });
                return;
            }
            if !g.m_Appliers.iter().any(|(s, _)| *s == char_serial) {
                g.m_Appliers.push((char_serial, char_name));
            }
        }
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _guild_join_apply_result_zocl { byRetCode: 0 }.encode(),
        });
    }

    /// Native: `CNetworkEX::GuildJoinAcceptRequest` @ `0x14015EFB0` (`[27, 13]` -> `[27, 14]`).
    pub fn pc_GuildJoinAcceptRequest(
        &mut self,
        slot: u16,
        req: &_guild_join_accept_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER {
            return;
        }
        let gid = self.players[idx].m_dwGuildSerial;
        let actor_serial = self.players[idx].m_dwAvatorSerial;
        let Some(g) = self.m_GuildMgr.m_Guilds.get_mut(&gid) else {
            return;
        };
        let has_perm = g
            .m_Members
            .iter()
            .any(|m| m.m_dwCharSerial == actor_serial && m.m_byGrade >= 1);
        if !has_perm {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _guild_join_accept_result_zocl {
                    byRetCode: 1,
                    dwApplierSerial: req.dwApplierSerial,
                }
                .encode(),
            });
            return;
        }
        let Some(pos) = g
            .m_Appliers
            .iter()
            .position(|(s, _)| *s == req.dwApplierSerial)
        else {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _guild_join_accept_result_zocl {
                    byRetCode: 2,
                    dwApplierSerial: req.dwApplierSerial,
                }
                .encode(),
            });
            return;
        };
        let (applier_serial, applier_name) = g.m_Appliers.remove(pos);
        if req.bAccept {
            g.m_Members.push(CGuildMember {
                m_dwCharSerial: applier_serial,
                m_wszCharName: applier_name,
                m_byGrade: 0,
            });
            for p in &mut self.players {
                if p.m_bLoad && p.m_dwAvatorSerial == applier_serial {
                    p.m_dwGuildSerial = gid;
                    break;
                }
            }
        }
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _guild_join_accept_result_zocl {
                byRetCode: 0,
                dwApplierSerial: applier_serial,
            }
            .encode(),
        });
    }

    /// Native: `CNetworkEX::GuildSelfLeaveRequest` (`[27, 16]` -> `[27, 17]`).
    pub fn pc_GuildSelfLeaveRequest(&mut self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER {
            return;
        }
        let gid = self.players[idx].m_dwGuildSerial;
        let char_serial = self.players[idx].m_dwAvatorSerial;
        let Some(g) = self.m_GuildMgr.m_Guilds.get_mut(&gid) else {
            return;
        };
        if g.m_dwMasterSerial == char_serial {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _guild_self_leave_result_zocl { byRetCode: 1 }.encode(),
            });
            return;
        }
        g.m_Members.retain(|m| m.m_dwCharSerial != char_serial);
        g.m_Room.m_MembersInside.remove(&char_serial);
        self.players[idx].m_dwGuildSerial = 0;
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _guild_self_leave_result_zocl { byRetCode: 0 }.encode(),
        });
    }

    /// Native: `CNetworkEX::GuildPushMoneyRequest` (`[27, 35]` -> `[27, 36]`).
    pub fn pc_GuildPushMoneyRequest(
        &mut self,
        slot: u16,
        req: &_guild_push_money_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER {
            return;
        }
        let gid = self.players[idx].m_dwGuildSerial;
        if gid == 0
            || self.players[idx].m_dwDalant < req.dwPushDalant
            || self.players[idx].m_dwGold < req.dwPushGold
        {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _guild_push_money_result_zocl {
                    byRetCode: 1,
                    qwTotalGold: 0,
                    qwTotalDalant: 0,
                }
                .encode(),
            });
            return;
        }
        let Some(g) = self.m_GuildMgr.m_Guilds.get_mut(&gid) else {
            return;
        };
        self.players[idx].m_dwDalant = self.players[idx]
            .m_dwDalant
            .saturating_sub(req.dwPushDalant);
        self.players[idx].m_dwGold = self.players[idx].m_dwGold.saturating_sub(req.dwPushGold);
        g.m_qwBankDalant = g.m_qwBankDalant.saturating_add(u64::from(req.dwPushDalant));
        g.m_qwBankGold = g.m_qwBankGold.saturating_add(u64::from(req.dwPushGold));

        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _guild_push_money_result_zocl {
                byRetCode: 0,
                qwTotalGold: g.m_qwBankGold,
                qwTotalDalant: g.m_qwBankDalant,
            }
            .encode(),
        });
    }

    /// Native: `CNetworkEX::GuildManageRequest` (`0x14015FF50`, `[27, 123]` -> `[27, 124]`):
    /// `1` = kick (`CGuild::ForceLeave` @ `0x1401D92D0`), `2` = set member grade, `3` = set emblem CRC.
    pub fn pc_GuildManageRequest(
        &mut self,
        slot: u16,
        req: &_guild_manage_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER {
            return;
        }
        let gid = self.players[idx].m_dwGuildSerial;
        let actor_serial = self.players[idx].m_dwAvatorSerial;
        let Some(g) = self.m_GuildMgr.m_Guilds.get_mut(&gid) else {
            return;
        };
        if g.m_dwMasterSerial != actor_serial {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _guild_manage_result_zocl {
                    byRetCode: 1,
                    byManageType: req.byManageType,
                }
                .encode(),
            });
            return;
        }

        let ret = match req.byManageType {
            1 => {
                if req.dwTargetSerial == actor_serial {
                    2
                } else {
                    g.m_Members.retain(|m| m.m_dwCharSerial != req.dwTargetSerial);
                    for p in &mut self.players {
                        if p.m_bLoad && p.m_dwAvatorSerial == req.dwTargetSerial {
                            p.m_dwGuildSerial = 0;
                            break;
                        }
                    }
                    0
                }
            }
            2 => {
                if let Some(m) = g
                    .m_Members
                    .iter_mut()
                    .find(|m| m.m_dwCharSerial == req.dwTargetSerial)
                {
                    m.m_byGrade = (req.dwParam as u8).min(1);
                    0
                } else {
                    2
                }
            }
            3 => {
                g.m_dwEmblemCRC = req.dwParam;
                0
            }
            _ => 3,
        };

        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _guild_manage_result_zocl {
                byRetCode: ret,
                byManageType: req.byManageType,
            }
            .encode(),
        });
    }

    /// Native: `CNetworkEX::GuildRoomRentRequest` (`[27, 102]` -> `[27, 103]`).
    pub fn pc_GuildRoomRentRequest(
        &mut self,
        slot: u16,
        req: &_guildroom_rent_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER {
            return;
        }
        let gid = self.players[idx].m_dwGuildSerial;
        let actor_serial = self.players[idx].m_dwAvatorSerial;
        let Some(g) = self.m_GuildMgr.m_Guilds.get_mut(&gid) else {
            return;
        };
        if g.m_dwMasterSerial != actor_serial || g.m_qwBankDalant < GUILD_ROOM_RENT_FEE_DALANT {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _guildroom_result_zocl {
                    byRetCode: 1,
                    byRoomType: req.byRoomType,
                }
                .encode(103),
            });
            return;
        }
        g.m_qwBankDalant = g.m_qwBankDalant.saturating_sub(GUILD_ROOM_RENT_FEE_DALANT);
        g.m_Room.m_bRented = true;
        g.m_Room.m_byRoomType = req.byRoomType;
        g.m_Room.m_u64ExpireTick = self.tick_count.saturating_add(72_000);
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _guildroom_result_zocl {
                byRetCode: 0,
                byRoomType: req.byRoomType,
            }
            .encode(103),
        });
    }

    /// Native: `CNetworkEX::GuildRoomEnterRequest` (`[27, 104]` -> `[27, 105]`).
    pub fn pc_GuildRoomEnterRequest(
        &mut self,
        slot: u16,
        req: &_guildroom_enter_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER {
            return;
        }
        let char_serial = self.players[idx].m_dwAvatorSerial;
        let gid = self.players[idx].m_dwGuildSerial;
        let Some(g) = self.m_GuildMgr.m_Guilds.get_mut(&req.dwGuildSerial) else {
            return;
        };
        if gid != req.dwGuildSerial || !g.m_Room.m_bRented {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _guildroom_result_zocl {
                    byRetCode: 1,
                    byRoomType: g.m_Room.m_byRoomType,
                }
                .encode(105),
            });
            return;
        }
        g.m_Room.m_MembersInside.insert(char_serial);
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _guildroom_result_zocl {
                byRetCode: 0,
                byRoomType: g.m_Room.m_byRoomType,
            }
            .encode(105),
        });
    }

    /// Native: `CNetworkEX::GuildRoomOutRequest` (`[27, 106]` -> `[27, 107]`).
    pub fn pc_GuildRoomOutRequest(&mut self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER {
            return;
        }
        let gid = self.players[idx].m_dwGuildSerial;
        let char_serial = self.players[idx].m_dwAvatorSerial;
        if let Some(g) = self.m_GuildMgr.m_Guilds.get_mut(&gid) {
            g.m_Room.m_MembersInside.remove(&char_serial);
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _guildroom_result_zocl {
                    byRetCode: 0,
                    byRoomType: g.m_Room.m_byRoomType,
                }
                .encode(107),
            });
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::SimConfig;

    #[test]
    fn guild_establish_join_bank_emblem_room_and_kick_lifecycle() {
        let mut sim = CMainThread::new(SimConfig::default(), Vec::new());
        for (slot, serial, name, dalant) in [
            (0u16, 10u32, "GuildLead", 2_000_000u32),
            (1u16, 11u32, "Recruit", 10_000u32),
        ] {
            let p = &mut sim.players[usize::from(slot)];
            p.m_bLoad = true;
            p.m_bLive = true;
            p.m_bMapIn = true;
            p.m_dwAvatorSerial = serial;
            p.m_wszAvatorName = name.to_string();
            p.m_byRaceCode = 0;
            p.m_dwDalant = dalant;
        }

        let mut out = Vec::new();
        sim.pc_GuildEstablishRequest(
            0,
            &_guild_establish_request_clzo {
                wszGuildName: "IronLegion".to_string(),
            },
            &mut out,
        );
        let gid = sim.players[0].m_dwGuildSerial;
        assert_eq!(gid, 1);
        assert_eq!(sim.players[0].m_dwDalant, 1_000_000);

        sim.pc_GuildJoinApplyRequest(
            1,
            &_guild_join_apply_request_clzo {
                wszGuildName: "IronLegion".to_string(),
            },
            &mut out,
        );
        sim.pc_GuildJoinAcceptRequest(
            0,
            &_guild_join_accept_request_clzo {
                dwApplierSerial: 11,
                bAccept: true,
            },
            &mut out,
        );
        assert_eq!(sim.players[1].m_dwGuildSerial, gid);

        // Deposit bank money & rent guild room
        sim.pc_GuildPushMoneyRequest(
            0,
            &_guild_push_money_request_clzo {
                dwPushGold: 0,
                dwPushDalant: 600_000,
            },
            &mut out,
        );
        sim.pc_GuildRoomRentRequest(0, &_guildroom_rent_request_clzo { byRoomType: 1 }, &mut out);
        sim.pc_GuildRoomEnterRequest(1, &_guildroom_enter_request_clzo { dwGuildSerial: gid }, &mut out);
        assert!(sim.m_GuildMgr.m_Guilds[&gid].m_Room.m_MembersInside.contains(&11));

        // Set emblem & kick member
        sim.pc_GuildManageRequest(
            0,
            &_guild_manage_request_clzo {
                byManageType: 3,
                dwTargetSerial: 0,
                dwParam: 0xDEAD_BEEF,
            },
            &mut out,
        );
        assert_eq!(sim.m_GuildMgr.m_Guilds[&gid].m_dwEmblemCRC, 0xDEAD_BEEF);

        sim.pc_GuildManageRequest(
            0,
            &_guild_manage_request_clzo {
                byManageType: 1,
                dwTargetSerial: 11,
                dwParam: 0,
            },
            &mut out,
        );
        assert_eq!(sim.players[1].m_dwGuildSerial, 0);
    }
}
