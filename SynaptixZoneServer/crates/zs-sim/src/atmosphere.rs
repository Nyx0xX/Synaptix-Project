//! Milestone 8 (`M8`) Track 7 Cross-Track Atmosphere, World Time, Weather & Chip War Sync
//! emitter (`[251, 1..=4]` S→C, `[251, 10]` C→S).
//!
//! **Locked Owner Decision #1:** When `SimConfig::gate_atmosphere_sync_to_modern_clients` is `true`
//! (default), `[251, 1..=4]` frames are emitted **strictly** to modern clients that either opted in
//! via `[251, 10]` (`m_bSupportsAtmosphereSync == true`) or run in `WireMode::StatUncap32`, ensuring
//! stock `RF_Online_415.bin` never receives unknown major opcode `251` and never disconnects.

#![allow(non_snake_case, non_camel_case_types)]

use zs_db::current_unix_u32;
use zs_protocol::atmosphere_wire::{
    AtmosphereSnapshot, AtmosphereSyncRequest, ChipWarPhaseSync, ServerCapabilities,
    SnapshotChipWar, SnapshotWeather, WeatherStateSync, WorldTimeSync, ATMOSPHERE_CONTRACT_VERSION,
    CAP_FLAG_ATMOSPHERE_SYNC, CAP_FLAG_STAT_UNCAP32,
};
use zs_protocol::{WireMode, MAX_PLAYER, PROTOCOL_VER_NATIVE_CLIENT_415};
use zs_world::PlayerBitset;

use crate::{CMainThread, ClientGateCommand};

/// Default AoP 4.15 day length in seconds (`6000.0 s` = 100 real-world minutes).
pub const DEFAULT_DAY_LENGTH_SEC: f32 = 6000.0;
/// Periodic `[251, 1]` world time sync cadence (`1200` ticks = `60 s` @ 20 Hz).
pub const ATMOSPHERE_TIME_SYNC_INTERVAL_TICKS: u64 = 1200;

/// Server-authoritative world atmosphere state (`CMainThread::m_Atmosphere`).
#[derive(Debug, Clone)]
pub struct AtmosphereState {
    pub day_fraction: f32,
    pub day_length_sec: f32,
    pub weather_id: String,
    pub weather_intensity: f32,
    pub weather_transition_sec: f32,
    pub weather_seed: u32,
    pub last_time_sync_tick: u64,
}

impl Default for AtmosphereState {
    fn default() -> Self {
        Self {
            day_fraction: 0.35,
            day_length_sec: DEFAULT_DAY_LENGTH_SEC,
            weather_id: "fair".to_string(),
            weather_intensity: 0.0,
            weather_transition_sec: 10.0,
            weather_seed: 0x5359_4E41,
            last_time_sync_tick: 0,
        }
    }
}

impl CMainThread {
    /// Returns `true` iff `slot` is allowed to receive `[251, 1..=4]` Atmosphere Sync packets.
    /// Strictly enforces Owner Decision #1 (`gate_atmosphere_sync_to_modern_clients`).
    #[inline]
    pub fn should_emit_atmosphere_sync(&self, slot: u16) -> bool {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER || !self.players[idx].m_bMapIn {
            return false;
        }
        if !self.cfg.gate_atmosphere_sync_to_modern_clients {
            return true;
        }
        self.players[idx].m_bSupportsAtmosphereSync || self.cfg.wire_mode == WireMode::StatUncap32
    }

    fn gather_atmosphere_recipients(&self) -> PlayerBitset {
        let mut set = PlayerBitset::EMPTY;
        for slot in 0..MAX_PLAYER as u16 {
            if self.should_emit_atmosphere_sync(slot) {
                set.insert(slot);
            }
        }
        set
    }

    /// Builds a complete `[251, 4]` `AtmosphereSnapshot` for `map_id`.
    pub fn build_atmosphere_snapshot(&self, map_id: String) -> AtmosphereSnapshot {
        let now_ms = u64::from(current_unix_u32()).saturating_mul(1000);
        AtmosphereSnapshot {
            version: ATMOSPHERE_CONTRACT_VERSION,
            server_unix_ms: Some(now_ms),
            world_time: Some((
                self.m_Atmosphere.day_fraction,
                self.m_Atmosphere.day_length_sec,
            )),
            map_id: Some(map_id),
            weather: Some(SnapshotWeather {
                weather_id: self.m_Atmosphere.weather_id.clone(),
                intensity: self.m_Atmosphere.weather_intensity,
                transition_s: self.m_Atmosphere.weather_transition_sec,
            }),
            seed: Some(self.m_Atmosphere.weather_seed),
            chip_war: Some(SnapshotChipWar {
                war_phase: self.m_HolySys.atmosphere_phase(),
                war_progress: self.m_HolySys.scene_progress(self.war_ms()),
                war_winner: self.m_HolySys.winner_faction_i8(),
            }),
        }
    }

    /// Builds `[251, 11]` `ServerCapabilities` (OQ-04) for modern clients.
    pub fn build_server_capabilities(&self) -> ServerCapabilities {
        let is_uncap = self.cfg.wire_mode == WireMode::StatUncap32;
        let mut flags = CAP_FLAG_ATMOSPHERE_SYNC;
        if is_uncap {
            flags |= CAP_FLAG_STAT_UNCAP32;
        }
        ServerCapabilities {
            contract_version: ATMOSPHERE_CONTRACT_VERSION,
            wire_mode: u8::from(is_uncap),
            max_party_size: if is_uncap { 12 } else { 8 },
            flags,
            protocol_version: PROTOCOL_VER_NATIVE_CLIENT_415,
        }
    }

    /// Handles C→S `[251, 10]` `AtmosphereSyncRequest`: marks the session as modern-client opted-in
    /// (`m_bSupportsAtmosphereSync = true`) and immediately responds with `[251, 4]` `AtmosphereSnapshot`
    /// plus `[251, 11]` `ServerCapabilities` (never sent to stock `RF_Online_415.bin`).
    pub fn handle_atmosphere_sync_request(
        &mut self,
        slot: u16,
        payload: &[u8],
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let idx = usize::from(slot);
        if idx >= MAX_PLAYER {
            return;
        }
        self.players[idx].m_bSupportsAtmosphereSync = true;
        let map_id = AtmosphereSyncRequest::decode(payload)
            .map(|r| r.map_id)
            .unwrap_or_default();
        let snap = self.build_atmosphere_snapshot(map_id);
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: snap.encode(),
        });
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: self.build_server_capabilities().encode(),
        });
    }

    /// Emits `[251, 4]` `AtmosphereSnapshot` on spawn ONLY if the client is opted in / modern.
    pub fn send_atmosphere_snapshot_if_eligible(
        &self,
        slot: u16,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        if !self.should_emit_atmosphere_sync(slot) {
            return;
        }
        let map_id = self
            .maps
            .get(usize::from(self.players[usize::from(slot)].m_wMapIndex))
            .map(|m| m.m_pMapSet.m_strCode.clone())
            .unwrap_or_default();
        gate_out.push(ClientGateCommand::SendFrame {
            slot,
            frame: self.build_atmosphere_snapshot(map_id).encode(),
        });
    }

    /// Broadcasts `[251, 1]` `WorldTimeSync` to eligible modern clients only.
    pub fn broadcast_atmosphere_world_time(
        &self,
        slew: bool,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        let recipients = self.gather_atmosphere_recipients();
        if recipients.count() == 0 {
            return;
        }
        let now_ms = u64::from(current_unix_u32()).saturating_mul(1000);
        gate_out.push(ClientGateCommand::CircleReport {
            recipients,
            except_slot: None,
            frame: WorldTimeSync {
                version: ATMOSPHERE_CONTRACT_VERSION,
                slew,
                day_fraction: self.m_Atmosphere.day_fraction,
                day_length_sec: self.m_Atmosphere.day_length_sec,
                server_unix_ms: Some(now_ms),
            }
            .encode(),
        });
    }

    /// Updates server weather state and broadcasts `[251, 2]` `WeatherStateSync` to eligible modern clients.
    pub fn set_and_broadcast_weather(
        &mut self,
        state_id: String,
        intensity: f32,
        transition_sec: f32,
        map_id: String,
        gate_out: &mut Vec<ClientGateCommand>,
    ) {
        self.m_Atmosphere.weather_id = state_id.clone();
        self.m_Atmosphere.weather_intensity = intensity.clamp(0.0, 1.0);
        self.m_Atmosphere.weather_transition_sec = transition_sec.clamp(0.0, 600.0);
        self.m_Atmosphere.weather_seed = self.m_Atmosphere.weather_seed.wrapping_add(1);

        let recipients = self.gather_atmosphere_recipients();
        if recipients.count() == 0 {
            return;
        }
        gate_out.push(ClientGateCommand::CircleReport {
            recipients,
            except_slot: None,
            frame: WeatherStateSync {
                version: ATMOSPHERE_CONTRACT_VERSION,
                intensity: self.m_Atmosphere.weather_intensity,
                transition_sec: self.m_Atmosphere.weather_transition_sec,
                seed: Some(self.m_Atmosphere.weather_seed),
                state_id,
                map_id,
            }
            .encode(),
        });
    }

    /// Broadcasts `[251, 3]` `ChipWarPhaseSync` to eligible modern clients only.
    pub fn broadcast_chipwar_phase_sync(&self, gate_out: &mut Vec<ClientGateCommand>) {
        let recipients = self.gather_atmosphere_recipients();
        if recipients.count() == 0 {
            return;
        }
        gate_out.push(ClientGateCommand::CircleReport {
            recipients,
            except_slot: None,
            frame: ChipWarPhaseSync {
                version: ATMOSPHERE_CONTRACT_VERSION,
                phase: self.m_HolySys.atmosphere_phase(),
                winner_faction: self.m_HolySys.winner_faction_i8(),
                flags: 0,
                progress: self.m_HolySys.scene_progress(self.war_ms()),
                map_id: "crag_mine".to_string(),
            }
            .encode(),
        });
    }

    /// Advances the world day clock and periodically broadcasts `[251, 1]`.
    pub fn tick_atmosphere_sync(&mut self, gate_out: &mut Vec<ClientGateCommand>) {
        let dt_frac = self.cfg.tick_interval_ms as f32 / 1000.0 / self.m_Atmosphere.day_length_sec.max(60.0);
        self.m_Atmosphere.day_fraction = (self.m_Atmosphere.day_fraction + dt_frac) % 1.0;

        if self.tick_count.saturating_sub(self.m_Atmosphere.last_time_sync_tick)
            >= ATMOSPHERE_TIME_SYNC_INTERVAL_TICKS
        {
            self.m_Atmosphere.last_time_sync_tick = self.tick_count;
            self.broadcast_atmosphere_world_time(true, gate_out);
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::SimConfig;

    #[test]
    fn atmosphere_sync_gates_stock_415_clients_and_delivers_to_opted_in_modern_clients() {
        let mut sim = CMainThread::new(SimConfig::default(), Vec::new());
        // Default config: Vanilla415 + gate_atmosphere_sync_to_modern_clients = true
        assert!(sim.cfg.gate_atmosphere_sync_to_modern_clients);

        // Slot 0: Stock RF_Online_415.bin (never sends [251, 10])
        sim.players[0].m_bLoad = true;
        sim.players[0].m_bLive = true;
        sim.players[0].m_bMapIn = true;

        // Slot 1: Modern SynaptixClient (sends [251, 10])
        sim.players[1].m_bLoad = true;
        sim.players[1].m_bLive = true;
        sim.players[1].m_bMapIn = true;

        let mut out = Vec::new();
        let req = AtmosphereSyncRequest {
            version: 1,
            map_id: "crag_mine".to_string(),
        };
        sim.handle_atmosphere_sync_request(1, &req.encode().payload, &mut out);
        assert!(!sim.should_emit_atmosphere_sync(0));
        assert!(sim.should_emit_atmosphere_sync(1));
        assert!(out
            .iter()
            .filter_map(|c| c.frame_for_slot(1))
            .any(|f| (f.type0, f.type1) == (251, 4)));
        assert!(out
            .iter()
            .filter_map(|c| c.frame_for_slot(1))
            .any(|f| (f.type0, f.type1) == (251, 11)));
        assert!(out.iter().filter_map(|c| c.frame_for_slot(0)).next().is_none());

        // Weather + Chip War phase broadcast reaches ONLY slot 1, NEVER slot 0
        out.clear();
        sim.set_and_broadcast_weather(
            "storm".to_string(),
            0.8,
            15.0,
            "crag_mine".to_string(),
            &mut out,
        );
        sim.broadcast_chipwar_phase_sync(&mut out);

        assert!(out.iter().filter_map(|c| c.frame_for_slot(0)).next().is_none());
        assert!(out
            .iter()
            .filter_map(|c| c.frame_for_slot(1))
            .any(|f| (f.type0, f.type1) == (251, 2)));
        assert!(out
            .iter()
            .filter_map(|c| c.frame_for_slot(1))
            .any(|f| (f.type0, f.type1) == (251, 3)));
    }
}
