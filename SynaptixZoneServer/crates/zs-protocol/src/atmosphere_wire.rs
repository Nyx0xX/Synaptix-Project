//! Milestone 8 (`M8`) Track 7 Cross-Track Atmosphere, World Time, Weather & Chip War Sync
//! wire codecs (`msg_type = 251`, `ATMOSPHERE_CONTRACT_VERSION = 1`).
//!
//! Strictly matches `SynaptixClient/_gemini_ui_datatable_sync_drop/SERVER_CONTRACT_ATMOSPHERE_SYNC.md`:
//! - `[251, 1]` `WorldTimeSync` (S→C, fixed `18B`)
//! - `[251, 2]` `WeatherStateSync` (S→C, variable `>= 16B`)
//! - `[251, 3]` `ChipWarPhaseSync` (S→C, variable `>= 9B`)
//! - `[251, 4]` `AtmosphereSnapshot` (S→C, variable `>= 3B`, presence bitmask `0x0001..=0x0020`)
//! - `[251, 10]` `AtmosphereSyncRequest` (C→S, variable `>= 2B`)

#![allow(non_snake_case, non_camel_case_types)]

use bytes::{BufMut, BytesMut};

use crate::frame::RfFrame;
use crate::{ProtocolError, Result};

/// Dedicated Synaptix Atmosphere message major type (`0xFB`).
pub const MSG_TYPE_ATMOSPHERE: u8 = 251;
/// Contract version `1` (`SERVER_CONTRACT_ATMOSPHERE_SYNC.md`).
pub const ATMOSPHERE_CONTRACT_VERSION: u8 = 1;

pub const SUB_WORLD_TIME_SYNC: u8 = 1;
pub const SUB_WEATHER_STATE_SYNC: u8 = 2;
pub const SUB_CHIP_WAR_PHASE_SYNC: u8 = 3;
pub const SUB_ATMOSPHERE_SNAPSHOT: u8 = 4;
pub const SUB_ATMOSPHERE_SYNC_REQUEST: u8 = 10;
pub const SUB_SERVER_CAPABILITIES: u8 = 11;

/// `ServerCapabilities::flags` bitmask (`[251, 11]`).
pub const CAP_FLAG_STAT_UNCAP32: u16 = 0x0001;
pub const CAP_FLAG_RELIC_COLLECTION: u16 = 0x0002;
pub const CAP_FLAG_ATMOSPHERE_SYNC: u16 = 0x0004;

/// `WorldTimeSync::flags` bit 0: smooth ~3s glide.
pub const WORLD_TIME_FLAG_SLEW: u8 = 0x01;
/// `WorldTimeSync::flags` bit 1: `server_unix_ms` is populated.
pub const WORLD_TIME_FLAG_HAS_SERVER_UNIX_MS: u8 = 0x02;

/// `WeatherStateSync::flags` bit 0: deterministic seed is populated.
pub const WEATHER_FLAG_HAS_SEED: u8 = 0x01;

/// `AtmosphereSnapshot::presence_mask` bits (ascending wire order).
pub const SNAP_MASK_SERVER_UNIX_MS: u16 = 0x0001;
pub const SNAP_MASK_WORLD_TIME: u16 = 0x0002;
pub const SNAP_MASK_MAP_ID: u16 = 0x0004;
pub const SNAP_MASK_WEATHER: u16 = 0x0008;
pub const SNAP_MASK_SEED: u16 = 0x0010;
pub const SNAP_MASK_CHIP_WAR: u16 = 0x0020;

/// Chip War sky phases (`[251, 3]` & `[251, 4]`).
pub const WAR_PHASE_NONE: u8 = 0;
pub const WAR_PHASE_OMEN: u8 = 1;
pub const WAR_PHASE_WAR: u8 = 2;
pub const WAR_PHASE_CLIMAX: u8 = 3;
pub const WAR_PHASE_AFTERMATH: u8 = 4;

#[inline]
fn read_u8(b: &[u8], off: &mut usize) -> Result<u8> {
    let v = *b.get(*off).ok_or(ProtocolError::TruncatedFrame {
        expected: *off + 1,
        actual: b.len(),
    })?;
    *off += 1;
    Ok(v)
}

#[inline]
fn read_u16(b: &[u8], off: &mut usize) -> Result<u16> {
    let sl = b
        .get(*off..*off + 2)
        .ok_or(ProtocolError::TruncatedFrame {
            expected: *off + 2,
            actual: b.len(),
        })?;
    *off += 2;
    Ok(u16::from_le_bytes([sl[0], sl[1]]))
}

#[inline]
fn read_u32(b: &[u8], off: &mut usize) -> Result<u32> {
    let sl = b
        .get(*off..*off + 4)
        .ok_or(ProtocolError::TruncatedFrame {
            expected: *off + 4,
            actual: b.len(),
        })?;
    *off += 4;
    Ok(u32::from_le_bytes([sl[0], sl[1], sl[2], sl[3]]))
}

#[inline]
fn read_u64(b: &[u8], off: &mut usize) -> Result<u64> {
    let sl = b
        .get(*off..*off + 8)
        .ok_or(ProtocolError::TruncatedFrame {
            expected: *off + 8,
            actual: b.len(),
        })?;
    *off += 8;
    Ok(u64::from_le_bytes([
        sl[0], sl[1], sl[2], sl[3], sl[4], sl[5], sl[6], sl[7],
    ]))
}

#[inline]
fn read_f32(b: &[u8], off: &mut usize) -> Result<f32> {
    Ok(f32::from_bits(read_u32(b, off)?))
}

#[inline]
fn read_utf8_prefixed(b: &[u8], off: &mut usize, max_len: usize) -> Result<String> {
    let len = usize::from(read_u8(b, off)?);
    if len > max_len {
        return Err(ProtocolError::InvalidPayload(
            "atmosphere string length exceeds contract maximum",
        ));
    }
    let sl = b
        .get(*off..*off + len)
        .ok_or(ProtocolError::TruncatedFrame {
            expected: *off + len,
            actual: b.len(),
        })?;
    *off += len;
    Ok(String::from_utf8_lossy(sl).into_owned())
}

#[inline]
fn write_utf8_prefixed(buf: &mut BytesMut, s: &str, max_len: usize) {
    let bytes = s.as_bytes();
    let len = bytes.len().min(max_len);
    buf.put_u8(len as u8);
    buf.put_slice(&bytes[..len]);
}

/// `[251, 1]` `WorldTimeSync` (S→C, fixed `18B`).
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct WorldTimeSync {
    pub version: u8,
    pub slew: bool,
    pub day_fraction: f32,
    pub day_length_sec: f32,
    pub server_unix_ms: Option<u64>,
}

impl Default for WorldTimeSync {
    fn default() -> Self {
        Self {
            version: ATMOSPHERE_CONTRACT_VERSION,
            slew: false,
            day_fraction: 0.5,
            day_length_sec: 6000.0,
            server_unix_ms: None,
        }
    }
}

impl WorldTimeSync {
    pub const WIRE_SIZE: usize = 18;

    pub fn encode(&self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::WIRE_SIZE);
        let mut flags = 0u8;
        if self.slew {
            flags |= WORLD_TIME_FLAG_SLEW;
        }
        if self.server_unix_ms.is_some() {
            flags |= WORLD_TIME_FLAG_HAS_SERVER_UNIX_MS;
        }
        buf.put_u8(self.version);
        buf.put_u8(flags);
        buf.put_f32_le(self.day_fraction.clamp(0.0, 1.0));
        buf.put_f32_le(self.day_length_sec.clamp(60.0, 864_000.0));
        buf.put_u64_le(self.server_unix_ms.unwrap_or(0));
        RfFrame::new(MSG_TYPE_ATMOSPHERE, SUB_WORLD_TIME_SYNC, buf.to_vec())
    }

    pub fn decode(b: &[u8]) -> Result<Self> {
        if b.len() < Self::WIRE_SIZE {
            return Err(ProtocolError::TruncatedFrame {
                expected: Self::WIRE_SIZE,
                actual: b.len(),
            });
        }
        let mut off = 0;
        let version = read_u8(b, &mut off)?;
        let flags = read_u8(b, &mut off)?;
        let day_fraction = read_f32(b, &mut off)?;
        let day_length_sec = read_f32(b, &mut off)?;
        let raw_ms = read_u64(b, &mut off)?;
        Ok(Self {
            version,
            slew: (flags & WORLD_TIME_FLAG_SLEW) != 0,
            day_fraction,
            day_length_sec,
            server_unix_ms: if (flags & WORLD_TIME_FLAG_HAS_SERVER_UNIX_MS) != 0 {
                Some(raw_ms)
            } else {
                None
            },
        })
    }
}

/// `[251, 2]` `WeatherStateSync` (S→C, variable `>= 16B`).
#[derive(Debug, Clone, PartialEq)]
pub struct WeatherStateSync {
    pub version: u8,
    pub intensity: f32,
    pub transition_sec: f32,
    pub seed: Option<u32>,
    pub state_id: String,
    pub map_id: String,
}

impl Default for WeatherStateSync {
    fn default() -> Self {
        Self {
            version: ATMOSPHERE_CONTRACT_VERSION,
            intensity: 0.0,
            transition_sec: 10.0,
            seed: None,
            state_id: "fair".to_string(),
            map_id: String::new(),
        }
    }
}

impl WeatherStateSync {
    pub fn encode(&self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(16 + self.state_id.len() + self.map_id.len());
        let flags = if self.seed.is_some() {
            WEATHER_FLAG_HAS_SEED
        } else {
            0
        };
        buf.put_u8(self.version);
        buf.put_u8(flags);
        buf.put_f32_le(self.intensity.clamp(0.0, 1.0));
        buf.put_f32_le(self.transition_sec.clamp(0.0, 600.0));
        buf.put_u32_le(self.seed.unwrap_or(0));
        write_utf8_prefixed(&mut buf, &self.state_id, 32);
        write_utf8_prefixed(&mut buf, &self.map_id, 64);
        RfFrame::new(MSG_TYPE_ATMOSPHERE, SUB_WEATHER_STATE_SYNC, buf.to_vec())
    }

    pub fn decode(b: &[u8]) -> Result<Self> {
        if b.len() < 16 {
            return Err(ProtocolError::TruncatedFrame {
                expected: 16,
                actual: b.len(),
            });
        }
        let mut off = 0;
        let version = read_u8(b, &mut off)?;
        let flags = read_u8(b, &mut off)?;
        let intensity = read_f32(b, &mut off)?;
        let transition_sec = read_f32(b, &mut off)?;
        let raw_seed = read_u32(b, &mut off)?;
        let state_id = read_utf8_prefixed(b, &mut off, 32)?;
        let map_id = read_utf8_prefixed(b, &mut off, 64)?;
        Ok(Self {
            version,
            intensity,
            transition_sec,
            seed: if (flags & WEATHER_FLAG_HAS_SEED) != 0 {
                Some(raw_seed)
            } else {
                None
            },
            state_id,
            map_id,
        })
    }
}

/// `[251, 3]` `ChipWarPhaseSync` (S→C, variable `>= 9B`).
#[derive(Debug, Clone, PartialEq)]
pub struct ChipWarPhaseSync {
    pub version: u8,
    pub phase: u8,
    pub winner_faction: i8,
    pub flags: u8,
    pub progress: f32,
    pub map_id: String,
}

impl Default for ChipWarPhaseSync {
    fn default() -> Self {
        Self {
            version: ATMOSPHERE_CONTRACT_VERSION,
            phase: WAR_PHASE_NONE,
            winner_faction: -1,
            flags: 0,
            progress: 0.0,
            map_id: "crag_mine".to_string(),
        }
    }
}

impl ChipWarPhaseSync {
    pub fn encode(&self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(9 + self.map_id.len());
        buf.put_u8(self.version);
        buf.put_u8(self.phase);
        buf.put_i8(self.winner_faction);
        buf.put_u8(self.flags);
        buf.put_f32_le(self.progress.clamp(0.0, 1.0));
        write_utf8_prefixed(&mut buf, &self.map_id, 64);
        RfFrame::new(MSG_TYPE_ATMOSPHERE, SUB_CHIP_WAR_PHASE_SYNC, buf.to_vec())
    }

    pub fn decode(b: &[u8]) -> Result<Self> {
        if b.len() < 9 {
            return Err(ProtocolError::TruncatedFrame {
                expected: 9,
                actual: b.len(),
            });
        }
        let mut off = 0;
        let version = read_u8(b, &mut off)?;
        let phase = read_u8(b, &mut off)?;
        let winner_faction = read_u8(b, &mut off)? as i8;
        let flags = read_u8(b, &mut off)?;
        let progress = read_f32(b, &mut off)?;
        let map_id = read_utf8_prefixed(b, &mut off, 64)?;
        Ok(Self {
            version,
            phase,
            winner_faction,
            flags,
            progress,
            map_id,
        })
    }
}

/// Optional weather block inside `[251, 4]` `AtmosphereSnapshot`.
#[derive(Debug, Clone, PartialEq)]
pub struct SnapshotWeather {
    pub weather_id: String,
    pub intensity: f32,
    pub transition_s: f32,
}

/// Optional Chip War block inside `[251, 4]` `AtmosphereSnapshot`.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct SnapshotChipWar {
    pub war_phase: u8,
    pub war_progress: f32,
    pub war_winner: i8,
}

/// `[251, 4]` `AtmosphereSnapshot` (S→C, variable `>= 3B`, presence bitmask `0x0001..=0x0020`).
#[derive(Debug, Clone, PartialEq)]
pub struct AtmosphereSnapshot {
    pub version: u8,
    pub server_unix_ms: Option<u64>,
    pub world_time: Option<(f32, f32)>,
    pub map_id: Option<String>,
    pub weather: Option<SnapshotWeather>,
    pub seed: Option<u32>,
    pub chip_war: Option<SnapshotChipWar>,
}

impl Default for AtmosphereSnapshot {
    fn default() -> Self {
        Self {
            version: ATMOSPHERE_CONTRACT_VERSION,
            server_unix_ms: None,
            world_time: None,
            map_id: None,
            weather: None,
            seed: None,
            chip_war: None,
        }
    }
}

impl AtmosphereSnapshot {
    pub fn presence_mask(&self) -> u16 {
        let mut mask = 0u16;
        if self.server_unix_ms.is_some() {
            mask |= SNAP_MASK_SERVER_UNIX_MS;
        }
        if self.world_time.is_some() {
            mask |= SNAP_MASK_WORLD_TIME;
        }
        if self.map_id.is_some() {
            mask |= SNAP_MASK_MAP_ID;
        }
        if self.weather.is_some() {
            mask |= SNAP_MASK_WEATHER;
        }
        if self.seed.is_some() {
            mask |= SNAP_MASK_SEED;
        }
        if self.chip_war.is_some() {
            mask |= SNAP_MASK_CHIP_WAR;
        }
        mask
    }

    pub fn encode(&self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(64);
        buf.put_u8(self.version);
        buf.put_u16_le(self.presence_mask());
        if let Some(ms) = self.server_unix_ms {
            buf.put_u64_le(ms);
        }
        if let Some((day_fraction, day_length_s)) = self.world_time {
            buf.put_f32_le(day_fraction.clamp(0.0, 1.0));
            buf.put_f32_le(day_length_s.clamp(60.0, 864_000.0));
        }
        if let Some(ref map_id) = self.map_id {
            write_utf8_prefixed(&mut buf, map_id, 64);
        }
        if let Some(ref w) = self.weather {
            write_utf8_prefixed(&mut buf, &w.weather_id, 32);
            buf.put_f32_le(w.intensity.clamp(0.0, 1.0));
            buf.put_f32_le(w.transition_s.clamp(0.0, 600.0));
        }
        if let Some(seed) = self.seed {
            buf.put_u32_le(seed);
        }
        if let Some(cw) = self.chip_war {
            buf.put_u8(cw.war_phase);
            buf.put_f32_le(cw.war_progress.clamp(0.0, 1.0));
            buf.put_i8(cw.war_winner);
        }
        RfFrame::new(MSG_TYPE_ATMOSPHERE, SUB_ATMOSPHERE_SNAPSHOT, buf.to_vec())
    }

    pub fn decode(b: &[u8]) -> Result<Self> {
        if b.len() < 3 {
            return Err(ProtocolError::TruncatedFrame {
                expected: 3,
                actual: b.len(),
            });
        }
        let mut off = 0;
        let version = read_u8(b, &mut off)?;
        let mask = read_u16(b, &mut off)?;
        let server_unix_ms = if (mask & SNAP_MASK_SERVER_UNIX_MS) != 0 {
            Some(read_u64(b, &mut off)?)
        } else {
            None
        };
        let world_time = if (mask & SNAP_MASK_WORLD_TIME) != 0 {
            let frac = read_f32(b, &mut off)?;
            let len_s = read_f32(b, &mut off)?;
            Some((frac, len_s))
        } else {
            None
        };
        let map_id = if (mask & SNAP_MASK_MAP_ID) != 0 {
            Some(read_utf8_prefixed(b, &mut off, 64)?)
        } else {
            None
        };
        let weather = if (mask & SNAP_MASK_WEATHER) != 0 {
            let weather_id = read_utf8_prefixed(b, &mut off, 32)?;
            let intensity = read_f32(b, &mut off)?;
            let transition_s = read_f32(b, &mut off)?;
            Some(SnapshotWeather {
                weather_id,
                intensity,
                transition_s,
            })
        } else {
            None
        };
        let seed = if (mask & SNAP_MASK_SEED) != 0 {
            Some(read_u32(b, &mut off)?)
        } else {
            None
        };
        let chip_war = if (mask & SNAP_MASK_CHIP_WAR) != 0 {
            let war_phase = read_u8(b, &mut off)?;
            let war_progress = read_f32(b, &mut off)?;
            let war_winner = read_u8(b, &mut off)? as i8;
            Some(SnapshotChipWar {
                war_phase,
                war_progress,
                war_winner,
            })
        } else {
            None
        };
        Ok(Self {
            version,
            server_unix_ms,
            world_time,
            map_id,
            weather,
            seed,
            chip_war,
        })
    }
}

/// `[251, 10]` `AtmosphereSyncRequest` (C→S, `>= 2B`).
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct AtmosphereSyncRequest {
    pub version: u8,
    pub map_id: String,
}

impl Default for AtmosphereSyncRequest {
    fn default() -> Self {
        Self {
            version: ATMOSPHERE_CONTRACT_VERSION,
            map_id: String::new(),
        }
    }
}

impl AtmosphereSyncRequest {
    pub fn encode(&self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(2 + self.map_id.len());
        buf.put_u8(self.version);
        write_utf8_prefixed(&mut buf, &self.map_id, 64);
        RfFrame::new(
            MSG_TYPE_ATMOSPHERE,
            SUB_ATMOSPHERE_SYNC_REQUEST,
            buf.to_vec(),
        )
    }

    pub fn decode(b: &[u8]) -> Result<Self> {
        if b.len() < 2 {
            return Err(ProtocolError::TruncatedFrame {
                expected: 2,
                actual: b.len(),
            });
        }
        let mut off = 0;
        let version = read_u8(b, &mut off)?;
        let map_id = read_utf8_prefixed(b, &mut off, 64)?;
        Ok(Self { version, map_id })
    }
}

/// `[251, 11]` `ServerCapabilities` (S→C, fixed `9B`, OQ-04 modern-client handshake).
/// Emitted strictly to modern clients alongside `[251, 10]` opt-in; NEVER sent to stock `RF_Online_415.bin`.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct ServerCapabilities {
    pub contract_version: u8,
    pub wire_mode: u8,
    pub max_party_size: u8,
    pub flags: u16,
    pub protocol_version: u32,
}

impl ServerCapabilities {
    pub const SIZE: usize = 9;

    #[inline]
    pub fn stat_uncap32(&self) -> bool {
        (self.flags & CAP_FLAG_STAT_UNCAP32) != 0
    }

    #[inline]
    pub fn relic_collection(&self) -> bool {
        (self.flags & CAP_FLAG_RELIC_COLLECTION) != 0
    }

    pub fn encode(&self) -> RfFrame {
        let mut buf = BytesMut::with_capacity(Self::SIZE);
        buf.put_u8(self.contract_version);
        buf.put_u8(self.wire_mode);
        buf.put_u8(self.max_party_size);
        buf.put_u16_le(self.flags);
        buf.put_u32_le(self.protocol_version);
        RfFrame::new(MSG_TYPE_ATMOSPHERE, SUB_SERVER_CAPABILITIES, buf.freeze())
    }

    pub fn decode(b: &[u8]) -> Result<Self> {
        if b.len() < Self::SIZE {
            return Err(ProtocolError::TruncatedFrame {
                expected: Self::SIZE,
                actual: b.len(),
            });
        }
        let mut off = 0;
        Ok(Self {
            contract_version: read_u8(b, &mut off)?,
            wire_mode: read_u8(b, &mut off)?,
            max_party_size: read_u8(b, &mut off)?,
            flags: read_u16(b, &mut off)?,
            protocol_version: read_u32(b, &mut off)?,
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn atmosphere_time_weather_and_chipwar_exact_contract_bytes() {
        let wt = WorldTimeSync {
            version: 1,
            slew: true,
            day_fraction: 0.75,
            day_length_sec: 6000.0,
            server_unix_ms: Some(1_766_000_000_123),
        };
        let f_wt = wt.encode();
        assert_eq!((f_wt.type0, f_wt.type1), (251, 1));
        assert_eq!(f_wt.payload.len(), 18);
        assert_eq!(f_wt.payload[0], 1);
        assert_eq!(f_wt.payload[1], 0x03);
        assert_eq!(WorldTimeSync::decode(&f_wt.payload).unwrap(), wt);

        let wx = WeatherStateSync {
            version: 1,
            intensity: 0.85,
            transition_sec: 12.0,
            seed: Some(0xDEAD_BEEF),
            state_id: "storm".to_string(),
            map_id: "crag_mine".to_string(),
        };
        let f_wx = wx.encode();
        assert_eq!((f_wx.type0, f_wx.type1), (251, 2));
        assert_eq!(f_wx.payload.len(), 16 + 5 + 9);
        assert_eq!(WeatherStateSync::decode(&f_wx.payload).unwrap(), wx);

        let cw = ChipWarPhaseSync {
            version: 1,
            phase: WAR_PHASE_CLIMAX,
            winner_faction: 1,
            flags: 0,
            progress: 0.9,
            map_id: "crag_mine".to_string(),
        };
        let f_cw = cw.encode();
        assert_eq!((f_cw.type0, f_cw.type1), (251, 3));
        assert_eq!(f_cw.payload.len(), 9 + 9);
        assert_eq!(ChipWarPhaseSync::decode(&f_cw.payload).unwrap(), cw);
    }

    #[test]
    fn atmosphere_snapshot_and_sync_request_bitmask_roundtrip() {
        let snap = AtmosphereSnapshot {
            version: 1,
            server_unix_ms: Some(1_766_000_000_555),
            world_time: Some((0.25, 6000.0)),
            map_id: Some("crag_mine".to_string()),
            weather: Some(SnapshotWeather {
                weather_id: "ash".to_string(),
                intensity: 0.6,
                transition_s: 5.0,
            }),
            seed: Some(42),
            chip_war: Some(SnapshotChipWar {
                war_phase: WAR_PHASE_WAR,
                war_progress: 0.4,
                war_winner: -1,
            }),
        };
        assert_eq!(snap.presence_mask(), 0x003F);
        let f = snap.encode();
        assert_eq!((f.type0, f.type1), (251, 4));
        assert_eq!(AtmosphereSnapshot::decode(&f.payload).unwrap(), snap);

        let req = AtmosphereSyncRequest {
            version: 1,
            map_id: "crag_mine".to_string(),
        };
        let f_req = req.encode();
        assert_eq!((f_req.type0, f_req.type1), (251, 10));
        assert_eq!(f_req.payload.len(), 2 + 9);
        assert_eq!(
            AtmosphereSyncRequest::decode(&f_req.payload).unwrap(),
            req
        );
    }

    #[test]
    fn server_capabilities_golden_hex_fixture_matches_contract() {
        let caps = ServerCapabilities {
            contract_version: 1,
            wire_mode: 0,
            max_party_size: 8,
            flags: CAP_FLAG_ATMOSPHERE_SYNC,
            protocol_version: crate::PROTOCOL_VER_NATIVE_CLIENT_415,
        };
        let frame = caps.encode();
        assert_eq!((frame.type0, frame.type1), (251, 11));
        // Golden hex fixture shared verbatim with docs/contract/protocol.json and gdext:
        // 01 00 08 04 00 24 89 01 00
        assert_eq!(
            frame.payload.as_ref(),
            &[0x01, 0x00, 0x08, 0x04, 0x00, 0x24, 0x89, 0x01, 0x00]
        );
        let decoded = ServerCapabilities::decode(&frame.payload).unwrap();
        assert_eq!(decoded, caps);
        assert!(!decoded.stat_uncap32());
        assert!(!decoded.relic_collection());
    }
}
