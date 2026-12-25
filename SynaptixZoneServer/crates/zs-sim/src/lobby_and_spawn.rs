//! Milestone 2 (`M2`) Lobby Character CRUD (`[1, 6..21]`), Fireguard/UILock (`[13, 126..135]`),
//! 10-Packet Field Download Burst (`[3, x]`), and Initial World Spawn + AOI Visibility
//! (`pc_NewPosStart` @ `0x14008A920`, `[3, 36]`, `[4, 9]`, `[3, 30..33]`, `[3, 22]`, `[3, 41..42]`).
//!
//! Verified 1:1 against `ZoneServer_Regular_1_0_x64 (Default).exe` (`zoneserver_index.sqlite`)
//! and Track 7 `SynaptixClient` (`AoP415Adapter`).

use zs_auth_link::{
    acct_sub, encode_uilock_refresh_request_wrac, encode_uilock_write_request_wrac,
    AccountLineOutbound, _enter_lobby_report_wrac, _logout_account_request_wrac,
    _select_avator_report_wrac,
};
use zs_db::{current_unix_u32, DqsCompletion, DqsRequest};
use zs_protocol::chipwar_wire::{
    _cutting_complete_request_clzo, _enable_nuclear_control_request_clzo,
    _mine_start_request_clzo, _ore_cutting_request_clzo, _ore_into_bag_request_clzo,
    _pt_request_change_tax_rate_clzo, _pt_request_vote_clzo, _select_nuclear_pos_request_clzo,
};
use zs_protocol::combat_wire::{
    _attack_force_request_clzo, _attack_gen_request_clzo, _attack_siege_request_clzo,
    _attack_skill_request_clzo, _class_skill_request_clzo, _force_request_clzo,
    _player_revival_request_clzo,
};
use zs_protocol::economy_social_wire::{
    _a_trade_clear_item_request_clzo, _a_trade_reg_item_request_clzo, _d_trade_add_request_clzo,
    _d_trade_answer_request_clzo, _d_trade_ask_request_clzo, _d_trade_bet_request_clzo,
    _d_trade_del_request_clzo, _d_trade_ok_request_clzo, _post_request_clzo,
    _post_serial_request_clzo, _unmannedtrader_buy_item_request_clzo,
    _unmannedtrader_search_list_request_clzo,
};
use zs_protocol::quest_wire::{
    _npc_quest_request_clzo, _quest_give_up_request_clzo, _quest_select_reward_repart_clzo,
};
use zs_protocol::social_wire::{
    _alter_party_loot_share_request_clzo, _guild_battle_goal_request_clzo,
    _guild_battle_suggest_request_clzo, _guild_establish_request_clzo,
    _guild_join_accept_request_clzo, _guild_join_apply_request_clzo, _guild_manage_request_clzo,
    _guild_push_money_request_clzo, _guildroom_enter_request_clzo, _guildroom_rent_request_clzo,
    _party_join_invitation_answer_clzo, _party_join_invitation_clzo,
    _party_leave_compulsion_request_clzo, _party_lock_request_clzo,
    _party_succession_request_clzo,
};
use zs_protocol::frame::RfFrame;
use zs_protocol::stat_uncap::_effect_cancel_request_zocl;
use zs_protocol::gate_wire::{
    _REGED_AVATOR_DB, _add_char_request_zone, _add_char_result_zone,
    _base_download_result_zocl, _base_download_result_zocl_list_embellish,
    _base_download_result_zocl_list_equip, _billing_inform_zocl, _del_char_request_zone,
    _del_char_result_zone, _enter_world_request_zone, _moveout_user_request_zone,
    _moveout_user_result_zone, _new_pos_start_request_clzo, _new_pos_start_result_zocl,
    _not_arranged_char_inform_zocl, _reged_char_result_zone,
    _reged_char_result_zone_LOCK_TYPE, _sel_char_request_zone, _sel_char_result_zone,
    _uilock_find_pw_request_clzo, _uilock_find_pw_result_zocl, _uilock_inform_request_zocl,
    _uilock_init_request_clzo, _uilock_update_info_request_clzo,
    _uilock_update_info_result_zocl, _uilock_user_certify_request_clzo,
    _uilock_user_certify_result_zocl,
};
use zs_protocol::init_wire::{
    float_to_short3, _STAT_DB_BASE, _animus_download_result_zocl, _cum_download_result_zocl,
    _exit_world_result_zocl, _force_download_result_zocl, _inven_download_result_zocl,
    _linkboard_download_result_zocl, _map_env_code_inform_zocl, _other_new_view_zocl,
    _other_shape_all_zocl, _other_shape_all_zocl_model, _other_shape_failure_zocl,
    _other_shape_part_zocl, _other_shape_request_clzo, _personal_automine_download_zocl,
    _player_destroy_zocl, _player_fixpositon_zocl, _player_macro_result_zocl,
    _quest_download_result_zocl, _quest_history_download_result_zocl,
    _unit_download_result_zocl,
};
use zs_protocol::item_wire::{
    _add_bag_request_clzo, _alter_item_slot_request_clzo, _buy_store_request_clzo,
    _downgrade_item_request_clzo, _embellish_request_clzo, _equip_part_request_clzo,
    _exchange_dalant_for_gold_request_clzo, _exchange_gold_for_dalant_request_clzo,
    _itembox_take_request_clzo, _off_part_request_clzo, _request_csi_buy_clzo,
    _res_division_request_clzo, _res_separation_request_clzo, _sell_store_request_clzo,
    _throw_storage_request_clzo, _trunk_download_request_clzo, _trunk_est_request_clzo,
    _trunk_io_merge_request_clzo, _trunk_io_money_request_clzo, _trunk_io_move_request_clzo,
    _trunk_io_swap_request_clzo, _upgrade_item_request_clzo, _use_potion_request_clzo,
};
use zs_protocol::summon_wire::{
    ANIMUS_DESTROY_RETURN, _animus_command_request_clzo, _animus_recall_request_clzo,
    _animus_target_request_clzo, _attack_unit_request_clzo, _back_tower_request_clzo,
    _back_trap_request_clzo, _make_tower_request_clzo, _make_trap_request_clzo,
    _unit_bullet_fill_request_clzo, _unit_bullet_replace_request_clzo,
    _unit_delivery_request_clzo, _unit_frame_buy_request_clzo, _unit_frame_repair_request_clzo,
    _unit_leave_request_clzo, _unit_pack_fill_request_clzo, _unit_part_tuning_request_clzo,
    _unit_sell_request_clzo,
};
use zs_protocol::MAX_PLAYER;
use crate::upgrade_and_loot::GetItemUpgedLv;
use zs_world::{CMapOperation, PlayerBitset};

use crate::{CMainThread, ClientGateCommand};

/// Native error codes verified in `CUserDB::Insert_Char_Request` (`0x1400C9F60`),
/// `CUserDB::Delete_Char_Request` (`0x1400CA4C0`), and `CNetworkEX::SelCharRequest` (`0x1401668A0`).
pub const RET_ERR_INVALID_SLOT: u8 = 9;
pub const RET_ERR_SLOT_STATE: u8 = 10;
pub const RET_ERR_DB_WAIT: u8 = 11;
pub const RET_ERR_INVALID_CHAR_NAME: u8 = 47; // 0x2F
pub const RET_ERR_MOVE_CHARACTER_LOCKED: u8 = 74;
pub const RET_ERR_TOURNAMENT_LOCKED: u8 = 76;

/// Validates character name rules from `CUserDB::Insert_Char_Request` @ `0x1400C9F60` (`.c:124854-124912`):
/// rejects empty/`>16B` names, whitespace, quotes, wildcards, SQL control symbols, and `"GM"` prefix for non-GMs.
pub fn is_valid_avator_name(name: &str, user_dgr: u8) -> bool {
    let bytes = name.as_bytes();
    if bytes.is_empty() || bytes.len() > 16 {
        return false;
    }
    if bytes.iter().any(|&b| {
        b <= 0x20
            || b == 0x7F
            || matches!(
                b,
                b'\'' | b'"' | b'*' | b'%' | b';' | b'\\' | b'/' | b',' | b'`'
            )
    }) {
        return false;
    }
    if name.contains("--") {
        return false;
    }
    if user_dgr == 0 && bytes.len() >= 2 && bytes[0..2].eq_ignore_ascii_case(b"GM") {
        return false;
    }
    true
}

fn is_valid_fallback_starter_class(race_code: u8, class_code: &str) -> bool {
    match race_code {
        0 => matches!(class_code, "BWB0" | "BRB0" | "BFB0" | "BSB0"),
        1 => matches!(class_code, "CWB0" | "CRB0" | "CFB0" | "CSB0"),
        2 => matches!(class_code, "AWB0" | "ARB0" | "ASB0"),
        _ => false,
    }
}

impl CMainThread {
    /// Removes an active `CPlayer` from its `CMapData` sparse sector cell and broadcasts
    /// `[3, 22]` `_player_destroy_zocl` (`7B`) to surrounding AOI peers (`CPlayer::OutOfMap` / `SendMsg_Destroy` @ `0x140099110`).
    pub fn remove_player_from_map_aoi(
        &mut self,
        slot: u16,
        by_state: u8,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bMapIn {
            return;
        }
        let map_idx = usize::from(self.players[idx].m_wMapIndex);
        let serial = self.players[idx].m_dwAvatorSerial;
        let pos = self.players[idx].m_fCurPos;
        let old_flat = self.players[idx].m_curSectorFlat.take();
        self.players[idx].m_bMapIn = false;

        let Some(map) = self.maps.get_mut(map_idx) else {
            return;
        };
        if let Some(flat) = old_flat {
            map.remove_player_from_sector(flat, slot);
        }
        if let Some((sx, sy, _)) = map.GetSectorIndex(pos[0], pos[2]) {
            let mut aoi = map.gather_aoi_players(sx, sy);
            aoi.remove(slot);
            if aoi.count() > 0 {
                gate_out.push(ClientGateCommand::CircleReport {
                    recipients: aoi,
                    except_slot: Some(slot),
                    frame: _player_destroy_zocl {
                        wIndex: slot,
                        dwSerial: serial,
                        byState: by_state,
                    }
                    .encode(),
                });
            }
        }
    }

    /// Native: `CMainThread::ClientExit` / socket teardown (`CUserDB::Exit_Account_Request` @ `0x1400C9460`).
    pub fn handle_client_disconnect(
        &mut self,
        slot: u16,
        gate_out: &mut Vec<ClientGateCommand>,
        auth_out: &mut Vec<AccountLineOutbound>,
        dqs_out: &mut Vec<DqsRequest>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.users[idx].m_bActive {
            return;
        }

        // M9 anti-dupe rollback on disconnect: unlock staged trade items & leave party before DB save
        self.pc_DTradeCancleRequest(slot, gate_out);
        self.pc_PartyLeaveSelfRequest(slot, true, gate_out);
        self.despawn_animus(slot, ANIMUS_DESTROY_RETURN, gate_out);
        self.despawn_parking_unit(slot, 1, gate_out);
        self.remove_player_from_map_aoi(slot, 0, gate_out);

        if self.players[idx].m_bLoad {
            let rec = self.players[idx]
                .to_character_record(self.users[idx].m_dwAccountSerial, &self.users[idx].m_szAccountID);
            dqs_out.push(DqsRequest::SaveAvatorLogout {
                id_world: self.users[idx].m_idWorld,
                account_serial: self.users[idx].m_dwAccountSerial,
                return_to_lobby: false,
                record: Box::new(rec),
            });
            self.players[idx].Reset();
        }

        let gid = self.users[idx].m_gidGlobal;
        self.users[idx].ParamInit();
        auth_out.push(AccountLineOutbound::SendFrame(
            _logout_account_request_wrac { gidGlobal: gid }.encode(),
        ));
    }

    /// Drains async PostgreSQL 17 DQS completions (`CMainThread::DQSCompleteProcess` @ `0x140186A80`).
    pub fn DQSCompleteProcess(
        &mut self,
        done: DqsCompletion,
        gate_out: &mut Vec<ClientGateCommand>,
        auth_out: &mut Vec<AccountLineOutbound>,
    ) {
        match done {
            DqsCompletion::RegedAvatorsLoaded {
                id_world,
                account_serial,
                ret_code,
                characters,
            } => {
                let idx = usize::from(id_world.wIndex);
                if idx >= MAX_PLAYER {
                    return;
                }
                let user = &mut self.users[idx];
                if !user.m_bActive
                    || user.m_idWorld != id_world
                    || user.m_dwAccountSerial != account_serial
                {
                    return;
                }
                user.m_bDBWait = false;
                user.m_RegedList = Default::default();
                let mut count = 0u8;
                let mut lock_types = [_reged_char_result_zone_LOCK_TYPE::LT_NONE as i32; 3];

                if ret_code == 0 {
                    user.m_bRegedLoaded = true;
                    for av in characters {
                        let s = usize::from(av.m_bySlotIndex);
                        if s < 3 && user.m_RegedList[s].m_bySlotIndex == 0xFF {
                            if user
                                .m_dwTournamentCharacterSerialList
                                .contains(&av.m_dwRecordNum)
                                && av.m_dwRecordNum != 0
                            {
                                lock_types[s] =
                                    _reged_char_result_zone_LOCK_TYPE::LT_TOURNAMENT_CHARACTER
                                        as i32;
                            } else if user
                                .m_dwRequestMoveCharacterSerialList
                                .contains(&av.m_dwRecordNum)
                                && av.m_dwRecordNum != 0
                            {
                                lock_types[s] =
                                    _reged_char_result_zone_LOCK_TYPE::LT_REQUEST_MOVE_CHARACTER
                                        as i32;
                            }
                            user.m_RegedList[s] = av;
                            count = count.saturating_add(1);
                        }
                    }
                }

                let slot = id_world.wIndex;
                gate_out.push(ClientGateCommand::SendFrame {
                    slot,
                    frame: _reged_char_result_zone {
                        byRetCode: ret_code,
                        byCharNum: count,
                        iLockType: lock_types,
                        RegedList: user.m_RegedList.clone(),
                    }
                    .encode(),
                });

                if ret_code == 0 {
                    gate_out.push(ClientGateCommand::SendFrame {
                        slot,
                        frame: _not_arranged_char_inform_zocl::default().encode(),
                    });
                    gate_out.push(ClientGateCommand::SendFrame {
                        slot,
                        frame: _uilock_inform_request_zocl {
                            byInformType: user.m_byUILock,
                            byFailCount: user.m_byUILock_failcnt,
                            byHintIndex: user.m_byUILock_HintIndex,
                            byFindPassFailCount: user.m_byUILock_FindPassFailCount,
                        }
                        .encode(),
                    });
                }
            }
            DqsCompletion::AvatorInserted {
                id_world,
                account_serial,
                ret_code,
                character,
            } => {
                let idx = usize::from(id_world.wIndex);
                if idx >= MAX_PLAYER {
                    return;
                }
                let user = &mut self.users[idx];
                if !user.m_bActive
                    || user.m_idWorld != id_world
                    || user.m_dwAccountSerial != account_serial
                {
                    return;
                }
                user.m_bDBWait = false;
                let mut added_slot = 0xFFu8;
                if ret_code == 0 {
                    if let Some(av) = character {
                        let s = usize::from(av.m_bySlotIndex);
                        if s < 3 {
                            added_slot = av.m_bySlotIndex;
                            user.m_RegedList[s] = av;
                        }
                    }
                }
                gate_out.push(ClientGateCommand::SendFrame {
                    slot: id_world.wIndex,
                    frame: _add_char_result_zone {
                        byRetCode: ret_code,
                        byAddSlotIndex: added_slot,
                    }
                    .encode(),
                });
            }
            DqsCompletion::AvatorDeleted {
                id_world,
                account_serial,
                ret_code,
                slot_index,
            } => {
                let idx = usize::from(id_world.wIndex);
                if idx >= MAX_PLAYER {
                    return;
                }
                let user = &mut self.users[idx];
                if !user.m_bActive
                    || user.m_idWorld != id_world
                    || user.m_dwAccountSerial != account_serial
                {
                    return;
                }
                user.m_bDBWait = false;
                if ret_code == 0 && usize::from(slot_index) < 3 {
                    user.m_RegedList[usize::from(slot_index)] = _REGED_AVATOR_DB::default();
                }
                gate_out.push(ClientGateCommand::SendFrame {
                    slot: id_world.wIndex,
                    frame: _del_char_result_zone {
                        byRetCode: ret_code,
                        bySlotIndex: slot_index,
                    }
                    .encode(),
                });
            }
            DqsCompletion::AvatorLoaded {
                id_world,
                account_serial,
                ret_code,
                slot_index,
                character,
            } => {
                let idx = usize::from(id_world.wIndex);
                if idx >= MAX_PLAYER {
                    return;
                }
                if !self.users[idx].m_bActive
                    || self.users[idx].m_idWorld != id_world
                    || self.users[idx].m_dwAccountSerial != account_serial
                {
                    return;
                }
                self.users[idx].m_bDBWait = false;
                let slot = id_world.wIndex;

                let (0, Some(rec)) = (ret_code, character) else {
                    gate_out.push(ClientGateCommand::SendFrame {
                        slot,
                        frame: _sel_char_result_zone {
                            byRetCode: if ret_code == 0 { 24 } else { ret_code },
                            bySlotIndex: slot_index,
                            dwWorldSerial: 0,
                            dwDalant: 0,
                            dwGold: 0,
                        }
                        .encode(),
                    });
                    return;
                };

                self.players[idx].Load(&rec, self.data_tables.as_deref(), &self.maps);
                let gid = self.users[idx].m_gidGlobal;
                let char_name = self.players[idx].m_wszAvatorName.clone();
                let avator_serial = self.players[idx].m_dwAvatorSerial;
                let level = self.players[idx].m_byLevel;
                let map_code = (self.players[idx].m_wMapIndex & 0xFF) as u8;
                let dalant = self.players[idx].m_dwDalant;
                let gold = self.players[idx].m_dwGold;

                auth_out.push(AccountLineOutbound::SendFrame(
                    _select_avator_report_wrac {
                        gidGlobal: gid,
                        wszCharName: char_name,
                        dwAvatorSerial: avator_serial,
                        byLevel: level,
                    }
                    .encode(),
                ));

                gate_out.push(ClientGateCommand::SendFrame {
                    slot,
                    frame: _map_env_code_inform_zocl {
                        byMapCode: map_code,
                        dwEnvCode: 0,
                        long_time: 0,
                    }
                    .encode(),
                });

                gate_out.push(ClientGateCommand::SendFrame {
                    slot,
                    frame: _sel_char_result_zone {
                        byRetCode: 0,
                        bySlotIndex: slot_index,
                        dwWorldSerial: avator_serial,
                        dwDalant: dalant,
                        dwGold: gold,
                    }
                    .encode(),
                });
            }
            DqsCompletion::AvatorLogoutSaved {
                id_world,
                account_serial,
                ret_code,
                return_to_lobby,
            } => {
                if !return_to_lobby {
                    return;
                }
                let idx = usize::from(id_world.wIndex);
                if idx >= MAX_PLAYER {
                    return;
                }
                let user = &mut self.users[idx];
                if !user.m_bActive
                    || user.m_idWorld != id_world
                    || user.m_dwAccountSerial != account_serial
                {
                    return;
                }
                user.m_bDBWait = false;
                user.m_bRegedLoaded = false;

                auth_out.push(AccountLineOutbound::SendFrame(
                    _enter_lobby_report_wrac {
                        gidGlobal: user.m_gidGlobal,
                    }
                    .encode(),
                ));

                gate_out.push(ClientGateCommand::SendFrame {
                    slot: id_world.wIndex,
                    frame: _moveout_user_result_zone {
                        byRetCode: ret_code,
                        dwIP: self.cfg.gate_public_ipv4,
                        wPort: self.cfg.gate_public_port,
                        dwZoneMasterKey: 0,
                    }
                    .encode(),
                });
            }
            DqsCompletion::CashBalanceResult { .. } => {}
            DqsCompletion::CashPurchaseCompleted { account_serial, request_id, result, .. } => {
                if let Some(pos) = self
                    .m_PendingCashOrders
                    .iter()
                    .position(|o| o.request_id == request_id && o.account_serial == account_serial)
                {
                    let order = self.m_PendingCashOrders.remove(pos);
                    self.complete_cash_shop_purchase(order, result, gate_out);
                }
            }
            DqsCompletion::AccountTrunkLoaded {
                id_world,
                account_serial,
                ret_code,
                trunk,
            } => {
                let idx = usize::from(id_world.wIndex);
                if ret_code == zs_db::DB_RET_OK && idx < MAX_PLAYER {
                    let user = &self.users[idx];
                    if user.m_bActive
                        && user.m_idWorld == id_world
                        && user.m_dwAccountSerial == account_serial
                    {
                        if let Some(rec) = trunk {
                            self.players[idx].apply_persisted_trunk(&rec);
                        }
                    }
                }
            }
            DqsCompletion::AccountTrunkSaved { .. } => {}
        }
    }

    /// Top-level `:27780` Game Gate packet router (`CNetworkEX::ClientLineAnalysis` @ `0x14016EE90`).
    pub fn ClientLineAnalysis(
        &mut self,
        slot: u16,
        peer_ipv4: [u8; 4],
        frame: &RfFrame,
        gate_out: &mut Vec<ClientGateCommand>,
        auth_out: &mut Vec<AccountLineOutbound>,
        dqs_out: &mut Vec<DqsRequest>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER {
            return;
        }

        if (frame.type0, frame.type1) == (1, 1) {
            if let Ok(req) = _enter_world_request_zone::decode(&frame.payload) {
                self.handle_enter_world_request(slot, peer_ipv4, &req, gate_out, auth_out);
            } else {
                gate_out.push(ClientGateCommand::CloseSlot { slot });
            }
            return;
        }

        if frame.type0 == 98 && !self.cfg.require_hackshield_handshake {
            return;
        }

        if !self.users[idx].m_bActive {
            gate_out.push(ClientGateCommand::CloseSlot { slot });
            return;
        }

        match (frame.type0, frame.type1) {
            (1, 6) => self.handle_move_lobby_request(slot, &frame.payload, gate_out, dqs_out),
            (1, 8) => self.handle_reged_char_request(slot, dqs_out),
            (1, 10) => self.handle_add_char_request(slot, &frame.payload, gate_out, dqs_out),
            (1, 12) => self.handle_del_char_request(slot, &frame.payload, gate_out, dqs_out),
            (1, 14) => self.handle_sel_char_request(slot, &frame.payload, gate_out, dqs_out),
            (2, sub) => self.dispatch_chat_packet(slot, sub, &frame.payload, gate_out),
            (13, 30) => self.handle_whisper_block_report(slot, &frame.payload),
            (13, 126) => self.handle_uilock_init_request(slot, &frame.payload, gate_out, auth_out),
            (13, 128) => {
                self.handle_uilock_certify_request(slot, &frame.payload, gate_out, auth_out)
            }
            (13, 130) => {
                self.handle_uilock_update_request(slot, &frame.payload, gate_out, auth_out)
            }
            (13, 133) => self.handle_uilock_find_pw_request(slot, &frame.payload, gate_out),
            (3, 1) => self.pc_NewPosStart(slot, &frame.payload, gate_out),
            (3, 3) => self.SendMsg_BaseDownloadResult(slot, gate_out),
            (3, 5) => self.SendMsg_InvenDownloadResult(slot, gate_out),
            (3, 7) => self.SendMsg_CumDownloadResult(slot, gate_out),
            (3, 9) => self.SendMsg_ForceDownloadResult(slot, gate_out),
            (3, 11) => self.SendMsg_QuestDownloadResult(slot, gate_out),
            (3, 13) => self.SendMsg_SpecialDownloadResult(slot, gate_out),
            (3, 30) => self.handle_other_shape_request(slot, &frame.payload, gate_out),
            (3, 37) => {
                if _player_revival_request_clzo::decode(&frame.payload).is_ok() {
                    self.pc_Revival(slot, gate_out);
                }
            }
            (3, 41) => self.handle_exit_world_request(slot, gate_out),
            (3, 46) => self.SendMsg_LinkBoardDownloadResult(slot, gate_out),
            (3, 49) => self.SendMsg_MacroRequest(slot, gate_out),
            (3, 54) => self.SendMsg_AMPInvenDownloadResult(slot, gate_out),
            (4, 1) => self.NextPoint(slot, &frame.payload, gate_out),
            (4, 2) => self.RealMovPosRequest(slot, &frame.payload, gate_out),
            (4, 19) => self.Stop(slot, &frame.payload, gate_out),
            (4, 26) => self.GotoBasePortalRequest(slot, &frame.payload, gate_out),
            (4, 28) => self.GotoAvatorRequest(slot, &frame.payload, gate_out),
            (4, 31) => self.MoveTypeChangeRequeset(slot, &frame.payload, gate_out),
            (5, 1) => {
                if let Ok(req) = _attack_gen_request_clzo::decode(&frame.payload) {
                    self.pc_PlayAttack_Gen(slot, &req, gate_out);
                }
            }
            (5, 2) => {
                if let Ok(req) = _attack_skill_request_clzo::decode(&frame.payload) {
                    self.pc_PlayAttack_Skill(slot, &req, gate_out);
                }
            }
            (5, 3) => {
                if let Ok(req) = _attack_force_request_clzo::decode(&frame.payload) {
                    self.pc_PlayAttack_Force(slot, &req, gate_out);
                }
            }
            (5, 4) => {
                if let Ok(req) = _attack_unit_request_clzo::decode(&frame.payload) {
                    self.pc_PlayAttack_Unit(slot, &req, gate_out);
                }
            }
            (5, 55) => {
                if let Ok(req) = _attack_siege_request_clzo::decode(&frame.payload) {
                    self.pc_PlayAttack_Siege(slot, &req, gate_out);
                }
            }
            (6, 1) => {
                if let Ok(req) = _force_request_clzo::decode(&frame.payload) {
                    self.pc_ForceRequest(slot, &req, current_unix_u32(), gate_out);
                }
            }
            (6, 4) => {
                if let Ok(req) = _class_skill_request_clzo::decode(4, &frame.payload) {
                    self.pc_SkillRequest(slot, 0, &req, current_unix_u32(), gate_out);
                }
            }
            (6, 7) => {
                if let Ok(req) = _class_skill_request_clzo::decode(7, &frame.payload) {
                    self.pc_SkillRequest(slot, 2, &req, current_unix_u32(), gate_out);
                }
            }
            (17, 18) => {
                if let Ok(req) = _make_tower_request_clzo::decode(&frame.payload) {
                    self.pc_MakeTowerRequest(slot, &req, gate_out);
                }
            }
            (17, 20) => {
                if let Ok(req) = _back_tower_request_clzo::decode(&frame.payload) {
                    self.pc_BackTowerRequest(slot, &req, gate_out);
                }
            }
            (17, 27) => {
                if let Ok(req) = _make_trap_request_clzo::decode(&frame.payload) {
                    self.pc_MakeTrapRequest(slot, &req, gate_out);
                }
            }
            (17, 38) => {
                if let Ok(req) = _back_trap_request_clzo::decode(&frame.payload) {
                    self.pc_BackTrapRequest(slot, &req, gate_out);
                }
            }
            (17, 110) => {
                if let Ok(req) = _effect_cancel_request_zocl::decode(&frame.payload) {
                    self.pc_EffectCancelRequest(slot, &req, gate_out);
                }
            }
            (22, 1) => {
                if let Ok(req) = _animus_recall_request_clzo::decode(&frame.payload) {
                    self.pc_AnimusRecallRequest(slot, &req, gate_out);
                }
            }
            (22, 3) => self.pc_AnimusReturnRequest(slot, gate_out),
            (22, 5) => {
                if let Ok(req) = _animus_command_request_clzo::decode(&frame.payload) {
                    self.pc_AnimusCommandRequest(slot, &req, gate_out);
                }
            }
            (22, 7) => {
                if let Ok(req) = _animus_target_request_clzo::decode(&frame.payload) {
                    self.pc_AnimusTargetRequest(slot, &req, gate_out);
                }
            }
            (23, 1) => {
                if let Ok(req) = _unit_frame_buy_request_clzo::decode(&frame.payload) {
                    self.pc_UnitFrameBuyRequest(slot, &req, gate_out);
                }
            }
            (23, 3) => {
                if let Ok(req) = _unit_sell_request_clzo::decode(&frame.payload) {
                    self.pc_UnitSellRequest(slot, &req, gate_out);
                }
            }
            (23, 5) => {
                if let Ok(req) = _unit_part_tuning_request_clzo::decode(&frame.payload) {
                    self.pc_UnitPartTuningRequest(slot, &req, gate_out);
                }
            }
            (23, 7) => {
                if let Ok(req) = _unit_frame_repair_request_clzo::decode(&frame.payload) {
                    self.pc_UnitFrameRepairRequest(slot, &req, gate_out);
                }
            }
            (23, 9) => {
                if let Ok(req) = _unit_bullet_fill_request_clzo::decode(&frame.payload) {
                    self.pc_UnitBulletFillRequest(slot, &req, gate_out);
                }
            }
            (23, 11) => {
                if let Ok(req) = _unit_pack_fill_request_clzo::decode(&frame.payload) {
                    self.pc_UnitPackFillRequest(slot, &req, gate_out);
                }
            }
            (23, 13) => {
                if let Ok(req) = _unit_delivery_request_clzo::decode(&frame.payload) {
                    self.pc_UnitDeliveryRequest(slot, &req, gate_out);
                }
            }
            (23, 15) => self.pc_UnitReturnRequest(slot, gate_out),
            (23, 17) => self.pc_UnitTakeRequest(slot, gate_out),
            (23, 19) => {
                if let Ok(req) = _unit_leave_request_clzo::decode(&frame.payload) {
                    self.pc_UnitLeaveRequest(slot, &req, gate_out);
                }
            }
            (23, 23) => {
                if let Ok(req) = _unit_bullet_replace_request_clzo::decode(&frame.payload) {
                    self.pc_UnitBulletReplaceRequest(slot, &req, gate_out);
                }
            }
            (13, 117) => self.pc_RequestTaxRate(slot, gate_out),
            (13, 119) => {
                if let Ok(req) = _pt_request_change_tax_rate_clzo::decode(&frame.payload) {
                    self.pc_RequestChangeTaxRate(slot, &req, gate_out);
                }
            }
            (14, 1) => {
                if let Ok(req) = _mine_start_request_clzo::decode(&frame.payload) {
                    self.pc_MineStart(slot, &req, gate_out);
                }
            }
            (14, 3) => self.pc_MineCancle(slot, gate_out),
            (14, 9) => {
                if let Ok(req) = _ore_cutting_request_clzo::decode(&frame.payload) {
                    self.pc_OreCutting(slot, &req, gate_out);
                }
            }
            (14, 11) => {
                if let Ok(req) = _ore_into_bag_request_clzo::decode(&frame.payload) {
                    self.pc_OreIntoBag(slot, &req, gate_out);
                }
            }
            (14, 13) => {
                if let Ok(req) = _cutting_complete_request_clzo::decode(&frame.payload) {
                    self.pc_CuttingComplete(slot, &req);
                }
            }
            (56, 1) => self.pc_RequestCandidateList(slot, gate_out),
            (56, 4) => {
                if let Ok(req) = _pt_request_vote_clzo::decode(&frame.payload) {
                    self.pc_PatriarchVoteRequest(slot, &req, gate_out);
                }
            }
            (60, 1) => {
                if let Ok(req) = _enable_nuclear_control_request_clzo::decode(&frame.payload) {
                    self.Request_EnableNuclearControl(slot, &req, gate_out);
                }
            }
            (60, 2) => {
                if let Ok(req) = _select_nuclear_pos_request_clzo::decode(&frame.payload) {
                    self.Request_SelectDropPosition(slot, &req, gate_out);
                }
            }
            (251, 10) => {
                self.handle_atmosphere_sync_request(slot, &frame.payload, gate_out);
            }
            // M9 Party (Major 16)
            (16, 1) => {
                if let Ok(req) = _party_join_invitation_clzo::decode(&frame.payload) {
                    self.pc_PartyJoinInvitation(slot, &req, gate_out);
                }
            }
            (16, 3) => {
                if let Ok(req) = _party_join_invitation_answer_clzo::decode(&frame.payload) {
                    self.pc_PartyJoinInvitationAnswer(slot, &req, gate_out);
                }
            }
            (16, 9) => self.pc_PartyLeaveSelfRequest(slot, false, gate_out),
            (16, 11) => {
                if let Ok(req) = _party_leave_compulsion_request_clzo::decode(&frame.payload) {
                    self.pc_PartyLeaveCompulsionRequest(slot, &req, gate_out);
                }
            }
            (16, 13) => self.pc_PartyDisjointRequest(slot, gate_out),
            (16, 15) => {
                if let Ok(req) = _party_succession_request_clzo::decode(&frame.payload) {
                    self.pc_PartySuccessionRequest(slot, &req, gate_out);
                }
            }
            (16, 17) => {
                if let Ok(req) = _party_lock_request_clzo::decode(&frame.payload) {
                    self.pc_PartyLockRequest(slot, &req, gate_out);
                }
            }
            (16, 28) => {
                if let Ok(req) = _alter_party_loot_share_request_clzo::decode(&frame.payload) {
                    self.pc_AlterPartyLootShareRequest(slot, &req, gate_out);
                }
            }
            // M9 P2P Direct Trade (Major 18)
            (18, 1) => {
                if let Ok(req) = _d_trade_ask_request_clzo::decode(&frame.payload) {
                    self.pc_DTradeAskRequest(slot, &req, gate_out);
                }
            }
            (18, 4) => {
                if let Ok(req) = _d_trade_answer_request_clzo::decode(&frame.payload) {
                    self.pc_DTradeAnswerRequest(slot, &req, gate_out);
                }
            }
            (18, 7) => self.pc_DTradeCancleRequest(slot, gate_out),
            (18, 10) => self.pc_DTradeLockRequest(slot, gate_out),
            (18, 13) => {
                if let Ok(req) = _d_trade_add_request_clzo::decode(&frame.payload) {
                    self.pc_DTradeAddRequest(slot, &req, gate_out);
                }
            }
            (18, 16) => {
                if let Ok(req) = _d_trade_del_request_clzo::decode(&frame.payload) {
                    self.pc_DTradeDelRequest(slot, &req, gate_out);
                }
            }
            (18, 19) => {
                if let Ok(req) = _d_trade_bet_request_clzo::decode(&frame.payload) {
                    self.pc_DTradeBetRequest(slot, &req, gate_out);
                }
            }
            (18, 22) => {
                if let Ok(req) = _d_trade_ok_request_clzo::decode(&frame.payload) {
                    self.pc_DTradeOKRequest(slot, &req, gate_out);
                }
            }
            // M9 Quests (Major 24)
            (24, 9) => {
                if let Ok(req) = _quest_select_reward_repart_clzo::decode(&frame.payload) {
                    self.pc_QuestSelectRewardReport(slot, &req, gate_out);
                }
            }
            (24, 17) => {
                if let Ok(req) = _npc_quest_request_clzo::decode(&frame.payload) {
                    self.pc_NPCQuestRequest(slot, &req, gate_out);
                }
            }
            (24, 49) => {
                if let Ok(req) = _quest_give_up_request_clzo::decode(&frame.payload) {
                    self.pc_QuestGiveupRequest(slot, &req, gate_out);
                }
            }
            // M9 Guild, GuildRoom & GuildBattle (Major 27)
            (27, 1) => {
                if let Ok(req) = _guild_establish_request_clzo::decode(&frame.payload) {
                    self.pc_GuildEstablishRequest(slot, &req, gate_out);
                }
            }
            (27, 6) => {
                if let Ok(req) = _guild_join_apply_request_clzo::decode(&frame.payload) {
                    self.pc_GuildJoinApplyRequest(slot, &req, gate_out);
                }
            }
            (27, 13) => {
                if let Ok(req) = _guild_join_accept_request_clzo::decode(&frame.payload) {
                    self.pc_GuildJoinAcceptRequest(slot, &req, gate_out);
                }
            }
            (27, 16) => self.pc_GuildSelfLeaveRequest(slot, gate_out),
            (27, 35) => {
                if let Ok(req) = _guild_push_money_request_clzo::decode(&frame.payload) {
                    self.pc_GuildPushMoneyRequest(slot, &req, gate_out);
                }
            }
            (27, 56) => {
                if let Ok(req) = _guild_battle_suggest_request_clzo::decode(&frame.payload) {
                    self.pc_GuildBattleSuggestRequest(slot, &req, gate_out);
                }
            }
            (27, 62) => self.pc_GuildBattleCurrentInfoRequest(slot, gate_out),
            (27, 73) => {
                if let Ok(req) = _guild_battle_goal_request_clzo::decode(&frame.payload) {
                    self.pc_GuildBattleGoalRequest(slot, &req, gate_out);
                }
            }
            (27, 102) => {
                if let Ok(req) = _guildroom_rent_request_clzo::decode(&frame.payload) {
                    self.pc_GuildRoomRentRequest(slot, &req, gate_out);
                }
            }
            (27, 104) => {
                if let Ok(req) = _guildroom_enter_request_clzo::decode(&frame.payload) {
                    self.pc_GuildRoomEnterRequest(slot, &req, gate_out);
                }
            }
            (27, 106) => self.pc_GuildRoomOutRequest(slot, gate_out),
            (27, 123) => {
                if let Ok(req) = _guild_manage_request_clzo::decode(&frame.payload) {
                    self.pc_GuildManageRequest(slot, &req, gate_out);
                }
            }
            // M9 Unmanned Trader / Auction House (Major 30)
            (30, 3) => {
                if let Ok(req) = _a_trade_reg_item_request_clzo::decode(&frame.payload) {
                    self.pc_ATradeRegItemRequest(slot, &req, gate_out);
                }
            }
            (30, 11) => {
                if let Ok(req) = _a_trade_clear_item_request_clzo::decode(&frame.payload) {
                    self.pc_ATradeClearItemRequest(slot, &req, gate_out);
                }
            }
            (30, 30) => {
                if let Ok(req) = _unmannedtrader_buy_item_request_clzo::decode(&frame.payload) {
                    self.pc_ATradeBuyItemRequest(slot, &req, gate_out);
                }
            }
            (30, 32) => {
                if let Ok(req) = _unmannedtrader_search_list_request_clzo::decode(&frame.payload) {
                    self.pc_ATradeRegedListRequest(slot, &req, gate_out);
                }
            }
            // M9 Post / Mail (Major 58)
            (58, 1) => {
                if let Ok(req) = _post_request_clzo::decode(&frame.payload) {
                    self.pc_PostSendRequest(slot, &req, gate_out);
                }
            }
            (58, 3) => self.pc_PostListRequest(slot, gate_out),
            (58, 5) => {
                if let Ok(req) = _post_serial_request_clzo::decode(&frame.payload) {
                    self.pc_PostContentRequest(slot, &req, gate_out);
                }
            }
            (58, 9) => {
                if let Ok(req) = _post_serial_request_clzo::decode(&frame.payload) {
                    self.pc_PostItemGoldRequest(slot, &req, gate_out);
                }
            }
            (58, 11) => {
                if let Ok(req) = _post_serial_request_clzo::decode(&frame.payload) {
                    self.pc_PostDeleteRequest(slot, &req, gate_out);
                }
            }
            (7, 2) => {
                if let Ok(req) = _itembox_take_request_clzo::decode(&frame.payload) {
                    self.pc_TakeGroundingItem(slot, req, gate_out);
                }
            }
            (7, 5) => {
                if let Ok(req) = _throw_storage_request_clzo::decode(&frame.payload) {
                    self.pc_ThrowStorageItem(slot, req.Item, gate_out);
                }
            }
            (7, 7) => {
                if let Ok(req) = _use_potion_request_clzo::decode(&frame.payload) {
                    self.pc_UsePotionItem(slot, req, gate_out);
                }
            }
            (7, 9) => {
                if let Ok(req) = _equip_part_request_clzo::decode(&frame.payload) {
                    self.pc_EquipPart(slot, req.Item, gate_out);
                }
            }
            (7, 11) => {
                if let Ok(req) = _embellish_request_clzo::decode(&frame.payload) {
                    self.pc_EmbellishPart(slot, req, gate_out);
                }
            }
            (7, 13) => {
                if let Ok(req) = _off_part_request_clzo::decode(&frame.payload) {
                    self.pc_OffPart(slot, req.Item, gate_out);
                }
            }
            (7, 17) => {
                if let Ok(req) = _upgrade_item_request_clzo::decode(&frame.payload) {
                    self.pc_UpgradeItem(slot, &req, gate_out);
                }
            }
            (7, 19) => {
                if let Ok(req) = _downgrade_item_request_clzo::decode(&frame.payload) {
                    self.pc_DowngradeItem(slot, &req, gate_out);
                }
            }
            (7, 21) => {
                if let Ok(req) = _add_bag_request_clzo::decode(&frame.payload) {
                    self.pc_AddBag(slot, req.wBagItemSerial, gate_out);
                }
            }
            (8, 1) => self.MovePortalRequest(slot, &frame.payload, gate_out),
            (12, 1) => {
                if let Ok(req) = _buy_store_request_clzo::decode(&frame.payload) {
                    self.pc_BuyItemStore(slot, &req, gate_out);
                }
            }
            (12, 4) => {
                if let Ok(req) = _sell_store_request_clzo::decode(&frame.payload) {
                    self.pc_SellItemStore(slot, &req, gate_out);
                }
            }
            (12, 8) => self.pc_StoreListRequest(slot, gate_out),
            (12, 10) => {
                if let Ok(req) = _exchange_dalant_for_gold_request_clzo::decode(&frame.payload) {
                    self.pc_ExchangeDalantForGold(slot, req.dwDalant, gate_out);
                }
            }
            (12, 11) => {
                if let Ok(req) = _exchange_gold_for_dalant_request_clzo::decode(&frame.payload) {
                    self.pc_ExchangeGoldForDalant(slot, req.dwGold, gate_out);
                }
            }
            (13, 6) => {
                if let Ok(req) = _res_separation_request_clzo::decode(&frame.payload) {
                    self.pc_ResSeparation(slot, req, gate_out);
                }
            }
            (13, 8) => {
                if let Ok(req) = _res_division_request_clzo::decode(&frame.payload) {
                    self.pc_ResDivision(slot, req, gate_out);
                }
            }
            (13, 16) => {
                if let Ok(req) = _alter_item_slot_request_clzo::decode(&frame.payload) {
                    self.pc_AlterItemSlotRequest(slot, &req);
                }
            }
            (34, 1) => {
                if let Ok(req) = _trunk_est_request_clzo::decode(&frame.payload) {
                    self.pc_TrunkEstRequest(slot, &req, gate_out);
                }
            }
            (34, 3) => {
                if let Ok(req) = _trunk_download_request_clzo::decode(&frame.payload) {
                    self.pc_TrunkDownloadRequest(slot, &req, gate_out);
                }
            }
            (34, 7) => self.pc_TrunkExtendRequest(slot, gate_out),
            (34, 14) => {
                if let Ok(req) = _trunk_io_move_request_clzo::decode(&frame.payload) {
                    self.pc_TrunkIoMoveRequest(slot, &req, gate_out);
                }
            }
            (34, 15) => {
                if let Ok(req) = _trunk_io_swap_request_clzo::decode(&frame.payload) {
                    self.pc_TrunkIoSwapRequest(slot, &req, gate_out);
                }
            }
            (34, 16) => {
                if let Ok(req) = _trunk_io_merge_request_clzo::decode(&frame.payload) {
                    self.pc_TrunkIoMergeRequest(slot, &req, gate_out);
                }
            }
            (34, 18) => {
                if let Ok(req) = _trunk_io_money_request_clzo::decode(&frame.payload) {
                    self.pc_TrunkIoMoneyRequest(slot, &req, gate_out);
                }
            }
            (34, 24) => self.pc_TrunkCreateCostIsFreeRequest(slot, gate_out),
            (57, 3) => {
                if let Ok(req) = _request_csi_buy_clzo::decode(&frame.payload) {
                    let account_serial = self.users[idx].m_dwAccountSerial;
                    if let Ok(order) = self.prepare_cash_shop_purchase(slot, account_serial, &req) {
                        dqs_out.push(DqsRequest::PurchaseCashItems {
                            id_world: self.users[idx].m_idWorld,
                            account_serial,
                            char_serial: self.players[idx].m_dwAvatorSerial,
                            request_id: order.request_id,
                            total_cash_cost: order.total_cash_cost,
                            order_ref: format!("csi:{}:{}", account_serial, order.request_id)
                        });
                        self.m_PendingCashOrders.push(order);
                    }
                }
            }
            _ => {}
        }
    }

    /// Native: `CNetworkEX::RegedCharRequest` @ `0x140166380` -> `CUserDB::Reged_Char_Request`.
    fn handle_reged_char_request(&mut self, slot: u16, dqs_out: &mut Vec<DqsRequest>) {
        let idx = usize::from(slot);
        let user = &mut self.users[idx];
        if user.m_bDBWait || self.players[idx].m_bLoad {
            return;
        }
        user.m_bDBWait = true;
        dqs_out.push(DqsRequest::LoadRegedAvators {
            id_world: user.m_idWorld,
            account_serial: user.m_dwAccountSerial,
            account_id: user.m_szAccountID.clone(),
        });
    }

    /// Native: `CNetworkEX::AddCharRequest` @ `0x1401664C0` -> `CUserDB::Insert_Char_Request` @ `0x1400C9F60`.
    fn handle_add_char_request(
        &mut self,
        slot: u16,
        payload: &[u8],
        gate_out: &mut Vec<ClientGateCommand>,
        dqs_out: &mut Vec<DqsRequest>,
    ) {
        let Ok(req) = _add_char_request_zone::decode(payload) else {
            gate_out.push(ClientGateCommand::CloseSlot { slot });
            return;
        };
        let idx = usize::from(slot);
        if self.players[idx].m_bLoad || !self.users[idx].m_bRegedLoaded {
            return;
        }
        if self.users[idx].m_bDBWait {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _add_char_result_zone {
                    byRetCode: RET_ERR_DB_WAIT,
                    byAddSlotIndex: req.bySlotIndex,
                }
                .encode(),
            });
            return;
        }

        let s = usize::from(req.bySlotIndex);
        if s >= 3 || req.byRaceSexCode > 4 {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _add_char_result_zone {
                    byRetCode: RET_ERR_INVALID_SLOT,
                    byAddSlotIndex: req.bySlotIndex,
                }
                .encode(),
            });
            return;
        }
        if self.users[idx].m_RegedList[s].m_bySlotIndex != 0xFF {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _add_char_result_zone {
                    byRetCode: RET_ERR_SLOT_STATE,
                    byAddSlotIndex: req.bySlotIndex,
                }
                .encode(),
            });
            return;
        }
        if !is_valid_avator_name(&req.wszCharName, self.users[idx].m_byUserDgr) {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _add_char_result_zone {
                    byRetCode: RET_ERR_INVALID_CHAR_NAME,
                    byAddSlotIndex: req.bySlotIndex,
                }
                .encode(),
            });
            return;
        }

        let race_code = req.byRaceSexCode >> 1;
        let cross_race_violation = self.users[idx]
            .m_RegedList
            .iter()
            .any(|av| av.m_bySlotIndex != 0xFF && (av.m_byRaceSexCode >> 1) != race_code);
        if cross_race_violation {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _add_char_result_zone {
                    byRetCode: RET_ERR_SLOT_STATE,
                    byAddSlotIndex: req.bySlotIndex,
                }
                .encode(),
            });
            return;
        }
        let class_ok = if let Some(tables) = self.data_tables.as_deref() {
            tables.get_class_summary(&req.szClassCode).is_some_and(|cls| {
                cls.m_nGrade == 0 && cls.m_nRaceCode == i32::from(race_code)
            })
        } else {
            is_valid_fallback_starter_class(race_code, &req.szClassCode)
        };
        if !class_ok {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _add_char_result_zone {
                    byRetCode: RET_ERR_SLOT_STATE,
                    byAddSlotIndex: req.bySlotIndex,
                }
                .encode(),
            });
            return;
        }

        let (start_map_index, start_pos) =
            CMapOperation::GetPosStartMap(&self.maps, race_code, u32::from(slot))
                .unwrap_or((u16::from(race_code), [0.0, 0.0, 0.0]));

        let user = &mut self.users[idx];
        user.m_bDBWait = true;
        dqs_out.push(DqsRequest::InsertAvator {
            id_world: user.m_idWorld,
            account_serial: user.m_dwAccountSerial,
            account_id: user.m_szAccountID.clone(),
            slot_index: req.bySlotIndex,
            char_name: req.wszCharName,
            race_sex_code: req.byRaceSexCode,
            class_code: req.szClassCode,
            base_shape: req.dwBaseShape,
            start_map_index,
            start_pos,
        });
    }

    /// Native: `CNetworkEX::DelCharRequest` @ `0x140166710` -> `CUserDB::Delete_Char_Request` @ `0x1400CA4C0`.
    fn handle_del_char_request(
        &mut self,
        slot: u16,
        payload: &[u8],
        gate_out: &mut Vec<ClientGateCommand>,
        dqs_out: &mut Vec<DqsRequest>,
    ) {
        let Ok(req) = _del_char_request_zone::decode(payload) else {
            gate_out.push(ClientGateCommand::CloseSlot { slot });
            return;
        };
        let idx = usize::from(slot);
        let user = &mut self.users[idx];
        if self.players[idx].m_bLoad || !user.m_bRegedLoaded || user.m_bDBWait {
            return;
        }
        let s = usize::from(req.bySlotIndex);
        if s >= 3 || user.m_RegedList[s].m_bySlotIndex == 0xFF {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _del_char_result_zone {
                    byRetCode: RET_ERR_SLOT_STATE,
                    bySlotIndex: req.bySlotIndex,
                }
                .encode(),
            });
            return;
        }
        let av_serial = user.m_RegedList[s].m_dwRecordNum;
        if user.m_dwRequestMoveCharacterSerialList.contains(&av_serial) && av_serial != 0 {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _del_char_result_zone {
                    byRetCode: RET_ERR_MOVE_CHARACTER_LOCKED,
                    bySlotIndex: req.bySlotIndex,
                }
                .encode(),
            });
            return;
        }
        if user.m_dwTournamentCharacterSerialList.contains(&av_serial) && av_serial != 0 {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _del_char_result_zone {
                    byRetCode: RET_ERR_TOURNAMENT_LOCKED,
                    bySlotIndex: req.bySlotIndex,
                }
                .encode(),
            });
            return;
        }

        user.m_bDBWait = true;
        dqs_out.push(DqsRequest::DeleteAvator {
            id_world: user.m_idWorld,
            account_serial: user.m_dwAccountSerial,
            slot_index: req.bySlotIndex,
            avator_serial: av_serial,
        });
    }

    /// Native: `CNetworkEX::SelCharRequest` @ `0x1401668A0` (`.c:197566-197613`).
    fn handle_sel_char_request(
        &mut self,
        slot: u16,
        payload: &[u8],
        gate_out: &mut Vec<ClientGateCommand>,
        dqs_out: &mut Vec<DqsRequest>,
    ) {
        let Ok(req) = _sel_char_request_zone::decode(payload) else {
            gate_out.push(ClientGateCommand::CloseSlot { slot });
            return;
        };
        let idx = usize::from(slot);
        let user = &mut self.users[idx];
        if self.players[idx].m_bLoad || !user.m_bRegedLoaded || user.m_bDBWait {
            return;
        }
        if user.m_byUserDgr == 0 && user.m_byUILock != 2 {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _sel_char_result_zone {
                    byRetCode: RET_ERR_SLOT_STATE,
                    bySlotIndex: req.bySlotIndex,
                    dwWorldSerial: 0,
                    dwDalant: 0,
                    dwGold: 0,
                }
                .encode(),
            });
            return;
        }
        let s = usize::from(req.bySlotIndex);
        if s >= 3 || user.m_RegedList[s].m_bySlotIndex == 0xFF {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _sel_char_result_zone {
                    byRetCode: RET_ERR_SLOT_STATE,
                    bySlotIndex: req.bySlotIndex,
                    dwWorldSerial: 0,
                    dwDalant: 0,
                    dwGold: 0,
                }
                .encode(),
            });
            return;
        }
        let av_serial = user.m_RegedList[s].m_dwRecordNum;
        if (user.m_dwRequestMoveCharacterSerialList.contains(&av_serial)
            || user.m_dwTournamentCharacterSerialList.contains(&av_serial))
            && av_serial != 0
        {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _sel_char_result_zone {
                    byRetCode: RET_ERR_TOURNAMENT_LOCKED,
                    bySlotIndex: req.bySlotIndex,
                    dwWorldSerial: 0,
                    dwDalant: 0,
                    dwGold: 0,
                }
                .encode(),
            });
            return;
        }

        user.m_bDBWait = true;
        user.m_bySelSlotIndex = req.bySlotIndex;
        dqs_out.push(DqsRequest::LoadAvator {
            id_world: user.m_idWorld,
            account_serial: user.m_dwAccountSerial,
            slot_index: req.bySlotIndex,
            avator_serial: av_serial,
        });
    }

    /// Native: `CNetworkEX::MoveLobbyRequest` @ `0x140166AB0` -> `CUserDB::Lobby_Char_Request` @ `0x1400CB5D0`.
    fn handle_move_lobby_request(
        &mut self,
        slot: u16,
        payload: &[u8],
        gate_out: &mut Vec<ClientGateCommand>,
        dqs_out: &mut Vec<DqsRequest>,
    ) {
        let _ = _moveout_user_request_zone::decode(payload);
        let idx = usize::from(slot);
        if !self.players[idx].m_bLoad || self.users[idx].m_bDBWait {
            return;
        }
        self.remove_player_from_map_aoi(slot, 0, gate_out);
        let rec = self.players[idx]
            .to_character_record(self.users[idx].m_dwAccountSerial, &self.users[idx].m_szAccountID);
        let s = usize::from(rec.slot_index);
        if s < 3 {
            self.users[idx].m_RegedList[s] = rec.to_reged_avator_db();
        }
        self.players[idx].Reset();
        self.users[idx].m_bDBWait = true;
        dqs_out.push(DqsRequest::SaveAvatorLogout {
            id_world: self.users[idx].m_idWorld,
            account_serial: self.users[idx].m_dwAccountSerial,
            return_to_lobby: true,
            record: Box::new(rec),
        });
    }

    fn handle_uilock_init_request(
        &mut self,
        slot: u16,
        payload: &[u8],
        gate_out: &mut Vec<ClientGateCommand>,
        auth_out: &mut Vec<AccountLineOutbound>,
    ) {
        let Ok(req) = _uilock_init_request_clzo::decode(payload) else {
            return;
        };
        let user = &self.users[usize::from(slot)];
        if req.uszUILockPW.len() < 4 || req.uszUILockPW != req.uszUILockPW_Confirm {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: zs_protocol::gate_wire::_uilock_init_result_zocl {
                    byRet: 1,
                    byUILock_HintIndex: req.byUILock_HintIndex,
                }
                .encode(),
            });
            return;
        }
        auth_out.push(AccountLineOutbound::SendFrame(
            encode_uilock_write_request_wrac(
                acct_sub::UILOCK_INIT_REQ,
                slot,
                user.m_dwAccountSerial,
                &req.uszUILockPW,
                req.byUILock_HintIndex,
                &req.uszUILock_HintAnswer,
            ),
        ));
    }

    fn handle_uilock_certify_request(
        &mut self,
        slot: u16,
        payload: &[u8],
        gate_out: &mut Vec<ClientGateCommand>,
        auth_out: &mut Vec<AccountLineOutbound>,
    ) {
        let Ok(req) = _uilock_user_certify_request_clzo::decode(payload) else {
            return;
        };
        let user = &mut self.users[usize::from(slot)];
        if req.szUILockPW == user.m_szUILock_pw {
            user.m_byUILock = 2;
            user.m_byUILock_failcnt = 0;
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _uilock_user_certify_result_zocl {
                    byRet: 0,
                    byFailCount: 0,
                }
                .encode(),
            });
        } else {
            user.m_byUILock_failcnt = user.m_byUILock_failcnt.saturating_add(1);
            auth_out.push(AccountLineOutbound::SendFrame(
                encode_uilock_refresh_request_wrac(
                    user.m_dwAccountSerial,
                    user.m_byUILock_failcnt,
                    user.m_byUILock_FindPassFailCount,
                    user.m_gidGlobal,
                ),
            ));
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _uilock_user_certify_result_zocl {
                    byRet: 1,
                    byFailCount: user.m_byUILock_failcnt,
                }
                .encode(),
            });
            if user.m_byUILock_failcnt >= 5 {
                gate_out.push(ClientGateCommand::CloseSlot { slot });
            }
        }
    }

    fn handle_uilock_update_request(
        &mut self,
        slot: u16,
        payload: &[u8],
        gate_out: &mut Vec<ClientGateCommand>,
        auth_out: &mut Vec<AccountLineOutbound>,
    ) {
        let Ok(req) = _uilock_update_info_request_clzo::decode(payload) else {
            return;
        };
        let user = &self.users[usize::from(slot)];
        if req.uszUILockPW_Old != user.m_szUILock_pw
            || req.uszUILockPW.len() < 4
            || req.uszUILockPW != req.uszUILockPW_Confirm
        {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _uilock_update_info_result_zocl { byRet: 1 }.encode(),
            });
            return;
        }
        auth_out.push(AccountLineOutbound::SendFrame(
            encode_uilock_write_request_wrac(
                acct_sub::UILOCK_UPDATE_REQ,
                slot,
                user.m_dwAccountSerial,
                &req.uszUILockPW,
                req.byHintIndex,
                &req.uszHintAnswer,
            ),
        ));
    }

    fn handle_uilock_find_pw_request(
        &mut self,
        slot: u16,
        payload: &[u8],
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let Ok(req) = _uilock_find_pw_request_clzo::decode(payload) else {
            return;
        };
        let user = &mut self.users[usize::from(slot)];
        if !user.m_uszUILock_HintAnswer.is_empty()
            && req.uszHintAnswer == user.m_uszUILock_HintAnswer
        {
            user.m_byUILock_FindPassFailCount = 0;
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _uilock_find_pw_result_zocl {
                    byRet: 0,
                    byFindPassFailCount: 0,
                    uszUILockPW: user.m_szUILock_pw.clone(),
                }
                .encode(),
            });
        } else {
            user.m_byUILock_FindPassFailCount = user.m_byUILock_FindPassFailCount.saturating_add(1);
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _uilock_find_pw_result_zocl {
                    byRet: 1,
                    byFindPassFailCount: user.m_byUILock_FindPassFailCount,
                    uszUILockPW: String::new(),
                }
                .encode(),
            });
        }
    }

    /// Native: `CPlayer::SendMsg_BaseDownloadResult` @ `0x14009C0C0` (`[3, 3]` -> `[3, 4]`, `274B`).
    pub fn SendMsg_BaseDownloadResult(&mut self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        let p = &mut self.players[usize::from(slot)];
        if !p.m_bLoad {
            return;
        }
        p.m_dwDownloadMask |= 1 << 0;
        let mut equip_list = [_base_download_result_zocl_list_equip::default(); 8];
        for (i, dst) in equip_list.iter_mut().enumerate() {
            if p.m_EquipKey[i] >= 0 {
                dst.sTableCode = i as i8;
                dst.wItemIndex = p.m_EquipKey[i] as u16;
                dst.dwUptInfo = p.m_EquipUpt[i];
            }
        }
        let mut class_hist = [u16::MAX; 3];
        class_hist[0] = p.m_wClassRecordIndex;

        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _base_download_result_zocl {
                byRetCode: 0,
                wZoneIndex: slot,
                dwExpRate: ((p.m_dExp.fract().clamp(0.0, 1.0)) * 10_000.0) as u32,
                wClassHistory: class_hist,
                dwHP: p.m_dwHP,
                dwSP: p.m_dwSP,
                dwFP: p.m_dwFP,
                byPlusKey: p.m_byPlusKey,
                wXorKey: p.m_wXorKey,
                dwMaxHP: p.m_dwMaxHP,
                dwMaxSP: p.m_dwMaxSP,
                dwMaxFP: p.m_dwMaxFP,
                wMapIndex: p.m_wMapIndex,
                fPos: p.m_fCurPos,
                EquipList: equip_list,
                EmbellishList: {
                    let mut emb = [_base_download_result_zocl_list_embellish::default(); 7];
                    for (i, dst) in emb.iter_mut().enumerate() {
                        if let Some(src) = p.m_dbEmbellish.m_pStorageList.get(i) {
                            if src.m_bLoad {
                                dst.sTableCode = src.m_byTableCode as i8;
                                dst.wItemIndex = src.m_wItemIndex;
                                dst.wNum = src.m_dwDur.min(u64::from(u16::MAX)) as u16;
                                dst.sClientIndex = src.m_byClientIndex as i8;
                                dst.byCsMethod = src.m_byCsMethod;
                                dst.dwT = src.m_dwT;
                            }
                        }
                    }
                    emb
                },
                dwMaxDP: p.m_dwMaxDP,
                dwDP: p.m_dwDP,
                ..Default::default()
            }
            .encode(),
        });
    }

    /// Native: `CPlayer::SendMsg_InvenDownloadResult` @ `0x14009C870` (`[3, 5]` -> `[3, 6]`).
    pub fn SendMsg_InvenDownloadResult(&mut self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        let p = &mut self.players[usize::from(slot)];
        if !p.m_bLoad {
            return;
        }
        p.m_dwDownloadMask |= 1 << 1;
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _inven_download_result_zocl {
                byRetCode: 0,
                byBagNum: p.m_byBagNum.max(1),
                ItemSlotInfo: {
                    let cap = p.active_inven_capacity();
                    p.m_dbInven.m_pStorageList[..cap]
                        .iter()
                        .filter(|c| c.m_bLoad)
                        .map(|c| c.to_inven_wire())
                        .collect()
                },
            }
            .encode(),
        });
    }

    /// Native: `CPlayer::SendMsg_CumDownloadResult` @ `0x14009CC60` (`[3, 7]` -> `[3, 8]`, `322B`).
    pub fn SendMsg_CumDownloadResult(&mut self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        let p = &mut self.players[usize::from(slot)];
        if !p.m_bLoad {
            return;
        }
        p.m_dwDownloadMask |= 1 << 2;
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _cum_download_result_zocl {
                byRetCode: 0,
                Stat: _STAT_DB_BASE::from_words(&p.m_StatCum),
                wleftResList: Vec::new(),
            }
            .encode(),
        });
    }

    /// Native: `CPlayer::SendMsg_ForceDownloadResult` @ `0x14009CE10` (`[3, 9]` -> `[3, 10]`).
    pub fn SendMsg_ForceDownloadResult(&mut self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        let p = &mut self.players[usize::from(slot)];
        if !p.m_bLoad {
            return;
        }
        p.m_dwDownloadMask |= 1 << 3;
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _force_download_result_zocl::default().encode(),
        });
    }

    /// Native: `CPlayer::SendMsg_QuestDownloadResult` @ `0x14009CFC0` + `0x14009D160` (`[3, 11]` -> `[3, 12]` + `[3, 57]`).
    pub fn SendMsg_QuestDownloadResult(&mut self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        let p = &mut self.players[usize::from(slot)];
        if !p.m_bLoad {
            return;
        }
        p.m_dwDownloadMask |= 1 << 4;
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _quest_download_result_zocl::default().encode(),
        });
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _quest_history_download_result_zocl::default().encode(),
        });
    }

    /// Native: `CPlayer::SendMsg_SpecialDownloadResult` @ `0x14009D2F0` (`[3, 13]` -> `[3, 14]` Bellato MAU / `[3, 15]` Cora/Accretia Animus).
    pub fn SendMsg_SpecialDownloadResult(
        &mut self,
        slot: u16,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let p = &mut self.players[usize::from(slot)];
        if !p.m_bLoad {
            return;
        }
        p.m_dwDownloadMask |= 1 << 5;
        let frame = if p.race_index() == 0 {
            _unit_download_result_zocl {
                UnitList: p
                    .m_UnitSlots
                    .iter()
                    .filter(|u| u.is_occupied())
                    .map(|u| u.to_download_wire())
                    .collect(),
            }
            .encode()
        } else {
            _animus_download_result_zocl {
                AnimusList: p
                    .m_AnimusSlots
                    .iter()
                    .filter(|a| a.m_bExist)
                    .map(|a| a.to_download_wire())
                    .collect(),
            }
            .encode()
        };
        gate_out.push(ClientGateCommand::SendFrame { slot, frame });
    }

    /// Native: `CPlayer::SendMsg_AMPInvenDownloadResult` @ `0x14009CAA0` (`[3, 54]` -> `[3, 55]`).
    pub fn SendMsg_AMPInvenDownloadResult(
        &mut self,
        slot: u16,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let p = &mut self.players[usize::from(slot)];
        if !p.m_bLoad {
            return;
        }
        p.m_dwDownloadMask |= 1 << 6;
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _personal_automine_download_zocl::default().encode(),
        });
    }

    /// Native: `CPlayer::SendMsg_LinkBoardDownloadResult` @ `0x14009DAC0` (`[3, 46]` -> `[3, 45]`, `157B`).
    pub fn SendMsg_LinkBoardDownloadResult(
        &mut self,
        slot: u16,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let p = &mut self.players[usize::from(slot)];
        if !p.m_bLoad {
            return;
        }
        p.m_dwDownloadMask |= 1 << 7;
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _linkboard_download_result_zocl::default().encode(),
        });
    }

    /// Native: `CPlayer::SendMsg_MacroRequest` @ `0x1400A8900` (`[3, 49]` -> `[3, 50]`, `954B`).
    pub fn SendMsg_MacroRequest(&mut self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        let p = &mut self.players[usize::from(slot)];
        if !p.m_bLoad {
            return;
        }
        p.m_dwDownloadMask |= 1 << 8;
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _player_macro_result_zocl::default().encode(),
        });
    }

    /// Native: `CNetworkEX::NewPosStartRequest` (`0x140160050`) -> `CPlayer::pc_NewPosStart` (`0x14008A920`)
    /// & `CPlayer::Create` (`0x140020F80`).
    ///
    /// Finalizes the 10-packet download burst, registers the player in `CMapData` sparse `sector_players`,
    /// emits `[29, 2]` `_billing_inform_zocl` + `[3, 2]` `_new_pos_start_result_zocl`, broadcasts `[3, 36]`
    /// `_other_new_view_zocl` to AOI peers, and sends `[4, 9]` `_player_fixpositon_zocl` of existing AOI peers!
    pub fn pc_NewPosStart(
        &mut self,
        slot: u16,
        payload: &[u8],
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let Ok(req) = _new_pos_start_request_clzo::decode(payload) else {
            gate_out.push(ClientGateCommand::CloseSlot { slot });
            return;
        };
        if req.byMapInMode >= 9 {
            gate_out.push(ClientGateCommand::CloseSlot { slot });
            return;
        }
        let idx = usize::from(slot);
        if !self.players[idx].m_bLoad {
            return;
        }
        if self.players[idx].m_bMapIn {
            self.remove_player_from_map_aoi(slot, 0, gate_out);
        }

        let map_idx = usize::from(self.players[idx].m_wMapIndex);
        let pos = self.players[idx].m_fCurPos;
        let mut aoi_peers = Vec::new();

        if let Some(map) = self.maps.get_mut(map_idx) {
            if let Some((sx, sy, flat)) = map.GetSectorIndex(pos[0], pos[2]) {
                map.insert_player_in_sector(flat, slot);
                self.players[idx].m_curSectorFlat = Some(flat);
                let aoi = map.gather_aoi_players(sx, sy);
                for peer in aoi.iter_slots() {
                    if peer != slot {
                        aoi_peers.push(peer);
                    }
                }
            }
        }
        self.players[idx].m_bMapIn = true;
        self.players[idx].m_bMove = false;
        self.players[idx].m_dwMoveCount = 0;

        let user = &self.users[idx];
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _billing_inform_zocl {
                iType: user.m_iBillingType,
                byPaymentType: user.m_byPaymentType,
                lRemainMin: user.m_lRemainTime,
                stEndDate: user.m_stEndDate,
            }
            .encode(),
        });

        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _new_pos_start_result_zocl {
                byMapInMode: req.byMapInMode,
            }
            .encode(),
        });

        let me = &self.players[idx];
        let my_new_view = _other_new_view_zocl {
            wIndex: slot,
            dwSerial: me.m_dwAvatorSerial,
            wEquipVer: me.m_wEquipVer,
            zPos: float_to_short3(me.m_fCurPos),
            byRaceCode: me.m_byRaceCode,
            byViewType: req.byMapInMode,
            dwStateFlag: 0,
            dwStateFlagEx: 0,
            wLastEffectCode: 0xFFFF,
            byColor: 0xFF,
        }
        .encode();

        let mut peer_set = PlayerBitset::EMPTY;
        for &peer_slot in &aoi_peers {
            let p_idx = usize::from(peer_slot);
            if p_idx < MAX_PLAYER && self.players[p_idx].m_bMapIn {
                peer_set.insert(peer_slot);
            }
        }
        if peer_set.count() > 0 {
            gate_out.push(ClientGateCommand::CircleReport {
                recipients: peer_set,
                except_slot: Some(slot),
                frame: my_new_view,
            });
        }

        for peer_slot in aoi_peers {
            let p_idx = usize::from(peer_slot);
            if p_idx >= MAX_PLAYER || !self.players[p_idx].m_bMapIn {
                continue;
            }

            let peer = &self.players[p_idx];
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _player_fixpositon_zocl {
                    wIndex: peer_slot,
                    dwSerial: peer.m_dwAvatorSerial,
                    wEquipVer: peer.m_wEquipVer,
                    byRaceCode: peer.m_byRaceCode,
                    zCur: float_to_short3(peer.m_fCurPos),
                    wLastEffectCode: 0xFFFF,
                    dwStateFlag: 0,
                    dwStateFlagEx: 0,
                    byColor: 0xFF,
                }
                .encode(),
            });
        }

        // Send AOI monsters (`[4, 11]` / `[4, 22]`), M7 summons/units/towers/traps, and M8 Chip War / Atmosphere
        self.send_aoi_monsters_to_player(slot, gate_out);
        self.send_aoi_animus_to_player(slot, gate_out);
        self.send_aoi_parking_units_to_player(slot, gate_out);
        self.send_aoi_towers_and_traps_to_player(slot, gate_out);
        self.send_aoi_chipwar_to_player(slot, gate_out);
        self.send_atmosphere_snapshot_if_eligible(slot, gate_out);
    }

    /// Native: `CNetworkEX::OtherShapeRequest` @ `0x1401605D0` (`[3, 30]` -> `[3, 31..33]`).
    fn handle_other_shape_request(
        &self,
        slot: u16,
        payload: &[u8],
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let Ok(req) = _other_shape_request_clzo::decode(payload) else {
            return;
        };
        let me_idx = usize::from(slot);
        let tgt_idx = usize::from(req.wIndex);
        if !self.players[me_idx].m_bMapIn
            || tgt_idx >= MAX_PLAYER
            || !self.players[tgt_idx].m_bMapIn
            || self.players[tgt_idx].m_wMapIndex != self.players[me_idx].m_wMapIndex
        {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _other_shape_failure_zocl {
                    wOtherIndex: req.wIndex,
                    byErrCode: 1,
                }
                .encode(),
            });
            return;
        }

        let tgt = &self.players[tgt_idx];
        let mut models = [_other_shape_all_zocl_model::default(); 8];
        for (i, m) in models.iter_mut().enumerate() {
            if tgt.m_EquipKey[i] >= 0 {
                m.wPartIndex = tgt.m_EquipKey[i] as u16;
                m.byLv = GetItemUpgedLv(tgt.m_EquipUpt[i]);
            }
        }

        if req.byReqType == _other_shape_request_clzo::SHAPE_PART {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _other_shape_part_zocl {
                    wIndex: req.wIndex,
                    dwSerial: tgt.m_dwAvatorSerial,
                    wEquipVer: tgt.m_wEquipVer,
                    byCashChangeStateFlag: 0,
                    ModelPerPart: models,
                    byHonorGuildRank: 0xFF,
                    bySpecialPart: 0xFF,
                    byFrameIndex: 0xFF,
                    byUnitPartIndex: [0xFF; 6],
                }
                .encode(),
            });
        } else {
            let face = ((tgt.m_dwBaseShape >> 16) & 0x0F) as u8;
            let hair = (tgt.m_dwBaseShape & 0x0F) as u8;
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _other_shape_all_zocl {
                    wIndex: req.wIndex,
                    dwSerial: tgt.m_dwAvatorSerial,
                    wEquipVer: tgt.m_wEquipVer,
                    byCashChangeStateFlag: 0,
                    byRecIndex: tgt.m_byRaceCode,
                    byFaceIndex: face,
                    byHairIndex: hair,
                    ModelPerPart: models,
                    byUserGrade: self.users[tgt_idx].m_byUserDgr,
                    dwGuildSerial: u32::MAX,
                    wszName: tgt.m_wszAvatorName.clone(),
                    byColor: 0xFF,
                    byHonorGuildRank: 0xFF,
                    bySpecialPart: 0xFF,
                    byFrameIndex: 0xFF,
                    byUnitPartIndex: [0xFF; 6],
                }
                .encode(),
            });
        }
    }

    /// Native: `CNetworkEX::ExitWorldRequest` @ `0x140160820` (`[3, 41]` -> `[3, 42]`).
    fn handle_exit_world_request(&mut self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        self.remove_player_from_map_aoi(slot, 0, gate_out);
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _exit_world_result_zocl { byRetCode: 0 }.encode(),
        });
    }
}
