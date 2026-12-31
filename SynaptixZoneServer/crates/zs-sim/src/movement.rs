//! Milestone 3 (`M3`) Encrypted Movement (`[4, 1]`, `[4, 2]`, `[4, 19]`, `[4, 31]`),
//! `CBsp` Server Ground Snap (`GetNextYposForServer` @ `0x140425D70`, `±23.0`) + EBP 3D Wall
//! Obstruction (`CanYouGoThere` @ `0x14042C3A0`), AOI Sector Diff Streaming (`PlayerBitset::diff`),
//! Encrypt-Once `CircleReport` Fan-Out (`[4, 4]`, `[4, 20]`, `[4, 25]`), and Portal / GM Teleportation
//! (`pc_MovePortal` @ `0x14008B350`, `OutOfMap` @ `0x1400274D0`, `[8, 1..2]`, `[4, 26]`, `[4, 28]`).

use zs_protocol::combat_wire::_alter_sp_inform_zocl;
use zs_protocol::notice_wire::_player_map_out_zocl;
use zs_protocol::init_wire::{
    float_to_short3, _map_env_code_inform_zocl, _player_destroy_zocl, _player_fixpositon_zocl,
};
use zs_protocol::move_wire::{
    _goto_avator_request_clzo, _goto_baseportal_request_clzo, _mode_change_request_clzo,
    _move_error_result_zocl, _move_potal_request_clzo, _move_potal_result_zocl, _move_request_clzo,
    _move_type_change_request_clzo, _player_move_zocl, _player_real_move_zocl, _player_stop_clzo,
    _player_stop_zocl, _real_movpos_request_clzo, _state_inform_zocl,
};
use zs_protocol::MAX_PLAYER;
use zs_world::{CMapOperation, PlayerBitset};

use crate::effect_param::state;
use crate::{CMainThread, CPlayer, ClientGateCommand};

/// Native movement validation error codes (`CPlayer::pc_MoveNext` @ `0x14008C190`, `.c:96089-96162`):
pub const MOVE_ERR_MAP_LOADING: u8 = 1;
pub const MOVE_ERR_NO_MOVE_EFFECT: u8 = 2;
pub const MOVE_ERR_NO_RUN_EFFECT: u8 = 3;
pub const MOVE_ERR_BSP_OUT_OF_BOUNDS: u8 = 4;
pub const MOVE_ERR_NO_SP: u8 = 5;
pub const MOVE_ERR_INVALID_STATE: u8 = 6;
pub const MOVE_ERR_TRADING: u8 = 7;
pub const MOVE_ERR_DEAD: u8 = 8;
pub const MOVE_ERR_SITTING: u8 = 10;
pub const MOVE_ERR_RUBBERBAND_DIST: u8 = 11;
pub const MOVE_ERR_SIEGE: u8 = 12;
pub const MOVE_ERR_STONE: u8 = 13;

/// Native portal error codes (`CPlayer::pc_MovePortal` @ `0x14008B350`, `.c:95742-96040`):
/// Errors of `pc_MovePortal` (`.c:95700-96055`). Those of the ship are in [`crate::transport_ship`].
pub mod portal_error {
    pub const NOT_IN_MAP: u8 = 1;
    pub const TRADING: u8 = 2;
    pub const SITTING: u8 = 3;
    pub const SIEGE: u8 = 4;
    pub const NO_PORTAL: u8 = 5;
    pub const RACE: u8 = 6;
    pub const NOT_INSIDE: u8 = 7;
    pub const NO_TARGET: u8 = 8;
    pub const SHIP_LEVEL: u8 = 14;
    pub const GUILD_BATTLE: u8 = 19;
    pub const NO_TICKET: u8 = 20;
    pub const TICKET_LEVEL: u8 = 21;
    pub const LEVEL: u8 = 23;
}

impl CMainThread {
    /// Gathers current AOI [`PlayerBitset`] around `slot`'s active map & world position.
    pub fn current_aoi_for_slot(&self, slot: u16) -> PlayerBitset {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bMapIn {
            return PlayerBitset::EMPTY;
        }
        let map_idx = usize::from(self.players[idx].m_wMapIndex);
        let pos = self.players[idx].m_fCurPos;
        let Some(map) = self.maps.get(map_idx) else {
            return PlayerBitset::EMPTY;
        };
        let Some((sx, sy, _)) = map.GetSectorIndex(pos[0], pos[2]) else {
            return PlayerBitset::EMPTY;
        };
        let near = map.gather_aoi_players(sx, sy);
        self.audience(slot, self.keep_layer(map_idx, self.players[idx].m_wMapLayer, near))
    }

    /// Returns the number of players currently registered in `slot`'s active `100.0` RF-unit sector.
    #[inline]
    pub fn current_sector_player_count(&self, slot: u16) -> usize {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bMapIn {
            return 0;
        }
        let Some(flat) = self.players[idx].m_curSectorFlat else {
            return 0;
        };
        self.maps
            .get(usize::from(self.players[idx].m_wMapIndex))
            .map_or(0, |m| m.sector_player_count(flat))
    }

    /// M10 Soft AOI Culling for movement updates inside ultra-dense sectors (`> 120` players/sector).
    /// Caps movement `CircleReport` fan-out to the nearest `aoi_dense_sector_peer_cap` (`150`) peers
    /// (always retaining `slot` itself) while leaving combat, HP, death, and skill `CircleReport`
    /// calls on full-priority `current_aoi_for_slot`.
    ///
    /// Returns `(recipients, was_culled)`.
    pub fn gather_dense_move_aoi_for_slot(&self, slot: u16) -> (PlayerBitset, bool) {
        let aoi = self.current_aoi_for_slot(slot);
        let sector_pop = self.current_sector_player_count(slot);
        let threshold = self.cfg.aoi_dense_sector_threshold;
        let peer_cap = self.cfg.aoi_dense_sector_peer_cap;

        if threshold == 0
            || peer_cap == 0
            || sector_pop < threshold
            || (aoi.count() as usize) <= peer_cap
        {
            return (aoi, false);
        }

        let origin = self.players[usize::from(slot)].m_fCurPos;
        let mut candidates: Vec<(u16, f32)> = Vec::with_capacity(aoi.count() as usize);
        for peer in aoi.iter_slots() {
            if peer == slot {
                continue;
            }
            let p = &self.players[usize::from(peer)];
            let dx = p.m_fCurPos[0] - origin[0];
            let dz = p.m_fCurPos[2] - origin[2];
            candidates.push((peer, dx * dx + dz * dz));
        }

        let keep_peers = peer_cap.saturating_sub(1);
        if candidates.len() > keep_peers {
            candidates.select_nth_unstable_by(keep_peers, |a, b| a.1.total_cmp(&b.1));
            candidates.truncate(keep_peers);
        }

        let mut capped = PlayerBitset::EMPTY;
        capped.insert(slot);
        for (peer, _) in candidates {
            capped.insert(peer);
        }
        (capped, true)
    }

    /// Validates `candidate_pos` against `CMapData::IsMapIn` (`0x1401285B0`) and
    /// `CLevel::GetNextYposForServer` (`0x140425D70`, `.c:96125`, `.c:96280`, `.c:96371`).
    /// Native `pc_MoveNext` / `pc_RealMovPos` / `pc_MoveStop` probe around `pfCur` (`candidate_pos`)
    /// and do NOT run `CanYouGoThere` on normal strides (which caused false rollbacks on stairs/slopes).
    fn validate_and_snap_move_pos(
        &self,
        map_idx: usize,
        prev_pos: [f32; 3],
        candidate_pos: [f32; 3],
        bypass_collision: bool,
    ) -> Result<[f32; 3], u8> {
        let Some(map) = self.maps.get(map_idx) else {
            return Err(MOVE_ERR_BSP_OUT_OF_BOUNDS);
        };
        if !map.IsMapIn(candidate_pos) {
            return Err(MOVE_ERR_BSP_OUT_OF_BOUNDS);
        }
        if bypass_collision || map.m_Bsp.mNode.is_empty() {
            return Ok(candidate_pos);
        }
        let Some(snapped_y) = map
            .m_Bsp
            .GetNextYposForServer(candidate_pos, candidate_pos)
            .or_else(|| map.m_Bsp.GetNextYposForServer(prev_pos, candidate_pos))
        else {
            return Err(MOVE_ERR_BSP_OUT_OF_BOUNDS);
        };
        Ok([candidate_pos[0], snapped_y, candidate_pos[2]])
    }

    /// Updates `slot`'s `100.0` RF-unit sector registration when `(old_pos -> new_pos)` crosses
    /// a sector boundary and streams incremental AOI enter/exit packets (`PlayerBitset::diff`):
    /// - `exited` peers receive `[3, 22]` `_player_destroy_zocl` (both directions).
    /// - `entered` peers receive `[4, 21]` `_player_real_move_zocl` (if moving) or `[4, 9]` `_player_fixpositon_zocl` (if stationary).
    fn update_player_sector_and_stream_aoi_diff(
        &mut self,
        slot: u16,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        let map_idx = usize::from(self.players[idx].m_wMapIndex);
        let old_flat = self.players[idx].m_curSectorFlat;
        let old_pos = self.players[idx].m_fOldPos;
        let new_pos = self.players[idx].m_fCurPos;

        let (prev_aoi, next_aoi, old_sec, new_sec) = {
            let Some(map) = self.maps.get_mut(map_idx) else {
                return;
            };
            let Some((new_sx, new_sy, new_flat)) = map.GetSectorIndex(new_pos[0], new_pos[2])
            else {
                return;
            };
            if old_flat == Some(new_flat) {
                return;
            }
            let (old_sec, prev) = if let Some((old_sx, old_sy, _)) =
                map.GetSectorIndex(old_pos[0], old_pos[2])
            {
                (Some((old_sx, old_sy)), map.gather_aoi_players(old_sx, old_sy))
            } else {
                (None, PlayerBitset::EMPTY)
            };
            if let Some(of) = old_flat {
                map.remove_player_from_sector(of, slot);
            }
            map.insert_player_in_sector(new_flat, slot);
            self.players[idx].m_curSectorFlat = Some(new_flat);
            let next = map.gather_aoi_players(new_sx, new_sy);
            (prev, next, old_sec, (new_sx, new_sy))
        };

        let layer = self.players[idx].m_wMapLayer;
        let prev_aoi = self.keep_layer(map_idx, layer, prev_aoi);
        let next_aoi = self.keep_layer(map_idx, layer, next_aoi);
        let (mut entered, mut exited) = PlayerBitset::diff(&prev_aoi, &next_aoi);
        entered.remove(slot);
        exited.remove(slot);

        // 1. Stream AOI exits (`[3, 22]` `_player_destroy_zocl`) in both directions
        if exited.count() > 0 {
            let me_destroy = _player_destroy_zocl {
                wIndex: slot,
                dwSerial: self.players[idx].m_dwAvatorSerial,
                byState: 0,
            }
            .encode();
            gate_out.push(ClientGateCommand::CircleReport {
                recipients: self.audience(slot, exited),
                except_slot: Some(slot),
                frame: me_destroy,
            });
            for peer_slot in exited.iter_slots() {
                let p_idx = usize::from(peer_slot);
                if p_idx < MAX_PLAYER && self.players[p_idx].m_bMapIn && self.may_see(slot, peer_slot) {
                    gate_out.push(ClientGateCommand::SendFrame {
                        slot,
                        frame: _player_destroy_zocl {
                            wIndex: peer_slot,
                            dwSerial: self.players[p_idx].m_dwAvatorSerial,
                            byState: 0,
                        }
                        .encode(),
                    });
                }
            }
        }

        // 2. Stream AOI entries (`[4, 21]` if moving, `[4, 9]` if stationary) in both directions
        if entered.count() > 0 {
            let me_appear = self.build_actor_appear_frame(slot);
            gate_out.push(ClientGateCommand::CircleReport {
                recipients: self.audience(slot, entered),
                except_slot: Some(slot),
                frame: me_appear,
            });
            for peer_slot in entered.iter_slots() {
                let p_idx = usize::from(peer_slot);
                if p_idx < MAX_PLAYER && self.players[p_idx].m_bMapIn && self.may_see(slot, peer_slot) {
                    let peer_appear = self.build_actor_appear_frame(peer_slot);
                    gate_out.push(ClientGateCommand::SendFrame {
                        slot,
                        frame: peer_appear,
                    });
                }
            }
        }

        // 3. Stream monster (`[4, 11]`/`[4, 22]`/`[3, 24]`) and NPC (`[4, 12]`/`[3, 25]`) AOI diffs
        self.stream_monster_aoi_diff_for_player(slot, map_idx, old_sec, new_sec, gate_out);
        // Native: `CPlayer::AlterSec` (`.exe.c:53997`).
        self.send_party_member_pos(slot, gate_out);
        self.stream_npc_aoi_diff_for_player(slot, map_idx, old_sec, new_sec, gate_out);
        self.guild_battle_objects_in_sight(slot, map_idx, old_sec, new_sec, gate_out);
    }

    fn build_actor_appear_frame(&self, actor_slot: u16) -> zs_protocol::frame::RfFrame {
        let p = &self.players[usize::from(actor_slot)];
        if p.m_bMove {
            _player_real_move_zocl {
                wIndex: actor_slot,
                dwSerial: p.m_dwAvatorSerial,
                dwEquipVer: p.m_wEquipVer,
                byRaceCode: p.m_byRaceCode,
                zCur: float_to_short3(p.m_fCurPos),
                zTar: [p.m_fTarPos[0] as i16, p.m_fTarPos[2] as i16],
                nAddSpeed: p.calc_add_speed(),
                wLastEffectCode: 0xFFFF,
                dwStateFlag: self.player_state_flag(p),
                dwStateFlagEx: self.player_state_flag_ex(p),
                byDirect: p.m_byMoveDirect,
                byColor: 0xFF,
            }
            .encode()
        } else {
            _player_fixpositon_zocl {
                wIndex: actor_slot,
                dwSerial: p.m_dwAvatorSerial,
                wEquipVer: p.m_wEquipVer,
                byRaceCode: p.m_byRaceCode,
                zCur: float_to_short3(p.m_fCurPos),
                wLastEffectCode: 0xFFFF,
                dwStateFlag: self.player_state_flag(p),
                dwStateFlagEx: self.player_state_flag_ex(p),
                byColor: 0xFF,
            }
            .encode()
        }
    }

    fn send_move_error_and_rollback(
        &mut self,
        slot: u16,
        err_code: u8,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        let cur = self.players[idx].m_fCurPos;
        tracing::info!(
            slot,
            err_code,
            cur_x = cur[0],
            cur_y = cur[1],
            cur_z = cur[2],
            moving = self.players[idx].m_bMove,
            "Movement rejected; sending [4, 3] MoveError rollback"
        );
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _move_error_result_zocl {
                byErrCode: err_code,
                fCur: cur,
            }
            .encode(),
        });
        if self.players[idx].m_bMove {
            self.players[idx].m_bMove = false;
            let aoi = self.current_aoi_for_slot(slot);
            let stop_frame = _player_stop_zocl {
                dwSerial: self.players[idx].m_dwAvatorSerial,
                zCur: float_to_short3(cur),
            }
            .encode();
            if aoi.count() > 0 {
                gate_out.push(ClientGateCommand::CircleReport {
                    recipients: aoi,
                    except_slot: None,
                    frame: stop_frame,
                });
            } else {
                gate_out.push(ClientGateCommand::SendFrame {
                    slot,
                    frame: stop_frame,
                });
            }
        }
    }

    /// Native: `CNetworkEX::NextPoint` @ `0x1401634E0` -> `CPlayer::pc_MoveNext` @ `0x14008C190`.
    pub fn NextPoint(
        &mut self,
        slot: u16,
        payload: &[u8],
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if !self.players[idx].m_bLoad {
            return;
        }
        let plus = self.players[idx].m_byPlusKey;
        let xor = self.players[idx].m_wXorKey;
        let Ok(req) = _move_request_clzo::decode_encrypted(payload, plus, xor) else {
            self.close_slot_with_reason(slot, Some((4, 1)), "move_request_decode_failed", gate_out);
            return;
        };
        if req.byMoveType > 2 {
            self.close_slot_with_reason(slot, Some((4, 1)), "move_request_invalid_move_type", gate_out);
            return;
        }
        if req.dwSerial <= self.players[idx].m_dwMoveCount {
            return;
        }
        self.players[idx].m_dwMoveCount = req.dwSerial;

        // `CPlayer::pc_MoveNext` (`.c:96090-96120`), in this order.
        let p = &self.players[idx];
        let refused = [
            (p.m_DTrade.m_bTrading, MOVE_ERR_TRADING),
            (!p.m_bLive, MOVE_ERR_DEAD),
            (p.m_bSiegeMode || self.siege_acting(slot), MOVE_ERR_SIEGE),
            (p.m_byStandType == 1, MOVE_ERR_SITTING),
            (!p.m_bMapIn, MOVE_ERR_MAP_LOADING),
            (p.m_EP.state(state::NO_MOVE), MOVE_ERR_NO_MOVE_EFFECT),
            (p.m_EP.state(state::NO_RUN) && req.byMoveType == 1, MOVE_ERR_NO_RUN_EFFECT),
            (p.m_EP.state(state::STUN), MOVE_ERR_STONE),
        ];
        if let Some((_, code)) = refused.iter().find(|(wrong, _)| *wrong) {
            self.send_move_error_and_rollback(slot, *code, gate_out);
            return;
        }

        let is_gm = self.users[idx].m_byUserDgr > 0;
        let cur_pos = self.players[idx].m_fCurPos;
        if !is_gm
            && ((cur_pos[0] - req.fCur[0]).abs() > 100.0
                || (cur_pos[2] - req.fCur[2]).abs() > 100.0)
        {
            self.send_move_error_and_rollback(slot, MOVE_ERR_RUBBERBAND_DIST, gate_out);
            return;
        }

        let map_idx = usize::from(self.players[idx].m_wMapIndex);
        let snapped = match self.validate_and_snap_move_pos(map_idx, cur_pos, req.fCur, is_gm) {
            Ok(p) => p,
            Err(err) => {
                self.send_move_error_and_rollback(slot, err, gate_out);
                return;
            }
        };

        // Running and flying need SP outside a town of the own race; starting to run costs a
        // little at once (`.c:96128-96150`, `.c:96182-96192`).
        let in_own_town = self
            .unit(crate::battle::OBJ_ID_PLAYER, slot)
            .is_some_and(|u| self.town_at(u.map, u.pos, u.race) == Some(u.race));
        if !in_own_town && req.byMoveType != 0 {
            let p = &self.players[idx];
            let start = self.data_tables.as_deref().map_or(1.0, |t| p.equip_speed(t));
            let too_tired = match p.using_unit() {
                Some(unit) => unit.m_wBooster == 0,
                None if p.m_bMove => p.m_dwSP == 0,
                None => start >= p.m_dwSP as f32,
            };
            if too_tired {
                self.send_move_error_and_rollback(slot, MOVE_ERR_NO_SP, gate_out);
                return;
            }
            if !p.is_riding() && !p.m_bMove && req.byMoveType == 1 {
                let p = &mut self.players[idx];
                p.m_dwSP = (p.m_dwSP as f32 - start).max(0.0) as u32;
                let frame = _alter_sp_inform_zocl { dwNewSP: p.m_dwSP }
                    .encode_for_mode(self.cfg.wire_mode);
                gate_out.push(ClientGateCommand::SendFrame { slot, frame });
            }
        }

        let tar = [f32::from(req.zTar[0]), snapped[1], f32::from(req.zTar[1])];
        let mut send_other = true;
        if self.players[idx].m_bMove && self.players[idx].m_byLastDirect == req.byDirect {
            let dx = (self.players[idx].m_fSendTarPos[0] - tar[0]).abs();
            let dz = (self.players[idx].m_fSendTarPos[1] - tar[2]).abs();
            if dx.max(dz) < 10.0 {
                send_other = false;
            }
        }
        if send_other {
            self.players[idx].m_fSendTarPos = [tar[0], tar[2]];
            self.players[idx].m_byLastDirect = req.byDirect;
        }

        self.players[idx].m_byMoveType = req.byMoveType;
        self.players[idx].m_byMoveDirect = req.byDirect;
        self.players[idx].m_fOldPos = cur_pos;
        self.players[idx].m_fCurPos = snapped;
        self.players[idx].m_fTarPos = tar;
        self.players[idx].m_bMove = true;
        self.stop_mining(slot, gate_out);

        self.update_player_sector_and_stream_aoi_diff(slot, gate_out);

        let move_frame = _player_move_zocl {
            dwSerial: self.players[idx].m_dwAvatorSerial,
            zCur: float_to_short3(snapped),
            zTar: req.zTar,
            nAddSpeed: self.players[idx].calc_add_speed(),
            byDirect: req.byDirect,
        }
        .encode();

        let sector_pop = self.current_sector_player_count(slot);
        let is_dense = self.cfg.aoi_dense_sector_threshold > 0
            && sector_pop >= self.cfg.aoi_dense_sector_threshold;
        if send_other && is_dense && self.cfg.aoi_dense_move_coalesce_ms > 0 {
            let coalesce_ticks = (self.cfg.aoi_dense_move_coalesce_ms / 50).max(1);
            let last_tick = self.players[idx].m_u64LastDenseMoveBroadcastTick;
            if last_tick > 0 && self.tick_count.saturating_sub(last_tick) < coalesce_ticks {
                send_other = false;
            }
        }

        if send_other {
            let (aoi, _culled) = self.gather_dense_move_aoi_for_slot(slot);
            if is_dense {
                self.players[idx].m_u64LastDenseMoveBroadcastTick = self.tick_count.max(1);
            }
            gate_out.push(ClientGateCommand::CircleReport {
                recipients: aoi,
                except_slot: None,
                frame: move_frame,
            });
        } else {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: move_frame,
            });
        }
    }

    /// Native: `CNetworkEX::RealMovPosRequest` @ `0x1401637F0` -> `CPlayer::pc_RealMovPos` @ `0x14008C860`.
    pub fn RealMovPosRequest(
        &mut self,
        slot: u16,
        payload: &[u8],
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if !self.players[idx].m_bLoad {
            return;
        }
        let plus = self.players[idx].m_byPlusKey;
        let xor = self.players[idx].m_wXorKey;
        let Ok(req) = _real_movpos_request_clzo::decode_encrypted(payload, plus, xor) else {
            self.close_slot_with_reason(slot, Some((4, 2)), "real_movpos_decode_failed", gate_out);
            return;
        };
        if req.dwSerial <= self.players[idx].m_dwMoveCount {
            return;
        }
        self.players[idx].m_dwMoveCount = req.dwSerial;

        if !self.players[idx].m_bMapIn {
            self.send_move_error_and_rollback(slot, MOVE_ERR_INVALID_STATE, gate_out);
            return;
        }
        if !self.players[idx].m_bMove {
            return;
        }
        let cur_pos = self.players[idx].m_fCurPos;
        if req.fCur == cur_pos {
            return;
        }
        let is_gm = self.users[idx].m_byUserDgr > 0;
        if !is_gm
            && ((cur_pos[0] - req.fCur[0]).abs() > 200.0
                || (cur_pos[2] - req.fCur[2]).abs() > 200.0)
        {
            self.send_move_error_and_rollback(slot, MOVE_ERR_RUBBERBAND_DIST, gate_out);
            return;
        }

        let map_idx = usize::from(self.players[idx].m_wMapIndex);
        let snapped = match self.validate_and_snap_move_pos(map_idx, cur_pos, req.fCur, is_gm) {
            Ok(p) => p,
            Err(err) => {
                self.send_move_error_and_rollback(slot, err, gate_out);
                return;
            }
        };

        self.players[idx].m_fOldPos = cur_pos;
        self.players[idx].m_fCurPos = snapped;
        self.update_player_sector_and_stream_aoi_diff(slot, gate_out);
    }

    /// Native: `CNetworkEX::Stop` @ `0x140163A20` -> `CPlayer::pc_MoveStop` @ `0x14008CBC0`.
    pub fn Stop(&mut self, slot: u16, payload: &[u8], gate_out: &mut Vec<ClientGateCommand>) {
        let idx = usize::from(slot);
        if !self.players[idx].m_bLoad {
            return;
        }
        let plus = self.players[idx].m_byPlusKey;
        let xor = self.players[idx].m_wXorKey;
        let Ok(req) = _player_stop_clzo::decode_encrypted(payload, plus, xor) else {
            self.close_slot_with_reason(slot, Some((4, 4)), "player_stop_decode_failed", gate_out);
            return;
        };
        if req.dwSerial <= self.players[idx].m_dwMoveCount {
            return;
        }
        self.players[idx].m_dwMoveCount = req.dwSerial;

        if !self.players[idx].m_bMapIn {
            self.send_move_error_and_rollback(slot, MOVE_ERR_INVALID_STATE, gate_out);
            return;
        }
        if !self.players[idx].m_bMove {
            return;
        }
        let cur_pos = self.players[idx].m_fCurPos;
        let is_gm = self.users[idx].m_byUserDgr > 0;
        if !is_gm
            && ((cur_pos[0] - req.fCur[0]).abs() > 200.0
                || (cur_pos[2] - req.fCur[2]).abs() > 200.0)
        {
            self.send_move_error_and_rollback(slot, MOVE_ERR_RUBBERBAND_DIST, gate_out);
            return;
        }

        let map_idx = usize::from(self.players[idx].m_wMapIndex);
        let snapped = match self.validate_and_snap_move_pos(map_idx, cur_pos, req.fCur, is_gm) {
            Ok(p) => p,
            Err(err) => {
                self.send_move_error_and_rollback(slot, err, gate_out);
                return;
            }
        };

        self.players[idx].m_fOldPos = cur_pos;
        self.players[idx].m_fCurPos = snapped;
        self.players[idx].m_bMove = false;
        self.update_player_sector_and_stream_aoi_diff(slot, gate_out);

        let aoi = self.current_aoi_for_slot(slot);
        gate_out.push(ClientGateCommand::CircleReport {
            recipients: aoi,
            except_slot: None,
            frame: _player_stop_zocl {
                dwSerial: self.players[idx].m_dwAvatorSerial,
                zCur: float_to_short3(snapped),
            }
            .encode(),
        });
    }

    /// Stops a player from the server side (`CCharacter::Stop` + `SendMsg_BreakStop`).
    pub(crate) fn stop_player(&mut self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        let p = &mut self.players[usize::from(slot)];
        if !p.m_bMove || !p.m_bMapIn {
            return;
        }
        p.m_bMove = false;
        p.m_fTarPos = p.m_fCurPos;
        let frame = _player_stop_zocl {
            dwSerial: p.m_dwAvatorSerial,
            zCur: float_to_short3(p.m_fCurPos),
        }
        .encode();
        gate_out.push(ClientGateCommand::CircleReport {
            recipients: self.current_aoi_for_slot(slot),
            except_slot: None,
            frame,
        });
    }

    /// Native: `CPlayer::SetStateFlag` (`.c:60480`). The tournament grades (47-49)
    /// come from a table that the original only reads, so nobody has one.
    pub(crate) fn player_state_flag(&self, p: &CPlayer) -> u64 {
        use crate::effect_param::{have, plus, state};
        use crate::race_vote::PUNISH_FREE_TARGET;
        let slot = p.m_wSlotIndex;
        let chaos_ends = p.m_ChaosUntil.filter(|end| self.now_ms() < *end);
        let last_tenth =
            chaos_ends.is_some_and(|end| (end - self.now_ms()) * 10 <= p.m_dwChaosLen);
        let seat = self.boss_type(p);
        let unseen = p.m_bLive && self.now_ms() >= p.m_u64RevealedUntilMs;
        let potion = |index: u16| p.m_ContPotion.iter().flatten().any(|c| c.m_wIndex == index);
        let bits = [
            (2, unseen && p.m_EP.hidden(false)),
            (6, self.party_boss_of(slot).is_some()),
            (8, p.m_EP.plus(plus::DETECT) > 0.0),
            (9, p.m_bObserver),
            (10, self.party_locked(slot)),
            (14, p.m_bBlockParty),
            (15, p.m_bBlockTrade),
            (16, seat == Some(0)),
            (17, seat.is_some_and(|s| s > 0)),
            (18, p.m_EP.state(state::STUN)),
            (19, p.m_EP.state(state::INVISIBLE)),
            (20, p.m_EP.state(state::FP_SHIELD)),
            (25, p.m_wSoccerBall.is_some()),
            (22, self.m_HolySys.m_dwDestroyerSerial == p.m_dwAvatorSerial && p.m_dwAvatorSerial != 0),
            (29, potion(237)),
            (30, self.is_snow_man(p)),
            (31, potion(238)),
            (41, self.has_after_effect(slot)),
            (43, p.m_u64NextAuraMs.is_some()),
            (27, chaos_ends.is_some() && !last_tenth),
            (28, last_tenth),
            (32, self.is_punished(slot, PUNISH_FREE_TARGET)),
            (42, p.m_byGuildMasterGrade > 0),
            (44, p.m_EP.have(have::STATE_44) > 0.0),
            (45, p.m_EP.have(have::STATE_45) > 0.0),
            (46, self.has_last_att_buff(p)),
            (51, unseen && p.m_EP.state(state::TRANSPARENT)),
            (52, p.m_EP.state(state::SLEEP)),
        ];
        let council = seat.filter(|s| *s > 0).map_or(0, |s| 1u64 << (32 + s));
        bits.iter()
            .filter(|(_, on)| *on)
            .fold(p.compute_state_flag() | council, |flag, (bit, _)| flag | 1 << bit)
    }

    /// Native: `CPlayer::SenseState` @ `0x14002EE30` (`.c:54966-54988`)
    /// -> `CPlayer::SendMsg_StateInform` @ `0x14009A1F0` (`[4, 25]`, `CircleReport` including self).
    pub fn SenseState(&mut self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bMapIn {
            return;
        }
        let prev = self.players[idx].m_dwLastState;
        let next = self.player_state_flag(&self.players[idx]);
        self.players[idx].m_dwLastState = next;
        if next != prev {
            let aoi = self.current_aoi_for_slot(slot);
            gate_out.push(ClientGateCommand::CircleReport {
                recipients: aoi,
                except_slot: None,
                frame: _state_inform_zocl {
                    dwSerial: self.players[idx].m_dwAvatorSerial,
                    dwState: next,
                }
                .encode(),
            });
        }
        self.sense_state_ex(slot, gate_out);
    }

    /// Native: `CNetworkEX::MoveTypeChangeRequeset` @ `0x140163E90` (preserves CCR typo `Requeset`)
    /// -> `CPlayer::pc_MoveModeChangeRequest` @ `0x14008DA90` (`.c:96765-96781`).
    pub fn MoveTypeChangeRequeset(
        &mut self,
        slot: u16,
        payload: &[u8],
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let Ok(req) = _move_type_change_request_clzo::decode(payload) else {
            return;
        };
        if req.byMoveType > 2 {
            self.close_slot_with_reason(slot, Some((4, 22)), "move_type_change_invalid_code", gate_out);
            return;
        }
        let idx = usize::from(slot);
        if !self.players[idx].m_bMapIn || !self.players[idx].m_bLive {
            return;
        }
        if req.byMoveType != 2 {
            self.break_cloak_booster(slot, gate_out);
        }
        self.players[idx].m_byMoveType = req.byMoveType;
        self.SenseState(slot, gate_out);
    }

    /// Native: `CNetworkEX::ModeChangeRequest` @ `0x14016B8A0` (`.c:200507-200555`, `[13, 21]`)
    /// -> `CPlayer::pc_ChangeModeType` @ `0x1400B9A50` (`.c:117777-117792`).
    pub fn ModeChangeRequest(
        &mut self,
        slot: u16,
        payload: &[u8],
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let payload_len = payload.len();
        let Ok(req) = _mode_change_request_clzo::decode(payload) else {
            tracing::info!(
                slot,
                payload_len,
                "ModeChangeRequest [13, 21] decode failed"
            );
            return;
        };
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER {
            return;
        }
        let map_in = self.players[idx].m_bMapIn;
        let live = self.players[idx].m_bLive;
        let trading = self.players[idx].m_DTrade.m_bTrading;
        let prev_state = self.players[idx].m_dwLastState;
        if !map_in || !live || trading {
            tracing::info!(
                slot,
                payload_len,
                by_mode_code = req.byModeCode,
                by_stand_code = req.byStandCode,
                map_in,
                live,
                trading,
                prev_state,
                next_state = prev_state,
                "ModeChangeRequest [13, 21] ignored due to player state"
            );
            return;
        }
        if req.byModeCode > 1 || req.byStandCode > 1 {
            tracing::info!(
                slot,
                payload_len,
                by_mode_code = req.byModeCode,
                by_stand_code = req.byStandCode,
                map_in,
                live,
                trading,
                prev_state,
                next_state = prev_state,
                "ModeChangeRequest [13, 21] invalid code; closing slot"
            );
            self.close_slot_with_reason(slot, Some((13, 21)), "mode_change_invalid_code", gate_out);
            return;
        }
        self.players[idx].m_byModeType = req.byModeCode;
        self.players[idx].m_byStandType = req.byStandCode;
        self.SenseState(slot, gate_out);
        let next_state = self.players[idx].m_dwLastState;
        tracing::info!(
            slot,
            payload_len,
            by_mode_code = req.byModeCode,
            by_stand_code = req.byStandCode,
            map_in,
            live,
            trading,
            prev_state,
            next_state,
            "ModeChangeRequest [13, 21] applied"
        );
    }

    /// Moves a player through a portal: [`Self::change_map`] and the portal answer `[8, 2]`.
    pub fn OutOfMap(
        &mut self,
        slot: u16,
        target_map_idx: u16,
        target_pos: [f32; 3],
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        self.change_map(slot, target_map_idx, 0, target_pos, 0, gate_out);
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _move_potal_result_zocl {
                byRet: 0,
                byMapIndex: (target_map_idx & 0xFF) as u8,
                fStartPos: target_pos,
                byZoneCode: 0,
            }
            .encode(),
        });
    }

    /// Native: `CPlayer::OutOfMap` @ `0x1400274D0` (`.c:52217-52290`). The caller sends the answer
    /// that names the new place. A special map (`m_nMapType` other than 0) is not saved.
    pub(crate) fn change_map(
        &mut self,
        slot: u16,
        map: u16,
        layer: u16,
        pos: [f32; 3],
        mode: u8,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        self.hide_abroad(slot, map, gate_out);
        let idx = usize::from(slot);
        self.ship_left(slot, false);
        self.animus_return(slot, crate::animus::RETURN_FORCED, gate_out);
        self.pc_DTradeCancleRequest(slot, gate_out);
        self.stop_mining(slot, gate_out);
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: _map_env_code_inform_zocl {
                byMapCode: (map & 0xFF) as u8,
                dwEnvCode: 0,
                long_time: 0,
            }
            .encode(),
        });
        // `SendMsg_MapOut` (`.c:52258`).
        let away = _player_map_out_zocl {
            byMapOutType: mode,
            dwSerial: self.players[idx].m_dwAvatorSerial,
            byNextMap: map as u8,
        };
        if self.players[idx].m_bMapIn {
            gate_out.push(ClientGateCommand::CircleReport {
                recipients: self.current_aoi_for_slot(slot),
                except_slot: Some(slot),
                frame: away.encode(),
            });
        }
        self.remove_player_from_map_aoi(slot, 1, gate_out);
        let special = |m: u16| {
            self.maps.get(usize::from(m)).is_some_and(|m| m.m_pMapSet.m_nMapType != 0)
        };
        let (from_special, to_special) = (special(self.players[idx].m_wMapIndex), special(map));
        if from_special {
            self.forget_guild_room_guest(slot);
        }
        let p = &mut self.players[idx];
        if !to_special {
            p.m_SavedPlace = None;
        } else if !from_special {
            p.m_SavedPlace = Some((p.m_wMapIndex, p.m_fCurPos));
        }
        p.m_wMapIndex = map;
        p.m_wMapLayer = layer;
        p.m_byMapInMode = mode;
        p.m_fOldPos = pos;
        p.m_fCurPos = pos;
        p.m_fTarPos = pos;
        p.m_LastRecv = Some((map, pos));
        p.m_bMove = false;
        p.m_dwMoveCount = 0;
    }

    /// Leaves only the players on `layer`, on a map that has layers.
    pub(crate) fn keep_layer(&self, map: usize, layer: u16, near: PlayerBitset) -> PlayerBitset {
        if self.maps.get(map).is_none_or(|m| m.m_pMapSet.m_nLayerNum <= 1) {
            return near;
        }
        let mut same = PlayerBitset::EMPTY;
        near.iter_slots()
            .filter(|s| self.players.get(usize::from(*s)).is_some_and(|p| p.m_wMapLayer == layer))
            .for_each(|s| same.insert(s));
        same
    }

    /// Native: `CNetworkEX::MovePortalRequest` @ `0x140162730` -> `CPlayer::pc_MovePortal` @ `0x14008B350`.
    pub fn MovePortalRequest(
        &mut self,
        slot: u16,
        payload: &[u8],
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let Ok(req) = _move_potal_request_clzo::decode(payload) else {
            return;
        };
        if !self.players[usize::from(slot)].m_bLoad {
            return;
        }
        if let Err(byRet) = self.move_portal(slot, &req, gate_out) {
            let frame = _move_potal_result_zocl {
                byRet,
                byMapIndex: 0xFF,
                fStartPos: [0.0; 3],
                byZoneCode: 0,
            }
            .encode();
            gate_out.push(ClientGateCommand::SendFrame { slot, frame });
        }
    }

    /// Native: `CPlayer::pc_MovePortal` (`.c:95700-96055`).
    fn move_portal(
        &mut self,
        slot: u16,
        req: &_move_potal_request_clzo,
        gate_out: &mut Vec<ClientGateCommand>,
    ) -> Result<(), u8> {
        use portal_error::*;
        let idx = usize::from(slot);
        let p = &self.players[idx];
        let early = [
            (p.m_bInGuildBattle, GUILD_BATTLE),
            (!p.m_bMapIn || !p.m_bLive, NOT_IN_MAP),
            (p.m_DTrade.m_bTrading, TRADING),
            (p.m_byStandType == 1, SITTING),
            (p.m_bSiegeMode, SIEGE),
        ];
        if let Some((_, code)) = early.iter().find(|(wrong, _)| *wrong) {
            return Err(*code);
        }
        let here = self.maps.get(usize::from(p.m_wMapIndex)).ok_or(NOT_IN_MAP)?;
        let portal = here.m_pPortal.get(usize::from(req.byPotalIndex)).ok_or(NO_PORTAL)?;
        let rec = portal.record.clone();
        if self.users[idx].m_byUserDgr == 0 {
            if rec.m_strUseRace.as_bytes().get(usize::from(p.m_byRaceCode)) == Some(&b'0') {
                return Err(RACE);
            }
            let inside = |d: &zs_data::_dummy_position| here.is_in_dummy(d, p.m_fCurPos);
            if !portal.dummy.as_ref().is_none_or(inside) {
                return Err(NOT_INSIDE);
            }
        }
        let portal_pos = portal.dummy.as_ref().map_or(p.m_fCurPos, |d| d.m_fCenterPos);
        let level = i32::from(p.m_byLevel);
        let link = rec.m_strLinkMapCode.trim();
        let is_link = |m: &zs_world::CMapData| m.m_pMapSet.m_strCode.eq_ignore_ascii_case(link);
        let target = self.maps.iter().position(is_link).ok_or(NO_TARGET)?;
        let dungeon = self.dungeon_portal_layer(slot, target as u16, req.byPotalIndex, portal_pos)?;
        let ship_layer = match dungeon {
            None => self.ship_portal(slot, target as u16, req.byPotalIndex)?,
            Some(_) => 0,
        };
        if self.maps[target].m_pMapSet.m_strCode == "Cauldron01" && level < 40 && dungeon.is_none() {
            return Err(SHIP_LEVEL);
        }
        let pos = self
            .random_portal_pos(target as u16, Some(&rec.m_strLinkPortalCode))
            .ok_or(NO_TARGET)?;
        let mission = dungeon.map(|_| self.dungeon_mission_at(slot, pos)).transpose()?;

        let limited = rec.m_nUpLevelLim > -1;
        if rec.m_bNeedConCheck != 0 {
            if level < rec.m_nNeedChrLevel || (limited && level >= rec.m_nUpLevelLim) {
                return Err(TICKET_LEVEL);
            }
            let fees = self.portal_fees(slot, &rec, req.wConsumeItemSerial).ok_or(NO_TICKET)?;
            for (place, amount) in fees {
                self.spend_from_bag(slot, place, amount, gate_out);
            }
        } else if rec.m_nUpLevelLim != -1
            && rec.m_nNeedChrLevel != -1
            && !(rec.m_nNeedChrLevel..rec.m_nUpLevelLim).contains(&level)
        {
            return Err(LEVEL);
        }

        match (dungeon, mission) {
            (Some(layer), Some(mission)) => {
                self.change_map(slot, target as u16, layer, pos, 1, gate_out);
                self.dungeon_goes_on(slot, mission, gate_out);
                let frame = _move_potal_result_zocl {
                    byRet: 0,
                    byMapIndex: target as u8,
                    fStartPos: pos,
                    byZoneCode: 0,
                }
                .encode();
                gate_out.push(ClientGateCommand::SendFrame { slot, frame });
            }
            _ => {
                self.OutOfMap(slot, target as u16, pos, gate_out);
                self.players[idx].m_wMapLayer = ship_layer;
            }
        }
        Ok(())
    }

    /// `GetUseConsumeItem` (`.c:95600`): the bag places and amounts a portal takes.
    fn portal_fees(
        &self,
        slot: u16,
        rec: &zs_data::_portal_fld,
        serials: [u16; 3],
    ) -> Option<Vec<(u8, u32)>> {
        let p = &self.players[usize::from(slot)];
        let mut fees = Vec::new();
        for (need, serial) in rec.m_ConsumeItemList.iter().zip(serials) {
            if need.m_strItemCode == "-1" || need.m_nConsumeCount < 0 {
                continue;
            }
            let item = p.m_dbInven.GetPtrFromSerial(serial).filter(|_| serial != 255)?;
            let code = self.data_tables.as_deref()?.item_code(item.m_byTableCode, item.m_wItemIndex)?;
            let amount = need.m_nConsumeCount as u32;
            let stacks = zs_data::m4_tables::IsOverLapItem(item.m_byTableCode);
            if code != need.m_strItemCode || (stacks && item.m_dwDur < u64::from(amount)) {
                return None;
            }
            if amount > 0 {
                fees.push((item.m_byStorageIndex, if stacks { amount } else { item.m_dwDur as u32 }));
            }
        }
        Some(fees)
    }

    /// Native: `CNetworkEX::GotoBasePortalRequest` @ `0x140163C50` (`[4, 26]`).
    pub fn GotoBasePortalRequest(
        &mut self,
        slot: u16,
        payload: &[u8],
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let Ok(_req) = _goto_baseportal_request_clzo::decode(payload) else {
            return;
        };
        let idx = usize::from(slot);
        if !self.players[idx].m_bMapIn || !self.players[idx].m_bLive {
            return;
        }
        self.go_home(slot, gate_out);
    }

    /// To the start point of the own race.
    pub(crate) fn go_home(&mut self, slot: u16, gate_out: &mut Vec<ClientGateCommand>) {
        let idx = usize::from(slot);
        let race = self.players[idx].race_index();
        let serial = self.players[idx].m_dwAvatorSerial;
        if let Some((hq_idx, hq_pos)) = CMapOperation::GetPosStartMap(&self.maps, race, serial) {
            self.change_map(slot, hq_idx, 0, hq_pos, crate::guild_room::MAP_OUT_RECALL, gate_out);
            let mut body = vec![0, hq_idx as u8];
            body.extend(hq_pos.iter().flat_map(|v| (*v as i16).to_le_bytes()));
            gate_out.push(ClientGateCommand::SendFrame { slot, frame: zs_protocol::frame::RfFrame::new(4, 27, body) });
        }
    }

    /// Native: `CNetworkEX::GotoAvatorRequest` @ `0x140163D00` (`[4, 28]`, GM teleport to player).
    pub fn GotoAvatorRequest(
        &mut self,
        slot: u16,
        payload: &[u8],
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let Ok(req) = _goto_avator_request_clzo::decode(payload) else {
            return;
        };
        let idx = usize::from(slot);
        if self.users[idx].m_byUserDgr == 0 || !self.players[idx].m_bLoad {
            return;
        }
        let target = self.players.iter().find(|p| {
            p.m_bMapIn && p.m_wszAvatorName.eq_ignore_ascii_case(req.wszAvatorName.trim())
        });
        if let Some(t) = target {
            let (t_map, t_pos) = (t.m_wMapIndex, t.m_fCurPos);
            self.OutOfMap(slot, t_map, t_pos, gate_out);
        }
    }
}

#[cfg(test)]
mod mode_change_tests {
    use super::*;
    use crate::SimConfig;
    use zs_protocol::move_wire::{
        STATE_FLAG_COMBAT_MODE, STATE_FLAG_FLY, STATE_FLAG_RUN, STATE_FLAG_SIT,
    };

    fn extract_state_inform(out: &[ClientGateCommand]) -> Option<_state_inform_zocl> {
        out.iter().find_map(|cmd| match cmd {
            ClientGateCommand::CircleReport { frame, .. }
                if frame.type0 == 4 && frame.type1 == 25 =>
            {
                _state_inform_zocl::decode(&frame.payload).ok()
            }
            _ => None,
        })
    }

    #[test]
    fn peace_combat_mode_roundtrip_invalid_reject_and_move_type_preservation() {
        let mut sim = CMainThread::new(SimConfig::default(), vec![]);
        sim.users[0].m_bActive = true;
        sim.players[0].m_bLoad = true;
        sim.players[0].m_bLive = true;
        sim.players[0].m_bMapIn = true;
        sim.players[0].m_dwAvatorSerial = 777;
        sim.players[0].m_byMoveType = 1; // Run
        sim.players[0].m_dwLastState = sim.players[0].compute_state_flag();
        assert_eq!(sim.players[0].m_dwLastState, STATE_FLAG_RUN);

        // 1. Peace -> Combat (byModeCode = 1, byStandCode = 0) via full ClientLineAnalysis [13, 21]
        let mut out = Vec::new();
        let mut auth_out = Vec::new();
        let mut dqs_out = Vec::new();
        let frame = _mode_change_request_clzo {
            byModeCode: 1,
            byStandCode: 0,
        }
        .encode();
        assert_eq!((frame.type0, frame.type1), (13, 21));
        sim.ClientLineAnalysis(
            0,
            [127, 0, 0, 1],
            &frame,
            &mut out,
            &mut auth_out,
            &mut dqs_out,
        );
        let st = extract_state_inform(&out).expect("expected [4, 25] state inform");
        assert_eq!(st.dwSerial, 777);
        assert_eq!(st.dwState, STATE_FLAG_RUN | STATE_FLAG_COMBAT_MODE);
        assert_eq!(sim.players[0].m_byModeType, 1);

        // 2. MoveTypeChangeRequeset (Walk = 0, then Fly = 2) must preserve Combat Mode bit
        out.clear();
        sim.MoveTypeChangeRequeset(0, &[0], &mut out);
        let st_walk = extract_state_inform(&out).expect("expected [4, 25] on Walk");
        assert_eq!(st_walk.dwState, STATE_FLAG_COMBAT_MODE);

        out.clear();
        sim.MoveTypeChangeRequeset(0, &[2], &mut out);
        let st_fly = extract_state_inform(&out).expect("expected [4, 25] on Fly");
        assert_eq!(st_fly.dwState, STATE_FLAG_COMBAT_MODE | STATE_FLAG_FLY);

        // 3. Combat -> Peace + Sit (byModeCode = 0, byStandCode = 1)
        out.clear();
        sim.ModeChangeRequest(0, &[0, 1], &mut out);
        let st_peace = extract_state_inform(&out).expect("expected [4, 25] on Peace+Sit");
        assert_eq!(st_peace.dwState, STATE_FLAG_FLY | STATE_FLAG_SIT);
        assert_eq!(sim.players[0].m_byModeType, 0);
        assert_eq!(sim.players[0].m_byStandType, 1);

        // 4. Invalid byModeCode (2) and invalid byStandCode (2) must CloseSlot with structured reason & opcode
        sim.users[0].m_dwAccountSerial = 7771;
        out.clear();
        sim.ModeChangeRequest(0, &[2, 0], &mut out);
        assert!(matches!(
            out.as_slice(),
            [ClientGateCommand::CloseSlot {
                slot: 0,
                account_serial: 7771,
                opcode: Some((13, 21)),
                reason: "mode_change_invalid_code",
            }]
        ));

        out.clear();
        sim.ModeChangeRequest(0, &[0, 2], &mut out);
        assert!(matches!(
            out.as_slice(),
            [ClientGateCommand::CloseSlot {
                slot: 0,
                account_serial: 7771,
                opcode: Some((13, 21)),
                reason: "mode_change_invalid_code",
            }]
        ));
    }

    #[test]
    fn idempotent_real_mov_pos_and_redundant_stop_do_not_emit_rollback() {
        let mut sim = CMainThread::new(SimConfig::default(), vec![]);
        sim.users[0].m_bActive = true;
        sim.players[0].m_bLoad = true;
        sim.players[0].m_bLive = true;
        sim.players[0].m_bMapIn = true;
        sim.players[0].m_dwAvatorSerial = 888;
        sim.players[0].m_fCurPos = [100.0, 10.0, 200.0];
        sim.players[0].m_bMove = false;

        let plus = sim.players[0].m_byPlusKey;
        let xor = sim.players[0].m_wXorKey;
        // 1. RealMovPosRequest while not moving -> silent ignore (NO [4, 3] rollback)
        let mut out = Vec::new();
        let real_pos_frame = _real_movpos_request_clzo {
            dwSerial: 1,
            fCur: [100.0, 10.0, 200.0],
        }
        .encode_encrypted(plus, xor);
        sim.RealMovPosRequest(0, &real_pos_frame.payload, &mut out);
        assert!(
            out.is_empty(),
            "idempotent RealMovPosRequest when !m_bMove must not emit [4, 3] rollback"
        );

        // 2. RealMovPosRequest while moving with identical fCur -> silent ignore
        sim.players[0].m_bMove = true;
        sim.RealMovPosRequest(0, &real_pos_frame.payload, &mut out);
        assert!(
            out.is_empty(),
            "idempotent RealMovPosRequest with unchanged fCur must not emit [4, 3] rollback"
        );

        // 3. Redundant Stop while !m_bMove -> silent ignore (NO [4, 3] rollback)
        sim.players[0].m_bMove = false;
        let stop_frame = _player_stop_clzo {
            dwSerial: 2,
            fCur: [100.0, 10.0, 200.0],
        }
        .encode_encrypted(plus, xor);
        sim.Stop(0, &stop_frame.payload, &mut out);
        assert!(
            out.is_empty(),
            "redundant Stop when !m_bMove must not emit [4, 3] rollback"
        );
    }
}
