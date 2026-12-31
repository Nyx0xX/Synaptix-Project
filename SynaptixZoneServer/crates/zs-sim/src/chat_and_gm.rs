//! Milestone 3 (`M3`) Multi-Channel Chat (`[2, x]`, `CPlayer::pc_ChatCircleRequest` @ `0x140060850`,
//! `CPlayer::pc_ChatFarRequest` @ `0x140061130`, `CPlayer::SendData_ChatTrans` @ `0x1400A03B0`)
//! and GM Cheat Command Engine (`ProcessCheatCommand` @ `0x14020DB80`, `CPlayer::dev_*`).
//!
//! Permanently neutralizes the hardcoded CCR `"ccrvmfhrmfoatkfkaemf"` whisper crash backdoor
//! present in native `ZoneServer_Regular_1_0_x64 (Default).exe` (`.c:76971-76975`).

use std::collections::HashMap;

use zs_auth_link::wire::{encode_user_block_request_wrac, BlockType};
use zs_auth_link::AccountLineOutbound;
use zs_data::m5_tables::SkillEffectSummary;
use zs_db::{SecurityAuditEvent, AUDIT_SEVERITY_HIGH, AUDIT_SEVERITY_INFO, AUDIT_SEVERITY_WARN};
use zs_protocol::chat_wire::{
    chat_multi_far_failure, chat_multi_far_trans, is_whisper_layout, _announ_message_receipt_udp,
    _chat_circle_request_clzo, _chat_far_failure_zocl, _chat_far_request_clzo,
    _chat_guild_request_clzo, _chat_message_receipt_udp, _chat_multi_far_request_clzo,
    _chat_operator_request_clzo, _chat_trade_request_clzo, _trans_gm_msg_inform_zocl,
    _whisper_block_report_clzo,
};
use zs_protocol::frame::RfFrame;
use zs_protocol::init_wire::_stat_inform_zocl;
use zs_protocol::move_wire::{_exchange_money_result_zocl, _level_up_zocl, _recover_zocl};
use zs_protocol::{MAX_PLAYER, _CLID};
use zs_world::PlayerBitset;

use crate::effect_param::have;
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
    GmCommandSpec { canonical: "animuslv", category: GmCategory::Level, default_min_dgr: 1, usage: "%animuslv <lv>", summary: "Level of the animus not summoned" },
    GmCommandSpec { canonical: "recalllv", category: GmCategory::Level, default_min_dgr: 1, usage: "%recalllv <lv>", summary: "Alias for %animuslv" },
    GmCommandSpec { canonical: "recallexp", category: GmCategory::Level, default_min_dgr: 1, usage: "%recallexp <exp>", summary: "EXP of the animus not summoned" },
    GmCommandSpec { canonical: "anipow", category: GmCategory::Level, default_min_dgr: 1, usage: "%anipow", summary: "Fill HP/FP of the animus not summoned" },
    GmCommandSpec { canonical: "spawn", category: GmCategory::Spawn, default_min_dgr: 1, usage: "%spawn <rec_idx> [cnt]", summary: "Spawn monster(s) nearby" },
    GmCommandSpec { canonical: "kill", category: GmCategory::Kill, default_min_dgr: 1, usage: "%kill <name|mob>", summary: "Kill player or nearest mob" },
    GmCommandSpec { canonical: "move", category: GmCategory::Teleport, default_min_dgr: 1, usage: "%move <map> [x z | x y z]", summary: "Teleport to map/coords, y picks the storey" },
    GmCommandSpec { canonical: "goto", category: GmCategory::Teleport, default_min_dgr: 1, usage: "%goto <player>", summary: "Teleport to player" },
    GmCommandSpec { canonical: "recall", category: GmCategory::Teleport, default_min_dgr: 1, usage: "%recall <player>", summary: "Summon player to GM" },
    GmCommandSpec { canonical: "pos", category: GmCategory::Teleport, default_min_dgr: 1, usage: "%pos", summary: "Show current map/pos" },
    GmCommandSpec { canonical: "where", category: GmCategory::Teleport, default_min_dgr: 1, usage: "%where", summary: "Alias for %pos" },
    GmCommandSpec { canonical: "neverdie", category: GmCategory::God, default_min_dgr: 1, usage: "%neverdie", summary: "Toggle god mode" },
    GmCommandSpec { canonical: "matchless", category: GmCategory::God, default_min_dgr: 1, usage: "%matchless", summary: "One-hit kill mode (native mgr_matchless)" },
    GmCommandSpec { canonical: "nomatchless", category: GmCategory::God, default_min_dgr: 1, usage: "%nomatchless", summary: "Disable one-hit kill mode" },
    GmCommandSpec { canonical: "hide", category: GmCategory::God, default_min_dgr: 2, usage: "%hide", summary: "Only game masters see you (%show ends it)" },
    GmCommandSpec { canonical: "show", category: GmCategory::God, default_min_dgr: 2, usage: "%show", summary: "Everybody sees you again" },
    GmCommandSpec { canonical: "full", category: GmCategory::God, default_min_dgr: 1, usage: "%full", summary: "Restore HP/FP/SP" },
    GmCommandSpec { canonical: "fullpoint", category: GmCategory::God, default_min_dgr: 1, usage: "%fullpoint", summary: "Alias for %full" },
    GmCommandSpec { canonical: "100succ", category: GmCategory::God, default_min_dgr: 1, usage: "%100succ", summary: "Toggle 100% upgrade/craft" },
    GmCommandSpec { canonical: "passdungeon", category: GmCategory::God, default_min_dgr: 1, usage: "%passdungeon", summary: "Finish the current dungeon mission" },
    GmCommandSpec { canonical: "chipwar", category: GmCategory::ChipWar, default_min_dgr: 2, usage: "%chipwar <start|status|phase N>", summary: "Control Chip War" },
    GmCommandSpec { canonical: "time", category: GmCategory::Time, default_min_dgr: 1, usage: "%time <0..24>", summary: "Set world clock hour" },
    GmCommandSpec { canonical: "weather", category: GmCategory::Weather, default_min_dgr: 1, usage: "%weather <id> [0..1]", summary: "Set & broadcast weather" },
    GmCommandSpec { canonical: "event", category: GmCategory::Money, default_min_dgr: 2, usage: "%event <process|hunt|gold|goldenbox> <start|stop> [min]", summary: "Action point and golden box events" },
    GmCommandSpec { canonical: "settlement", category: GmCategory::ChipWar, default_min_dgr: 2, usage: "%settlement <set 0|1 guild> | <clear [race] [0|1]>", summary: "Owner of a settlement and its mining machine" },
    GmCommandSpec { canonical: "ship", category: GmCategory::Teleport, default_min_dgr: 2, usage: "%ship <step|ride|out 0|1>", summary: "Next landing or departure, go aboard or ashore" },
    GmCommandSpec { canonical: "timelimit", category: GmCategory::Time, default_min_dgr: 2, usage: "%timelimit <0 off|1 on|2 suspend>", summary: "Play time limit of the server" },
    GmCommandSpec { canonical: "fatigue", category: GmCategory::Time, default_min_dgr: 2, usage: "%fatigue [0..100]", summary: "Show or set your play time fatigue" },
    GmCommandSpec { canonical: "points", category: GmCategory::Money, default_min_dgr: 2, usage: "%points <0 process|1 hunt|2 gold> <amount>", summary: "Set your action points" },
    GmCommandSpec { canonical: "cashevent", category: GmCategory::Money, default_min_dgr: 2, usage: "%cashevent <set|oneone|limited|discount|conditional|stop> [sec]", summary: "Start or stop a cash shop sale" },
    GmCommandSpec { canonical: "kick", category: GmCategory::Kick, default_min_dgr: 1, usage: "%kick <player>", summary: "Disconnect player" },
    GmCommandSpec { canonical: "notice", category: GmCategory::Kick, default_min_dgr: 1, usage: "%notice <msg>", summary: "Broadcast world GM notice" },
    GmCommandSpec { canonical: "mute", category: GmCategory::Mute, default_min_dgr: 1, usage: "%mute <player> [mins]", summary: "Mute player chat" },
    GmCommandSpec { canonical: "steal", category: GmCategory::Mute, default_min_dgr: 2, usage: "%steal <player|off>", summary: "Read every chat line of a player" },
    GmCommandSpec { canonical: "freemake", category: GmCategory::God, default_min_dgr: 1, usage: "%freemake", summary: "Toggle crafting without materials" },
    GmCommandSpec { canonical: "freerecall", category: GmCategory::God, default_min_dgr: 1, usage: "%freerecall", summary: "Next animus recall without waiting" },
    GmCommandSpec { canonical: "pcroom", category: GmCategory::God, default_min_dgr: 2, usage: "%pcroom", summary: "Toggle the PC room rates and gifts for yourself" },
    GmCommandSpec { canonical: "ban", category: GmCategory::Ban, default_min_dgr: 2, usage: "%ban <player> [hours] [reason]", summary: "Ban account (default: for ever) & disconnect" },
    GmCommandSpec { canonical: "userchatban", category: GmCategory::Ban, default_min_dgr: 2, usage: "%userchatban <player> <hours> <reason>", summary: "Lock the chat of an account" },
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

/// `byMessageType` of `[2, 10]` `_chat_message_receipt_udp` (`.exe.c:76692-77440`).
pub const CHAT_TYPE_SYSTEM: u8 = 0;
pub const CHAT_TYPE_CIRCLE: u8 = 1;
pub const CHAT_TYPE_WHISPER: u8 = 2;
pub const CHAT_TYPE_PARTY: u8 = 3;
/// Between operators (`mgr_whisper`).
pub const CHAT_TYPE_OPERATORS: u8 = 5;
pub const CHAT_TYPE_MAP: u8 = 9;
/// Whisper from an operator.
pub const CHAT_TYPE_GM_WHISPER: u8 = 12;

/// `byMessageType` of `[2, 11]` `_announ_message_receipt_udp` (`.exe.c:77116-77800`).
pub const ANNOUNCE_TYPE_RACE: u8 = 4;
pub const ANNOUNCE_TYPE_GUILD: u8 = 7;
pub const ANNOUNCE_TYPE_GUILD_MEMBER: u8 = 8;
pub const ANNOUNCE_TYPE_RACE_LEADERS: u8 = 10;
pub const ANNOUNCE_TYPE_GUILD_COMMITTEE: u8 = 11;
pub const ANNOUNCE_TYPE_REPRESENTATION: u8 = 13;
pub const ANNOUNCE_TYPE_ALL: u8 = 14;
pub const ANNOUNCE_TYPE_RACE_CRY: u8 = 18;
pub const ANNOUNCE_TYPE_TRADE: u8 = 19;

/// Dalant for one line of trade chat (`.exe.c:77628`).
const TRADE_CHAT_FEE: u32 = 1_000;
/// `[2, 100]` codes: no guild or no such member (-54), member offline (-49).
const GUILD_CHAT_NO_MEMBER: u8 = 0xCA;
const GUILD_CHAT_OFFLINE: u8 = 0xCF;
/// Hours that the account server reads as "no end".
const BAN_FOR_EVER: i32 = 999;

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
            // Dead players read it too: `m_bLive` stays set for a corpse in the original
            // (`.c:213970`, `m_bCorpse` `.c:52146`).
            if p.m_bLoad {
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

        let line = || _chat_circle_request_clzo::decode_with_sub(sub_opcode, payload).ok();
        let grade = self.users[idx].m_byUserDgr;
        match sub_opcode {
            // `pc_ChatOperatorRequest` (`.exe.c:76692`).
            1 if grade >= 2 => {
                if let Ok(req) = _chat_operator_request_clzo::decode(payload) {
                    for (i, p) in self.players.iter().enumerate() {
                        let reached = req.byRaceCode == 0xFF
                            || self.users[i].m_byUserDgr > 0
                            || p.race_index() == req.byRaceCode;
                        if p.m_bLoad && reached {
                            self.SendData_ChatTrans(
                                i as u16,
                                CHAT_TYPE_SYSTEM,
                                u32::MAX,
                                req.byRaceCode,
                                false,
                                &req.wszChatData,
                                0xFF,
                                "",
                                gate_out,
                            );
                        }
                    }
                }
            }
            2 => {
                if let Some(req) = line() {
                    if grade > 0 && req.wszChatData.starts_with('%') {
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
                } else if let Some(req) = line() {
                    self.pc_ChatPartyRequest(slot, &req.wszChatData, gate_out);
                }
            }
            // The original ignores `[2, 8]`; `SynaptixClient` sends race chat with it.
            6 | 8 => {
                if let Some(req) = line() {
                    self.pc_ChatRaceRequest(slot, &req.wszChatData, gate_out);
                }
            }
            7 => {
                if let Some(req) = line() {
                    let cmd = req
                        .wszChatData
                        .strip_prefix('%')
                        .unwrap_or(&req.wszChatData)
                        .to_string();
                    let _ = self.ProcessCheatCommand(slot, &cmd, gate_out);
                }
            }
            // `mgr_whisper` (`.exe.c:91988`): operators talk to each other.
            9 if grade >= 2 => {
                if let Some(req) = line() {
                    let p = &self.players[idx];
                    for i in (0..MAX_PLAYER).filter(|&i| self.users[i].m_byUserDgr >= 2) {
                        if self.players[i].m_bLoad {
                            self.SendData_ChatTrans(
                                i as u16,
                                CHAT_TYPE_OPERATORS,
                                p.m_dwAvatorSerial,
                                p.race_index(),
                                false,
                                &req.wszChatData,
                                0,
                                &p.m_wszAvatorName,
                                gate_out,
                            );
                        }
                    }
                }
            }
            10 => {
                if let Some(&b) = payload.first() {
                    self.players[idx].m_bRecvMapChat = b != 0;
                }
            }
            11 => {
                if let Some(req) = line() {
                    self.pc_ChatMapRequest(slot, &req.wszChatData, gate_out);
                }
            }
            // The council of the race among itself (`.c:77539`, `.c:77682`).
            12 | 14 => {
                // Kind 14 also reaches the guild masters.
                let speaks = |p: &CPlayer| {
                    self.boss_type(p).is_some() || sub_opcode == 14 && p.m_byGuildMasterGrade > 0
                };
                if let Some(req) = line().filter(|_| speaks(&self.players[idx])) {
                    let kind = if sub_opcode == 12 {
                        ANNOUNCE_TYPE_RACE_LEADERS
                    } else {
                        ANNOUNCE_TYPE_REPRESENTATION
                    };
                    let race = self.players[idx].race_index();
                    let hears = |i: usize| {
                        self.players[i].race_index() == race && speaks(&self.players[i])
                    };
                    self.announce(slot, kind, 0xFF, 0, &req.wszChatData, hears, gate_out);
                }
            }
            13 => {
                if let Some(req) = line() {
                    self.pc_ChatGuildEstSenRequest(slot, &req.wszChatData, gate_out);
                }
            }
            15 => {
                if let Some(&b) = payload.first() {
                    self.players[idx].m_bRecvAllChat = b != 0;
                }
            }
            // `pc_ChatAllRequest` (`.exe.c:77441`): the own race only.
            16 => {
                if let Some(req) = line() {
                    let race = self.players[idx].race_index();
                    let same_race = |i: usize| self.players[i].race_index() == race;
                    let text = &req.wszChatData;
                    self.announce(slot, ANNOUNCE_TYPE_ALL, 0, 0, text, same_race, gate_out);
                }
            }
            20 => {
                if let Ok(req) = _chat_trade_request_clzo::decode(sub_opcode, payload) {
                    self.pc_ChatTradeRequestMsg(slot, &req, gate_out);
                }
            }
            // `[2, 4]` is the short form without a receiver that `SynaptixClient` sends.
            4 => {
                if let Some(req) = line() {
                    self.pc_ChatGuildRequest(slot, u32::MAX, &req.wszChatData, gate_out);
                }
            }
            99 => {
                if let Ok(req) = _chat_guild_request_clzo::decode(payload) {
                    self.pc_ChatGuildRequest(slot, req.dwDstSerial, &req.wszChatData, gate_out);
                }
            }
            101 => {
                if let Ok(req) = _chat_multi_far_request_clzo::decode(payload) {
                    self.pc_ChatMultiFarRequest(slot, &req, gate_out);
                }
            }
            // `pc_ChatRaceBossCryRequest` (`.exe.c:77280`).
            104 => {
                if let Some(req) = line().filter(|_| self.is_race_boss(&self.players[idx])) {
                    let (race, map) = (self.players[idx].race_index(), self.players[idx].m_wMapIndex);
                    let near = |i: usize| {
                        let p = &self.players[i];
                        p.race_index() == race && p.m_bMapIn && p.m_wMapIndex == map
                    };
                    let text = &req.wszChatData;
                    self.announce(slot, ANNOUNCE_TYPE_RACE_CRY, 0xFF, 0, text, near, gate_out);
                }
            }
            17..=19 => {
                if let Some(req) = line() {
                    self.set_greeting(slot, sub_opcode, &req.wszChatData);
                }
            }
            105 if grade >= 2 => {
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

    /// Chat lock of the account, `%mute`, or a sentence of the race (told with `[13, 117]`).
    fn chat_locked(&self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) -> bool {
        let idx = usize::from(slot);
        self.users[idx].m_bChatLock
            || self
                .m_Muted
                .get(&self.users[idx].m_dwAccountSerial)
                .is_some_and(|until| self.now_ms() < *until)
            || self.is_punished_and_told(slot, crate::race_vote::PUNISH_CHAT, gate_out)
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
        if self.chat_locked(slot, gate_out) || !self.players[idx].m_bMapIn {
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
        let near = self.keep_layer(usize::from(me.m_wMapIndex), me.m_wMapLayer, near);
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
                || self.players[p_idx].race_index() == sender_race
                || self.hears_all_races(p_idx)
            {
                equal_set.insert(peer);
            } else {
                differ_set.insert(peer);
            }
        }

        self.steal_chat(slot, CHAT_TYPE_CIRCLE, chat_text, gate_out);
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
        if self.chat_locked(slot, gate_out) || !self.players[idx].m_bLoad {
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
            !sender_is_gm && dst.race_index() != sender_race && !self.hears_all_races(dst_idx);

        self.steal_chat(slot, msg_type, chat_text, gate_out);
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
        // The sender's own line names the receiver (`.exe.c:77012`).
        self.SendData_ChatTrans(
            slot,
            msg_type,
            me.m_dwAvatorSerial,
            sender_race,
            false,
            chat_text,
            0,
            &dst.m_wszAvatorName,
            gate_out,
        );
    }

    pub fn pc_ChatPartyRequest(
        &self,
        slot: u16,
        chat_text: &str,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if self.chat_locked(slot, gate_out) || !self.players[idx].m_bLoad {
            return;
        }
        let me = &self.players[idx];
        let mut recips = PlayerBitset::EMPTY;
        for m_slot in self.party_members(slot) {
            recips.insert(m_slot);
        }
        if recips.count() == 0 {
            return;
        }
        self.steal_chat(slot, CHAT_TYPE_PARTY, chat_text, gate_out);
        gate_out.push(ClientGateCommand::CircleReport {
            recipients: recips,
            except_slot: None,
            frame: _chat_message_receipt_udp {
                byMessageType: CHAT_TYPE_PARTY,
                dwSenderSerial: me.m_dwAvatorSerial,
                wszSenderName: me.m_wszAvatorName.clone(),
                byRaceCode: me.race_index(),
                bFiltering: false,
                byPvpGrade: 0xFF,
                wszChatData: chat_text.to_string(),
            }
            .encode(),
        });
    }

    /// Reads the other races too: operators, race bosses and owners of the charm (`.c:76803`).
    fn hears_all_races(&self, i: usize) -> bool {
        let p = &self.players[i];
        self.users[i].m_byUserDgr >= 2
            || p.m_EP.have(have::HEAR_ALL_RACES) != 0.0
            || self.is_race_boss(p)
    }

    /// Native: `CPlayer::pc_ChatMapRequest` (`.exe.c:77361`): own race, own map, unless switched off.
    fn pc_ChatMapRequest(&self, slot: u16, text: &str, gate_out: &mut Vec<ClientGateCommand>) {
        let idx = usize::from(slot);
        let me = &self.players[idx];
        if self.chat_locked(slot, gate_out) || !me.m_bMapIn {
            return;
        }
        let mut recipients = PlayerBitset::EMPTY;
        for (i, p) in self.players.iter().enumerate() {
            if p.m_bMapIn
                && p.m_wMapIndex == me.m_wMapIndex
                && p.race_index() == me.race_index()
                && p.m_bRecvMapChat
            {
                recipients.insert(i as u16);
            }
        }
        self.steal_chat(slot, CHAT_TYPE_MAP, text, gate_out);
        if recipients.count() > 0 {
            gate_out.push(ClientGateCommand::CircleReport {
                recipients,
                except_slot: None,
                frame: _chat_message_receipt_udp {
                    byMessageType: CHAT_TYPE_MAP,
                    dwSenderSerial: me.m_dwAvatorSerial,
                    wszSenderName: me.m_wszAvatorName.clone(),
                    byRaceCode: me.race_index(),
                    bFiltering: false,
                    byPvpGrade: 0,
                    wszChatData: text.to_string(),
                }
                .encode(),
            });
        }
    }

    /// Sends `[2, 11]` to every living player that `reached` accepts.
    #[allow(clippy::too_many_arguments)]
    fn announce(
        &self,
        slot: u16,
        byMessageType: u8,
        byPvpGrade: u8,
        bySubType: u8,
        text: &str,
        reached: impl Fn(usize) -> bool,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if self.chat_locked(slot, gate_out) || !self.players[idx].m_bMapIn {
            return;
        }
        let mut recipients = PlayerBitset::EMPTY;
        for (i, p) in self.players.iter().enumerate() {
            // A dead player still reads (`m_bLive` is not `m_bCorpse`, `.c:52146`).
            if p.m_bLoad && reached(i) {
                recipients.insert(i as u16);
            }
        }
        if recipients.count() == 0 {
            return;
        }
        self.steal_chat(slot, byMessageType, text, gate_out);
        let me = &self.players[idx];
        gate_out.push(ClientGateCommand::CircleReport {
            recipients,
            except_slot: None,
            frame: _announ_message_receipt_udp {
                byMessageType,
                bySenderRace: me.race_index(),
                dwSenderSerial: me.m_dwAvatorSerial,
                wszSenderName: me.m_wszAvatorName.clone(),
                byPvpGrade,
                bySubType,
                wszChatData: text.to_string(),
            }
            .encode(),
        });
    }

    /// Native: `CPlayer::pc_ChatRaceRequest` (`.exe.c:77216`): only the council may speak.
    fn pc_ChatRaceRequest(&self, slot: u16, text: &str, gate_out: &mut Vec<ClientGateCommand>) {
        if self.boss_type(&self.players[usize::from(slot)]).is_none() {
            return;
        }
        let race = self.players[usize::from(slot)].race_index();
        let reached = |i: usize| {
            self.users[i].m_byUserDgr >= 2 || self.players[i].race_index() == race
        };
        self.announce(slot, ANNOUNCE_TYPE_RACE, 0xFF, 0, text, reached, gate_out);
    }

    /// Native: `CPlayer::pc_ChatTradeRequestMsg` (`.exe.c:77611`): own race, 1000 Dalant a line.
    fn pc_ChatTradeRequestMsg(
        &mut self,
        slot: u16,
        req: &_chat_trade_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        let locked = self.chat_locked(slot, gate_out);
        let me = &mut self.players[idx];
        if locked || !me.m_bMapIn || me.m_dwDalant < TRADE_CHAT_FEE {
            return;
        }
        me.m_dwDalant -= TRADE_CHAT_FEE;
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: me.SendMsg_AlterMoneyInform(0),
        });
        let race = me.race_index();
        let same_race = |i: usize| self.players[i].race_index() == race;
        let (kind, text) = (ANNOUNCE_TYPE_TRADE, &req.wszChatData);
        self.announce(slot, kind, 0, req.bySubType, text, same_race, gate_out);
    }

    /// Native: `CPlayer::pc_ChatGuildRequest` (`.exe.c:77116`).
    ///
    /// Deviation: a muted player cannot speak here either; the original forgets that check.
    fn pc_ChatGuildRequest(
        &self,
        slot: u16,
        dwDstSerial: u32,
        text: &str,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let guild = self.players[usize::from(slot)].m_dwGuildSerial;
        let in_guild = |i: usize| self.players[i].m_dwGuildSerial == guild;
        // `SynaptixClient` sends 0 for "everybody".
        let everybody = dwDstSerial == u32::MAX || dwDstSerial == 0;
        let is_member = guild != 0
            && (everybody
                || self.m_GuildMgr.m_Guilds.get(&guild).is_some_and(|g| {
                    g.m_Members.iter().any(|m| m.m_dwCharSerial == dwDstSerial)
                }));
        let refuse = |code| ClientGateCommand::SendFrame {
            slot,
            frame: RfFrame::new(2, 100, vec![code]),
        };
        if !is_member {
            gate_out.push(refuse(GUILD_CHAT_NO_MEMBER));
            return;
        }
        if everybody {
            self.announce(slot, ANNOUNCE_TYPE_GUILD, 0, 0, text, in_guild, gate_out);
            return;
        }
        let target = |i: usize| in_guild(i) && self.players[i].m_dwAvatorSerial == dwDstSerial;
        if (0..MAX_PLAYER).any(|i| self.players[i].m_bLoad && target(i)) {
            let kind = ANNOUNCE_TYPE_GUILD_MEMBER;
            self.announce(slot, kind, 0, 0, text, target, gate_out);
        } else {
            gate_out.push(refuse(GUILD_CHAT_OFFLINE));
        }
    }

    /// Native: `CPlayer::pc_ChatGuildEstSenRequest` (`.exe.c:77756`): guild master and committee.
    fn pc_ChatGuildEstSenRequest(
        &self,
        slot: u16,
        text: &str,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let guild = self.players[usize::from(slot)].m_dwGuildSerial;
        let Some(guild) = self.m_GuildMgr.m_Guilds.get(&guild) else {
            return;
        };
        let committee = |i: usize| {
            guild.m_Members.iter().any(|m| {
                m.m_byClassInGuild >= 1 && m.m_dwCharSerial == self.players[i].m_dwAvatorSerial
            })
        };
        if committee(usize::from(slot)) {
            let kind = ANNOUNCE_TYPE_GUILD_COMMITTEE;
            self.announce(slot, kind, 0xFF, 0, text, committee, gate_out);
        }
    }

    /// Native: `CPlayer::pc_ChatMultiFarRequest` (`.exe.c:77815`), at most 4 receivers.
    ///
    /// Deviation: a muted player cannot speak here either; the original forgets that check.
    fn pc_ChatMultiFarRequest(
        &self,
        slot: u16,
        req: &_chat_multi_far_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if self.chat_locked(slot, gate_out) || !self.players[idx].m_bMapIn {
            return;
        }
        let is_operator = |i: usize| self.users[i].m_byUserDgr >= 2;
        let mut found: Vec<usize> = Vec::new();
        for name in &req.Names {
            let target = self
                .players
                .iter()
                .position(|p| p.m_bLoad && p.m_wszAvatorName.eq_ignore_ascii_case(name));
            let code = match target {
                None => 1,
                Some(i) if self.players[i].m_bBlockWhisper => 2,
                Some(i) if i == idx => 4,
                Some(i) if found.contains(&i) => 5,
                Some(i)
                    if !is_operator(idx)
                        && !is_operator(i)
                        && self.players[i].race_index() != self.players[idx].race_index()
                        && self.players[i].m_EP.have(have::HEAR_ALL_RACES) <= 0.0 =>
                {
                    3
                }
                Some(i) => {
                    found.push(i);
                    continue;
                }
            };
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: chat_multi_far_failure(name, code),
            });
        }
        if found.is_empty() {
            return;
        }
        let names: Vec<String> = found
            .iter()
            .map(|&i| self.players[i].m_wszAvatorName.clone())
            .collect();
        let me = &self.players[idx].m_wszAvatorName;
        let frame = chat_multi_far_trans(me, &names, &req.wszMsg);
        for i in found.into_iter().chain([idx]) {
            gate_out.push(ClientGateCommand::SendFrame {
                slot: i as u16,
                frame: frame.clone(),
            });
        }
    }

    fn gm_text(&self, slot: u16, text: &str, gate_out: &mut Vec<ClientGateCommand>) {
        self.SendData_ChatTrans(slot, CHAT_TYPE_SYSTEM, u32::MAX, 0xFF, false, text, 0xFF, "", gate_out);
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
            .map(|c| match c {
                '"' | '\\' => '\'',
                c if c.is_control() => ' ',
                c => c,
            })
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

    /// Native: `CPlayer::mgr_user_ban` (`.c:93958`): `[50, 110]` to the account server.
    fn block_user(&mut self, gm: u16, target: u16, block: BlockType, hours: i32, reason: &str) {
        let user = &self.users[usize::from(target)];
        self.pending_auth.push(AccountLineOutbound::SendFrame(encode_user_block_request_wrac(
            block,
            hours,
            user.m_gidGlobal,
            self.users[usize::from(gm)].m_idWorld,
            (reason, &self.players[usize::from(gm)].m_wszAvatorName),
            user.m_dwAccountSerial,
        )));
    }

    /// `pc_UserChatBlockResult` (`.c:215931`): tells the operator how it went.
    pub(crate) fn user_block_result(
        &self,
        result: u8,
        gm: _CLID,
        account: u32,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let there = self.users.get(usize::from(gm.wIndex));
        if there.is_some_and(|u| u.m_bActive && u.m_idWorld == gm) {
            let how = if result == 0 { "OK" } else { "FAIL (account server)" };
            let text = format!("block account {account} >> {how}");
            self.SendData_ChatTrans(
                gm.wIndex, CHAT_TYPE_SYSTEM, u32::MAX, 0xFF, false, &text, 0xFF, "", gate_out,
            );
        }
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
                        let number = args.get(1).and_then(|s| s.parse::<u8>().ok()).unwrap_or(1);
                        self.start_war(number.clamp(1, 3), gate_out);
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
                        self.set_scene(crate::chipwar::HolyScene::from_code(ph), gate_out);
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
            "event" => self.gm_point_event(args, zs_db::current_unix_u32()),
            "points" => {
                let kind = args.first().and_then(|a| a.parse::<usize>().ok());
                let points = args.get(1).and_then(|a| a.parse::<u32>().ok());
                let (Some(kind @ 0..=2), Some(points)) = (kind, points) else { return false };
                self.set_action_point(slot, kind, points, gate_out);
                true
            }
            "settlement" => self.gm_settlement(args, gate_out),
            "ship" => self.gm_ship(slot, args, gate_out),
            "timelimit" => self.gm_time_limit(args),
            "fatigue" => {
                let Some(text) = self.gm_fatigue(slot, args, gate_out) else { return false };
                self.gm_text(slot, &text, gate_out);
                true
            }
            "cashevent" => self.gm_cash_event(args, zs_db::current_unix_u32(), gate_out),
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
                let now = self.now_ms();
                self.m_Muted.retain(|_, until| *until > now);
                self.m_Muted.insert(self.users[t_slot].m_dwAccountSerial, now + mins * 60_000);
                true
            }
            // `ct_userchatban` (`.c:281470`).
            "userchatban" => {
                let [name, hours, reason] = args else { return false };
                let Ok(hours) = hours.parse::<i32>() else { return false };
                let Some(target) = self.players.iter().enumerate().position(|(i, p)| {
                    p.m_bLoad
                        && p.m_wszAvatorName.eq_ignore_ascii_case(name)
                        && self.users[i].m_byUserDgr < self.users[idx].m_byUserDgr
                }) else {
                    return false;
                };
                self.users[target].m_bChatLock = true;
                let frame = RfFrame::new(2, 12, vec![1]);
                gate_out.push(ClientGateCommand::SendFrame { slot: target as u16, frame });
                let hours = hours.clamp(1, BAN_FOR_EVER);
                self.block_user(slot, target as u16, BlockType::Chat, hours, reason);
                true
            }
            "steal" => args.first().is_some_and(|name| self.gm_steal_chat(slot, name)),
            // `.c:280785`, `[7, 34]`.
            "freemake" => {
                let on = &mut self.players[idx].m_bFreeMake;
                *on = !*on;
                let frame = RfFrame::new(7, 34, vec![u8::from(*on)]);
                Self::send_to(gate_out, slot, frame);
                true
            }
            // `.c:92745`, `[22, 13]`.
            "freerecall" => {
                let on = &mut self.players[idx].m_bFreeRecallWaitTime;
                *on = !*on;
                let frame = RfFrame::new(22, 13, vec![u8::from(*on)]);
                Self::send_to(gate_out, slot, frame);
                true
            }
            // `ct_primium` and `ct_mepcbang` (`.c:281757`, `.c:284213`).
            "pcroom" => {
                self.users[idx].m_bPcBang = !self.users[idx].m_bPcBang;
                self.pc_room_login(slot, gate_out);
                true
            }
            "ban" => {
                let Some(&target_name) = args.first() else {
                    return false;
                };
                // An operator cannot ban one of the same or a higher degree (own rule).
                let Some((t_slot, _)) = self.players.iter().enumerate().find(|(i, p)| {
                    p.m_bLoad
                        && p.m_wszAvatorName.eq_ignore_ascii_case(target_name)
                        && self.users[*i].m_byUserDgr < self.users[idx].m_byUserDgr
                }) else {
                    return false;
                };
                let (hours, reason) = match args.get(1).map(|a| a.parse::<i32>()) {
                    Some(Ok(hours)) => (hours.clamp(1, BAN_FOR_EVER), &args[2..]),
                    _ => (BAN_FOR_EVER, &args[1..]),
                };
                self.block_user(slot, t_slot as u16, BlockType::Login, hours, &reason.join(" "));
                self.close_slot_with_reason(t_slot as u16, Some((2, 7)), "gm_ban_command", gate_out);
                true
            }
            // `ct_set_animus_lv`, `ct_set_animus_exp`, `ct_full_animus_gauge` (`.c:279851-282640`).
            "animuslv" | "recalllv" => args
                .first()
                .and_then(|s| s.parse::<i32>().ok())
                .is_some_and(|level| args.len() == 1 && self.dev_set_animus_lv(slot, level, gate_out)),
            "recallexp" => {
                let Some(exp) = args.first().and_then(|s| s.parse::<u64>().ok()) else {
                    return false;
                };
                self.dev_set_animus_exp(slot, exp, gate_out);
                true
            }
            "anipow" => self.dev_full_animus_gauge(slot, gate_out),
            "lv" | "level" => {
                let Some(lv) = args.first().and_then(|s| s.parse::<u8>().ok()) else {
                    return false;
                };
                if !(1..=80).contains(&lv) {
                    return false;
                }
                let p = &mut self.players[idx];
                p.m_byLevel = lv;
                p.m_byMaxLevel = p.m_byMaxLevel.max(lv);
                p.m_dExp = 0.0;
                p.recalc_max_vitals(self.data_tables.as_deref());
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
            "hide" | "transparent" => self.trace_as_observer(slot, true, gate_out),
            "show" => self.trace_as_observer(slot, false, gate_out),
            "neverdie" => {
                self.players[idx].m_bNeverDie = !self.players[idx].m_bNeverDie;
                true
            }
            // Native: `ct_set_matchless` / `ct_release_matchless` -> `CPlayer::mgr_matchless` (`.c:90981`).
            "matchless" => {
                if self.players[idx].m_bCheat_Matchless {
                    false
                } else {
                    self.players[idx].m_bCheat_Matchless = true;
                    true
                }
            }
            "nomatchless" => {
                if !self.players[idx].m_bCheat_Matchless {
                    false
                } else {
                    self.players[idx].m_bCheat_Matchless = false;
                    true
                }
            }
            "passdungeon" => self.gm_finish_mission(slot),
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
                let tar_pos = if args.len() >= 4 {
                    let at: Vec<f32> = args[1..4].iter().filter_map(|a| a.parse().ok()).collect();
                    let &[x, y, z] = at.as_slice() else {
                        return false;
                    };
                    let Some(floor) = tar_map.m_Bsp.floor_near([x, y, z]) else {
                        return false;
                    };
                    [x, floor, z]
                } else if args.len() == 3 {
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
        self.refresh_vitals_after_equip_change(slot, gate_out);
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
        self.refresh_vitals_after_equip_change(slot, gate_out);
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
            ..Default::default()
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

        sim.data_tables = Some(std::sync::Arc::new(zs_data::GameDataTables::default()));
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
        // The database looks up the balance first.
        let Some(zs_db::DqsRequest::QueryCashBalance { id_world, account_serial }) = dqs_out.pop() else {
            panic!("expected a balance query");
        };
        let done = zs_db::DqsCompletion::CashBalanceResult { id_world, account_serial, cash_balance: 7 };
        sim.DQSCompleteProcess(done, &mut out, &mut auth_out);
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

#[cfg(test)]
mod channel_tests {
    use super::*;
    use crate::SimConfig;

    /// `(receivers, opcode, message type)` of every chat frame.
    fn heard(out: Vec<ClientGateCommand>) -> Vec<(Vec<u16>, u8, u8)> {
        out.into_iter()
            .filter_map(|c| match c {
                ClientGateCommand::SendFrame { slot, frame } if frame.type0 == 2 => {
                    Some((vec![slot], frame.type1, frame.payload[0]))
                }
                ClientGateCommand::CircleReport {
                    recipients, frame, ..
                } => Some((recipients.iter_slots().collect(), frame.type1, frame.payload[0])),
                _ => None,
            })
            .collect()
    }

    /// Players 0 and 1 share race and guild; player 2 is of another race.
    fn world() -> CMainThread {
        let mut sim = CMainThread::new(SimConfig::default(), Vec::new());
        for i in 0..3usize {
            let p = &mut sim.players[i];
            p.m_bLoad = true;
            p.m_bLive = true;
            p.m_bMapIn = true;
            p.m_dwAvatorSerial = 100 + i as u32;
            p.m_wszAvatorName = format!("Voice{i}");
            p.m_bRecvMapChat = true;
            p.m_dwDalant = 1_500;
        }
        sim.players[2].m_byRaceCode = sim.players[0].m_byRaceCode ^ 2;
        sim
    }

    fn say(sim: &mut CMainThread, slot: u16, sub: u8, payload: &[u8]) -> Vec<(Vec<u16>, u8, u8)> {
        let mut out = Vec::new();
        sim.dispatch_chat_packet(slot, sub, payload, &mut out);
        heard(out)
    }

    #[test]
    fn channels_use_the_native_packet_and_type() {
        let mut sim = world();
        let hi = [3u8, b'h', b'i', 0];
        assert_eq!(say(&mut sim, 0, 11, &hi), vec![(vec![0, 1], 10, 9)]);
        assert_eq!(say(&mut sim, 0, 16, &hi), vec![(vec![0, 1], 11, 14)]);

        // Trade chat costs 1000 Dalant a line.
        let trade = [2u8, 3, b'h', b'i', 0];
        assert_eq!(say(&mut sim, 0, 20, &trade), vec![(vec![0, 1], 11, 19)]);
        assert_eq!(sim.players[0].m_dwDalant, 500);
        assert!(say(&mut sim, 0, 20, &trade).is_empty());

        // Race chat needs the race leader; a plain player cannot fake a system line.
        assert!(say(&mut sim, 0, 6, &hi).is_empty());
        assert!(say(&mut sim, 0, 17, &hi).is_empty());
        assert!(say(&mut sim, 0, 1, &trade).is_empty());
        let race = usize::from(sim.players[0].race_index());
        sim.m_Patriarch.m_Council[race][0] =
            Some(crate::patriarch::Councillor { m_dwSerial: 100, ..Default::default() });
        assert_eq!(say(&mut sim, 0, 6, &hi), vec![(vec![0, 1], 11, 4)]);
    }

    #[test]
    fn guild_chat_reaches_the_guild_or_one_member() {
        let mut sim = world();
        let all = [0xFF, 0xFF, 0xFF, 0xFF, 3, b'h', b'i', 0];
        assert_eq!(say(&mut sim, 0, 99, &all), vec![(vec![0], 100, 0xCA)]);
        sim.players[0].m_dwGuildSerial = 7;
        sim.players[1].m_dwGuildSerial = 7;
        assert_eq!(say(&mut sim, 0, 99, &all), vec![(vec![0, 1], 11, 7)]);
    }

    #[test]
    fn party_chat_works_for_every_member() {
        let mut sim = world();
        let hi = [3u8, b'h', b'i', 0];
        assert!(say(&mut sim, 1, 5, &[&hi[..], &[0; 253]].concat()).is_empty());
        sim.parties[0].m_members = vec![0, 1];
        sim.players[0].m_wPartyIndex = Some(0);
        sim.players[1].m_wPartyIndex = Some(0);
        let heard = say(&mut sim, 1, 5, &[&hi[..], &[0; 253]].concat());
        assert_eq!(heard, vec![(vec![0, 1], 10, 3)]);
    }

    #[test]
    fn whisper_to_several_players_names_the_failures() {
        let mut sim = world();
        let mut body = vec![3u8];
        for name in ["Voice1", "Voice2", "Nobody"] {
            body.push(name.len() as u8);
            body.extend_from_slice(name.as_bytes());
        }
        body.extend_from_slice(&[3, b'h', b'i', 0]);
        let req = [&(body.len() as u16).to_le_bytes()[..], &body].concat();
        let sent = say(&mut sim, 0, 101, &req);
        let shape: Vec<_> = sent.iter().map(|s| (s.0[0], s.1)).collect();
        assert_eq!(shape, vec![(0, 103), (0, 103), (1, 102), (0, 102)]);
    }
}
