//! Milestone 3 (`M3`) Multi-Channel Chat (`[2, x]`, `CPlayer::pc_ChatCircleRequest` @ `0x140060850`,
//! `CPlayer::pc_ChatFarRequest` @ `0x140061130`, `CPlayer::SendData_ChatTrans` @ `0x1400A03B0`)
//! and GM Cheat Command Engine (`ProcessCheatCommand` @ `0x14020DB80`, `CPlayer::dev_*`).
//!
//! Permanently neutralizes the hardcoded CCR `"ccrvmfhrmfoatkfkaemf"` whisper crash backdoor
//! present in native `ZoneServer_Regular_1_0_x64 (Default).exe` (`.c:76971-76975`).

use zs_protocol::chat_wire::{
    is_whisper_layout, _chat_circle_request_clzo, _chat_far_failure_zocl, _chat_far_request_clzo,
    _chat_message_receipt_udp, _chat_trade_request_clzo, _trans_gm_msg_inform_zocl,
    _whisper_block_report_clzo,
};
use zs_protocol::move_wire::{_exchange_money_result_zocl, _level_up_zocl, _recover_zocl};
use zs_protocol::MAX_PLAYER;
use zs_world::PlayerBitset;

use crate::{CMainThread, CPlayer, ClientGateCommand};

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
            6 | 8 => {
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
                if let Ok(req) = _chat_circle_request_clzo::decode_with_sub(sub_opcode, payload) {
                    // M6 links CGuild roster; in M3 echoes back cleanly to sender if not chat-locked.
                    if !self.users[idx].m_bChatLock {
                        let p = &self.players[idx];
                        self.SendData_ChatTrans(
                            slot,
                            CHAT_TYPE_GUILD,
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

    /// Native: `ProcessCheatCommand` @ `0x14020DB80` (`.c:278434-278556`).
    /// Validates GM authority (`m_byUserDgr >= 1`), rejects nested `%`, executes native `CPlayer::dev_*`
    /// commands, and replies `"<cmd> >> OK"` / `"FAIL(grammar or logic)"` / `"ERROR (authority)"` / `"ERROR (command)"`.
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

        let mut parts = cmd_str.split_whitespace();
        let verb = parts.next().unwrap_or_default().to_ascii_lowercase();
        let known = matches!(
            verb.as_str(),
            "lv" | "level"
                | "dalant"
                | "gold"
                | "full"
                | "fullpoint"
                | "neverdie"
                | "move"
                | "goto"
                | "recall"
                | "kick"
                | "notice"
                | "pos"
                | "where"
                | "item"
                | "loot"
                | "100succ"
        );
        if !known {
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
        }

        if self.users[idx].m_byUserDgr == 0 {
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

        let args: Vec<&str> = parts.collect();
        let ok = self.execute_gm_cheat_verb(slot, &verb, &args, gate_out);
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
                let p = &mut self.players[idx];
                p.m_dwHP = p.m_dwMaxHP;
                p.m_dwFP = p.m_dwMaxFP;
                p.m_dwSP = p.m_dwMaxSP;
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
                gate_out.push(ClientGateCommand::CloseSlot {
                    slot: t_slot as u16,
                });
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
            _ => false,
        }
    }
}
