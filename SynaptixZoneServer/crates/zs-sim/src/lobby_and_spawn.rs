//! Milestone 2 (`M2`) Lobby Character CRUD (`[1, 6..21]`), Fireguard/UILock (`[13, 127..135]`),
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
use zs_protocol::chat_wire::{
    _guild_battle_block_report_clzo, _party_req_block_report_clzo, _trade_block_report_clzo,
};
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
    _npc_dialog_request_clzo, _npc_quest_list_request_clzo, _npc_quest_request_clzo,
    _quest_give_up_request_clzo, _quest_select_reward_repart_clzo,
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
    float_to_short3, _STAT_DB_BASE, _alter_link_slot_request_clzo, _animus_download_result_zocl,
    _buddy_download_result_zocl, _cum_download_result_zocl, _exit_world_result_zocl,
    _force_download_result_zocl, _force_download_result_zocl_list, _guild_honor_list_requst_clzo,
    _guild_honor_list_result_zocl, _inven_download_result_zocl, _linkboard_download_result_zocl,
    _map_env_code_inform_zocl, _notify_raceboss_cry_msg_request_zocl, _other_new_view_zocl,
    _other_shape_all_zocl, _other_shape_all_zocl_model, _other_shape_failure_zocl,
    _other_shape_part_zocl, _other_shape_request_clzo, _personal_automine_download_zocl,
    _player_destroy_zocl, _player_fixpositon_zocl, _player_macro_result_zocl,
    _player_macro_update_request_clzo, _quest_download_result_zocl,
    _quest_history_download_result_zocl, _set_target_object_request_clzo,
    _set_target_object_result_zocl, _unit_download_result_zocl,
};
use zs_protocol::item_wire::{
    _add_bag_request_clzo, _alter_item_slot_request_clzo, _buy_store_request_clzo,
    _downgrade_item_request_clzo, _embellish_request_clzo, _equip_part_request_clzo,
    _exchange_dalant_for_gold_request_clzo, _exchange_gold_for_dalant_request_clzo,
    _itembox_take_request_clzo, _limit_item_num_request_clzo, _off_part_request_clzo,
    _request_csi_buy_clzo, _request_csi_goods_list_clzo, _res_division_request_clzo,
    _res_separation_request_clzo, _sell_store_request_clzo, _throw_storage_request_clzo,
    _trunk_download_request_clzo, _trunk_est_request_clzo, _trunk_io_merge_request_clzo,
    _trunk_io_money_request_clzo, _trunk_io_move_request_clzo,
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
                self.close_slot_with_reason(slot, Some((1, 1)), "enter_world_decode_failed", gate_out);
            }
            return;
        }

        if frame.type0 == 98 && !self.cfg.require_hackshield_handshake {
            return;
        }

        if !self.users[idx].m_bActive {
            self.close_slot_with_reason(
                slot,
                Some((frame.type0, frame.type1)),
                "packet_received_before_enter_world",
                gate_out,
            );
            return;
        }

        match (frame.type0, frame.type1) {
            (1, 6) => self.handle_move_lobby_request(slot, &frame.payload, gate_out, dqs_out),
            (1, 8) => self.handle_reged_char_request(slot, dqs_out),
            (1, 10) => self.handle_add_char_request(slot, &frame.payload, gate_out, dqs_out),
            (1, 12) => self.handle_del_char_request(slot, &frame.payload, gate_out, dqs_out),
            (1, 14) => self.handle_sel_char_request(slot, &frame.payload, gate_out, dqs_out),
            (1, 17) => {
                tracing::trace!(slot, payload_len = frame.payload.len(), "TutorialProcessReport [1, 17]");
            }
            (1, 22) => {
                let now_sec = zs_db::current_unix_u32();
                let mut buf = Vec::with_capacity(5);
                buf.push(0u8);
                buf.extend_from_slice(&now_sec.to_le_bytes());
                gate_out.push(ClientGateCommand::SendFrame {
                    slot,
                    frame: zs_protocol::frame::RfFrame::new(1, 23, buf),
                });
            }
            (1, 26) => {
                let now_sec = zs_db::current_unix_u32();
                gate_out.push(ClientGateCommand::SendFrame {
                    slot,
                    frame: zs_protocol::frame::RfFrame::new(1, 27, now_sec.to_le_bytes().to_vec()),
                });
            }
            (2, sub) => self.dispatch_chat_packet(slot, sub, &frame.payload, gate_out),
            (13, 17) => self.handle_alter_link_board_slot_request(slot, &frame.payload, gate_out),
            (13, 25) => self.handle_alter_window_info_request(slot, &frame.payload),
            (13, 28) => self.handle_release_target_object_request(slot, &frame.payload),
            (13, 30) => self.handle_party_req_block_report(slot, &frame.payload),
            (13, 31) => self.handle_whisper_block_report(slot, &frame.payload),
            (13, 32) => self.handle_trade_block_report(slot, &frame.payload),
            (13, 35) => self.handle_guild_battle_block_report(slot, &frame.payload),
            (13, 36) => self.handle_player_macro_update(slot, &frame.payload),
            (13, 104) => self.handle_notify_raceboss_cry_msg(slot, gate_out),
            (13, 127) => self.handle_uilock_init_request(slot, &frame.payload, gate_out, auth_out),
            (13, 129) => {
                self.handle_uilock_certify_request(slot, &frame.payload, gate_out, auth_out)
            }
            (13, 131) => {
                self.handle_uilock_update_request(slot, &frame.payload, gate_out, auth_out)
            }
            (13, 134) => self.handle_uilock_find_pw_request(slot, &frame.payload, gate_out),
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
            (4, 32) => {
                // Native `CNetworkEX::MoveInfoRequeset` (`.c:196112`) is an explicit no-op (`return 1;`).
                tracing::trace!(
                    slot,
                    payload_len = frame.payload.len(),
                    "MoveInfoRequeset [4, 32] (native no-op)"
                );
            }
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
            (17, 1) => {
                if let Ok(req) = _force_request_clzo::decode(&frame.payload) {
                    self.pc_ForceRequest(slot, &req, current_unix_u32(), gate_out);
                }
            }
            (17, 4) => {
                if let Ok(req) = _class_skill_request_clzo::decode(4, &frame.payload) {
                    self.pc_SkillRequest(slot, 0, &req, current_unix_u32(), gate_out);
                }
            }
            (17, 7) => {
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
            (0xF8, 0xFF) => {
                // Synaptix.dll Ping Overlay (`0xFFF8`) echo fallback for encrypted/sim callers
                if frame.payload.len() == 4 {
                    gate_out.push(ClientGateCommand::SendFrame {
                        slot,
                        frame: RfFrame::new(0xF8, 0xFF, frame.payload.clone()),
                    });
                }
            }
            (11, 6) => self.pc_SelectClassRequest(slot, &frame.payload, gate_out),
            (11, 24) => self.pc_InitClassRequest(slot, gate_out),
            (11, 26) => self.pc_InitClassCostRequest(slot, gate_out),
            (7, 26) => self.pc_UseRecoverLossExpItemRequest(slot, gate_out),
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
            (13, 118) => self.pc_RequestTaxRate(slot, gate_out),
            (13, 120) => {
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
            // M9/S4 Party (Major 16)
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
            (16, 4) => {
                if let Ok(req) = zs_protocol::social_wire::_party_join_application_clzo::decode(&frame.payload) {
                    self.pc_PartyJoinApplication(slot, &req, gate_out);
                }
            }
            (16, 6) => {
                if let Ok(req) = zs_protocol::social_wire::_party_join_application_answer_clzo::decode(&frame.payload) {
                    self.pc_PartyJoinApplicationAnswer(slot, &req, gate_out);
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
            (16, 31) => {
                if let Ok(req) = zs_protocol::social_wire::_away_party_invitation_request_clzo::decode(&frame.payload) {
                    self.pc_AwayPartyInvitation(slot, &req, gate_out);
                }
            }
            (16, 34) => {
                if let Ok(req) = zs_protocol::social_wire::_away_party_join_invitation_answer_clzo::decode(&frame.payload) {
                    self.pc_AwayPartyInvitationAnswer(slot, &req, gate_out);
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
            // M9/S4 Quests (Major 24)
            (24, 3) => {
                if let Ok(req) = zs_protocol::quest_wire::_select_waited_quest_report_clzo::decode(&frame.payload) {
                    self.pc_SelectWaitedQuestReport(slot, &req, gate_out);
                }
            }
            (24, 9) => {
                if let Ok(req) = _quest_select_reward_repart_clzo::decode(&frame.payload) {
                    self.pc_QuestSelectRewardReport(slot, &req, gate_out);
                }
            }
            (24, 10) => {
                if let Ok(req) = _npc_dialog_request_clzo::decode(&frame.payload) {
                    self.pc_RequestDialogWithNPC(slot, &req, gate_out);
                }
            }
            (24, 11) | (24, 14) => self.pc_NPCWatchingAck(slot, gate_out),
            (24, 17) => {
                if let Ok(req) = _npc_quest_request_clzo::decode(&frame.payload) {
                    self.pc_NPCQuestRequest(slot, &req, gate_out);
                }
            }
            (24, 20) => {
                if let Ok(req) = _npc_quest_list_request_clzo::decode(&frame.payload) {
                    self.pc_RequestQuestListFromNPC(slot, &req, gate_out);
                }
            }
            (24, 49) => {
                if let Ok(req) = _quest_give_up_request_clzo::decode(&frame.payload) {
                    self.pc_QuestGiveupRequest(slot, &req, gate_out);
                }
            }
            // M9/S4 Guild, GuildRoom & GuildBattle (Major 27)
            (27, 1) => {
                if let Ok(req) = _guild_establish_request_clzo::decode(&frame.payload) {
                    self.pc_GuildEstablishRequest(slot, &req, gate_out);
                }
            }
            (27, 5) => self.pc_GuildDownloadRequest(slot, gate_out),
            (27, 6) => {
                if let Ok(req) = _guild_join_apply_request_clzo::decode(&frame.payload) {
                    self.pc_GuildJoinApplyRequest(slot, &req, gate_out);
                }
            }
            (27, 10) => self.pc_GuildJoinApplyCancelRequest(slot, gate_out),
            (27, 13) => {
                if let Ok(req) = _guild_join_accept_request_clzo::decode(&frame.payload) {
                    self.pc_GuildJoinAcceptRequest(slot, &req, gate_out);
                }
            }
            (27, 16) => self.pc_GuildSelfLeaveRequest(slot, gate_out),
            (27, 19) => {
                if let Ok(req) = zs_protocol::social_wire::_guild_offer_suggest_request_clzo::decode(&frame.payload) {
                    self.pc_GuildOfferSuggestRequest(slot, &req, gate_out);
                }
            }
            (27, 21) => {
                let syn_key = if frame.payload.len() >= 4 {
                    u32::from_le_bytes([
                        frame.payload[0],
                        frame.payload[1],
                        frame.payload[2],
                        frame.payload[3],
                    ])
                } else {
                    0
                };
                self.pc_GuildCancelSuggestRequest(slot, syn_key, gate_out);
            }
            (27, 25) => {
                if let Ok(req) = zs_protocol::social_wire::_guild_vote_request_clzo::decode(&frame.payload) {
                    self.pc_GuildVoteRequest(slot, &req, gate_out);
                }
            }
            (27, 33) => {
                let gid = if frame.payload.len() >= 4 {
                    u32::from_le_bytes([
                        frame.payload[0],
                        frame.payload[1],
                        frame.payload[2],
                        frame.payload[3],
                    ])
                } else {
                    self.players[idx].m_dwGuildSerial
                };
                self.pc_GuildQueryInfoRequest(slot, gid, gate_out);
            }
            (27, 35) => {
                if let Ok(req) = _guild_push_money_request_clzo::decode(&frame.payload) {
                    self.pc_GuildPushMoneyRequest(slot, &req, gate_out);
                }
            }
            (27, 47) => self.pc_GuildBattleListAck(slot, 48, gate_out),
            (27, 50) => self.pc_GuildBattleListAck(slot, 51, gate_out),
            (27, 56) => {
                if let Ok(req) = _guild_battle_suggest_request_clzo::decode(&frame.payload) {
                    self.pc_GuildBattleSuggestRequest(slot, &req, gate_out);
                }
            }
            (27, 58) => self.pc_GuildBattleListAck(slot, 59, gate_out),
            (27, 62) => self.pc_GuildBattleCurrentInfoRequest(slot, gate_out),
            (27, 70) => {
                if let Ok(req) = zs_protocol::social_wire::_guild_battle_take_gravity_stone_request_clzo::decode(&frame.payload) {
                    self.pc_GuildBattleGravityStoneRequest(slot, req.iPortalInx, gate_out);
                }
            }
            (27, 71) => {
                if let Ok(req) = zs_protocol::social_wire::_guild_battle_get_gravity_stone_request_clzo::decode(&frame.payload) {
                    self.pc_GuildBattleGravityStoneRequest(slot, i32::from(req.wIndex), gate_out);
                }
            }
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
            (27, 108) => self.pc_GuildRoomRestTimeRequest(slot, gate_out),
            (27, 113) => self.pc_GuildHonorSimpleAck(slot, 114, gate_out),
            (27, 115) => {
                let page = frame.payload.first().copied().unwrap_or(0);
                self.pc_GuildListRequest(slot, page, gate_out);
            }
            (27, 118) => self.pc_GuildHonorSimpleAck(slot, 119, gate_out),
            (27, 123) => {
                if let Ok(req) = _guild_manage_request_clzo::decode(&frame.payload) {
                    self.pc_GuildManageRequest(slot, &req, gate_out);
                }
            }
            // M9/S3 Unmanned Trader / Auction House (Major 30)
            (30, 3) => {
                if let Ok(req) = _a_trade_reg_item_request_clzo::decode(&frame.payload) {
                    self.pc_ATradeRegItemRequest(slot, &req, gate_out);
                }
            }
            (30, 9) => {
                if let Ok(req) = zs_protocol::economy_social_wire::_a_trade_price_request_clzo::decode(&frame.payload) {
                    self.pc_ATradeAdjustPriceRequest(slot, &req, gate_out);
                }
            }
            (30, 11) => {
                if let Ok(req) = _a_trade_clear_item_request_clzo::decode(&frame.payload) {
                    self.pc_ATradeClearItemRequest(slot, &req, gate_out);
                }
            }
            (30, 23) => self.pc_ATradeTaxRateRequest(slot, gate_out),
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
            (30, 34) => {
                if let Ok(req) = zs_protocol::economy_social_wire::_a_trade_price_request_clzo::decode(&frame.payload) {
                    self.pc_ATradeReRegistRequest(slot, &req, gate_out);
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
            (58, 14) => {
                if let Ok(req) = _post_serial_request_clzo::decode(&frame.payload) {
                    self.pc_PostReturnConfirmRequest(slot, &req, gate_out);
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
            (7, 15) => {
                if let Ok(req) = zs_protocol::item_wire::_make_item_request_clzo::decode(&frame.payload) {
                    self.pc_MakeItem(slot, &req, gate_out);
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
            (7, 28) => {
                if let Ok(req) = zs_protocol::item_wire::_combine_item_request_clzo::decode(&frame.payload) {
                    self.pc_CombineItem(slot, &req, gate_out);
                }
            }
            (7, 32) => {
                if let Ok(req) = zs_protocol::item_wire::_combine_ex_item_request_clzo::decode(&frame.payload) {
                    self.pc_CombineItemEx(slot, &req, gate_out);
                }
            }
            (7, 35) => {
                if let Ok(req) = zs_protocol::item_wire::_combine_ex_item_accept_request_clzo::decode(&frame.payload) {
                    self.pc_CombineItemExAccept(slot, &req, gate_out);
                }
            }
            (7, 37) => {
                if let Ok(req) = zs_protocol::item_wire::_use_fire_cracker_item_request_clzo::decode(&frame.payload) {
                    self.pc_UseFireCrackerItem(slot, &req, gate_out);
                }
            }
            (7, 45) => {
                if let Ok(req) = zs_protocol::item_wire::_set_item_check_request_clzo::decode(&frame.payload) {
                    self.pc_SetItemCheckRequest(slot, &req, gate_out);
                }
            }
            (7, 51) => {
                // Native: `CNetworkEX::RadarCharListRequest` -> `[7, 52]` same-map radar blip list.
                if self.players[idx].m_bLoad && self.players[idx].m_bMapIn {
                    let my_map = self.players[idx].m_wMapIndex;
                    let mut entries: Vec<(u32, i16, i16, u8)> = Vec::new();
                    for (i, p) in self.players.iter().enumerate() {
                        if i != idx && p.m_bLoad && p.m_bLive && p.m_bMapIn && p.m_wMapIndex == my_map {
                            entries.push((
                                p.m_dwAvatorSerial,
                                p.m_fCurPos[0].clamp(-32000.0, 32000.0) as i16,
                                p.m_fCurPos[2].clamp(-32000.0, 32000.0) as i16,
                                p.race_index(),
                            ));
                            if entries.len() >= 32 {
                                break;
                            }
                        }
                    }
                    let mut out = Vec::with_capacity(1 + entries.len() * 9);
                    out.push(entries.len() as u8);
                    for (serial, x, z, race) in entries {
                        out.extend_from_slice(&serial.to_le_bytes());
                        out.extend_from_slice(&x.to_le_bytes());
                        out.extend_from_slice(&z.to_le_bytes());
                        out.push(race);
                    }
                    gate_out.push(ClientGateCommand::SendFrame {
                        slot,
                        frame: zs_protocol::frame::RfFrame::new(7, 52, out),
                    });
                }
            }
            (8, 1) => self.MovePortalRequest(slot, &frame.payload, gate_out),
            (8, 3) => {
                // Native: `CNetworkEX::RegistBindRequest` -> `[8, 4]` `_regist_bind_result_zocl`.
                if self.players[idx].m_bLoad && self.players[idx].m_bMapIn {
                    let map_idx = self.players[idx].m_wMapIndex;
                    let pos = self.players[idx].m_fCurPos;
                    self.players[idx].m_wBindMapIndex = map_idx;
                    self.players[idx].m_fBindPos = pos;
                    gate_out.push(ClientGateCommand::SendFrame {
                        slot,
                        frame: zs_protocol::frame::RfFrame::new(8, 4, vec![0u8]),
                    });
                }
            }
            (8, 9) => {
                if let Ok(req) = zs_protocol::world_special_wire::_enter_return_gate_request_clzo::decode(&frame.payload) {
                    self.pc_EnterReturnGateRequest(slot, &req, gate_out);
                }
            }
            (13, 2) => {
                if let Ok(req) = zs_protocol::world_special_wire::_storage_inven_change_request_clzo::decode(2, &frame.payload) {
                    self.pc_ForceInvenChangeRequest(slot, &req, gate_out);
                }
            }
            (13, 4) => {
                if let Ok(req) = zs_protocol::world_special_wire::_storage_inven_change_request_clzo::decode(4, &frame.payload) {
                    self.pc_AnimusInvenChangeRequest(slot, &req, gate_out);
                }
            }
            (13, 115) => {
                if let Ok(req) = zs_protocol::world_special_wire::_pt_request_punishment_clzo::decode(&frame.payload) {
                    self.pc_RequestPatriarchPunishment(slot, &req, gate_out);
                }
            }
            (17, 34) => {
                if let Ok(req) = zs_protocol::world_special_wire::_decide_recall_request_clzo::decode(&frame.payload) {
                    self.pc_DecideRecallRequest(slot, &req, gate_out);
                }
            }
            (17, sub @ 40..=42) => {
                if let Ok(req) = zs_protocol::world_special_wire::_recall_teleport_request_clzo::decode(sub, &frame.payload) {
                    self.pc_RecallTeleportRequest(slot, sub, &req, gate_out);
                }
            }
            (17, 99) => {
                if let Ok(req) = zs_protocol::world_special_wire::_thorw_skill_request_clzo::decode(&frame.payload) {
                    self.pc_ThrowSkillRequest(slot, &req, gate_out);
                }
            }
            (17, 102) => {
                if let Ok(req) = zs_protocol::world_special_wire::_thorw_unit_request_clzo::decode(&frame.payload) {
                    self.pc_ThrowUnitRequest(slot, &req, gate_out);
                }
            }
            (25, 24) => {
                self.pc_MoveToOwnStoneMapRequest(slot, gate_out);
            }
            (26, 1) => {
                if let Ok(req) = zs_protocol::world_special_wire::_propose_vote_request_clzo::decode(&frame.payload) {
                    self.pc_ProposeVoteRequest(slot, &req, gate_out);
                }
            }
            (26, 5) => {
                if let Ok(req) = zs_protocol::world_special_wire::_cast_vote_request_clzo::decode(&frame.payload) {
                    self.pc_CastVoteRequest(slot, &req, gate_out);
                }
            }
            (28, 1) => {
                if let Ok(req) = zs_protocol::world_special_wire::_transform_siege_mode_request_clzo::decode(&frame.payload) {
                    self.pc_TransformSiegeModeRequest(slot, &req, gate_out);
                }
            }
            (28, 4) => {
                self.pc_ReleaseSiegeModeRequest(slot, gate_out);
            }
            (35, 201) => {
                if let Ok(req) = zs_protocol::world_special_wire::_darkhole_open_request_clzo::decode(&frame.payload) {
                    self.pc_DarkHoleOpenRequest(slot, &req, gate_out);
                }
            }
            (35, 203) => {
                if let Ok(req) = zs_protocol::world_special_wire::_darkhole_enter_request_clzo::decode(&frame.payload) {
                    self.pc_DarkHoleEnterRequest(slot, &req, gate_out);
                }
            }
            (35, 205) => {
                self.pc_DarkHoleExitRequest(slot, false, gate_out);
            }
            (35, 207) => {
                self.pc_DarkHoleExitRequest(slot, true, gate_out);
            }
            (35, 210) => {
                if let Ok(req) = zs_protocol::world_special_wire::_darkhole_answer_reenter_request_clzo::decode(&frame.payload) {
                    self.pc_DarkHoleAnswerReenterRequest(slot, &req, gate_out);
                }
            }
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
            (12, 17) => {
                if let Ok(req) = _limit_item_num_request_clzo::decode(&frame.payload) {
                    self.pc_LimitItemNumRequest(slot, req.dwStoreIndex, gate_out);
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
            (13, 12) => {
                if let Ok(req) = zs_protocol::item_wire::_potion_socket_separation_request_clzo::decode(&frame.payload) {
                    self.pc_PotionSocketSeparation(slot, req, gate_out);
                }
            }
            (13, 14) => {
                if let Ok(req) = zs_protocol::item_wire::_potion_socket_division_request_clzo::decode(&frame.payload) {
                    self.pc_PotionSocketDivision(slot, req, gate_out);
                }
            }
            (13, 16) => {
                if let Ok(req) = _alter_item_slot_request_clzo::decode(&frame.payload) {
                    self.pc_AlterItemSlotRequest(slot, &req);
                }
            }
            (13, 21) => self.ModeChangeRequest(slot, &frame.payload, gate_out),
            (13, 22) => {
                // Native: `CNetworkEX::GustureRequest` -> `[13, 23]` broadcast to self + AOI.
                if let Ok(req) = zs_protocol::social_wire::_gesture_request_clzo::decode(&frame.payload) {
                    if self.players[idx].m_bLoad {
                        let mut out = Vec::with_capacity(6);
                        out.extend_from_slice(&self.players[idx].m_dwAvatorSerial.to_le_bytes());
                        out.extend_from_slice(&u16::from(req.byGestureType).to_le_bytes());
                        let frame_out = zs_protocol::frame::RfFrame::new(13, 23, out);
                        let mut recips = zs_world::PlayerBitset::EMPTY;
                        if let Some(map) = self.maps.get(usize::from(self.players[idx].m_wMapIndex)) {
                            let pos = self.players[idx].m_fCurPos;
                            if let Some((sx, sy, _)) = map.GetSectorIndex(pos[0], pos[2]) {
                                recips = map.gather_aoi_players_radius(sx, sy, 3);
                            }
                        }
                        if recips.count() > 0 {
                            gate_out.push(ClientGateCommand::CircleReport {
                                recipients: recips,
                                except_slot: None,
                                frame: frame_out,
                            });
                        } else {
                            gate_out.push(ClientGateCommand::SendFrame {
                                slot,
                                frame: frame_out,
                            });
                        }
                    }
                }
            }
            (13, 26) => {
                if let Ok(req) = _set_target_object_request_clzo::decode(&frame.payload) {
                    self.pc_SetTargetObjectRequest(slot, &req, gate_out);
                }
            }
            (13, 37) => {
                let race = frame.payload.first().copied().unwrap_or_else(|| self.players[idx].race_index());
                self.pc_GuildRankListRequest(slot, race, 38, gate_out);
            }
            (13, 39) => {
                let race = frame.payload.first().copied().unwrap_or_else(|| self.players[idx].race_index());
                self.pc_GuildRankListRequest(slot, race, 40, gate_out);
            }
            (13, 106) => {
                // Native: `CNetworkEX::SetGroupTargetObjectRequest` -> `[13, 107]` party/self broadcast.
                if let Ok(req) = zs_protocol::social_wire::_set_group_target_object_request_clzo::decode(&frame.payload) {
                    if self.players[idx].m_bLoad {
                        let mut out = Vec::with_capacity(8);
                        out.push(req.byGroupType);
                        out.push(req.byID);
                        out.extend_from_slice(&req.dwSerial.to_le_bytes());
                        out.push(req.byGroupType);
                        out.push(0u8);
                        let reply = zs_protocol::frame::RfFrame::new(13, 107, out);
                        if let Some(pid) = self.players[idx].m_wPartyIndex {
                            for &m_slot in &self.parties[usize::from(pid)].m_members {
                                gate_out.push(ClientGateCommand::SendFrame {
                                    slot: m_slot,
                                    frame: reply.clone(),
                                });
                            }
                        } else {
                            gate_out.push(ClientGateCommand::SendFrame { slot, frame: reply });
                        }
                    }
                }
            }
            (13, 108) => {
                // Native: `CNetworkEX::ReleaseGroupTargetObjectRequest` -> `[13, 109]` party/self broadcast.
                if let Ok(req) = zs_protocol::social_wire::_release_group_target_object_request_clzo::decode(&frame.payload) {
                    if self.players[idx].m_bLoad {
                        let reply = zs_protocol::frame::RfFrame::new(13, 109, vec![req.byGroupType]);
                        if let Some(pid) = self.players[idx].m_wPartyIndex {
                            for &m_slot in &self.parties[usize::from(pid)].m_members {
                                gate_out.push(ClientGateCommand::SendFrame {
                                    slot: m_slot,
                                    frame: reply.clone(),
                                });
                            }
                        } else {
                            gate_out.push(ClientGateCommand::SendFrame { slot, frame: reply });
                        }
                    }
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
            (34, 5) => {
                if let Ok(req) = zs_protocol::item_wire::_trunk_change_passwd_request_clzo::decode(&frame.payload) {
                    self.pc_TrunkChangePasswdRequest(slot, &req, gate_out);
                }
            }
            (34, 7) => self.pc_TrunkExtendRequest(slot, gate_out),
            (34, 9) => {
                if let Ok(req) = zs_protocol::item_wire::_trunk_alter_item_slot_request_clzo::decode(&frame.payload) {
                    self.pc_TrunkAlterItemSlotRequest(slot, &req);
                }
            }
            (34, 10) => {
                if let Ok(req) = zs_protocol::item_wire::_trunk_division_request_clzo::decode(10, &frame.payload) {
                    self.pc_TrunkDivisionRequest(slot, &req, 11, gate_out);
                }
            }
            (34, 12) => {
                if let Ok(req) = zs_protocol::item_wire::_trunk_division_request_clzo::decode(12, &frame.payload) {
                    self.pc_TrunkDivisionRequest(slot, &req, 13, gate_out);
                }
            }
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
            (34, 20) => self.pc_TrunkPwHintIndexRequest(slot, gate_out),
            (34, 22) => {
                if let Ok(req) = zs_protocol::item_wire::_trunk_hint_answer_request_clzo::decode(&frame.payload) {
                    self.pc_TrunkHintAnswerRequest(slot, &req, gate_out);
                }
            }
            (34, 24) => self.pc_TrunkCreateCostIsFreeRequest(slot, gate_out),
            (57, 1) => {
                if _request_csi_goods_list_clzo::decode(&frame.payload).is_ok() {
                    self.pc_CashShopGoodsListRequest(slot, gate_out);
                }
            }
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
            (27, 111) => self.handle_guild_honor_list_request(slot, &frame.payload, gate_out),
            (31, 3) => self.handle_buddy_download_request(slot, gate_out),
            (31, 8) => {
                if let Ok(req) = zs_protocol::social_wire::_buddy_add_request_clzo::decode(&frame.payload) {
                    self.pc_BuddyAddRequest(slot, &req, gate_out);
                }
            }
            (31, 12) => {
                if let Ok(req) = zs_protocol::social_wire::_buddy_add_answer_clzo::decode(&frame.payload) {
                    self.pc_BuddyAddAnswer(slot, &req, gate_out);
                }
            }
            (31, 15) => {
                if let Ok(req) = zs_protocol::social_wire::_buddy_del_request_clzo::decode(&frame.payload) {
                    self.pc_BuddyDelRequest(slot, &req, gate_out);
                }
            }
            (85, 17..=20) => {
                tracing::trace!(
                    slot,
                    type0 = frame.type0,
                    type1 = frame.type1,
                    payload_len = frame.payload.len(),
                    "SynaptixGuard custom extension packet (silent no-op)"
                );
            }
            _ => {
                tracing::info!(
                    slot,
                    type0 = frame.type0,
                    type1 = frame.type1,
                    payload_len = frame.payload.len(),
                    "Unhandled client packet in ClientLineAnalysis"
                );
            }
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
            self.close_slot_with_reason(slot, Some((1, 10)), "add_char_decode_failed", gate_out);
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
            self.close_slot_with_reason(slot, Some((1, 12)), "del_char_decode_failed", gate_out);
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
            self.close_slot_with_reason(slot, Some((1, 14)), "sel_char_decode_failed", gate_out);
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
                self.close_slot_with_reason(slot, Some((33, 3)), "uilock_max_fail_count_exceeded", gate_out);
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
        let items: Vec<_force_download_result_zocl_list> = p
            .m_dbForce
            .m_pStorageList
            .iter()
            .filter(|con| con.m_bLoad)
            .take(88)
            .map(|con| _force_download_result_zocl_list {
                wItemIndex: con.m_wItemIndex,
                dwCum: con.m_dwDur as u32,
                byCsMethod: con.m_byCsMethod,
                dwT: con.m_dwT,
            })
            .collect();
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _force_download_result_zocl {
                byRetCode: 0,
                ItemSlotInfo: items,
            }
            .encode(),
        });
    }

    /// Native: `CPlayer::pc_SetTargetObjectRequest` @ `0x1400B7E70` (`.c:117860-117910`)
    /// -> `CPlayer::SendMsg_SetTargetObjectResult` @ `0x1400A4DF0` (`.c:108102-108133`, `[13, 26]` -> `[13, 27]`).
    pub fn pc_SetTargetObjectRequest(
        &self,
        slot: u16,
        req: &_set_target_object_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        let Some(me) = self.players.get(idx) else {
            return;
        };
        if !me.m_bLoad {
            return;
        }
        let my_map = me.m_wMapIndex;
        let (ret_code, hp_rate, grade) = match (req.byKind, req.byID) {
            (_, 0) => {
                if let Some(target) = self.players.get(usize::from(req.wIndex)).filter(|p| {
                    p.m_bLoad && p.m_bLive && p.m_dwAvatorSerial == req.dwSerial && p.m_wMapIndex == my_map
                }) {
                    // Native `CPlayer::CalcCurHPRate` @ `0x140038270` (`.exe.c:58637`): `0..=10000` basis points.
                    let pct = if target.m_dwMaxHP > 0 {
                        ((u64::from(target.m_dwHP) * 10_000) / u64::from(target.m_dwMaxHP)).min(10_000) as u16
                    } else {
                        10_000
                    };
                    (0u8, pct, target.m_byLevel)
                } else {
                    (1u8, 0u16, 0u8)
                }
            }
            (_, 1) => {
                if let Some(mon) = self.monsters.get(usize::from(req.wIndex)).filter(|m| {
                    m.m_bLive && m.m_dwObjSerial == req.dwSerial && m.m_wMapIndex == my_map
                }) {
                    let pct = if mon.m_dwMaxHP > 0 {
                        ((u64::from(mon.m_dwHP) * 10_000) / u64::from(mon.m_dwMaxHP)).min(10_000) as u16
                    } else {
                        10_000
                    };
                    (0u8, pct, mon.m_byLevel)
                } else {
                    (1u8, 0u16, 0u8)
                }
            }
            (1, 2) => {
                // `obj_kind_item (1) + id_holy_stone (2)` (Chip War Holy Stones)
                if let Some(st) = self
                    .m_HolySys
                    .m_Stones
                    .iter()
                    .find(|s| s.m_bLive && s.m_dwObjSerial == req.dwSerial)
                {
                    let pct = if st.m_dwMaxHP > 0 {
                        ((u64::from(st.m_dwHP) * 10_000) / u64::from(st.m_dwMaxHP)).min(10_000) as u16
                    } else {
                        10_000
                    };
                    (0u8, pct, 0u8)
                } else {
                    (1u8, 0u16, 0u8)
                }
            }
            (_, 2) => {
                // Match server-managed `CMerchant` NPCs by either `m_dwSerial` (`0x0200_0000 + slot`)
                // OR `m_dwStoreIndex`, and also match `m_Stores` directly (client spawns store NPCs
                // from `[12, 9]` `_store_list_result_zocl` with `dwSerial = dwStoreIndex`).
                let found_npc = self
                    .m_Npcs
                    .get(usize::from(req.wIndex))
                    .filter(|n| {
                        n.m_bLive
                            && n.m_wMapIndex == my_map
                            && (n.m_dwSerial == req.dwSerial || n.m_dwStoreIndex == req.dwSerial)
                    })
                    .or_else(|| {
                        self.m_Npcs.iter().find(|n| {
                            n.m_bLive
                                && n.m_wMapIndex == my_map
                                && (n.m_dwSerial == req.dwSerial || n.m_dwStoreIndex == req.dwSerial)
                        })
                    })
                    .is_some();
                let found_store = found_npc
                    || self
                        .m_Stores
                        .iter()
                        .any(|s| s.m_dwStoreIndex == req.dwSerial && s.m_wMapIndex == my_map);
                if found_store {
                    (0u8, 10_000u16, 0u8)
                } else {
                    (1u8, 0u16, 0u8)
                }
            }
            (_, 3) => {
                if let Some(ani) = self
                    .animus
                    .iter()
                    .find(|a| a.m_bLive && a.m_dwObjSerial == req.dwSerial && a.m_wMapIndex == my_map)
                {
                    let pct = if ani.m_dwMaxHP > 0 {
                        ((u64::from(ani.m_dwHP) * 10_000) / u64::from(ani.m_dwMaxHP)).min(10_000) as u16
                    } else {
                        10_000
                    };
                    (0u8, pct, ani.m_byLevel)
                } else {
                    (1u8, 0u16, 0u8)
                }
            }
            (_, 4) => {
                if let Some(tw) = self
                    .guard_towers
                    .iter()
                    .find(|t| t.m_bLive && t.m_dwObjSerial == req.dwSerial && t.m_wMapIndex == my_map)
                {
                    let pct = if tw.m_dwMaxHP > 0 {
                        ((u64::from(tw.m_dwHP) * 10_000) / u64::from(tw.m_dwMaxHP)).min(10_000) as u16
                    } else {
                        10_000
                    };
                    (0u8, pct, 0u8)
                } else {
                    (1u8, 0u16, 0u8)
                }
            }
            _ => (1u8, 0u16, 0u8),
        };

        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _set_target_object_result_zocl {
                byRetCode: ret_code,
                byKind: req.byKind,
                byID: req.byID,
                dwSerial: req.dwSerial,
                wHPRate: hp_rate,
                byGrade: grade,
                bForce: false,
            }
            .encode(),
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
        let linkboard = _linkboard_download_result_zocl {
            wLinkBoard: p.m_wLinkBoard,
            byLinkLock: p.m_byLinkLock,
            ..Default::default()
        };
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: linkboard.encode(),
        });
    }

    /// Native: `CPlayer::SendMsg_MacroRequest` @ `0x1400A8900` (`[3, 49]` -> `[3, 50]`, `954B`).
    pub fn SendMsg_MacroRequest(&mut self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        let p = &mut self.players[usize::from(slot)];
        if !p.m_bLoad {
            return;
        }
        p.m_dwDownloadMask |= 1 << 8;
        let frame = match &p.m_MacroRaw {
            Some(raw) if raw.len() == _player_macro_result_zocl::PAYLOAD_LEN => RfFrame::new(
                _player_macro_result_zocl::TYPE0,
                _player_macro_result_zocl::TYPE1,
                raw.clone(),
            ),
            _ => _player_macro_result_zocl::default().encode(),
        };
        gate_out.push(ClientGateCommand::SendFrame { slot, frame });
    }

    /// Native: `CNetworkEX::AlterLinkBoardSlotRequest` @ `0x14016B530` (`[13, 17]`) ->
    /// `CPlayer::pc_AlterLinkBoardSlotRequest` @ `0x1400B98A0`.
    pub fn handle_alter_link_board_slot_request(
        &mut self,
        slot: u16,
        payload: &[u8],
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bLoad {
            return;
        }
        let Ok(req) = _alter_link_slot_request_clzo::decode(payload) else {
            self.close_slot_with_reason(slot, Some((13, 17)), "alter_link_board_decode_failed", gate_out);
            return;
        };
        for entry in &req.list {
            if entry.bySlotIndex >= 50 || (entry.byLinkCode != 0xFF && entry.byLinkCode >= 7) {
                self.close_slot_with_reason(slot, Some((13, 17)), "alter_link_board_invalid_slot_or_code", gate_out);
                return;
            }
        }
        let p = &mut self.players[idx];
        for entry in &req.list {
            let slot_idx = usize::from(entry.bySlotIndex);
            p.m_wLinkBoard[slot_idx] = if entry.byLinkCode == 0xFF {
                u16::MAX
            } else {
                entry.wIndex
            };
        }
        p.m_byLinkLock = req.byLinkLock;
    }

    /// Native: `CNetworkEX::PartyReqBlockReport` (`[13, 30]`) -> `CPlayer::pc_PartyReqBlock` @ `0x1400BB0E0`.
    pub fn handle_party_req_block_report(&mut self, slot: u16, payload: &[u8]) {
        if let Ok(req) = _party_req_block_report_clzo::decode(payload) {
            let idx = usize::from(slot);
            if idx < MAX_PLAYER && self.players[idx].m_bLoad {
                self.players[idx].m_bBlockParty = req.bBlock;
            }
        }
    }

    /// Native: `CNetworkEX::TradeBlockReport` (`[13, 32]`) -> `CPlayer::pc_TradeBlock` @ `0x1400BB160`.
    pub fn handle_trade_block_report(&mut self, slot: u16, payload: &[u8]) {
        if let Ok(req) = _trade_block_report_clzo::decode(payload) {
            let idx = usize::from(slot);
            if idx < MAX_PLAYER && self.players[idx].m_bLoad {
                self.players[idx].m_bBlockTrade = req.bBlock;
            }
        }
    }

    /// Native: `CNetworkEX::GuildBattleBlockReport` (`[13, 35]`) -> `CPlayer::pc_GuildBattleBlock` @ `0x1400BB1A0`.
    pub fn handle_guild_battle_block_report(&mut self, slot: u16, payload: &[u8]) {
        if let Ok(req) = _guild_battle_block_report_clzo::decode(payload) {
            let idx = usize::from(slot);
            if idx < MAX_PLAYER && self.players[idx].m_bLoad {
                self.players[idx].m_bBlockGuildBattleMsg = req.bBlock;
            }
        }
    }

    /// Native: `CNetworkEX::PlayerMacroUpdate` (`[13, 36]`, `954B`) -> `CPlayer::pc_MacroUpdate` @ `0x1400BBB30`.
    pub fn handle_player_macro_update(&mut self, slot: u16, payload: &[u8]) {
        if let Ok(req) = _player_macro_update_request_clzo::decode(payload) {
            let idx = usize::from(slot);
            if idx < MAX_PLAYER && self.players[idx].m_bLoad {
                self.players[idx].m_MacroRaw = Some(req.raw);
            }
        }
    }

    /// Native: `CNetworkEX::AlterWindowInfoRequest` (`[13, 25]`, `56B`, `.c:200593`).
    pub fn handle_alter_window_info_request(&mut self, slot: u16, payload: &[u8]) {
        if let Ok(req) = zs_protocol::chat_wire::_alter_window_info_request_clzo::decode(payload) {
            let idx = usize::from(slot);
            if idx < MAX_PLAYER && self.players[idx].m_bLoad {
                self.players[idx].m_WindowInfo = req.to_words();
            }
        }
    }

    /// Native: `CNetworkEX::ReleaseTargetObjectRequest` (`[13, 28]`, `1B`, `.c:200648`).
    pub fn handle_release_target_object_request(&mut self, slot: u16, payload: &[u8]) {
        if let Ok(req) = zs_protocol::chat_wire::_release_target_object_request_clzo::decode(payload) {
            let idx = usize::from(slot);
            if idx < MAX_PLAYER && self.players[idx].m_bLoad {
                tracing::trace!(slot, dum = req.sDum, "ReleaseTargetObjectRequest [13, 28]");
            }
        }
    }

    /// Native: `CNetworkEX::NotifyRaceBossCryMsg` (`[13, 104]`) -> `CPlayer::pc_NotifyRaceBossCryMsg` @
    /// `0x1400BBC40` -> `CPlayer::SendMsg_RaceBossCryMsg` @ `0x1400AA9F0` (`[13, 105]`, `650B`).
    pub fn handle_notify_raceboss_cry_msg(
        &mut self,
        slot: u16,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bLoad {
            return;
        }
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _notify_raceboss_cry_msg_request_zocl::default().encode(),
        });
    }

    /// Native: `CNetworkEX::GuildHonorListRequest` (`[27, 111]`) -> `CPlayer::pc_GuildHonorListRequest` @
    /// `0x140077410` -> `CHonorGuild::SendCurrHonorGuildList` @ `0x1401DCAC0` (`[27, 112]`).
    pub fn handle_guild_honor_list_request(
        &mut self,
        slot: u16,
        payload: &[u8],
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bLoad {
            return;
        }
        if let Ok(req) = _guild_honor_list_requst_clzo::decode(payload) {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _guild_honor_list_result_zocl::encode_empty(req.byUI),
            });
        }
    }

    /// Native: `CNetworkEX::BuddyDownloadRequest` (`[31, 3]`) -> `CPlayer::pc_BuddyDownloadRequest` @
    /// `0x14005FCF0` (`[31, 4]`, `3B` when empty).
    pub fn handle_buddy_download_request(
        &mut self,
        slot: u16,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER
            || !self.players[idx].m_bLoad
            || self.players[idx].m_bBuddyListDownload
        {
            return;
        }
        self.players[idx].m_bBuddyListDownload = true;
        let count = self.players[idx].m_Buddies.len().min(50);
        let mut s_data = Vec::with_capacity(1 + count * 21);
        s_data.push(count as u8);
        for (buddy_serial, buddy_name) in self.players[idx].m_Buddies.iter().take(count) {
            s_data.extend_from_slice(&buddy_serial.to_le_bytes());
            let mut nb = [0u8; 17];
            let b = buddy_name.as_bytes();
            let n = b.len().min(16);
            nb[..n].copy_from_slice(&b[..n]);
            s_data.extend_from_slice(&nb);
        }
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _buddy_download_result_zocl { sData: s_data }.encode(),
        });
    }

    /// Native: `CNetworkEX::NewPosStartRequest` (`0x140160050`) -> `CPlayer::pc_NewPosStart` (`0x14008A920`)
    /// & `CPlayer::Create` (`0x140020F80`).
    /// Returns `true` when `[29, 2]` `_billing_inform_zocl` carries a valid non-zero expiration
    /// date (`_SYSTEMTIME` with `wYear > 0 && wMonth > 0 && wDay > 0`). Never emits `[29, 2]`
    /// for free/unlimited accounts (`iType <= 1`) or zeroed `0-0-0` dates (even when `iType == 2 | 5`
    /// with `remain_min > 0`), preventing the native 4.15 client notice
    /// `(null) : Allowed to use until 0(year) 0(month) 0(day)`.
    pub(crate) fn should_emit_billing_inform(
        i_type: i16,
        remain_min: i32,
        end_date: &zs_protocol::_SYSTEMTIME,
    ) -> bool {
        if i_type <= 1 {
            return false;
        }
        let has_valid_end_date = end_date.wYear > 0 && end_date.wMonth > 0 && end_date.wDay > 0;
        if !has_valid_end_date {
            return false;
        }
        if i_type == 2 || i_type == 5 {
            return remain_min > 0;
        }
        true
    }

    /// Finalizes the 10-packet download burst, registers the player in `CMapData` sparse `sector_players`,
    /// emits `[29, 2]` `_billing_inform_zocl` (only for timed/expiring accounts with valid `stEndDate`)
    /// and `[3, 2]` `_new_pos_start_result_zocl`, broadcasts `[3, 36]` `_other_new_view_zocl` to AOI
    /// peers, and sends `[4, 9]` `_player_fixpositon_zocl` of existing AOI peers!
    pub fn pc_NewPosStart(
        &mut self,
        slot: u16,
        payload: &[u8],
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let Ok(req) = _new_pos_start_request_clzo::decode(payload) else {
            self.close_slot_with_reason(slot, Some((3, 1)), "new_pos_start_decode_failed", gate_out);
            return;
        };
        if req.byMapInMode >= 9 {
            self.close_slot_with_reason(slot, Some((3, 1)), "new_pos_start_invalid_map_in_mode", gate_out);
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
        if self.players[idx].booster_effect_slot().is_some() {
            self.players[idx].m_byMoveType = 2;
        }
        // Native `CPlayer::Create` clears the cached state and calls `SenseState` (`.c:50120`,
        // `.c:50364`), so the player also receives `[4, 25]` about itself. The client enables the
        // Booster skill icon only from that packet (`sub_4521B0` -> `sub_48F650`).
        self.SendMsg_EconomyInform(slot, gate_out);
        self.players[idx].m_dwLastState = 0;
        self.SenseState(slot, gate_out);

        let user = &self.users[idx];
        let emit_billing = Self::should_emit_billing_inform(
            user.m_iBillingType,
            user.m_lRemainTime,
            &user.m_stEndDate,
        );
        tracing::info!(
            account_serial = user.m_dwAccountSerial,
            i_type = user.m_iBillingType,
            by_payment_type = user.m_byPaymentType,
            remain_min = user.m_lRemainTime,
            end_year = user.m_stEndDate.wYear,
            end_month = user.m_stEndDate.wMonth,
            end_day = user.m_stEndDate.wDay,
            emit_billing,
            "pc_NewPosStart [29, 2] billing inform evaluation"
        );
        if emit_billing {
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
        }

        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _new_pos_start_result_zocl {
                byMapInMode: req.byMapInMode,
            }
            .encode(),
        });

        // Re-emit persisted SFCont buffs/debuffs with remaining time on world entry (S2)
        let now_sec = current_unix_u32();
        for cat in &self.players[idx].m_SFCont {
            for eff in cat {
                if !eff.m_bExist {
                    continue;
                }
                let elapsed = now_sec.saturating_sub(eff.m_dwStartSec);
                let rem = u32::from(eff.m_wDurSec).saturating_sub(elapsed);
                if rem == 0 {
                    continue;
                }
                let rem_u16 = rem.min(u32::from(u16::MAX)) as u16;
                let eff_bit = zs_protocol::combat_wire::CalcEffectBit(
                    u16::from(eff.m_byEffectCode),
                    eff.m_wEffectIndex,
                );
                gate_out.push(ClientGateCommand::SendFrame {
                    slot,
                    frame: zs_protocol::combat_wire::_effect_add_inform_zocl {
                        byLv: eff.m_byLv.max(1),
                        wEffectCode: eff_bit,
                        wDurSec: rem_u16,
                        dwPlayerSerial: eff.m_dwPlayerSerial,
                        wszPlayerName: eff.m_wszPlayerName.clone(),
                    }
                    .encode(),
                });
                gate_out.push(ClientGateCommand::SendFrame {
                    slot,
                    frame: zs_protocol::combat_wire::_effect_start_inform_zocl {
                        byLv: eff.m_byLv.max(1),
                        wEffectCode: eff_bit,
                        wDurSec: rem_u16,
                    }
                    .encode(),
                });
            }
        }

        let me = &self.players[idx];
        let my_new_view = _other_new_view_zocl {
            wIndex: slot,
            dwSerial: me.m_dwAvatorSerial,
            wEquipVer: me.m_wEquipVer,
            zPos: float_to_short3(me.m_fCurPos),
            byRaceCode: me.m_byRaceCode,
            byViewType: req.byMapInMode,
            dwStateFlag: me.m_dwLastState,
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
                    dwStateFlag: peer.compute_state_flag(),
                    dwStateFlagEx: 0,
                    byColor: 0xFF,
                }
                .encode(),
            });
        }

        // Send AOI monsters (`[4, 11]` / `[4, 22]`), NPCs (`[4, 12]`), M7 summons/units/towers/traps, and M8 Chip War / Atmosphere
        self.send_aoi_monsters_to_player(slot, gate_out);
        self.send_aoi_npcs_to_player(slot, gate_out);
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

#[cfg(test)]
mod billing_inform_tests {
    use super::*;
    use crate::SimConfig;
    use zs_protocol::_SYSTEMTIME;

    fn make_systemtime(year: u16, month: u16, day: u16) -> _SYSTEMTIME {
        _SYSTEMTIME {
            wYear: year,
            wMonth: month,
            wDay: day,
            ..Default::default()
        }
    }

    #[test]
    fn billing_inform_suppressed_for_free_or_zero_date_and_emitted_for_timed_accounts() {
        let mut sim = CMainThread::new(SimConfig::default(), vec![]);
        sim.users[0].m_bActive = true;
        sim.players[0].m_bLoad = true;
        sim.players[0].m_dwAvatorSerial = 101;

        // 1. Free / unlimited account (iType = 1, zeroed stEndDate) must NOT emit [29, 2]
        sim.users[0].m_iBillingType = 1;
        sim.users[0].m_byPaymentType = 0;
        sim.users[0].m_lRemainTime = 0;
        sim.users[0].m_stEndDate = _SYSTEMTIME::default();

        let mut out = Vec::new();
        sim.pc_NewPosStart(0, &[0u8], &mut out);
        assert!(
            !out.iter().any(|cmd| matches!(
                cmd,
                ClientGateCommand::SendFrame { frame, .. } if frame.type0 == 29 && frame.type1 == 2
            )),
            "free/unlimited account must not emit [29, 2] with zeroed date"
        );
        assert!(out.iter().any(|cmd| matches!(
            cmd,
            ClientGateCommand::SendFrame { frame, .. } if frame.type0 == 3 && frame.type1 == 2
        )));

        // 2. Non-minute billing type with zeroed stEndDate must NOT emit [29, 2]
        sim.users[0].m_iBillingType = 3;
        sim.users[0].m_lRemainTime = 0;
        sim.users[0].m_stEndDate = _SYSTEMTIME::default();
        out.clear();
        sim.pc_NewPosStart(0, &[0u8], &mut out);
        assert!(!out.iter().any(|cmd| matches!(
            cmd,
            ClientGateCommand::SendFrame { frame, .. } if frame.type0 == 29 && frame.type1 == 2
        )));

        // 3. Expiring date-based account (iType = 3, 2027-06-15) MUST emit [29, 2]
        let end_date = make_systemtime(2027, 6, 15);
        sim.users[0].m_iBillingType = 3;
        sim.users[0].m_byPaymentType = 1;
        sim.users[0].m_lRemainTime = 0;
        sim.users[0].m_stEndDate = end_date;
        out.clear();
        sim.pc_NewPosStart(0, &[0u8], &mut out);
        let billing_frame = out.iter().find_map(|cmd| match cmd {
            ClientGateCommand::SendFrame { frame, .. } if frame.type0 == 29 && frame.type1 == 2 => {
                Some(frame)
            }
            _ => None,
        });
        assert!(billing_frame.is_some(), "expiring date account must emit [29, 2]");
        if let Some(frame) = billing_frame {
            assert_eq!(frame.payload.len(), 23);
            assert_eq!(&frame.payload[7..23], &end_date.to_bytes());
        }

        // 4. Minute-based timed account with zeroed 0-0-0 stEndDate MUST be suppressed
        sim.users[0].m_iBillingType = 2;
        sim.users[0].m_byPaymentType = 2;
        sim.users[0].m_lRemainTime = 120;
        sim.users[0].m_stEndDate = _SYSTEMTIME::default();
        out.clear();
        sim.pc_NewPosStart(0, &[0u8], &mut out);
        assert!(
            !out.iter().any(|cmd| matches!(
                cmd,
                ClientGateCommand::SendFrame { frame, .. } if frame.type0 == 29 && frame.type1 == 2
            )),
            "minute-based timed account with 0-0-0 stEndDate must NOT emit [29, 2]"
        );

        // 5. Minute-based timed account with valid non-zero stEndDate MUST emit [29, 2]
        sim.users[0].m_stEndDate = end_date;
        out.clear();
        sim.pc_NewPosStart(0, &[0u8], &mut out);
        assert!(
            out.iter().any(|cmd| matches!(
                cmd,
                ClientGateCommand::SendFrame { frame, .. } if frame.type0 == 29 && frame.type1 == 2
            )),
            "minute-based timed account with valid stEndDate must emit [29, 2]"
        );
    }

    #[test]
    fn force_skill_and_class_skill_dispatch_on_native_type0_17() {
        let mut sim = CMainThread::new(SimConfig::default(), vec![]);
        sim.users[0].m_bActive = true;
        sim.players[0].m_bLoad = true;
        sim.players[0].m_bLive = true;
        sim.players[0].m_dwAvatorSerial = 101;
        sim.players[0].m_dwFP = 500;
        sim.players[0].m_dwSP = 500;
        let ip = [127, 0, 0, 1];
        let mut gate_out = Vec::new();
        let mut auth_out = Vec::new();
        let mut dqs_out = Vec::new();

        let dst = zs_protocol::combat_wire::_CHRID {
            byID: 0,
            wIndex: 0,
            dwSerial: 101,
        };
        // Native (17, 4) SkillRequest must dispatch and emit [17, 10] effect add inform
        let skill_frame = _class_skill_request_clzo {
            wSkillIndex: 1,
            idDst: dst,
            byAttackSerial: 1,
            wConsumeItemSerial: [0xFFFF; 3],
        }
        .encode(_class_skill_request_clzo::SKILL_TYPE1);
        assert_eq!((skill_frame.type0, skill_frame.type1), (17, 4));
        sim.ClientLineAnalysis(0, ip, &skill_frame, &mut gate_out, &mut auth_out, &mut dqs_out);
        assert!(
            !gate_out.is_empty(),
            "native (17, 4) SkillRequest must dispatch via ClientLineAnalysis"
        );

        // Stale wrong-type0 (6, 4) must NOT dispatch
        gate_out.clear();
        let stale_frame = RfFrame::new(6, 4, skill_frame.payload.clone());
        sim.ClientLineAnalysis(0, ip, &stale_frame, &mut gate_out, &mut auth_out, &mut dqs_out);
        assert!(gate_out.is_empty(), "stale (6, 4) must not dispatch");
    }

    #[test]
    fn live_playtest_ui_macro_honor_buddy_and_guard_opcodes() {
        let mut sim = CMainThread::new(SimConfig::default(), vec![]);
        sim.users[0].m_bActive = true;
        sim.players[0].m_bLoad = true;
        sim.players[0].m_bLive = true;
        let ip = [127, 0, 0, 1];
        let mut gate_out = Vec::new();
        let mut auth_out = Vec::new();
        let mut dqs_out = Vec::new();

        // 1. Block reports: [13, 30] Party, [13, 31] Whisper, [13, 32] Trade, [13, 35] GuildBattle
        for (t1, val) in [(30u8, 1u8), (31, 1), (32, 1), (35, 1)] {
            let f = RfFrame::new(13, t1, vec![val]);
            sim.ClientLineAnalysis(0, ip, &f, &mut gate_out, &mut auth_out, &mut dqs_out);
        }
        assert!(sim.players[0].m_bBlockParty);
        assert!(sim.players[0].m_bBlockWhisper);
        assert!(sim.players[0].m_bBlockTrade);
        assert!(sim.players[0].m_bBlockGuildBattleMsg);

        // 2. [13, 17] AlterLinkBoardSlotRequest: empty lock update (2B) + slot write (6B)
        let f_lb_empty = RfFrame::new(13, 17, vec![1u8, 0u8]);
        sim.ClientLineAnalysis(0, ip, &f_lb_empty, &mut gate_out, &mut auth_out, &mut dqs_out);
        assert_eq!(sim.players[0].m_byLinkLock, 1);
        let f_lb_set = RfFrame::new(13, 17, vec![0u8, 1u8, 4u8, 1u8, 0x34u8, 0x12u8]);
        sim.ClientLineAnalysis(0, ip, &f_lb_set, &mut gate_out, &mut auth_out, &mut dqs_out);
        assert_eq!(sim.players[0].m_byLinkLock, 0);
        assert_eq!(sim.players[0].m_wLinkBoard[4], 0x1234);

        // 3. [13, 36] PlayerMacroUpdate (954B) persists into [3, 49] -> [3, 50] download
        let mut macro_raw = vec![0u8; 954];
        macro_raw[0] = 0x5A;
        macro_raw[953] = 0xA5;
        let f_macro = RfFrame::new(13, 36, macro_raw.clone());
        sim.ClientLineAnalysis(0, ip, &f_macro, &mut gate_out, &mut auth_out, &mut dqs_out);
        gate_out.clear();
        let f_macro_dl = RfFrame::new(3, 49, vec![]);
        sim.ClientLineAnalysis(0, ip, &f_macro_dl, &mut gate_out, &mut auth_out, &mut dqs_out);
        assert!(gate_out.iter().any(|c| matches!(
            c,
            ClientGateCommand::SendFrame { frame, .. }
                if frame.type0 == 3 && frame.type1 == 50 && frame.payload.as_ref() == macro_raw.as_slice()
        )));

        // 4. [13, 104] NotifyRaceBossCryMsg -> [13, 105] (650B)
        gate_out.clear();
        let f_cry = RfFrame::new(13, 104, vec![0u8]);
        sim.ClientLineAnalysis(0, ip, &f_cry, &mut gate_out, &mut auth_out, &mut dqs_out);
        assert!(gate_out.iter().any(|c| matches!(
            c,
            ClientGateCommand::SendFrame { frame, .. }
                if frame.type0 == 13 && frame.type1 == 105 && frame.payload.len() == 650
        )));

        // 5. [27, 111] GuildHonorListRequest -> [27, 112] (2B, echoing byUI)
        gate_out.clear();
        let f_honor = RfFrame::new(27, 111, vec![3u8]);
        sim.ClientLineAnalysis(0, ip, &f_honor, &mut gate_out, &mut auth_out, &mut dqs_out);
        assert!(gate_out.iter().any(|c| matches!(
            c,
            ClientGateCommand::SendFrame { frame, .. }
                if frame.type0 == 27 && frame.type1 == 112 && frame.payload.as_ref() == [0u8, 3u8]
        )));

        // 6. [31, 3] BuddyDownloadRequest -> [31, 4] (3B: wDataSize=1, byBudNum=0), once per session
        gate_out.clear();
        let f_buddy = RfFrame::new(31, 3, vec![0u8]);
        sim.ClientLineAnalysis(0, ip, &f_buddy, &mut gate_out, &mut auth_out, &mut dqs_out);
        assert!(gate_out.iter().any(|c| matches!(
            c,
            ClientGateCommand::SendFrame { frame, .. }
                if frame.type0 == 31 && frame.type1 == 4 && frame.payload.as_ref() == [1u8, 0u8, 0u8]
        )));
        gate_out.clear();
        sim.ClientLineAnalysis(0, ip, &f_buddy, &mut gate_out, &mut auth_out, &mut dqs_out);
        assert!(gate_out.is_empty(), "duplicate [31, 3] must be ignored once downloaded");

        // 7. SynaptixGuard custom extensions [85, 17/18/20] are silent no-ops (no CloseSlot)
        gate_out.clear();
        for (t1, len) in [(17u8, 7usize), (18, 1), (20, 4)] {
            let f = RfFrame::new(85, t1, vec![0u8; len]);
            sim.ClientLineAnalysis(0, ip, &f, &mut gate_out, &mut auth_out, &mut dqs_out);
        }
        assert!(gate_out.is_empty());
    }

    #[test]
    fn player_linkboard_and_macro_persist_across_logout_and_reload() {
        let mut sim = CMainThread::new(SimConfig::default(), vec![]);
        sim.users[0].m_bActive = true;
        sim.players[0].m_bLoad = true;
        sim.players[0].m_bLive = true;
        sim.players[0].m_dwAvatorSerial = 777;
        sim.players[0].m_bySlotIndex = 0;
        sim.players[0].m_wszAvatorName = "HotbarHero".to_string();
        sim.players[0].m_szClassCode = "BWB0".to_string();

        let ip = [127, 0, 0, 1];
        let mut gate_out = Vec::new();
        let mut auth_out = Vec::new();
        let mut dqs_out = Vec::new();

        // Mutate LinkBoard slot 7 -> 0x0456 with lock=1 via [13, 17]
        let f_lb = RfFrame::new(13, 17, vec![1u8, 1u8, 7u8, 2u8, 0x56u8, 0x04u8]);
        sim.ClientLineAnalysis(0, ip, &f_lb, &mut gate_out, &mut auth_out, &mut dqs_out);
        assert_eq!(sim.players[0].m_byLinkLock, 1);
        assert_eq!(sim.players[0].m_wLinkBoard[7], 0x0456);

        // Mutate 954B macro blob via [13, 36]
        let mut macro_blob = vec![0u8; 954];
        macro_blob[0] = 0x3C;
        macro_blob[400] = 0x7E;
        macro_blob[953] = 0xC3;
        let f_macro = RfFrame::new(13, 36, macro_blob.clone());
        sim.ClientLineAnalysis(0, ip, &f_macro, &mut gate_out, &mut auth_out, &mut dqs_out);

        // Export on logout and reload into a fresh slot via CPlayer::Load
        let saved_rec = sim.players[0].to_character_record(9001, "hotbar_acct");
        assert_eq!(saved_rec.link_lock, 1);
        assert_eq!(saved_rec.link_board[7], 0x0456);
        assert_eq!(saved_rec.macro_raw.as_deref(), Some(macro_blob.as_slice()));

        sim.players[1].Load(&saved_rec, None, &[]);
        sim.users[1].m_bActive = true;
        assert_eq!(sim.players[1].m_byLinkLock, 1);
        assert_eq!(sim.players[1].m_wLinkBoard[7], 0x0456);
        assert_eq!(sim.players[1].m_wLinkBoard[0], u16::MAX);
        assert_eq!(
            sim.players[1].m_MacroRaw.as_deref(),
            Some(macro_blob.as_slice())
        );

        // Verify [3, 46] -> [3, 45] and [3, 49] -> [3, 50] emit persisted state on relogin
        gate_out.clear();
        sim.SendMsg_LinkBoardDownloadResult(1, &mut gate_out);
        sim.SendMsg_MacroRequest(1, &mut gate_out);

        let lb_frame = gate_out
            .iter()
            .find_map(|c| match c {
                ClientGateCommand::SendFrame { slot: 1, frame }
                    if frame.type0 == 3 && frame.type1 == 45 =>
                {
                    Some(frame)
                }
                _ => None,
            })
            .expect("[3, 45] linkboard download frame expected");
        assert_eq!(lb_frame.payload.len(), _linkboard_download_result_zocl::PAYLOAD_LEN);
        assert_eq!(u16::from_le_bytes([lb_frame.payload[14], lb_frame.payload[15]]), 0x0456);

        assert!(gate_out.iter().any(|c| matches!(
            c,
            ClientGateCommand::SendFrame { slot: 1, frame }
                if frame.type0 == 3 && frame.type1 == 50 && frame.payload.as_ref() == macro_blob.as_slice()
        )));
    }

    #[test]
    fn synaptix_ping_0xfff8_echoes_4byte_timestamp_unchanged() {
        let mut sim = CMainThread::new(SimConfig::default(), vec![]);
        sim.users[0].m_bActive = true;
        sim.players[0].m_bLoad = true;
        sim.players[0].m_bLive = true;

        let tick_ms = 0xDEAD_BEEFu32.to_le_bytes().to_vec();
        let ping = RfFrame::new(0xF8, 0xFF, tick_ms.clone());
        let mut gate_out = Vec::new();
        let mut auth_out = Vec::new();
        let mut dqs_out = Vec::new();

        sim.ClientLineAnalysis(
            0,
            [127, 0, 0, 1],
            &ping,
            &mut gate_out,
            &mut auth_out,
            &mut dqs_out,
        );

        let pong = gate_out
            .iter()
            .find_map(|c| match c {
                ClientGateCommand::SendFrame { slot: 0, frame }
                    if frame.type0 == 0xF8 && frame.type1 == 0xFF =>
                {
                    Some(frame)
                }
                _ => None,
            })
            .expect("expected (0xF8, 0xFF) pong echo");
        assert_eq!(pong.payload.as_ref(), tick_ms.as_slice());
    }

    #[test]
    fn playtest_bug_6_and_7_target_hp_basis_points_and_firecracker_opcode() {
        let mut sim = CMainThread::new(SimConfig::default(), vec![]);
        sim.users[0].m_bActive = true;
        sim.players[0].m_bLoad = true;
        sim.players[0].m_bLive = true;
        sim.players[0].m_dwAvatorSerial = 4242;
        sim.players[0].m_wMapIndex = 0;

        // Bug 6: Monster at 100% HP -> wHPRate == 10_000; at 50% HP -> wHPRate == 5_000
        sim.monsters[0].m_bLive = true;
        sim.monsters[0].m_wIndex = 0;
        sim.monsters[0].m_dwObjSerial = 8888;
        sim.monsters[0].m_dwHP = 4_000;
        sim.monsters[0].m_dwMaxHP = 4_000;
        let ip = [127, 0, 0, 1];
        let mut gate_out = Vec::new();
        let mut auth_out = Vec::new();
        let mut dqs_out = Vec::new();

        let tgt_req = zs_protocol::init_wire::_set_target_object_request_clzo {
            byKind: 0,
            byID: zs_protocol::monster_wire::OBJ_ID_MONSTER,
            wIndex: 0,
            dwSerial: 8888,
        };
        sim.pc_SetTargetObjectRequest(0, &tgt_req, &mut gate_out);
        let resp_full = gate_out
            .iter()
            .find_map(|c| c.frame_for_slot(0).filter(|f| (f.type0, f.type1) == (13, 27)))
            .expect("expected [13, 27] target response");
        let hp_rate_full = u16::from_le_bytes([resp_full.payload[7], resp_full.payload[8]]);
        assert_eq!(hp_rate_full, 10_000, "full HP monster must report 10,000 basis points");

        sim.monsters[0].m_dwHP = 2_000;
        gate_out.clear();
        sim.pc_SetTargetObjectRequest(0, &tgt_req, &mut gate_out);
        let resp_half = gate_out
            .iter()
            .find_map(|c| c.frame_for_slot(0).filter(|f| (f.type0, f.type1) == (13, 27)))
            .expect("expected [13, 27] target response at 50% HP");
        let hp_rate_half = u16::from_le_bytes([resp_half.payload[7], resp_half.payload[8]]);
        assert_eq!(hp_rate_half, 5_000, "half HP monster must report 5,000 basis points");

        // Bug 7: [7, 37] UseFireCrackerItemRequest consumes 1 stack, emits [7, 38] + [7, 39]
        sim.players[0].m_dbInven.m_pStorageList[0] = crate::inventory::_STORAGE_LIST_db_con {
            m_bLoad: true,
            m_byStorageIndex: 0,
            m_byTableCode: 32,
            m_wItemIndex: 3,
            m_dwDur: 2,
            m_wSerial: 55,
            ..Default::default()
        };
        gate_out.clear();
        let fc_frame = RfFrame::new(7, 37, 55u16.to_le_bytes().to_vec());
        sim.ClientLineAnalysis(0, ip, &fc_frame, &mut gate_out, &mut auth_out, &mut dqs_out);
        assert_eq!(sim.players[0].m_dbInven.m_pStorageList[0].m_dwDur, 1);
        assert!(
            gate_out.iter().any(|c| c.frame_for_slot(0).is_some_and(|f| (f.type0, f.type1) == (7, 38) && f.payload[0] == 0)),
            "FireCracker must emit [7, 38] result with cRet=0"
        );
        assert!(
            gate_out.iter().any(|c| match c {
                ClientGateCommand::SendFrame { slot: 0, frame }
                | ClientGateCommand::CircleReport { frame, .. } => {
                    (frame.type0, frame.type1) == (7, 39)
                }
                _ => false,
            }),
            "FireCracker must emit [7, 39] AOI inform"
        );
    }
}
