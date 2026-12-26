//! Milestone 3 (`M3`) Multi-Channel Chat (`[2, x]`, `CPlayer::pc_ChatCircleRequest` @ `0x140060850`,
//! `CPlayer::pc_ChatFarRequest` @ `0x140061130`, `CPlayer::SendData_ChatTrans` @ `0x1400A03B0`)
//! and GM Cheat Command Engine (`ProcessCheatCommand` @ `0x14020DB80`, `CPlayer::dev_*`).
//!
//! Permanently neutralizes the hardcoded CCR `"ccrvmfhrmfoatkfkaemf"` whisper crash backdoor
//! present in native `ZoneServer_Regular_1_0_x64 (Default).exe` (`.c:76971-76975`).

use std::collections::HashMap;

use zs_data::m5_tables::SkillEffectSummary;
use zs_db::{SecurityAuditEvent, AUDIT_SEVERITY_HIGH, AUDIT_SEVERITY_INFO, AUDIT_SEVERITY_WARN};
use zs_protocol::chat_wire::{
    is_whisper_layout, _chat_circle_request_clzo, _chat_far_failure_zocl, _chat_far_request_clzo,
    _chat_message_receipt_udp, _chat_trade_request_clzo, _trans_gm_msg_inform_zocl,
    _whisper_block_report_clzo,
};
use zs_protocol::init_wire::_stat_inform_zocl;
use zs_protocol::move_wire::{_exchange_money_result_zocl, _level_up_zocl, _recover_zocl};
use zs_protocol::MAX_PLAYER;
use zs_world::PlayerBitset;

use crate::inventory::{MAX_FORCE_SLOTS, _STORAGE_LIST_db_con};
use crate::{CMainThread, CPlayer, ClientGateCommand};

/// Categories for `%gm [category]` help output (System 6.17).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum GmCategory {
    Help,
    Item,
    Level,
    Money,
    Skills,
    Spawn,
    Kill,
    Teleport,
    God,
    ChipWar,
    Time,
    Weather,
    Kick,
    Mute,
    Ban,
}

impl GmCategory {
    pub const ALL: &'static [GmCategory] = &[
        Self::Item,
        Self::Level,
        Self::Money,
        Self::Skills,
        Self::Spawn,
        Self::Kill,
        Self::Teleport,
        Self::God,
        Self::ChipWar,
        Self::Time,
        Self::Weather,
        Self::Kick,
        Self::Mute,
        Self::Ban,
    ];

    pub const fn slug(self) -> &'static str {
        match self {
            Self::Help => "help",
            Self::Item => "item",
            Self::Level => "level",
            Self::Money => "money",
            Self::Skills => "skills",
            Self::Spawn => "spawn",
            Self::Kill => "kill",
            Self::Teleport => "teleport",
            Self::God => "god",
            Self::ChipWar => "chipwar",
            Self::Time => "time",
            Self::Weather => "weather",
            Self::Kick => "kick",
            Self::Mute => "mute",
            Self::Ban => "ban",
        }
    }

    pub fn parse(s: &str) -> Option<Self> {
        match s.to_ascii_lowercase().as_str() {
            "help" | "gm" => Some(Self::Help),
            "item" | "items" | "loot" => Some(Self::Item),
            "level" | "lv" => Some(Self::Level),
            "money" | "currency" | "dalant" | "gold" => Some(Self::Money),
            "skills" | "skill" | "force" | "pt" => Some(Self::Skills),
            "spawn" | "mob" | "monster" => Some(Self::Spawn),
            "kill" => Some(Self::Kill),
            "teleport" | "tp" | "move" | "warp" => Some(Self::Teleport),
            "god" | "buff" | "debug" => Some(Self::God),
            "chipwar" | "cw" | "war" => Some(Self::ChipWar),
            "time" | "clock" => Some(Self::Time),
            "weather" | "sky" => Some(Self::Weather),
            "kick" | "notice" | "mod" => Some(Self::Kick),
            "mute" => Some(Self::Mute),
            "ban" => Some(Self::Ban),
            _ => None,
        }
    }
}

/// Static specification for a registered GM command (System 6.17).
#[derive(Debug, Clone, Copy)]
pub struct GmCommandSpec {
    pub canonical: &'static str,
    pub category: GmCategory,
    pub default_min_dgr: u8,
    pub usage: &'static str,
    pub summary: &'static str,
}

pub const GM_COMMAND_SPECS: &[GmCommandSpec] = &[
    GmCommandSpec { canonical: "gm", category: GmCategory::Help, default_min_dgr: 1, usage: "%gm [category]", summary: "List GM categories or commands" },
    GmCommandSpec { canonical: "help", category: GmCategory::Help, default_min_dgr: 1, usage: "%help [category]", summary: "Alias for %gm" },
    GmCommandSpec { canonical: "item", category: GmCategory::Item, default_min_dgr: 1, usage: "%item <code> [cnt] [tal] [upg]", summary: "Grant item to bag" },
    GmCommandSpec { canonical: "loot", category: GmCategory::Item, default_min_dgr: 1, usage: "%loot <code> [cnt]", summary: "Alias for %item" },
    GmCommandSpec { canonical: "lv", category: GmCategory::Level, default_min_dgr: 1, usage: "%lv <1..80>", summary: "Set character level" },
    GmCommandSpec { canonical: "level", category: GmCategory::Level, default_min_dgr: 1, usage: "%level <1..80>", summary: "Alias for %lv" },
    GmCommandSpec { canonical: "dalant", category: GmCategory::Money, default_min_dgr: 1, usage: "%dalant <amt>", summary: "Set Dalant/Disena/CP" },
    GmCommandSpec { canonical: "gold", category: GmCategory::Money, default_min_dgr: 1, usage: "%gold <amt>", summary: "Set Gold" },
    GmCommandSpec { canonical: "allskill", category: GmCategory::Skills, default_min_dgr: 1, usage: "%allskill <cum>", summary: "Set all skill/PT cum" },
    GmCommandSpec { canonical: "allskillpt", category: GmCategory::Skills, default_min_dgr: 1, usage: "%allskillpt <1..99>", summary: "Set all PT levels" },
    GmCommandSpec { canonical: "fullforce", category: GmCategory::Skills, default_min_dgr: 1, usage: "%fullforce", summary: "Grant all force reavers" },
    GmCommandSpec { canonical: "upskill", category: GmCategory::Skills, default_min_dgr: 1, usage: "%upskill <idx> <cum>", summary: "Set one skill cum" },
    GmCommandSpec { canonical: "upforce", category: GmCategory::Skills, default_min_dgr: 1, usage: "%upforce <idx> <cum>", summary: "Set one force cum" },
    GmCommandSpec { canonical: "spawn", category: GmCategory::Spawn, default_min_dgr: 1, usage: "%spawn <rec_idx> [cnt]", summary: "Spawn monster(s) nearby" },
    GmCommandSpec { canonical: "kill", category: GmCategory::Kill, default_min_dgr: 1, usage: "%kill <name|mob>", summary: "Kill player or nearest mob" },
    GmCommandSpec { canonical: "move", category: GmCategory::Teleport, default_min_dgr: 1, usage: "%move <map> [x z]", summary: "Teleport to map/coords" },
    GmCommandSpec { canonical: "goto", category: GmCategory::Teleport, default_min_dgr: 1, usage: "%goto <player>", summary: "Teleport to player" },
    GmCommandSpec { canonical: "recall", category: GmCategory::Teleport, default_min_dgr: 1, usage: "%recall <player>", summary: "Summon player to GM" },
    GmCommandSpec { canonical: "pos", category: GmCategory::Teleport, default_min_dgr: 1, usage: "%pos", summary: "Show current map/pos" },
    GmCommandSpec { canonical: "where", category: GmCategory::Teleport, default_min_dgr: 1, usage: "%where", summary: "Alias for %pos" },
    GmCommandSpec { canonical: "neverdie", category: GmCategory::God, default_min_dgr: 1, usage: "%neverdie", summary: "Toggle god mode" },
    GmCommandSpec { canonical: "full", category: GmCategory::God, default_min_dgr: 1, usage: "%full", summary: "Restore HP/FP/SP" },
    GmCommandSpec { canonical: "fullpoint", category: GmCategory::God, default_min_dgr: 1, usage: "%fullpoint", summary: "Alias for %full" },
    GmCommandSpec { canonical: "100succ", category: GmCategory::God, default_min_dgr: 1, usage: "%100succ", summary: "Toggle 100% upgrade/craft" },
    GmCommandSpec { canonical: "chipwar", category: GmCategory::ChipWar, default_min_dgr: 2, usage: "%chipwar <start|status|phase N>", summary: "Control Chip War" },
    GmCommandSpec { canonical: "time", category: GmCategory::Time, default_min_dgr: 1, usage: "%time <0..24>", summary: "Set world clock hour" },
    GmCommandSpec { canonical: "weather", category: GmCategory::Weather, default_min_dgr: 1, usage: "%weather <id> [0..1]", summary: "Set & broadcast weather" },
    GmCommandSpec { canonical: "kick", category: GmCategory::Kick, default_min_dgr: 1, usage: "%kick <player>", summary: "Disconnect player" },
    GmCommandSpec { canonical: "notice", category: GmCategory::Kick, default_min_dgr: 1, usage: "%notice <msg>", summary: "Broadcast world GM notice" },
    GmCommandSpec { canonical: "mute", category: GmCategory::Mute, default_min_dgr: 1, usage: "%mute <player> [mins]", summary: "Mute player chat" },
    GmCommandSpec { canonical: "ban", category: GmCategory::Ban, default_min_dgr: 2, usage: "%ban <player> [reason]", summary: "Ban & disconnect player" },
];

/// Runtime-configurable GM command alias & min-degree overrides (`zoneserver.toml` `[gm.aliases]` / `[gm.min_dgr]`).
#[derive(Debug, Clone, Default)]
pub struct GmRegistryConfig {
    pub aliases: HashMap<String, String>,
    pub min_dgr: HashMap<String, u8>,
}

impl GmRegistryConfig {
    /// Resolves `raw_verb` (checking configured `[gm.aliases]` first) to its static `GmCommandSpec`.
    pub fn resolve(&self, raw_verb: &str) -> Option<&'static GmCommandSpec> {
        let lower = raw_verb.to_ascii_lowercase();
        let canonical = self
            .aliases
            .iter()
            .find(|(k, _)| k.eq_ignore_ascii_case(&lower))
            .map(|(_, v)| v.to_ascii_lowercase())
            .unwrap_or(lower);
        GM_COMMAND_SPECS.iter().find(|s| s.canonical == canonical)
    }

    /// Returns effective minimum GM authority degree for `spec` (defaulting to `spec.default_min_dgr`).
    pub fn required_dgr(&self, spec: &GmCommandSpec) -> u8 {
        self.min_dgr
            .iter()
            .find(|(k, _)| k.eq_ignore_ascii_case(spec.canonical))
            .map(|(_, &d)| d.max(1))
            .unwrap_or(spec.default_min_dgr)
    }
}

/// Native `byMessageType` values inside `[2, 10]` `_chat_message_receipt_udp`:
pub const CHAT_TYPE_SYSTEM: u8 = 0;
pub const CHAT_TYPE_CIRCLE: u8 = 1;
pub const CHAT_TYPE_WHISPER: u8 = 2;
pub const CHAT_TYPE_PARTY: u8 = 3;
pub const CHAT_TYPE_GUILD: u8 = 4;
pub const CHAT_TYPE_RACE: u8 = 5;
pub const CHAT_TYPE_MAP: u8 = 10;
pub const CHAT_TYPE_GM_WHISPER: u8 = 12;
pub const CHAT_TYPE_ALL: u8 = 15;
pub const CHAT_TYPE_TRADE: u8 = 19;

impl CMainThread {
    /// Native: `CPlayer::SendData_ChatTrans` @ `0x1400A03B0` (`.c:105256-105304`).
    #[allow(clippy::too_many_arguments)]
    pub fn SendData_ChatTrans(
        &self,
        slot: u16,
        by_chat_type: u8,
        sender_serial: u32,
        by_race_code: u8,
        b_filter: bool,
        message: &str,
        by_pvp_grade: u8,
        sender_name: &str,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _chat_message_receipt_udp {
                byMessageType: by_chat_type,
                dwSenderSerial: sender_serial,
                wszSenderName: sender_name.to_string(),
                byRaceCode: by_race_code,
                bFiltering: b_filter,
                byPvpGrade: by_pvp_grade,
                wszChatData: message.to_string(),
            }
            .encode(),
        });
    }

    /// Native: `CMainThread::pc_AllUserGMNoticeInform` @ `0x14018AB50` (`.c:213941-213971`).
    /// Broadcasts `[2, 14]` `_trans_gm_msg_inform_zocl` across all active players via `CircleReport`.
    pub fn pc_AllUserGMNoticeInform(&self, msg: &str, gate_out: &mut Vec<ClientGateCommand>) {
        let mut recipients = PlayerBitset::EMPTY;
        for (i, p) in self.players.iter().enumerate() {
            if p.m_bLoad && p.m_bLive {
                recipients.insert(i as u16);
            }
        }
        if recipients.count() > 0 {
            gate_out.push(ClientGateCommand::CircleReport {
                recipients,
                except_slot: None,
                frame: _trans_gm_msg_inform_zocl {
                    wszChatData: msg.to_string(),
                }
                .encode(),
            });
        }
    }

    /// Routes all `type0 == 2` chat frames (`CNetworkEX::ClientLineAnalysis` `.c:202502-202578`).
    pub fn dispatch_chat_packet(
        &mut self,
        slot: u16,
        sub_opcode: u8,
        payload: &[u8],
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if !self.players[idx].m_bLoad {
            return;
        }

        match sub_opcode {
            1 => {
                if self.users[idx].m_byUserDgr > 0 {
                    if let Ok(req) = _chat_circle_request_clzo::decode_with_sub(1, payload) {
                        self.broadcast_filtered_channel_chat(
                            slot,
                            CHAT_TYPE_SYSTEM,
                            &req.wszChatData,
                            false,
                            false,
                            gate_out,
                        );
                    }
                }
            }
            2 => {
                if let Ok(req) = _chat_circle_request_clzo::decode_with_sub(2, payload) {
                    if self.users[idx].m_byUserDgr > 0 && req.wszChatData.starts_with('%') {
                        let stripped = req.wszChatData.trim_start_matches('%').to_string();
                        let _ = self.ProcessCheatCommand(slot, &stripped, gate_out);
                    } else {
                        self.pc_ChatCircleRequest(slot, &req.wszChatData, gate_out);
                    }
                }
            }
            3 | 5 => {
                if is_whisper_layout(sub_opcode, payload) {
                    if let Ok(req) = _chat_far_request_clzo::decode(sub_opcode, payload) {
                        self.pc_ChatFarRequest(slot, &req.wszName, &req.wszChatData, gate_out);
                    }
                } else if let Ok(req) =
                    _chat_circle_request_clzo::decode_with_sub(sub_opcode, payload)
                {
                    self.pc_ChatPartyRequest(slot, &req.wszChatData, gate_out);
                }
            }
            6 => {
                if let Ok(req) = _chat_circle_request_clzo::decode_with_sub(sub_opcode, payload) {
                    self.broadcast_filtered_channel_chat(
                        slot,
                        CHAT_TYPE_RACE,
                        &req.wszChatData,
                        true,
                        false,
                        gate_out,
                    );
                }
            }
            7 => {
                if let Ok(req) = _chat_circle_request_clzo::decode_with_sub(7, payload) {
                    let cmd = req
                        .wszChatData
                        .strip_prefix('%')
                        .unwrap_or(&req.wszChatData)
                        .to_string();
                    let _ = self.ProcessCheatCommand(slot, &cmd, gate_out);
                }
            }
            8 | 12 | 14 | 17 | 18 | 19 | 104 => {
                if let Ok(req) = _chat_circle_request_clzo::decode_with_sub(sub_opcode, payload) {
                    let ctype = if matches!(sub_opcode, 8 | 17) {
                        CHAT_TYPE_SYSTEM
                    } else if sub_opcode == 19 {
                        CHAT_TYPE_GUILD
                    } else {
                        CHAT_TYPE_RACE
                    };
                    self.broadcast_filtered_channel_chat(
                        slot,
                        ctype,
                        &req.wszChatData,
                        !matches!(sub_opcode, 8 | 17),
                        false,
                        gate_out,
                    );
                }
            }
            9 => {
                if let Ok(req) = _chat_circle_request_clzo::decode_with_sub(9, payload) {
                    if self.users[idx].m_byUserDgr > 0 {
                        self.broadcast_filtered_channel_chat(
                            slot,
                            CHAT_TYPE_GM_WHISPER,
                            &req.wszChatData,
                            false,
                            false,
                            gate_out,
                        );
                    }
                }
            }
            10 => {
                if let Some(&b) = payload.first() {
                    self.players[idx].m_bRecvMapChat = b != 0;
                }
            }
            11 => {
                if let Ok(req) = _chat_circle_request_clzo::decode_with_sub(11, payload) {
                    self.broadcast_filtered_channel_chat(
                        slot,
                        CHAT_TYPE_MAP,
                        &req.wszChatData,
                        true,
                        true,
                        gate_out,
                    );
                }
            }
            13 | 20 => {
                if let Ok(req) = _chat_trade_request_clzo::decode(sub_opcode, payload) {
                    self.broadcast_filtered_channel_chat(
                        slot,
                        CHAT_TYPE_TRADE,
                        &req.wszChatData,
                        true,
                        false,
                        gate_out,
                    );
                } else if let Ok(req) =
                    _chat_circle_request_clzo::decode_with_sub(sub_opcode, payload)
                {
                    self.broadcast_filtered_channel_chat(
                        slot,
                        CHAT_TYPE_TRADE,
                        &req.wszChatData,
                        true,
                        false,
                        gate_out,
                    );
                }
            }
            15 => {
                if let Some(&b) = payload.first() {
                    self.players[idx].m_bRecvAllChat = b != 0;
                }
            }
            16 => {
                if let Ok(req) = _chat_circle_request_clzo::decode_with_sub(16, payload) {
                    self.broadcast_filtered_channel_chat(
                        slot,
                        CHAT_TYPE_ALL,
                        &req.wszChatData,
                        false,
                        false,
                        gate_out,
                    );
                }
            }
            4 | 99 => {
                // Native `[2, 99]` `_chat_guild_request_clzo`: `u32 dwDstSerial + u8 bySize + text`
                // (also accept compact `u8 bySize + text`). Broadcasts to all online guild members.
                let chat_text = if payload.len() >= 6 && usize::from(payload[4]) <= payload.len() - 5
                {
                    let len = usize::from(payload[4]).min(payload.len().saturating_sub(5));
                    let slice = &payload[5..5 + len];
                    let end = slice.iter().position(|&b| b == 0).unwrap_or(slice.len());
                    Some(String::from_utf8_lossy(&slice[..end]).into_owned())
                } else {
                    _chat_circle_request_clzo::decode_with_sub(sub_opcode, payload)
                        .ok()
                        .map(|r| r.wszChatData)
                };
                if let Some(text) = chat_text {
                    if !self.users[idx].m_bChatLock {
                        let sender_serial = self.players[idx].m_dwAvatorSerial;
                        let sender_race = self.players[idx].race_index();
                        let sender_name = self.players[idx].m_wszAvatorName.clone();
                        let gid = self.players[idx].m_dwGuildSerial;
                        if gid != 0 {
                            let mut targets = Vec::new();
                            for (i, other) in self.players.iter().enumerate() {
                                if other.m_bLoad && other.m_bLive && other.m_dwGuildSerial == gid {
                                    targets.push(i as u16);
                                }
                            }
                            for dst_slot in targets {
                                self.SendData_ChatTrans(
                                    dst_slot,
                                    CHAT_TYPE_GUILD,
                                    sender_serial,
                                    sender_race,
                                    false,
                                    &text,
                                    0,
                                    &sender_name,
                                    gate_out,
                                );
                            }
                        } else {
                            self.SendData_ChatTrans(
                                slot,
                                CHAT_TYPE_GUILD,
                                sender_serial,
                                sender_race,
                                false,
                                &text,
                                0,
                                &sender_name,
                                gate_out,
                            );
                        }
                    }
                }
            }
            101 => {
                // Native `[2, 101]` `ChatMultiFarRequest` (`u16 wSize + sData`).
                if payload.len() >= 3 {
                    let n = usize::from(u16::from_le_bytes([payload[0], payload[1]]))
                        .min(payload.len().saturating_sub(2));
                    let slice = &payload[2..2 + n];
                    let end = slice.iter().position(|&b| b == 0).unwrap_or(slice.len());
                    let text = String::from_utf8_lossy(&slice[..end]).into_owned();
                    let p = &self.players[idx];
                    self.SendData_ChatTrans(
                        slot,
                        CHAT_TYPE_WHISPER,
                        p.m_dwAvatorSerial,
                        p.race_index(),
                        false,
                        &text,
                        0,
                        &p.m_wszAvatorName,
                        gate_out,
                    );
                }
            }
            105 if self.users[idx].m_byUserDgr > 0 => {
                if let Ok(req) = _chat_circle_request_clzo::decode_with_sub(105, payload) {
                    self.pc_AllUserGMNoticeInform(&req.wszChatData, gate_out);
                }
            }
            _ => {}
        }
    }

    pub fn handle_whisper_block_report(&mut self, slot: u16, payload: &[u8]) {
        if let Ok(req) = _whisper_block_report_clzo::decode(payload) {
            let idx = usize::from(slot);
            if idx < MAX_PLAYER && self.players[idx].m_bLoad {
                self.players[idx].m_bBlockWhisper = req.bBlock;
            }
        }
    }

    /// Native: `CPlayer::pc_ChatCircleRequest` @ `0x140060850` (`.c:76720-76830`).
    /// Broadcasts `[2, 10]` within a 3-sector radius: same-race & GMs receive `bFiltering = false`,
    /// opposing-race non-GMs receive `bFiltering = true` via encrypt-once `CircleReport`.
    pub fn pc_ChatCircleRequest(
        &self,
        slot: u16,
        chat_text: &str,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if self.users[idx].m_bChatLock || !self.players[idx].m_bMapIn {
            return;
        }
        let me = &self.players[idx];
        let Some(map) = self.maps.get(usize::from(me.m_wMapIndex)) else {
            return;
        };
        let Some((sx, sy, _)) = map.GetSectorIndex(me.m_fCurPos[0], me.m_fCurPos[2]) else {
            return;
        };
        let near = map.gather_aoi_players_radius(sx, sy, 3);
        let sender_is_gm = self.users[idx].m_byUserDgr >= 2;
        let sender_race = me.race_index();

        let mut equal_set = PlayerBitset::EMPTY;
        let mut differ_set = PlayerBitset::EMPTY;
        for peer in near.iter_slots() {
            let p_idx = usize::from(peer);
            if p_idx >= MAX_PLAYER || !self.players[p_idx].m_bMapIn {
                continue;
            }
            if sender_is_gm
                || self.users[p_idx].m_byUserDgr >= 2
                || self.players[p_idx].race_index() == sender_race
            {
                equal_set.insert(peer);
            } else {
                differ_set.insert(peer);
            }
        }

        if equal_set.count() > 0 {
            gate_out.push(ClientGateCommand::CircleReport {
                recipients: equal_set,
                except_slot: None,
                frame: _chat_message_receipt_udp {
                    byMessageType: CHAT_TYPE_CIRCLE,
                    dwSenderSerial: me.m_dwAvatorSerial,
                    wszSenderName: me.m_wszAvatorName.clone(),
                    byRaceCode: sender_race,
                    bFiltering: false,
                    byPvpGrade: 0,
                    wszChatData: chat_text.to_string(),
                }
                .encode(),
            });
        }
        if differ_set.count() > 0 {
            gate_out.push(ClientGateCommand::CircleReport {
                recipients: differ_set,
                except_slot: None,
                frame: _chat_message_receipt_udp {
                    byMessageType: CHAT_TYPE_CIRCLE,
                    dwSenderSerial: me.m_dwAvatorSerial,
                    wszSenderName: me.m_wszAvatorName.clone(),
                    byRaceCode: sender_race,
                    bFiltering: true,
                    byPvpGrade: 0,
                    wszChatData: String::new(),
                }
                .encode(),
            });
        }
    }

    /// Native: `CPlayer::pc_ChatFarRequest` @ `0x140061130` (`.c:76936-77040`).
    /// Note: Stock 4.15 contains a CCR crash backdoor when `chat_text == "ccrvmfhrmfoatkfkaemf"`
    /// (`.c:76971-76975` dereferencing `0x7A0`). In `SynaptixZoneServer`, it is safely dropped/treated normally.
    pub fn pc_ChatFarRequest(
        &self,
        slot: u16,
        dst_name: &str,
        chat_text: &str,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if self.users[idx].m_bChatLock || !self.players[idx].m_bLoad {
            return;
        }
        let target_name = dst_name.trim();
        let Some((dst_idx, dst)) = self
            .players
            .iter()
            .enumerate()
            .find(|(_, p)| p.m_bLoad && p.m_wszAvatorName.eq_ignore_ascii_case(target_name))
        else {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _chat_far_failure_zocl { bBlock: false }.encode(),
            });
            return;
        };

        let sender_is_gm = self.users[idx].m_byUserDgr >= 2;
        if !sender_is_gm && dst.m_bBlockWhisper {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _chat_far_failure_zocl { bBlock: true }.encode(),
            });
            return;
        }

        let me = &self.players[idx];
        let sender_race = me.race_index();
        let msg_type = if sender_is_gm {
            CHAT_TYPE_GM_WHISPER
        } else {
            CHAT_TYPE_WHISPER
        };
        let filter_for_dst =
            !sender_is_gm && self.users[dst_idx].m_byUserDgr < 2 && dst.race_index() != sender_race;

        self.SendData_ChatTrans(
            dst_idx as u16,
            msg_type,
            me.m_dwAvatorSerial,
            sender_race,
            filter_for_dst,
            chat_text,
            0,
            &me.m_wszAvatorName,
            gate_out,
        );
        if dst_idx != idx {
            self.SendData_ChatTrans(
                slot,
                msg_type,
                me.m_dwAvatorSerial,
                sender_race,
                false,
                chat_text,
                0,
                &me.m_wszAvatorName,
                gate_out,
            );
        }
    }

    pub fn pc_ChatPartyRequest(
        &self,
        slot: u16,
        chat_text: &str,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if self.users[idx].m_bChatLock || !self.players[idx].m_bLoad {
            return;
        }
        let me = &self.players[idx];
        let mut recips = PlayerBitset::EMPTY;
        for &m_slot in &self.parties[idx].m_members {
            if usize::from(m_slot) < MAX_PLAYER && self.players[usize::from(m_slot)].m_bLoad {
                recips.insert(m_slot);
            }
        }
        recips.insert(slot);
        gate_out.push(ClientGateCommand::CircleReport {
            recipients: recips,
            except_slot: None,
            frame: _chat_message_receipt_udp {
                byMessageType: CHAT_TYPE_PARTY,
                dwSenderSerial: me.m_dwAvatorSerial,
                wszSenderName: me.m_wszAvatorName.clone(),
                byRaceCode: me.race_index(),
                bFiltering: false,
                byPvpGrade: 0,
                wszChatData: chat_text.to_string(),
            }
            .encode(),
        });
    }

    fn broadcast_filtered_channel_chat(
        &self,
        slot: u16,
        msg_type: u8,
        chat_text: &str,
        same_race_only: bool,
        same_map_only: bool,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if self.users[idx].m_bChatLock || !self.players[idx].m_bLoad {
            return;
        }
        let me = &self.players[idx];
        let my_race = me.race_index();
        let my_map = me.m_wMapIndex;
        let sender_is_gm = self.users[idx].m_byUserDgr >= 2;

        let mut recips = PlayerBitset::EMPTY;
        for (i, p) in self.players.iter().enumerate() {
            if !p.m_bLoad {
                continue;
            }
            if same_map_only && (!p.m_bMapIn || p.m_wMapIndex != my_map) {
                continue;
            }
            if same_race_only
                && !sender_is_gm
                && self.users[i].m_byUserDgr < 2
                && p.race_index() != my_race
            {
                continue;
            }
            recips.insert(i as u16);
        }
        if recips.count() > 0 {
            gate_out.push(ClientGateCommand::CircleReport {
                recipients: recips,
                except_slot: None,
                frame: _chat_message_receipt_udp {
                    byMessageType: msg_type,
                    dwSenderSerial: me.m_dwAvatorSerial,
                    wszSenderName: me.m_wszAvatorName.clone(),
                    byRaceCode: my_race,
                    bFiltering: false,
                    byPvpGrade: 0,
                    wszChatData: chat_text.to_string(),
                }
                .encode(),
            });
        }
    }

    fn send_gm_help_chunks(
        &self,
        slot: u16,
        category_arg: Option<&str>,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        let mut lines: Vec<String> = Vec::new();
        if let Some(cat_str) = category_arg {
            let Some(cat) = GmCategory::parse(cat_str) else {
                self.SendData_ChatTrans(
                    slot,
                    CHAT_TYPE_SYSTEM,
                    u32::MAX,
                    0xFF,
                    false,
                    "Unknown GM category. Use %gm to list categories.",
                    0xFF,
                    "",
                    gate_out,
                );
                return false;
            };
            for spec in GM_COMMAND_SPECS.iter().filter(|s| s.category == cat) {
                let dgr = self.cfg.gm.required_dgr(spec);
                lines.push(format!("[d{}] {} - {}", dgr, spec.usage, spec.summary));
            }
        } else {
            let slugs: Vec<&str> = GmCategory::ALL.iter().map(|c| c.slug()).collect();
            lines.push(format!("GM categories (%gm <cat>): {}", slugs.join(", ")));
        }

        // Pack into <= 200B chat chunks so native RF chat packets never truncate.
        let mut buf = String::new();
        for line in lines {
            if !buf.is_empty() && buf.len() + 3 + line.len() > 200 {
                self.SendData_ChatTrans(
                    slot,
                    CHAT_TYPE_SYSTEM,
                    u32::MAX,
                    0xFF,
                    false,
                    &buf,
                    0xFF,
                    "",
                    gate_out,
                );
                buf.clear();
            }
            if !buf.is_empty() {
                buf.push_str(" | ");
            }
            if line.len() > 200 {
                let truncated: String = line.chars().take(196).collect();
                buf.push_str(&truncated);
            } else {
                buf.push_str(&line);
            }
        }
        if !buf.is_empty() {
            self.SendData_ChatTrans(
                slot,
                CHAT_TYPE_SYSTEM,
                u32::MAX,
                0xFF,
                false,
                &buf,
                0xFF,
                "",
                gate_out,
            );
        }
        true
    }

    fn record_gm_audit(
        &mut self,
        slot: u16,
        event_type: &str,
        severity: i16,
        canonical: &str,
        raw_command: &str,
        ok: bool,
    ) {
        let idx = usize::from(slot);
        let acct = self.users[idx].m_dwAccountSerial;
        let char_serial = self.players[idx].m_dwAvatorSerial;
        let ip = self.users[idx].m_dwIP;
        let dgr = self.users[idx].m_byUserDgr;
        let sanitized_raw: String = raw_command
            .chars()
            .take(180)
            .map(|c| if c == '"' || c == '\\' { '\'' } else { c })
            .collect();
        self.pending_audit_events.push(SecurityAuditEvent::new(
            event_type,
            severity,
            acct,
            char_serial,
            ip,
            format!(
                "{{\"cmd\":\"{canonical}\",\"raw\":\"{sanitized_raw}\",\"dgr\":{dgr},\"ok\":{ok}}}"
            ),
        ));
    }

    /// Native: `ProcessCheatCommand` @ `0x14020DB80` (`.c:278434-278556`).
    /// Resolves via `GmCommandSpec` registry (`[gm.aliases]` / `[gm.min_dgr]`), validates GM authority,
    /// audits every execution to `world_security_audit_log`, and replies `"<cmd> >> OK"` /
    /// `"FAIL(grammar or logic)"` / `"ERROR (authority)"` / `"ERROR (command)"`.
    pub fn ProcessCheatCommand(
        &mut self,
        slot: u16,
        raw_command: &str,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bLoad {
            return false;
        }
        let cmd_str = raw_command.trim();
        if cmd_str.contains('%') || cmd_str.is_empty() {
            let reply = format!("{raw_command} >> FAIL(grammar or logic)");
            self.SendData_ChatTrans(
                slot,
                CHAT_TYPE_SYSTEM,
                u32::MAX,
                0xFF,
                false,
                &reply,
                0xFF,
                "",
                gate_out,
            );
            return false;
        }

        let tokens: Vec<&str> = cmd_str.split_whitespace().collect();
        let first = tokens.first().copied().unwrap_or_default().to_ascii_lowercase();
        let (verb, args): (String, &[&str]) = if tokens.len() >= 2
            && first == "allskill"
            && tokens[1].eq_ignore_ascii_case("pt")
        {
            ("allskillpt".to_string(), &tokens[2..])
        } else if tokens.len() >= 2 && first == "full" && tokens[1].eq_ignore_ascii_case("force") {
            ("fullforce".to_string(), &tokens[2..])
        } else {
            (first, if tokens.len() > 1 { &tokens[1..] } else { &[] })
        };

        let Some(spec) = self.cfg.gm.resolve(&verb) else {
            let reply = format!("{raw_command} >> ERROR (command)");
            self.SendData_ChatTrans(
                slot,
                CHAT_TYPE_SYSTEM,
                u32::MAX,
                0xFF,
                false,
                &reply,
                0xFF,
                "",
                gate_out,
            );
            return false;
        };

        let req_dgr = self.cfg.gm.required_dgr(spec);
        if self.users[idx].m_byUserDgr < req_dgr {
            self.record_gm_audit(
                slot,
                "gm_command_denied",
                AUDIT_SEVERITY_WARN,
                spec.canonical,
                cmd_str,
                false,
            );
            let reply = format!("{raw_command} >> ERROR (authority)");
            self.SendData_ChatTrans(
                slot,
                CHAT_TYPE_SYSTEM,
                u32::MAX,
                0xFF,
                false,
                &reply,
                0xFF,
                "",
                gate_out,
            );
            return false;
        }

        let ok = self.execute_gm_cheat_verb(slot, spec.canonical, args, gate_out);
        let sev = match spec.category {
            GmCategory::Ban | GmCategory::Kick | GmCategory::ChipWar => AUDIT_SEVERITY_HIGH,
            _ => AUDIT_SEVERITY_INFO,
        };
        self.record_gm_audit(slot, "gm_command", sev, spec.canonical, cmd_str, ok);

        let reply = if ok {
            format!("{raw_command} >> OK")
        } else {
            format!("{raw_command} >> FAIL(grammar or logic)")
        };
        self.SendData_ChatTrans(
            slot,
            CHAT_TYPE_SYSTEM,
            u32::MAX,
            0xFF,
            false,
            &reply,
            0xFF,
            "",
            gate_out,
        );
        ok
    }

    fn execute_gm_cheat_verb(
        &mut self,
        slot: u16,
        verb: &str,
        args: &[&str],
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        let idx = usize::from(slot);
        match verb {
            "gm" | "help" => self.send_gm_help_chunks(slot, args.first().copied(), gate_out),
            "spawn" => {
                let Some(rec_idx) = args.first().and_then(|s| s.parse::<u16>().ok()) else {
                    return false;
                };
                let count = args
                    .get(1)
                    .and_then(|s| s.parse::<usize>().ok())
                    .unwrap_or(1)
                    .clamp(1, 10);
                let map_idx = self.players[idx].m_wMapIndex;
                let base_pos = self.players[idx].m_fCurPos;
                let mut spawned = 0usize;
                for i in 0..count {
                    let pos = [base_pos[0] + (i as f32) * 5.0 + 10.0, base_pos[1], base_pos[2] + 10.0];
                    if self.spawn_monster(map_idx, rec_idx, pos, None, None, gate_out).is_some() {
                        spawned += 1;
                    }
                }
                spawned > 0
            }
            "kill" => {
                let Some(&target) = args.first() else {
                    return false;
                };
                if target.eq_ignore_ascii_case("mob") || target.eq_ignore_ascii_case("monster") {
                    let gm_map = self.players[idx].m_wMapIndex;
                    if let Some(&m_slot) = self
                        .active_monster_slots
                        .iter()
                        .find(|&&ms| self.monsters[usize::from(ms)].m_bLive && self.monsters[usize::from(ms)].m_wMapIndex == gm_map)
                    {
                        self.despawn_monster(
                            m_slot,
                            zs_protocol::monster_wire::MONSTER_DESTROY_DIE,
                            gate_out,
                        );
                        return true;
                    }
                    return false;
                }
                let Some((t_slot, _)) = self.players.iter().enumerate().find(|(_, p)| {
                    p.m_bLoad && p.m_wszAvatorName.eq_ignore_ascii_case(target)
                }) else {
                    return false;
                };
                self.players[t_slot].m_dwHP = 0;
                self.players[t_slot].m_bLive = false;
                true
            }
            "chipwar" => {
                let sub = args.first().copied().unwrap_or("status").to_ascii_lowercase();
                match sub.as_str() {
                    "start" => {
                        self.start_chipwar_battle(20 * 3600, gate_out);
                        true
                    }
                    "status" => {
                        let msg = format!(
                            "ChipWar scene={:?} master={} seq={}",
                            self.m_HolySys.m_Scene,
                            self.m_HolySys.m_byMasterRace,
                            self.m_HolySys.m_u64WarSequence
                        );
                        self.SendData_ChatTrans(slot, CHAT_TYPE_SYSTEM, u32::MAX, 0xFF, false, &msg, 0xFF, "", gate_out);
                        true
                    }
                    "phase" => {
                        let Some(ph) = args.get(1).and_then(|s| s.parse::<u8>().ok()) else {
                            return false;
                        };
                        self.m_HolySys.m_Scene = match ph {
                            0 => crate::chipwar::ChipWarScene::Idle,
                            1 => crate::chipwar::ChipWarScene::Omen,
                            2 => crate::chipwar::ChipWarScene::Battle,
                            3 => crate::chipwar::ChipWarScene::KeeperActive,
                            _ => crate::chipwar::ChipWarScene::Aftermath,
                        };
                        self.broadcast_chipwar_phase_sync(gate_out);
                        true
                    }
                    _ => false,
                }
            }
            "time" => {
                let Some(hour) = args.first().and_then(|s| s.parse::<f32>().ok()) else {
                    return false;
                };
                if !(0.0..=24.0).contains(&hour) {
                    return false;
                }
                self.m_Atmosphere.day_fraction = (hour / 24.0).rem_euclid(1.0);
                self.broadcast_atmosphere_world_time(true, gate_out);
                true
            }
            "weather" => {
                let Some(&state_id) = args.first() else {
                    return false;
                };
                let intensity = args.get(1).and_then(|s| s.parse::<f32>().ok()).unwrap_or(0.6);
                let map_id = self
                    .maps
                    .get(usize::from(self.players[idx].m_wMapIndex))
                    .map(|m| m.m_pMapSet.m_strCode.clone())
                    .unwrap_or_else(|| "world".to_string());
                self.set_and_broadcast_weather(state_id.to_string(), intensity, 5.0, map_id, gate_out);
                true
            }
            "mute" => {
                let Some(&target_name) = args.first() else {
                    return false;
                };
                let mins = args.get(1).and_then(|s| s.parse::<u64>().ok()).unwrap_or(10).clamp(1, 1440);
                let Some((t_slot, _)) = self.players.iter().enumerate().find(|(_, p)| {
                    p.m_bLoad && p.m_wszAvatorName.eq_ignore_ascii_case(target_name)
                }) else {
                    return false;
                };
                self.players[t_slot].m_u64MuteUntilTick = self.tick_count.saturating_add(mins * 1200);
                true
            }
            "ban" => {
                let Some(&target_name) = args.first() else {
                    return false;
                };
                let Some((t_slot, _)) = self.players.iter().enumerate().find(|(i, p)| {
                    *i != idx && p.m_bLoad && p.m_wszAvatorName.eq_ignore_ascii_case(target_name)
                }) else {
                    return false;
                };
                self.close_slot_with_reason(t_slot as u16, Some((2, 7)), "gm_ban_command", gate_out);
                true
            }
            "lv" | "level" => {
                let Some(lv) = args.first().and_then(|s| s.parse::<u8>().ok()) else {
                    return false;
                };
                if !(1..=80).contains(&lv) {
                    return false;
                }
                let (hp_bns, fp_bns, sp_bns) = self
                    .data_tables
                    .as_deref()
                    .and_then(|t| t.get_class_summary(&self.players[idx].m_szClassCode))
                    .map(|c| (c.m_nBnsForHP.max(1), c.m_nBnsForFP.max(1), c.m_nBnsForSP.max(1)))
                    .unwrap_or((1, 1, 1));
                let p = &mut self.players[idx];
                p.m_byLevel = lv;
                p.m_dExp = 0.0;
                p.m_dwMaxHP = CPlayer::_CalcMaxHP(lv, hp_bns);
                p.m_dwMaxFP = if p.race_index() == 2 {
                    0
                } else {
                    CPlayer::_CalcMaxFP(lv, fp_bns)
                };
                p.m_dwMaxSP = CPlayer::_CalcMaxSP(lv, sp_bns);
                p.m_dwMaxDP = p.m_dwMaxHP / 2;
                p.m_dwHP = p.m_dwMaxHP;
                p.m_dwFP = p.m_dwMaxFP;
                p.m_dwSP = p.m_dwMaxSP;
                let serial = p.m_dwAvatorSerial;
                let rec_frame = _recover_zocl {
                    dwHP: p.m_dwHP,
                    dwFP: p.m_dwFP,
                    dwST: p.m_dwSP,
                    dwDP: p.m_dwDP,
                }
                .encode(self.cfg.wire_mode);

                let aoi = self.current_aoi_for_slot(slot);
                let lv_frame = _level_up_zocl {
                    dwSerial: serial,
                    byLevel: lv,
                }
                .encode();
                if aoi.count() > 0 {
                    gate_out.push(ClientGateCommand::CircleReport {
                        recipients: aoi,
                        except_slot: None,
                        frame: lv_frame,
                    });
                } else {
                    gate_out.push(ClientGateCommand::SendFrame {
                        slot,
                        frame: lv_frame,
                    });
                }
                gate_out.push(ClientGateCommand::SendFrame {
                    slot,
                    frame: rec_frame,
                });
                true
            }
            "dalant" => {
                let Some(val) = args.first().and_then(|s| s.parse::<i64>().ok()) else {
                    return false;
                };
                let new_d = if val < 0 {
                    2_000_000_000
                } else {
                    val.min(2_000_000_000) as u32
                };
                self.players[idx].m_dwDalant = new_d;
                let gold = self.players[idx].m_dwGold;
                gate_out.push(ClientGateCommand::SendFrame {
                    slot,
                    frame: _exchange_money_result_zocl {
                        byErrCode: 0,
                        dwLeftDalant: new_d,
                        dwLeftGold: gold,
                    }
                    .encode(),
                });
                gate_out.push(ClientGateCommand::SendFrame {
                    slot,
                    frame: self.players[idx].SendMsg_AlterMoneyInform(0),
                });
                true
            }
            "gold" => {
                let Some(val) = args.first().and_then(|s| s.parse::<i64>().ok()) else {
                    return false;
                };
                let new_g = if val < 0 {
                    500_000
                } else {
                    val.min(500_000) as u32
                };
                self.players[idx].m_dwGold = new_g;
                let dalant = self.players[idx].m_dwDalant;
                gate_out.push(ClientGateCommand::SendFrame {
                    slot,
                    frame: _exchange_money_result_zocl {
                        byErrCode: 0,
                        dwLeftDalant: dalant,
                        dwLeftGold: new_g,
                    }
                    .encode(),
                });
                gate_out.push(ClientGateCommand::SendFrame {
                    slot,
                    frame: self.players[idx].SendMsg_AlterMoneyInform(0),
                });
                true
            }
            "full" | "fullpoint" => {
                let tables = self.data_tables.as_deref();
                let p = &mut self.players[idx];
                p.recalc_max_vitals(tables);
                p.m_dwHP = p.m_dwMaxHP;
                p.m_dwFP = p.m_dwMaxFP;
                p.m_dwSP = p.m_dwMaxSP;
                p.m_dwDP = p.m_dwMaxDP;
                let max_frame = zs_protocol::stat_uncap::_max_hfsp_zocl_32 {
                    dwMaxHP: p.m_dwMaxHP,
                    dwMaxFP: p.m_dwMaxFP,
                    dwMaxST: p.m_dwMaxSP,
                }
                .encode_for_mode(self.cfg.wire_mode);
                let rec_frame = zs_protocol::stat_uncap::_recover_zocl_32 {
                    dwHP: p.m_dwHP,
                    dwFP: p.m_dwFP,
                    dwST: p.m_dwSP,
                    dwDP: p.m_dwDP,
                }
                .encode_for_mode(self.cfg.wire_mode);
                gate_out.push(ClientGateCommand::SendFrame {
                    slot,
                    frame: max_frame,
                });
                gate_out.push(ClientGateCommand::SendFrame {
                    slot,
                    frame: rec_frame,
                });
                true
            }
            "neverdie" => {
                self.players[idx].m_bNeverDie = !self.players[idx].m_bNeverDie;
                true
            }
            "100succ" => {
                self.players[idx].m_bCheat_100SuccMake = !self.players[idx].m_bCheat_100SuccMake;
                true
            }
            "item" | "loot" => {
                let Some(&code) = args.first() else {
                    return false;
                };
                let count = args.get(1).and_then(|s| s.parse::<usize>().ok()).unwrap_or(1);
                let tal_code = args.get(2).copied();
                let upg_lv = args.get(3).and_then(|s| s.parse::<u8>().ok()).unwrap_or(0);
                self.dev_loot_item(slot, code, count, tal_code, upg_lv, gate_out) > 0
            }
            "move" => {
                let Some(&map_tok) = args.first() else {
                    return false;
                };
                let found = if let Ok(m_idx) = map_tok.parse::<usize>() {
                    self.maps.get(m_idx).map(|m| (m_idx as u16, m))
                } else {
                    self.maps
                        .iter()
                        .enumerate()
                        .find(|(_, m)| m.m_pMapSet.m_strCode.eq_ignore_ascii_case(map_tok))
                        .map(|(i, m)| (i as u16, m))
                };
                let Some((tar_idx, tar_map)) = found else {
                    return false;
                };
                let tar_pos = if args.len() >= 3 {
                    let Ok(x) = args[1].parse::<f32>() else {
                        return false;
                    };
                    let Ok(z) = args[2].parse::<f32>() else {
                        return false;
                    };
                    let top_y = f32::from(tar_map.m_Bsp.bb_max[1]);
                    let sy = tar_map.m_Bsp.GetFirstYpos([x, top_y, z], 0);
                    let y = if sy > -65_000.0 && sy < 65_000.0 {
                        sy
                    } else {
                        0.0
                    };
                    [x, y, z]
                } else {
                    tar_map
                        .m_pStartDummy
                        .first()
                        .map(|d| d.m_fCenterPos)
                        .or_else(|| {
                            tar_map
                                .m_pPortal
                                .first()
                                .and_then(|p| p.dummy.as_ref().map(|d| d.m_fCenterPos))
                        })
                        .unwrap_or([0.0, 0.0, 0.0])
                };
                self.OutOfMap(slot, tar_idx, tar_pos, gate_out);
                true
            }
            "goto" => {
                let Some(&target_name) = args.first() else {
                    return false;
                };
                let Some(t) = self.players.iter().find(|p| {
                    p.m_bLoad && p.m_wszAvatorName.eq_ignore_ascii_case(target_name)
                }) else {
                    return false;
                };
                let (t_map, t_pos) = (t.m_wMapIndex, t.m_fCurPos);
                self.OutOfMap(slot, t_map, t_pos, gate_out);
                true
            }
            "recall" => {
                let Some(&target_name) = args.first() else {
                    return false;
                };
                let Some((t_slot, _)) = self.players.iter().enumerate().find(|(_, p)| {
                    p.m_bLoad && p.m_wszAvatorName.eq_ignore_ascii_case(target_name)
                }) else {
                    return false;
                };
                let (gm_map, gm_pos) = (self.players[idx].m_wMapIndex, self.players[idx].m_fCurPos);
                self.OutOfMap(t_slot as u16, gm_map, gm_pos, gate_out);
                true
            }
            "kick" => {
                let Some(&target_name) = args.first() else {
                    return false;
                };
                let Some((t_slot, _)) = self.players.iter().enumerate().find(|(i, p)| {
                    *i != idx && p.m_bLoad && p.m_wszAvatorName.eq_ignore_ascii_case(target_name)
                }) else {
                    return false;
                };
                self.close_slot_with_reason(
                    t_slot as u16,
                    Some((2, 7)),
                    "gm_kick_command",
                    gate_out,
                );
                true
            }
            "notice" => {
                if args.is_empty() {
                    return false;
                }
                let text = args.join(" ");
                self.pc_AllUserGMNoticeInform(&text, gate_out);
                true
            }
            "pos" | "where" => {
                let p = &self.players[idx];
                let map_code = self
                    .maps
                    .get(usize::from(p.m_wMapIndex))
                    .map(|m| m.m_pMapSet.m_strCode.as_str())
                    .unwrap_or("unknown");
                let info = format!(
                    "Map={}({}) Pos=({:.1}, {:.1}, {:.1}) Online={}",
                    map_code,
                    p.m_wMapIndex,
                    p.m_fCurPos[0],
                    p.m_fCurPos[1],
                    p.m_fCurPos[2],
                    self.active_user_count()
                );
                self.SendData_ChatTrans(
                    slot,
                    CHAT_TYPE_SYSTEM,
                    u32::MAX,
                    0xFF,
                    false,
                    &info,
                    0xFF,
                    "",
                    gate_out,
                );
                true
            }
            "allskill" => {
                let Some(cum) = args.first().and_then(|s| s.parse::<u32>().ok()) else {
                    return false;
                };
                self.dev_up_all(slot, cum, gate_out)
            }
            "allskillpt" => {
                let Some(pt_lv) = args.first().and_then(|s| s.parse::<u32>().ok()) else {
                    return false;
                };
                self.dev_up_all_pt(slot, pt_lv, gate_out)
            }
            "fullforce" => self.dev_full_force(slot, gate_out),
            "upskill" => {
                let Some(skill_idx) = args.first().and_then(|s| s.parse::<usize>().ok()) else {
                    return false;
                };
                let Some(cum) = args.get(1).and_then(|s| s.parse::<u32>().ok()) else {
                    return false;
                };
                self.dev_up_skill(slot, skill_idx, cum, gate_out)
            }
            "upforce" => {
                let Some(force_idx) = args.first().and_then(|s| s.parse::<usize>().ok()) else {
                    return false;
                };
                let Some(cum) = args.get(1).and_then(|s| s.parse::<u32>().ok()) else {
                    return false;
                };
                self.dev_up_forcemastery(slot, force_idx, cum, gate_out)
            }
            _ => false,
        }
    }

    /// Native: `CPlayer::SendMsg_StatInform` @ `0x14009A580` (`.c:102508-102532`, `[3, 43]`).
    pub fn SendMsg_StatInform(
        &self,
        slot: u16,
        by_stat_index: u8,
        dw_new_stat: u32,
        by_reason: u8,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _stat_inform_zocl {
                byStatIndex: by_stat_index,
                dwNewStat: dw_new_stat,
                byReason: by_reason,
            }
            .encode(),
        });
    }

    fn recalc_max_hfsp_and_notify(&mut self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        let idx = usize::from(slot);
        let (hp_bns, fp_bns, sp_bns) = self
            .data_tables
            .as_deref()
            .and_then(|t| t.get_class_summary(&self.players[idx].m_szClassCode))
            .map(|c| (c.m_nBnsForHP.max(1), c.m_nBnsForFP.max(1), c.m_nBnsForSP.max(1)))
            .unwrap_or((1, 1, 1));
        let p = &mut self.players[idx];
        p.m_dwMaxHP = CPlayer::_CalcMaxHP(p.m_byLevel, hp_bns);
        p.m_dwMaxFP = if p.race_index() == 2 {
            0
        } else {
            CPlayer::_CalcMaxFP(p.m_byLevel, fp_bns)
        };
        p.m_dwMaxSP = CPlayer::_CalcMaxSP(p.m_byLevel, sp_bns);
        p.m_dwMaxDP = p.m_dwMaxHP / 2;
        p.m_dwHP = p.m_dwHP.min(p.m_dwMaxHP);
        p.m_dwFP = p.m_dwFP.min(p.m_dwMaxFP);
        p.m_dwSP = p.m_dwSP.min(p.m_dwMaxSP);
        let rec_frame = _recover_zocl {
            dwHP: p.m_dwHP,
            dwFP: p.m_dwFP,
            dwST: p.m_dwSP,
            dwDP: p.m_dwDP,
        }
        .encode(self.cfg.wire_mode);
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: rec_frame,
        });
    }

    /// Returns per-skill divisor matching native `Skill.dat` active skill count per `m_nMastIndex`.
    fn skill_mastery_divisors(&self) -> [u32; 48] {
        let mut divs = [1u32; 48];
        let Some(tables) = self.data_tables.as_deref() else {
            return divs;
        };
        let Some(skill_tbl) = tables.m_tblEffectData.first() else {
            return divs;
        };
        let mut mast_counts: HashMap<i32, u32> = HashMap::new();
        let mut skill_mast: [Option<i32>; 48] = [None; 48];
        let limit = skill_tbl.record_count().min(48);
        for (i, slot_mast) in skill_mast.iter_mut().enumerate().take(limit) {
            if let Some(row) = skill_tbl.GetRecord(i) {
                if let Some(sk) = SkillEffectSummary::decode_row(row) {
                    if sk.m_bEnable && !sk.m_strCode.is_empty() && !sk.m_strCode.eq_ignore_ascii_case("FF") {
                        *slot_mast = Some(sk.m_nMastIndex);
                        *mast_counts.entry(sk.m_nMastIndex).or_insert(0) += 1;
                    }
                }
            }
        }
        for (i, mast_opt) in skill_mast.iter().enumerate() {
            if let Some(mast_idx) = mast_opt {
                divs[i] = mast_counts.get(mast_idx).copied().unwrap_or(1).max(1);
            }
        }
        divs
    }

    /// Native: `CPlayer::dev_up_all` (`ct_up_allskill` @ `0x140213A00`, `.c:92617-92696`).
    pub fn dev_up_all(
        &mut self,
        slot: u16,
        n_cum: u32,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bLoad {
            return false;
        }
        let divs = self.skill_mastery_divisors();
        let mut new_stats = [0u32; 80];
        for (i, out_val) in new_stats.iter_mut().enumerate() {
            *out_val = match i {
                0..=3 => n_cum,
                4..=51 => {
                    if n_cum == 0 {
                        0
                    } else {
                        n_cum.div_ceil(divs[i - 4])
                    }
                }
                52..=79 => n_cum,
                _ => 0,
            };
        }
        self.players[idx].m_StatCum = new_stats;
        for (stat_idx, &val) in new_stats.iter().enumerate() {
            self.SendMsg_StatInform(slot, stat_idx as u8, val, 0, gate_out);
        }
        self.recalc_max_hfsp_and_notify(slot, gate_out);
        true
    }

    /// Native: `CPlayer::dev_up_all_pt` (`ct_up_allskill_pt` @ `0x140214B80`, `.c:91579-91707`).
    pub fn dev_up_all_pt(
        &mut self,
        slot: u16,
        n_lv: u32,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bLoad || !(1..=99).contains(&n_lv) {
            return false;
        }
        let race = self.players[idx].race_index();
        let divs = self.skill_mastery_divisors();
        let lv = f64::from(n_lv);
        let battle_cum = (((1000.0_f64 * 1000.0 + 4.0 * lv * lv * 1000.0).sqrt() - 1000.0) / 2.0)
            .powi(2)
            .round()
            .max(0.0) as u32;
        let shield_cum = (((100.0_f64 * 100.0 + 4.0 * lv * lv * 100.0).sqrt() - 100.0) / 2.0)
            .powi(2)
            .round()
            .max(0.0) as u32;
        let skill_total_cum = ((lv.powi(4) / 10.0).ceil() - 1.0).max(0.0) as u32;
        let force_cum = ((lv.powi(4) / 14.0).ceil() - 1.0).max(0.0) as u32;
        let make_01_cum = (((lv * lv - 1.0) / 3.0) * 1.1 + 0.9).max(0.0) as u32;
        let make_2_cum = (((lv * lv - 1.0) / 3.0) * 10.0 + 0.9).max(0.0) as u32;
        let def_cum = if race == 2 {
            battle_cum
        } else {
            (n_lv - 1).saturating_mul(n_lv - 1).saturating_mul(15_000)
        };

        let mut new_stats = [0u32; 80];
        for (i, out_val) in new_stats.iter_mut().enumerate() {
            *out_val = match i {
                0..=2 => battle_cum,
                3 => shield_cum,
                4..=51 => {
                    if skill_total_cum == 0 {
                        0
                    } else {
                        skill_total_cum.div_ceil(divs[i - 4])
                    }
                }
                52..=75 => force_cum,
                76 | 77 => make_01_cum,
                78 => make_2_cum,
                79 => def_cum,
                _ => 0,
            };
        }
        self.players[idx].m_StatCum = new_stats;
        for (stat_idx, &val) in new_stats.iter().enumerate() {
            self.SendMsg_StatInform(slot, stat_idx as u8, val, 0, gate_out);
        }
        self.recalc_max_hfsp_and_notify(slot, gate_out);
        true
    }

    /// Native: `CPlayer::dev_full_force` (`ct_full_force` @ `0x140213D50`, `.c:92907-92971`).
    pub fn dev_full_force(&mut self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) -> bool {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bLoad {
            return false;
        }
        let force_indices: Vec<u16> = if let Some(tables) = self.data_tables.as_deref() {
            if let Some(force_tbl) = tables.m_tblItemData.get(15) {
                (0..force_tbl.record_count().min(MAX_FORCE_SLOTS))
                    .map(|i| i as u16)
                    .collect()
            } else {
                (0..24u16).collect()
            }
        } else {
            (0..24u16).collect()
        };

        let p = &mut self.players[idx];
        for item_idx in force_indices {
            if let Some(existing) = p
                .m_dbForce
                .m_pStorageList
                .iter_mut()
                .find(|c| c.m_bLoad && c.m_wItemIndex == item_idx)
            {
                existing.m_dwDur = 0x00FF_FFFF;
                existing.m_dwLv = 0x0FFF_FFFF;
            } else {
                let serial = p.GetNewItemSerial();
                let con = _STORAGE_LIST_db_con {
                    m_bLoad: true,
                    m_byStorageIndex: 0,
                    m_byTableCode: 15,
                    m_wItemIndex: item_idx,
                    m_dwDur: 0x00FF_FFFF,
                    m_dwLv: 0x0FFF_FFFF,
                    m_wSerial: serial,
                    m_bLock: false,
                    m_byClientIndex: 0,
                    m_byCsMethod: 0,
                    m_dwT: 0,
                };
                let _ = p.Emb_AddForce(con);
            }
        }
        self.SendMsg_ForceDownloadResult(slot, gate_out);
        true
    }

    /// Native: `CPlayer::dev_up_skill` (`ct_up_skill` @ `.c:226363`).
    pub fn dev_up_skill(
        &mut self,
        slot: u16,
        skill_idx: usize,
        n_cum: u32,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bLoad || skill_idx >= 48 {
            return false;
        }
        let stat_idx = 4 + skill_idx;
        self.players[idx].m_StatCum[stat_idx] = n_cum;
        self.SendMsg_StatInform(slot, stat_idx as u8, n_cum, 0, gate_out);
        true
    }

    /// Native: `CPlayer::dev_up_forcemastery` (`ct_up_forcemastery` @ `.c:226368`).
    pub fn dev_up_forcemastery(
        &mut self,
        slot: u16,
        force_idx: usize,
        n_cum: u32,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> bool {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bLoad || force_idx >= 24 {
            return false;
        }
        let stat_idx = 52 + force_idx;
        self.players[idx].m_StatCum[stat_idx] = n_cum;
        self.SendMsg_StatInform(slot, stat_idx as u8, n_cum, 0, gate_out);
        true
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use zs_protocol::init_wire::{_set_target_object_request_clzo, _set_target_object_result_zocl};
    use zs_protocol::item_wire::{
        _limit_item_num_info_zocl, _limit_item_num_request_clzo, _request_csi_goods_list_clzo,
        _result_csi_goods_list_zocl,
    };
    use zs_protocol::quest_wire::{
        _npc_dialog_request_clzo, _npc_quest_list_request_clzo, _npc_quest_list_result_zocl,
    };

    use crate::store_and_trunk::{CMerchant, NPC_SERIAL_BASE};
    use crate::SimConfig;

    fn make_gm_sim() -> CMainThread {
        let mut sim = CMainThread::new(SimConfig::default(), vec![]);
        sim.users[0].m_bActive = true;
        sim.users[0].m_byUserDgr = 2;
        sim.players[0].m_bLoad = true;
        sim.players[0].m_bLive = true;
        sim.players[0].m_bMapIn = true;
        sim.players[0].m_byLevel = 50;
        sim.players[0].m_byRaceCode = 2; // Cora Male
        sim.players[0].m_dwAvatorSerial = 1001;
        sim.players[0].m_wszAvatorName = "test-cora".to_string();
        sim
    }

    #[test]
    fn gm_allskill_allskillpt_full_force_upskill_upforce_emit_client_sync_packets() {
        let mut sim = make_gm_sim();
        let mut out = Vec::new();

        // 1. %allskill 50000 -> sets all 80 slots & emits 80 [3, 43] + [4, 24] recover + system OK
        assert!(sim.ProcessCheatCommand(0, "allskill 50000", &mut out));
        let stat_frames = out
            .iter()
            .filter(|cmd| {
                matches!(
                    cmd,
                    ClientGateCommand::SendFrame { frame, .. }
                        if frame.type0 == 3 && frame.type1 == 43
                )
            })
            .count();
        assert_eq!(stat_frames, 80);
        assert_eq!(sim.players[0].m_StatCum[0], 50_000);
        assert_eq!(sim.players[0].m_StatCum[79], 50_000);

        // 2. %allskill pt 99 (two-word form) -> Cora race=1 defense=(98^2)*15000 = 144_060_000
        out.clear();
        assert!(sim.ProcessCheatCommand(0, "allskill pt 99", &mut out));
        assert_eq!(sim.players[0].m_StatCum[79], 98 * 98 * 15_000);
        assert!(sim.players[0].m_StatCum[0] > 0);
        assert!(sim.players[0].m_StatCum[52] > 0);

        // 3. %allskillpt 99 (single-word form) & out-of-range rejection
        out.clear();
        assert!(sim.ProcessCheatCommand(0, "allskillpt 99", &mut out));
        assert!(!sim.ProcessCheatCommand(0, "allskillpt 100", &mut out));
        assert!(!sim.ProcessCheatCommand(0, "allskillpt 0", &mut out));

        // 4. %full force (two-word form) -> populates m_dbForce and emits [3, 10]
        out.clear();
        assert!(sim.ProcessCheatCommand(0, "full force", &mut out));
        let loaded_force = sim.players[0]
            .m_dbForce
            .m_pStorageList
            .iter()
            .filter(|c| c.m_bLoad)
            .count();
        assert!(loaded_force >= 24);
        assert!(out.iter().any(|cmd| matches!(
            cmd,
            ClientGateCommand::SendFrame { frame, .. } if frame.type0 == 3 && frame.type1 == 10
        )));

        // 5. %upskill & %upforce single-index updates
        out.clear();
        assert!(sim.ProcessCheatCommand(0, "upskill 3 12345", &mut out));
        assert_eq!(sim.players[0].m_StatCum[7], 12_345);
        assert!(sim.ProcessCheatCommand(0, "upforce 5 67890", &mut out));
        assert_eq!(sim.players[0].m_StatCum[57], 67_890);
    }

    #[test]
    fn npc_buttons_target_and_cash_shop_opcodes_dispatch_cleanly() {
        let mut sim = make_gm_sim();
        sim.players[0].m_fCurPos = [10.0, 0.0, 10.0];
        sim.m_Stores.push(crate::store_and_trunk::CItemStore {
            m_dwStoreIndex: 42,
            m_strStoreCode: "npc_store".to_string(),
            m_wMapIndex: 0,
            m_byNpcRaceCode: 0xFF,
            m_fCenterPos: [10.0, 0.0, 10.0],
            m_nStoreTrade: 0,
            m_items: Vec::new(),
        });
        sim.m_Npcs.push(CMerchant {
            m_wSlotIndex: 0,
            m_dwSerial: NPC_SERIAL_BASE,
            m_wRecIndex: 1,
            m_dwStoreIndex: 42,
            m_wMapIndex: 0,
            m_fCurPos: [10.0, 0.0, 10.0],
            m_strNpcCode: "npc_store".to_string(),
            m_bLive: true,
        });

        let mut out = Vec::new();
        let mut auth_out = Vec::new();
        let mut dqs_out = Vec::new();

        // (12, 17) -> (12, 18) LimitItemNumRequest
        let f_lim = _limit_item_num_request_clzo { dwStoreIndex: 42 }.encode();
        sim.ClientLineAnalysis(0, [127, 0, 0, 1], &f_lim, &mut out, &mut auth_out, &mut dqs_out);
        let lim_resp = out
            .iter()
            .find_map(|c| match c {
                ClientGateCommand::SendFrame { frame, .. }
                    if frame.type0 == 12 && frame.type1 == 18 =>
                {
                    _limit_item_num_info_zocl::decode(&frame.payload).ok()
                }
                _ => None,
            })
            .expect("expected [12, 18] response");
        assert_eq!(lim_resp.dwStoreIndex, 42);
        assert!(lim_resp.LimitItemInfo.is_empty());

        // (24, 10) NPCDialogRequest (silent ack) & (24, 20) -> (24, 21) NPCQuestListRequest
        out.clear();
        let f_dlg = _npc_dialog_request_clzo { dwStoreIndex: 42 }.encode();
        sim.ClientLineAnalysis(0, [127, 0, 0, 1], &f_dlg, &mut out, &mut auth_out, &mut dqs_out);
        assert!(out.is_empty());

        let f_ql = _npc_quest_list_request_clzo { dwStoreIndex: 42 }.encode();
        sim.ClientLineAnalysis(0, [127, 0, 0, 1], &f_ql, &mut out, &mut auth_out, &mut dqs_out);
        let ql_resp = out
            .iter()
            .find_map(|c| match c {
                ClientGateCommand::SendFrame { frame, .. }
                    if frame.type0 == 24 && frame.type1 == 21 =>
                {
                    _npc_quest_list_result_zocl::decode(&frame.payload).ok()
                }
                _ => None,
            })
            .expect("expected [24, 21] response");
        assert!(ql_resp.QuestIndexList.is_empty());

        // (57, 1) -> (57, 2) CashShopGoodsListRequest
        out.clear();
        let f_csi = _request_csi_goods_list_clzo.encode();
        sim.ClientLineAnalysis(0, [127, 0, 0, 1], &f_csi, &mut out, &mut auth_out, &mut dqs_out);
        assert!(out.iter().any(|c| matches!(
            c,
            ClientGateCommand::SendFrame { frame, .. }
                if frame.type0 == 57
                    && frame.type1 == 2
                    && _result_csi_goods_list_zocl::decode(&frame.payload).is_ok()
        )));

        // (13, 26) -> (13, 27) SetTargetObjectRequest (targeting NPC)
        out.clear();
        let f_tgt = _set_target_object_request_clzo {
            byKind: 0,
            byID: 2,
            wIndex: 0,
            dwSerial: NPC_SERIAL_BASE,
        }
        .encode();
        sim.ClientLineAnalysis(0, [127, 0, 0, 1], &f_tgt, &mut out, &mut auth_out, &mut dqs_out);
        let tgt_resp = out
            .iter()
            .find_map(|c| match c {
                ClientGateCommand::SendFrame { frame, .. }
                    if frame.type0 == 13 && frame.type1 == 27 =>
                {
                    _set_target_object_result_zocl::decode(&frame.payload).ok()
                }
                _ => None,
            })
            .expect("expected [13, 27] response");
        assert_eq!(tgt_resp.byRetCode, 0);
        assert_eq!(tgt_resp.wHPRate, 10_000);
        assert_eq!(tgt_resp.dwSerial, NPC_SERIAL_BASE);

        // Live Bug #4: client clicking a store NPC spawned from [12, 9] sends dwSerial = dwStoreIndex (42)
        out.clear();
        let f_tgt_store = _set_target_object_request_clzo {
            byKind: 0,
            byID: 2,
            wIndex: 0,
            dwSerial: 42,
        }
        .encode();
        sim.ClientLineAnalysis(0, [127, 0, 0, 1], &f_tgt_store, &mut out, &mut auth_out, &mut dqs_out);
        let tgt_store_resp = out
            .iter()
            .find_map(|c| match c {
                ClientGateCommand::SendFrame { frame, .. }
                    if frame.type0 == 13 && frame.type1 == 27 =>
                {
                    _set_target_object_result_zocl::decode(&frame.payload).ok()
                }
                _ => None,
            })
            .expect("expected [13, 27] response for store serial");
        assert_eq!(tgt_store_resp.byRetCode, 0);
        assert_eq!(tgt_store_resp.dwSerial, 42);

        // Live Bug #3: `%full` in StatUncap32 emits 12B [11, 3] + 16B [11, 2] with exact 32-bit HP/FP/SP/DP
        sim.cfg.wire_mode = zs_protocol::WireMode::StatUncap32;
        sim.players[0].m_dwHP = 1;
        out.clear();
        assert!(sim.ProcessCheatCommand(0, "full", &mut out));
        let max_frame = out
            .iter()
            .find_map(|c| match c {
                ClientGateCommand::SendFrame { frame, .. } if frame.type0 == 11 && frame.type1 == 3 => Some(frame),
                _ => None,
            })
            .expect("expected [11, 3] max_hfsp frame");
        assert_eq!(max_frame.payload.len(), 12);
        let rec_frame = out
            .iter()
            .find_map(|c| match c {
                ClientGateCommand::SendFrame { frame, .. } if frame.type0 == 11 && frame.type1 == 2 => Some(frame),
                _ => None,
            })
            .expect("expected [11, 2] recover frame");
        assert_eq!(rec_frame.payload.len(), 16);
        let hp_wire = u32::from_le_bytes([
            rec_frame.payload[0],
            rec_frame.payload[1],
            rec_frame.payload[2],
            rec_frame.payload[3],
        ]);
        assert_eq!(hp_wire, sim.players[0].m_dwMaxHP);
    }
}
