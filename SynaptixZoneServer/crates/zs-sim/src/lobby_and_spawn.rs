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
use zs_db::{current_unix_u32, CharacterName, DqsCompletion, DqsRequest};
use zs_protocol::chat_wire::{
    _guild_battle_block_report_clzo, _party_req_block_report_clzo, _trade_block_report_clzo,
};
use zs_protocol::chipwar_wire::{
    _cutting_complete_request_clzo, _enable_nuclear_control_request_clzo,
    _mine_start_request_clzo, _ore_cutting_request_clzo, _ore_into_bag_request_clzo,
    _pt_request_change_tax_rate_clzo, _select_nuclear_pos_request_clzo,
};
use zs_protocol::council_wire::_pvp_rank_list_request_clzo;
use zs_protocol::auction_wire;
use zs_protocol::combat_wire::{
    _attack_force_request_clzo, _attack_gen_request_clzo, _attack_siege_request_clzo,
    _attack_skill_request_clzo, _class_skill_request_clzo, _force_request_clzo,
    _player_revival_request_clzo,
};
use zs_protocol::economy_social_wire::{
    _d_trade_add_request_clzo,
    _d_trade_answer_request_clzo, _d_trade_ask_request_clzo, _d_trade_bet_request_clzo,
    _d_trade_del_request_clzo, _d_trade_ok_request_clzo, _post_request_clzo,
    _post_serial_request_clzo,
};
use zs_protocol::quest_wire::{
    _npc_dialog_request_clzo, _npc_quest_list_request_clzo, _npc_quest_request_clzo,
    _quest_give_up_request_clzo, _quest_select_reward_repart_clzo,
};
use zs_protocol::social_wire::{
    _alter_party_loot_share_request_clzo, _party_join_invitation_answer_clzo, _party_join_invitation_clzo,
    _party_leave_compulsion_request_clzo, _party_lock_request_clzo,
    _party_succession_request_clzo,
};
use zs_protocol::frame::RfFrame;
use zs_protocol::guild_wire::MSG_TYPE_GUILD;
use zs_protocol::stat_uncap::_effect_cancel_request_zocl;
use zs_protocol::gate_wire::{
    _add_char_request_zone, _add_char_result_zone,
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
    _cum_download_result_zocl, _exit_world_result_zocl,
    _force_download_result_zocl, _force_download_result_zocl_list, 
     _inven_download_result_zocl, _linkboard_download_result_zocl,
    _map_env_code_inform_zocl, _other_new_view_zocl,
    _other_shape_all_zocl, _other_shape_all_zocl_model, _other_shape_failure_zocl,
    _other_shape_part_zocl, _other_shape_request_clzo,
    _player_destroy_zocl, _player_fixpositon_zocl, _player_macro_result_zocl,
    _player_macro_update_request_clzo, _set_target_object_request_clzo,
    _unit_download_result_zocl,
};
use zs_protocol::item_wire::{
    _add_bag_request_clzo, _alter_item_slot_request_clzo, _buy_store_request_clzo,
    _downgrade_item_request_clzo, _embellish_request_clzo, _equip_part_request_clzo,
    _exchange_dalant_for_gold_request_clzo, _exchange_gold_for_dalant_request_clzo,
    _itembox_take_request_clzo, _limit_item_num_request_clzo, _off_part_request_clzo,
    _request_csi_buy_clzo, _res_division_request_clzo,
    _res_separation_request_clzo, _sell_store_request_clzo, _throw_storage_request_clzo,
    _trunk_download_request_clzo, _trunk_est_request_clzo, _trunk_io_merge_request_clzo,
    _trunk_io_money_request_clzo, _trunk_io_move_request_clzo,
    _trunk_io_swap_request_clzo, _upgrade_item_request_clzo, _use_potion_request_clzo,
};
use zs_protocol::summon_wire::{
    TOWER_DESTROY_LOGOUT, _animus_command_request_clzo, _animus_recall_request_clzo,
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

/// Which requests the native handlers drop without an answer: while a trade window is open
/// (`bDTradeMode`) and while the player is dead (`m_bCorpse`). Collected from every `CNetworkEX`
/// handler (`.c:189000-203800`).
fn refused_while(kind: (u8, u8)) -> (bool, bool) {
    match kind {
        (4, 26 | 28 | 31)
        | (5, _)
        | (7, 2 | 5 | 9 | 11 | 13 | 15 | 17 | 19 | 21 | 28 | 30 | 32 | 35 | 49 | 66 | 75)
        | (8, 1 | 3)
        | (12, 1 | 4 | 10 | 11)
        | (13, 21)
        | (14, 1 | 3 | 9 | 11 | 13)
        | (16, 1 | 3 | 4 | 6 | 9 | 11 | 13 | 15 | 17 | 28 | 31 | 34)
        | (17, 1 | 4 | 7 | 18 | 20 | 27 | 38 | 40..=42 | 99 | 102)
        | (18, 1 | 4)
        | (22, 1 | 3)
        | (23, 1 | 3 | 5 | 7 | 9 | 11 | 13 | 15 | 17 | 19 | 23)
        | (24, 17 | 20)
        | (28, 1 | 4)
        | (30, 3 | 23 | 30)
        | (34, 1 | 3 | 5 | 7 | 14..=16) => (true, true),
        (7, 7)
        | (13, 2 | 4 | 6 | 8 | 12 | 14)
        | (24, 3 | 9)
        | (27, 1)
        | (30, 9 | 11 | 32 | 34)
        | (34, 10 | 12 | 18 | 20 | 22 | 24) => (true, false),
        (12, 17 | 19 | 21 | 23) | (13, 22) | (18, 10 | 13 | 16 | 19 | 22) | (22, 5 | 7) => {
            (false, true)
        }
        _ => (false, false),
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
            let near = map.gather_aoi_players(sx, sy);
            let same = self.keep_layer(map_idx, self.players[idx].m_wMapLayer, near);
            let mut aoi = self.audience(slot, same);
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

    /// Closes the trade window, leaves the party and tells the buddies, before a character
    /// leaves the world (`.exe.c:51210`, `51275`).
    fn leave_social(&mut self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        self.pc_DTradeCancleRequest(slot, gate_out);
        self.pc_PartyLeaveSelfRequest(slot, true, gate_out);
        self.buddy_logoff(slot, gate_out);
    }

    /// Everything that ends when a character leaves the world, before it is saved: trade offers
    /// are unlocked and summoned things go back into the bag.
    pub(crate) fn leave_world(&mut self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        self.pc_room_logout(slot, gate_out);
        if self.m_ChatSteal.is_some_and(|(listener, _)| listener == slot) {
            self.m_ChatSteal = None;
        }
        self.ship_left(slot, true);
        self.leave_dungeon(slot, true, gate_out);
        self.war_logout(slot);
        self.council_logout(slot, gate_out);
        self.leave_social(slot, gate_out);
        self.trader_logout(usize::from(slot));
        self.guild_logoff(slot, gate_out);
        self.animus_return(slot, crate::animus::RETURN_FORCED, gate_out);
        self.return_all_towers(slot, TOWER_DESTROY_LOGOUT, gate_out);
        self.remove_machine(slot, crate::personal_automine::OWNER_LEFT, gate_out);
        self.force_pull_unit(slot, true, gate_out);
        self.remove_player_from_map_aoi(slot, 0, gate_out);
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

        self.leave_world(slot, gate_out);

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
                user.m_dwArrangePassCase0.clear();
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
                let chat_lock = user.m_bChatLock;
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
                    // The account may not chat (`.c:124756`).
                    if chat_lock {
                        let frame = RfFrame::new(2, 12, vec![1]);
                        gate_out.push(ClientGateCommand::SendFrame { slot, frame });
                    }
                    gate_out.push(ClientGateCommand::SendFrame {
                        slot,
                        frame: _not_arranged_char_inform_zocl::default().encode(),
                    });
                    if user.m_byUserDgr == 0 {
                        // Native client (`sub_56DA50`) opens existing-password prompt for any non-zero `byInformType`.
                        // Keep `byInformType = 0` when `m_szUILock_pw` is empty even if `require_uilock = false`
                        // promoted server-side `m_byUILock = 2` for `SelCharRequest` bypass.
                        let wire_inform_type =
                            if user.m_byUILock == 0 || user.m_szUILock_pw.is_empty() {
                                0
                            } else {
                                1
                            };
                        gate_out.push(ClientGateCommand::SendFrame {
                            slot,
                            frame: _uilock_inform_request_zocl {
                                byInformType: wire_inform_type,
                                byFailCount: user.m_byUILock_failcnt,
                                byHintIndex: user.m_byUILock_HintIndex,
                                byFindPassFailCount: user.m_byUILock_FindPassFailCount,
                            }
                            .encode(),
                        });
                    }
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
                            self.m_World.add_character(CharacterName {
                                serial: av.m_dwRecordNum,
                                name: av.m_wszAvatorName.clone(),
                                race_sex_code: av.m_byRaceSexCode,
                                account_serial,
                                level: av.m_byLevel,
                                pvp_point: 0.0,
                            });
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
                    let gone = std::mem::take(&mut user.m_RegedList[usize::from(slot_index)]);
                    self.m_World.forget_name(&gone.m_wszAvatorName);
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
                self.board_again(slot);
                self.elan_login(slot);
                self.note_character(slot);
                self.players[idx].m_u64NextSaveMs = self.now_ms() + 300_000;
                self.trader_find_items(slot);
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
            DqsCompletion::AvatorRenamed { id_world, avator_serial, name, ret_code } => {
                self.rename_done(id_world, avator_serial, &name, ret_code, gate_out);
            }
            DqsCompletion::CashBalanceResult { id_world, account_serial, cash_balance } => {
                self.send_cash_balance(id_world, account_serial, cash_balance, gate_out);
            }
            DqsCompletion::CashPurchaseCompleted { id_world, account_serial, request_id, result } => {
                if let Some(pos) = self
                    .m_PendingCashOrders
                    .iter()
                    .position(|o| o.request_id == request_id && o.account_serial == account_serial)
                {
                    let order = self.m_PendingCashOrders.remove(pos);
                    self.complete_cash_shop_purchase(id_world, order, result, gate_out);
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
            DqsCompletion::WorldLoaded(world) => self.world_loaded(world),
            DqsCompletion::WorldSaved { ok } => self.world_saved(ok),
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

        let (while_trading, while_dead) = refused_while((frame.type0, frame.type1));
        let p = &self.players[idx];
        if p.m_bMapIn && (while_trading && p.m_DTrade.m_bTrading || while_dead && !p.m_bLive) {
            tracing::debug!(slot, type0 = frame.type0, type1 = frame.type1, "refused in this state");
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
            (1, 22) => self.handle_alive_char_request(slot, &frame.payload, gate_out),
            // `CNetworkEX::NotifyLocalTimeRequest` (`.c:197725`): code 1 before the player is in
            // the world.
            (1, 26) => {
                let time = self.players[usize::from(slot)]
                    .m_bMapIn
                    .then(|| crate::clock::c_time(zs_db::current_unix_u32()));
                let mut body = vec![match time {
                    None => 1,
                    Some(None) => 2,
                    Some(Some(_)) => 0,
                }];
                for part in time.flatten().unwrap_or_default() {
                    body.extend(part.to_le_bytes());
                }
                Self::send_to(gate_out, slot, RfFrame::new(1, 27, body));
            }
            (2, sub) => self.dispatch_chat_packet(slot, sub, &frame.payload, gate_out),
            (13, 17) => self.handle_alter_link_board_slot_request(slot, &frame.payload, gate_out),
            (13, 25) => self.handle_alter_window_info_request(slot, &frame.payload),
            (13, 28) => self.players[idx].m_Target = None,
            (13, 30) => self.handle_party_req_block_report(slot, &frame.payload),
            (13, 31) => self.handle_whisper_block_report(slot, &frame.payload),
            (13, 32) => self.handle_trade_block_report(slot, &frame.payload),
            (13, 35) => self.handle_guild_battle_block_report(slot, &frame.payload),
            (13, 36) => self.handle_player_macro_update(slot, &frame.payload),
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
            (33, 5) => self.pc_TransShipRenewTicketRequest(slot, &frame.payload, gate_out),
            (3, 46) => self.SendMsg_LinkBoardDownloadResult(slot, gate_out),
            (3, 49) => self.SendMsg_MacroRequest(slot, gate_out),
            (7, 63) => self.pc_UseRecallTeleportItem(slot, &frame.payload, gate_out),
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
                    self.pc_ForceRequest(slot, &req, gate_out);
                }
            }
            (17, 4) => {
                if let Ok(req) = _class_skill_request_clzo::decode(4, &frame.payload) {
                    self.pc_SkillRequest(slot, 0, &req, gate_out);
                }
            }
            (17, 7) => {
                if let Ok(req) = _class_skill_request_clzo::decode(7, &frame.payload) {
                    self.pc_SkillRequest(slot, 2, &req, gate_out);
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
            (11, 24) => match frame.payload.first() {
                Some(0) | None => self.pc_InitClassRequest(slot, gate_out),
                Some(2) => self.class_refine_event(slot, gate_out),
                _ => {}
            },
            (11, 26) => self.pc_InitClassCostRequest(slot, gate_out),
            (7, 26) => self.pc_UseRecoverLossExpItemRequest(slot, &frame.payload, gate_out),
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
            (14, minor @ (15 | 17..=21 | 23 | 24 | 26)) => {
                self.automine_request(slot, minor, &frame.payload, gate_out);
            }
            (14, minor @ 42..=63) => {
                self.personal_automine_request(slot, minor, &frame.payload, gate_out);
            }
            (14, 13) => {
                if let Ok(req) = _cutting_complete_request_clzo::decode(&frame.payload) {
                    self.pc_CuttingComplete(slot, &req, gate_out);
                }
            }
            (13, 18) => {
                if let Ok(req) = _pvp_rank_list_request_clzo::decode(&frame.payload) {
                    self.pc_PvpRankListRequest(slot, req, gate_out);
                }
            }
            (56, minor) => self.election_request(slot, minor, &frame.payload, gate_out),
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
                    self.pc_SelectQuestAfterHappenEvent(slot, req.bySelectQuestIndex, gate_out);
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
            (24, 11) => {
                if let Ok(store) = zs_protocol::quest_wire::decode_npc_watching(&frame.payload) {
                    self.pc_RequestWatchingWithNPC(slot, store, gate_out);
                }
            }
            (24, 14) => {
                if let Ok(place) = zs_protocol::quest_wire::decode_brief_pass(&frame.payload) {
                    self.pc_BriefPass(slot, place, gate_out);
                }
            }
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
            (MSG_TYPE_GUILD, minor) => self.guild_request(slot, minor, &frame.payload, gate_out),
            // M9/S3 Unmanned Trader / Auction House (Major 30)
            (30, 3) => {
                if let Ok(req) = auction_wire::_a_trade_reg_item_request_clzo::decode(&frame.payload) {
                    self.pc_ATradeRegItemRequest(slot, &req, gate_out);
                }
            }
            (30, 9) => {
                if let Ok(req) = auction_wire::_a_trade_adjust_price_request_clzo::decode(&frame.payload) {
                    self.pc_ATradeAdjustPriceRequest(slot, &req, gate_out);
                }
            }
            (30, 11) => {
                if let Ok(req) = auction_wire::_a_trade_clear_item_request_clzo::decode(&frame.payload) {
                    self.pc_ATradeClearItemRequest(slot, &req, gate_out);
                }
            }
            (30, 23) => self.pc_ATradeTaxRateRequest(slot, gate_out),
            (30, 30) => {
                if let Ok(req) = auction_wire::_unmannedtrader_buy_item_request_clzo::decode(&frame.payload) {
                    self.pc_ATradeBuyItemRequest(slot, &req, gate_out);
                }
            }
            (30, 32) => {
                if let Ok(req) = auction_wire::_unmannedtrader_search_list_request_clzo::decode(&frame.payload) {
                    self.pc_ATradeRegedListRequest(slot, &req, gate_out);
                }
            }
            (30, 34) => {
                if let Ok(req) = auction_wire::_unmannedtrader_re_regist_request_clzo::decode(&frame.payload) {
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
                if let Ok(req) = zs_protocol::craft_wire::_make_item_request_clzo::decode(&frame.payload) {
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
            (7, 66) => self.pc_CharacterRenameCash(slot, &frame.payload, gate_out),
            (7, 28) => {
                if let Ok(req) = zs_protocol::craft_wire::_combine_item_request_clzo::decode(&frame.payload) {
                    self.pc_CombineItem(slot, &req, gate_out);
                }
            }
            (7, 30) => {
                if let Ok(req) = zs_protocol::craft_wire::_exchange_item_request_clzo::decode(&frame.payload) {
                    self.pc_ExchangeItem(slot, &req, gate_out);
                }
            }
            (7, 32) => {
                if let Ok(req) = zs_protocol::craft_wire::_combine_ex_item_request_clzo::decode(&frame.payload) {
                    self.pc_CombineItemEx(slot, &req, gate_out);
                }
            }
            (7, 35) => {
                if let Ok(req) = zs_protocol::craft_wire::_combine_ex_item_accept_request_clzo::decode(&frame.payload) {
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
            (4, 33) => {}
            (5, 5) => {
                if let Ok(req) = zs_protocol::notice_wire::_attack_test_request_clzo::decode(&frame.payload) {
                    self.attack_test(slot, &req, gate_out);
                }
            }
            (7, 46) => self.soccer_ball(slot, &frame.payload, gate_out),
            (11, 33) => {
                if let Ok(req) = zs_protocol::notice_wire::_pc_room_reward_info_clzo::decode(&frame.payload) {
                    self.pc_room_choice(slot, &req, gate_out);
                }
            }
            (13, 145) => self.logout_time(slot, zs_db::current_unix_u32(), gate_out),
            (52, 1) => self.boss_message(slot, &frame.payload, gate_out),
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
                self.pc_DarkHoleAnswerReenterRequest(slot, gate_out);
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
            (12, 19) => self.pc_TalikRecoverList(slot, gate_out),
            (12, 21) => {
                if let [a, b, count, ..] = frame.payload[..] {
                    self.pc_PvpCashRecover(slot, u16::from_le_bytes([a, b]), count, gate_out);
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
                                let near = map.gather_aoi_players_radius(sx, sy, 3);
                                let me = &self.players[idx];
                                recips = self.keep_layer(usize::from(me.m_wMapIndex), me.m_wMapLayer, near);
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
            (13, minor @ (37 | 39)) => {
                if let Ok(req) = zs_protocol::guild_wire::_guild_rank_request_clzo::decode(&frame.payload) {
                    self.pc_GuildRankListRequest(slot, minor == 39, &req, gate_out);
                }
            }
            (13, 106) => {
                if let Ok(req) = zs_protocol::social_wire::_set_group_target_object_request_clzo::decode(&frame.payload) {
                    self.pc_SetGroupTargetObjectRequest(slot, &req, gate_out);
                }
            }
            (13, 108) => {
                if let Ok(req) = zs_protocol::social_wire::_release_group_target_object_request_clzo::decode(&frame.payload) {
                    self.pc_ReleaseGroupTargetObjectRequest(slot, &req, gate_out);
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
            (57, 1) if self.cfg.cash_items_by_gold => {
                if self.players[idx].m_bLive && self.players[idx].m_bMapIn {
                    self.send_cash_goods(slot, i64::from(self.players[idx].m_dwGold), gate_out);
                }
            }
            (57, 1) => {
                if self.players[idx].m_bLive && self.players[idx].m_bMapIn {
                    dqs_out.push(DqsRequest::QueryCashBalance {
                        id_world: self.users[idx].m_idWorld,
                        account_serial: self.users[idx].m_dwAccountSerial,
                    });
                }
            }
            (57, 3) if self.cfg.cash_items_by_gold => {
                if let Ok(req) = _request_csi_buy_clzo::decode(&frame.payload) {
                    self.buy_cash_items_with_gold(slot, &req, gate_out);
                }
            }
            (57, 3) => {
                if let Ok(req) = _request_csi_buy_clzo::decode(&frame.payload) {
                    let account_serial = self.users[idx].m_dwAccountSerial;
                    match self.prepare_cash_shop_purchase(slot, account_serial, &req) {
                        Some(Ok(order)) => {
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
                        Some(Err(code)) => gate_out.push(Self::frame_for_slot(
                            slot,
                            zs_protocol::item_wire::cash_shop_error(code),
                        )),
                        None => {}
                    }
                }
            }
            (31, 3) => self.pc_BuddyDownloadRequest(slot, gate_out),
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
            kind if self.minor_request(slot, kind, &frame.payload, gate_out) => {}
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
    /// Native: `CNetworkEX::AliveCharRequest` (`.c:197661`), `CUserDB::Alive_Char_Request`
    /// (`.c:128849`): brings back a character that a merge of servers left out. This server never
    /// merges, `[1, 21]` always lists nobody, so the answer `[1, 23]` is a refusal every time.
    pub(crate) fn handle_alive_char_request(
        &mut self,
        slot: u16,
        payload: &[u8],
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        const NOT_ALLOWED: u8 = 50;
        const NOT_FOUND: u8 = 57;
        const PASS_SLOTS: usize = 50;
        let now = self.now_ms();
        let bad = "alive_char_decode_failed";
        let &[case @ 0..=1, a, b, c, d, .., to @ 0..=2] = payload else {
            return self.close_slot_with_reason(slot, Some((1, 22)), bad, gate_out);
        };
        if payload.len() != 23 {
            return self.close_slot_with_reason(slot, Some((1, 22)), bad, gate_out);
        }
        let serial = u32::from_le_bytes([a, b, c, d]);
        let user = &mut self.users[usize::from(slot)];
        let wait = if case == 1 { 5_000 } else { 120_000 };
        if user.m_u64AliveCharacterCheckMs.is_some_and(|last| now.saturating_sub(last) < wait) {
            return;
        }
        user.m_u64AliveCharacterCheckMs = Some(now);
        let used = user.m_RegedList[usize::from(to)].m_bySlotIndex != 0xFF;
        let passed = case == 0 || user.m_dwArrangePassCase0.contains(&serial);
        let code = if used || !passed { NOT_ALLOWED } else { NOT_FOUND };
        if case == 0 && user.m_dwArrangePassCase0.len() < PASS_SLOTS {
            user.m_dwArrangePassCase0.push(serial);
        }
        let mut body = vec![0u8; 5 + zs_protocol::gate_wire::_REGED_AVATOR_DB::SIZE];
        body[0] = code;
        gate_out.push(ClientGateCommand::SendFrame { slot, frame: RfFrame::new(1, 23, body) });
    }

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
        self.leave_world(slot, gate_out);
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
        let p = &self.players[usize::from(slot)];
        let guild = self.guild_of(slot).map(|(g, _)| g);
        let guild_grade = if p.m_byGuildMasterGrade > 0 { p.m_byGuildMasterGrade } else { 0 };
        let bonus = crate::guild::master_bonus_percent(guild_grade);
        let mut equip_list = [_base_download_result_zocl_list_equip::default(); 8];
        for (i, dst) in equip_list.iter_mut().enumerate() {
            if p.m_EquipKey[i] >= 0 {
                dst.sTableCode = i as i8;
                dst.wItemIndex = p.m_EquipKey[i] as u16;
                dst.dwUptInfo = p.m_EquipUpt[i];
                let item = &p.m_dbEquip.m_pStorageList[i];
                (dst.byCsMethod, dst.dwT) = (item.m_byCsMethod, item.m_dwT);
            }
        }

        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _base_download_result_zocl {
                byRetCode: 0,
                wZoneIndex: slot,
                dwExpRate: p.exp_rate(self.data_tables.as_deref()),
                // The classes before the current one (`.c:103363`).
                wClassHistory: p.m_wClassHistory,
                dPvpPoint: p.m_dPvpPoint,
                dPvpCashBag: p.m_dPvpCash,
                dPvpTempCash: p.m_PvpDay.m_dTempCash,
                dwPvpRank: self.m_Ranking.entry(p.m_dwAvatorSerial).map_or(0, |e| e.m_dwRank),
                byPvpClass: p.m_byPvpGrade,
                byHolyMasterState: self.m_HolySys.holy_master_state(),
                dwGuildSerial: guild.map_or(u32::MAX, |g| g.m_dwSerial),
                byHonorGuildRank: guild
                    .map_or(0xFF, |g| self.m_GuildMgr.honor_rank(p.race_index(), g.m_dwSerial)),
                byGuildGrade: guild_grade,
                byEffectValue: [bonus; 2],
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
                // Native: `m_dbTrunk.m_nUsedNum` (`.c:103388`). Zero makes the client offer
                // "Set-up storage" in place of "Storage" (client `.c:325600` area, byte 264).
                byUseTrunkSlotNum: p.m_Trunk.m_byTrunkSlotNum,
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
                wleftResList: p.left_resources(),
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
                    .m_dbAnimus
                    .m_pStorageList
                    .iter()
                    .filter(|c| c.m_bLoad)
                    .map(|c| zs_protocol::init_wire::_animus_download_result_zocl_list {
                        sItemIndex: c.m_wItemIndex as i8,
                        dwExp: c.m_dwDur,
                        dwParam: c.m_dwLv,
                        byCsMethod: c.m_byCsMethod,
                        dwT: c.m_dwT,
                    })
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
        Self::send_to(gate_out, slot, self.automine_bag(slot));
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
        // The places of the windows come along (`.c:103980-103985`).
        let w = p.m_WindowInfo;
        let linkboard = _linkboard_download_result_zocl {
            wLinkBoard: p.link_board_for_client(),
            byLinkLock: p.m_byLinkLock,
            dwSkill: [w[0], w[1]],
            dwForce: [w[2], w[3]],
            dwCharacter: [w[4], w[5]],
            dwAnimus: [w[6], w[7]],
            dwInven: w[8],
            dwInvenWindow: [w[9], w[10], w[11], w[12], w[13]],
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
            p.set_link(entry);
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
                let aoi = self.keep_layer(map_idx, self.players[idx].m_wMapLayer, aoi);
                self.guild_battle_objects_in_sight(slot, map_idx, None, (sx, sy), gate_out);
                for peer in aoi.iter_slots() {
                    if peer != slot {
                        aoi_peers.push(peer);
                    }
                }
            }
        }
        self.players[idx].m_bMapIn = true;
        self.players[idx].m_bMove = false;
        let first_time = !std::mem::replace(&mut self.players[idx].m_bBuddyLogin, true);
        if first_time {
            self.hide_abroad_at_login(slot);
            self.buddy_login(slot, gate_out);
            self.guild_login(slot, gate_out);
            self.resend_pending_combine(slot, gate_out);
            self.send_radar_delay(slot, gate_out);
            self.send_ore_amount(slot, gate_out);
            self.send_order_view(slot, gate_out);
            self.war_login(slot, gate_out);
            self.council_login(slot, gate_out);
            self.tell_boss_record(slot, gate_out);
            self.greet(slot, gate_out);
            self.long_absence(slot, gate_out);
            self.potion_login(slot, gate_out);
            self.restore_towers(slot, gate_out);
            self.informs_at_login(slot, gate_out);
            self.time_limit_login(slot, zs_db::current_unix_u32(), gate_out);
            self.ship_login(slot, gate_out);
            self.action_points_at_login(slot, gate_out);
            self.reset_action_points(slot, gate_out);
            if !std::mem::replace(&mut self.players[idx].m_bStarted, true)
                && self.players[idx].m_byLevel == 1
            {
                // `.c:50610-50614`
                self.quest_event(slot, zs_data::quest_tables::EVENT_LEVEL_UP, "1", gate_out);
                self.give_starter_boxes(slot, gate_out);
            }
            self.cash_events_at_login(slot, zs_db::current_unix_u32(), gate_out);
            self.pc_room_login(slot, gate_out);
            // Away for 30 days (`.c:50846`): not in the ranking of the race.
            let last = self.players[idx].m_dwLastConnUnix;
            if last != 0 && zs_db::current_unix_u32().saturating_sub(last) > 30 * 86_400 {
                Self::send_to(gate_out, slot, RfFrame::new(59, 3, 1i32.to_le_bytes().to_vec()));
            }
            self.elan_told(slot, gate_out);
            // `SendMsg_BuyCashItemMode` (`.c:50904`): 0 when gold buys the goods of the cash shop.
            let mode = u8::from(!self.cfg.cash_items_by_gold);
            Self::send_to(gate_out, slot, RfFrame::new(59, 17, vec![mode]));
        }
        if !first_time {
            self.ship_entered(slot, gate_out);
        }
        self.guild_battle_map_in(slot, gate_out);
        self.send_bombs_in_the_air(slot, gate_out);
        self.trader_complete_create(slot, gate_out);
        self.send_party_member_pos(slot, gate_out);
        self.check_region(slot, gate_out);
        self.check_group_targets(slot, gate_out);
        self.players[idx].m_dwMoveCount = 0;
        if self.players[idx].booster_effect_slot().is_some() {
            self.players[idx].m_byMoveType = 2;
        }
        // Native `CPlayer::Create` clears the cached state and calls `SenseState` (`.c:50120`,
        // `.c:50364`), so the player also receives `[4, 25]` about itself. The client enables the
        // Booster skill icon only from that packet (`sub_4521B0` -> `sub_48F650`).
        self.SendMsg_EconomyInform(slot, gate_out);
        self.players[idx].m_dwLastState = 0;
        self.players[idx].m_dwLastStateEx = 0;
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
            dwStateFlagEx: self.player_state_flag_ex(me),
            wLastEffectCode: 0xFFFF,
            byColor: me.m_byBattleColor,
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
                recipients: self.audience(slot, peer_set),
                except_slot: Some(slot),
                frame: my_new_view,
            });
        }

        for peer_slot in aoi_peers {
            let p_idx = usize::from(peer_slot);
            if p_idx >= MAX_PLAYER || !self.players[p_idx].m_bMapIn || !self.may_see(slot, peer_slot) {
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
                    dwStateFlag: self.player_state_flag(peer),
                    dwStateFlagEx: self.player_state_flag_ex(peer),
                    byColor: peer.m_byBattleColor,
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
        self.send_machines_to(slot, gate_out);
        self.send_dark_hole_to(slot, gate_out);
        self.send_return_gates_to(slot, gate_out);
        self.send_aoi_chipwar_to_player(slot, gate_out);
        self.send_atmosphere_snapshot_if_eligible(slot, gate_out);
        self.check_group_map_points(slot, gate_out);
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

        if !self.may_see(slot, req.wIndex) {
            return;
        }
        let tgt = &self.players[tgt_idx];
        let (special, frame, parts) = tgt.special_part();
        let mut models = [_other_shape_all_zocl_model::default(); 8];
        for (i, m) in models.iter_mut().enumerate() {
            if tgt.m_EquipKey[i] >= 0 {
                m.wPartIndex = tgt.m_EquipKey[i] as u16;
                m.byLv = GetItemUpgedLv(tgt.m_EquipUpt[i]);
            }
        }

        let honor_rank = self.m_GuildMgr.honor_rank(tgt.race_index(), tgt.m_dwGuildSerial);
        if req.byReqType == _other_shape_request_clzo::SHAPE_PART {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _other_shape_part_zocl {
                    wIndex: req.wIndex,
                    dwSerial: tgt.m_dwAvatorSerial,
                    wEquipVer: tgt.m_wEquipVer,
                    byCashChangeStateFlag: 0,
                    ModelPerPart: models,
                    byHonorGuildRank: honor_rank,
                    bySpecialPart: special,
                    byFrameIndex: frame,
                    byUnitPartIndex: parts,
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
                    dwGuildSerial: if tgt.m_dwGuildSerial == 0 { u32::MAX } else { tgt.m_dwGuildSerial },
                    wszName: tgt.m_wszAvatorName.clone(),
                    byColor: tgt.m_byBattleColor,
                    byHonorGuildRank: honor_rank,
                    bySpecialPart: special,
                    byFrameIndex: frame,
                    byUnitPartIndex: parts,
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
        let mut sim = crate::test_support::flat_world(Default::default(), None);
        crate::test_support::fighter(&mut sim, 0, 0, 101, [0.0; 3]);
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
        let f_lb_set = RfFrame::new(13, 17, vec![0u8, 1u8, 4u8, 1u8, 0x34u8, 0x02u8]);
        sim.ClientLineAnalysis(0, ip, &f_lb_set, &mut gate_out, &mut auth_out, &mut dqs_out);
        assert_eq!(sim.players[0].m_byLinkLock, 0);
        assert_eq!(sim.players[0].m_wLinkBoard[4], 0x1234, "force 0x234 with code 1");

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
        assert_eq!(sim.players[0].m_wLinkBoard[7], 0x2456);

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
        assert_eq!(saved_rec.link_board[7], 0x2456);
        assert_eq!(saved_rec.macro_raw.as_deref(), Some(macro_blob.as_slice()));

        sim.players[1].Load(&saved_rec, None, &[]);
        sim.users[1].m_bActive = true;
        assert_eq!(sim.players[1].m_byLinkLock, 1);
        assert_eq!(sim.players[1].m_wLinkBoard[7], 0x2456);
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
        assert_eq!(u16::from_le_bytes([lb_frame.payload[14], lb_frame.payload[15]]), 0x2456);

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
