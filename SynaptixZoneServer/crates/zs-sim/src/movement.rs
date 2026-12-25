//! Milestone 3 (`M3`) Encrypted Movement (`[4, 1]`, `[4, 2]`, `[4, 19]`, `[4, 31]`),
//! `CBsp` Server Ground Snap (`GetNextYposForServer` @ `0x140425D70`, `±23.0`) + EBP 3D Wall
//! Obstruction (`CanYouGoThere` @ `0x14042C3A0`), AOI Sector Diff Streaming (`PlayerBitset::diff`),
//! Encrypt-Once `CircleReport` Fan-Out (`[4, 4]`, `[4, 20]`, `[4, 25]`), and Portal / GM Teleportation
//! (`pc_MovePortal` @ `0x14008B350`, `OutOfMap` @ `0x1400274D0`, `[8, 1..2]`, `[4, 26]`, `[4, 28]`).

use zs_protocol::init_wire::{
    float_to_short3, _map_env_code_inform_zocl, _player_destroy_zocl, _player_fixpositon_zocl,
};
use zs_protocol::move_wire::{
    _goto_avator_request_clzo, _goto_baseportal_request_clzo, _move_error_result_zocl,
    _move_potal_request_clzo, _move_potal_result_zocl, _move_request_clzo,
    _move_type_change_request_clzo, _player_move_zocl, _player_real_move_zocl, _player_stop_clzo,
    _player_stop_zocl, _real_movpos_request_clzo, _state_inform_zocl,
};
use zs_protocol::MAX_PLAYER;
use zs_world::{CMapOperation, PlayerBitset};

use crate::{CMainThread, ClientGateCommand};

/// Native movement validation error codes (`CPlayer::pc_MoveNext` @ `0x14008C190`, `.c:96089-96162`):
pub const MOVE_ERR_MAP_LOADING: u8 = 1;
pub const MOVE_ERR_BSP_OUT_OF_BOUNDS: u8 = 4;
pub const MOVE_ERR_NO_SP: u8 = 5;
pub const MOVE_ERR_INVALID_STATE: u8 = 6;
pub const MOVE_ERR_DEAD: u8 = 8;
pub const MOVE_ERR_RUBBERBAND_DIST: u8 = 11;

/// Native portal error codes (`CPlayer::pc_MovePortal` @ `0x14008B350`, `.c:95742-96040`):
pub const PORTAL_ERR_NOT_IN_MAP: u8 = 1;
pub const PORTAL_ERR_INVALID_INDEX: u8 = 5;
pub const PORTAL_ERR_DENIED_RACE_OR_MAP: u8 = 8;
pub const PORTAL_ERR_LEVEL_LIMIT: u8 = 23;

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
        map.gather_aoi_players(sx, sy)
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

    /// Validates `candidate_pos` against `CMapData::IsMapIn` (`0x1401285B0`),
    /// `CBsp::GetNextYposForServer` (`0x140425D70`, strict `±23.0` window + `+0.01` `CheckEdgeNormal`),
    /// and `CBsp::CanYouGoThere` (`0x14042C3A0`, `+16.0` eye-height 3D EBP vertical wall quads).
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
        let Some(snapped_y) = map.m_Bsp.GetNextYposForServer(prev_pos, candidate_pos) else {
            return Err(MOVE_ERR_BSP_OUT_OF_BOUNDS);
        };
        let snapped = [candidate_pos[0], snapped_y, candidate_pos[2]];
        if map.m_Bsp.m_bLoadedEbp && !map.m_Bsp.CanYouGoThere(prev_pos, snapped) {
            return Err(MOVE_ERR_BSP_OUT_OF_BOUNDS);
        }
        Ok(snapped)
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

        let (prev_aoi, next_aoi) = {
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
            let prev = if let Some((old_sx, old_sy, _)) = map.GetSectorIndex(old_pos[0], old_pos[2])
            {
                map.gather_aoi_players(old_sx, old_sy)
            } else {
                PlayerBitset::EMPTY
            };
            if let Some(of) = old_flat {
                map.remove_player_from_sector(of, slot);
            }
            map.insert_player_in_sector(new_flat, slot);
            self.players[idx].m_curSectorFlat = Some(new_flat);
            let next = map.gather_aoi_players(new_sx, new_sy);
            (prev, next)
        };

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
                recipients: exited,
                except_slot: Some(slot),
                frame: me_destroy,
            });
            for peer_slot in exited.iter_slots() {
                let p_idx = usize::from(peer_slot);
                if p_idx < MAX_PLAYER && self.players[p_idx].m_bMapIn {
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
                recipients: entered,
                except_slot: Some(slot),
                frame: me_appear,
            });
            for peer_slot in entered.iter_slots() {
                let p_idx = usize::from(peer_slot);
                if p_idx < MAX_PLAYER && self.players[p_idx].m_bMapIn {
                    let peer_appear = self.build_actor_appear_frame(peer_slot);
                    gate_out.push(ClientGateCommand::SendFrame {
                        slot,
                        frame: peer_appear,
                    });
                }
            }
        }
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
                nAddSpeed: 0,
                wLastEffectCode: 0xFFFF,
                dwStateFlag: u64::from(p.m_byMoveType),
                dwStateFlagEx: 0,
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
                dwStateFlag: u64::from(p.m_byMoveType),
                dwStateFlagEx: 0,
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
            gate_out.push(ClientGateCommand::CloseSlot { slot });
            return;
        };
        if req.byMoveType > 2 {
            gate_out.push(ClientGateCommand::CloseSlot { slot });
            return;
        }
        if req.dwSerial <= self.players[idx].m_dwMoveCount {
            return;
        }
        self.players[idx].m_dwMoveCount = req.dwSerial;

        if !self.players[idx].m_bLive {
            self.send_move_error_and_rollback(slot, MOVE_ERR_DEAD, gate_out);
            return;
        }
        if !self.players[idx].m_bMapIn {
            self.send_move_error_and_rollback(slot, MOVE_ERR_MAP_LOADING, gate_out);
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

        let in_own_hq = self
            .maps
            .get(map_idx)
            .is_some_and(|m| m.m_pMapSet.m_nRaceVillageCode == i32::from(self.players[idx].race_index()));
        if !in_own_hq && (req.byMoveType == 1 || req.byMoveType == 2) && self.players[idx].m_dwSP == 0 {
            self.send_move_error_and_rollback(slot, MOVE_ERR_NO_SP, gate_out);
            return;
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

        self.update_player_sector_and_stream_aoi_diff(slot, gate_out);

        let move_frame = _player_move_zocl {
            dwSerial: self.players[idx].m_dwAvatorSerial,
            zCur: float_to_short3(snapped),
            zTar: req.zTar,
            nAddSpeed: 0,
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
            gate_out.push(ClientGateCommand::CloseSlot { slot });
            return;
        };
        if req.dwSerial <= self.players[idx].m_dwMoveCount {
            return;
        }
        self.players[idx].m_dwMoveCount = req.dwSerial;

        if !self.players[idx].m_bMove || !self.players[idx].m_bMapIn {
            self.send_move_error_and_rollback(slot, MOVE_ERR_INVALID_STATE, gate_out);
            return;
        }
        let cur_pos = self.players[idx].m_fCurPos;
        if req.fCur == cur_pos {
            self.send_move_error_and_rollback(slot, MOVE_ERR_INVALID_STATE, gate_out);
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
            gate_out.push(ClientGateCommand::CloseSlot { slot });
            return;
        };
        if req.dwSerial <= self.players[idx].m_dwMoveCount {
            return;
        }
        self.players[idx].m_dwMoveCount = req.dwSerial;

        if !self.players[idx].m_bMove || !self.players[idx].m_bMapIn {
            self.send_move_error_and_rollback(slot, MOVE_ERR_INVALID_STATE, gate_out);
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

    /// Native: `CNetworkEX::MoveTypeChangeRequeset` @ `0x140163E90` (preserves CCR typo `Requeset`)
    /// -> `CPlayer::pc_MoveModeChangeRequest` @ `0x14008DA90`.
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
            gate_out.push(ClientGateCommand::CloseSlot { slot });
            return;
        }
        let idx = usize::from(slot);
        if !self.players[idx].m_bMapIn || !self.players[idx].m_bLive {
            return;
        }
        self.players[idx].m_byMoveType = req.byMoveType;
        let aoi = self.current_aoi_for_slot(slot);
        gate_out.push(ClientGateCommand::CircleReport {
            recipients: aoi,
            except_slot: None,
            frame: _state_inform_zocl {
                dwSerial: self.players[idx].m_dwAvatorSerial,
                dwState: u64::from(req.byMoveType),
            }
            .encode(),
        });
    }

    /// Native: `CPlayer::OutOfMap` @ `0x1400274D0` (`.c:52217-52266`).
    pub fn OutOfMap(
        &mut self,
        slot: u16,
        target_map_idx: u16,
        target_pos: [f32; 3],
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        self.remove_player_from_map_aoi(slot, 1, gate_out);
        self.players[idx].m_wMapIndex = target_map_idx;
        self.players[idx].m_fOldPos = target_pos;
        self.players[idx].m_fCurPos = target_pos;
        self.players[idx].m_fTarPos = target_pos;
        self.players[idx].m_bMove = false;
        self.players[idx].m_dwMoveCount = 0;

        let map_code = (target_map_idx & 0xFF) as u8;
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
            frame: _move_potal_result_zocl {
                byRet: 0,
                byMapIndex: map_code,
                fStartPos: target_pos,
                byZoneCode: 0,
            }
            .encode(),
        });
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
        let idx = usize::from(slot);
        if !self.players[idx].m_bMapIn || !self.players[idx].m_bLive {
            gate_out.push(ClientGateCommand::SendFrame {
                slot,
                frame: _move_potal_result_zocl {
                    byRet: PORTAL_ERR_NOT_IN_MAP,
                    byMapIndex: 0xFF,
                    fStartPos: [0.0; 3],
                    byZoneCode: 0,
                }
                .encode(),
            });
            return;
        }

        let cur_map_idx = usize::from(self.players[idx].m_wMapIndex);
        let is_gm = self.users[idx].m_byUserDgr > 0;
        let race_idx = usize::from(self.players[idx].race_index());
        let level = i32::from(self.players[idx].m_byLevel);

        let portal_res = (|| -> Result<(u16, [f32; 3]), u8> {
            let cur_map = self.maps.get(cur_map_idx).ok_or(PORTAL_ERR_NOT_IN_MAP)?;
            let portal = cur_map
                .m_pPortal
                .get(usize::from(req.byPotalIndex))
                .ok_or(PORTAL_ERR_INVALID_INDEX)?;
            let rec = &portal.record;

            if !is_gm {
                let use_race = rec.m_strUseRace.as_bytes();
                if use_race.len() > race_idx && use_race[race_idx] == b'0' {
                    return Err(PORTAL_ERR_DENIED_RACE_OR_MAP);
                }
                if rec.m_bNeedConCheck == 0 {
                    if rec.m_nNeedChrLevel > 0 && level < rec.m_nNeedChrLevel {
                        return Err(PORTAL_ERR_LEVEL_LIMIT);
                    }
                    if rec.m_nUpLevelLim > 0 && level >= rec.m_nUpLevelLim {
                        return Err(PORTAL_ERR_LEVEL_LIMIT);
                    }
                }
            }

            let (tar_idx, tar_map) = self
                .maps
                .iter()
                .enumerate()
                .find(|(_, m)| {
                    m.m_pMapSet
                        .m_strCode
                        .eq_ignore_ascii_case(rec.m_strLinkMapCode.trim())
                })
                .ok_or(PORTAL_ERR_DENIED_RACE_OR_MAP)?;

            let tar_pos = tar_map
                .GetPortal(&rec.m_strLinkPortalCode)
                .and_then(|p| p.dummy.as_ref().map(|d| d.m_fCenterPos))
                .or_else(|| tar_map.m_pStartDummy.first().map(|d| d.m_fCenterPos))
                .unwrap_or([0.0, 0.0, 0.0]);
            Ok((tar_idx as u16, tar_pos))
        })();

        match portal_res {
            Ok((tar_map_idx, tar_pos)) => self.OutOfMap(slot, tar_map_idx, tar_pos, gate_out),
            Err(err_code) => {
                gate_out.push(ClientGateCommand::SendFrame {
                    slot,
                    frame: _move_potal_result_zocl {
                        byRet: err_code,
                        byMapIndex: 0xFF,
                        fStartPos: [0.0; 3],
                        byZoneCode: 0,
                    }
                    .encode(),
                });
            }
        }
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
        let race = self.players[idx].race_index();
        let serial = self.players[idx].m_dwAvatorSerial;
        if let Some((hq_idx, hq_pos)) = CMapOperation::GetPosStartMap(&self.maps, race, serial) {
            self.OutOfMap(slot, hq_idx, hq_pos, gate_out);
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
