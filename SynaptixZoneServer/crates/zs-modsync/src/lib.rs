//! Hardened `SynaptixGuard` `ModSyncServer` (`TCP :10005`, `SynPacketHeader` magic `0x5359`).
//!
//! Verified 1:1 against `SynaptixGuard/src/shared/protocol/{Protocol.h, Opcodes.h}` and
//! `SynaptixGuard/src/server/net/ModSyncServer.cpp`, while resolving audit finding `CTR-009`
//! by validating `SessionAuthRequest (103)` tokens against a server-side session registry
//! before granting any elevated user grade.

#![allow(non_snake_case, non_camel_case_types)]

use std::collections::HashMap;
use std::sync::Arc;
use std::time::Duration;

use bytes::{BufMut, Bytes, BytesMut};
use parking_lot::RwLock;
use thiserror::Error;
use tokio::io::{AsyncReadExt, AsyncWriteExt};
use tokio::net::{TcpListener, TcpStream};
use tokio::sync::{watch, Semaphore};
use zs_protocol::{read_fixed_cstr, write_fixed_cstr};

/// `constexpr uint16_t SYN_PACKET_MAGIC = 0x5359;` (`'SY'`, `Protocol.h:8`)
pub const SYN_PACKET_MAGIC: u16 = 0x5359;
pub const SYN_HEADER_LEN: usize = 8;
pub const MAX_MODSYNC_BODY_LEN: usize = 1024 * 1024;
/// The largest request a client may send; only answers are larger.
const MAX_REQUEST_LEN: u32 = 64 * 1024;
/// Twice the places of the game server: a client that reconnects needs a second one for a while.
const MAX_CONNECTIONS: usize = 2 * 2532;
/// A request that started has to be complete within this time.
const REQUEST_TIMEOUT: Duration = Duration::from_secs(10);

#[derive(Debug, Error)]
pub enum ModSyncError {
    #[error("invalid SynPacketHeader magic 0x{0:04X} (expected 0x5359)")]
    InvalidMagic(u16),
    #[error("ModSync body length {0} exceeds 1 MiB ceiling")]
    OversizedBody(u32),
    #[error("I/O error: {0}")]
    Io(#[from] std::io::Error),
}

/// `struct SynPacketHeader` (`sizeof == 8`, `#pragma pack(1)`, `Protocol.h:10-16`).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct SynPacketHeader {
    pub magic: u16,
    pub opcode: u16,
    pub length: u32,
}

impl SynPacketHeader {
    pub fn new(opcode: u16, length: u32) -> Self {
        Self {
            magic: SYN_PACKET_MAGIC,
            opcode,
            length,
        }
    }

    pub fn from_bytes(b: &[u8; 8]) -> Result<Self, ModSyncError> {
        let magic = u16::from_le_bytes([b[0], b[1]]);
        if magic != SYN_PACKET_MAGIC {
            return Err(ModSyncError::InvalidMagic(magic));
        }
        let opcode = u16::from_le_bytes([b[2], b[3]]);
        let length = u32::from_le_bytes([b[4], b[5], b[6], b[7]]);
        if length as usize > MAX_MODSYNC_BODY_LEN {
            return Err(ModSyncError::OversizedBody(length));
        }
        Ok(Self {
            magic,
            opcode,
            length,
        })
    }

    pub fn to_bytes(self) -> [u8; 8] {
        let mut out = [0u8; 8];
        out[0..2].copy_from_slice(&self.magic.to_le_bytes());
        out[2..4].copy_from_slice(&self.opcode.to_le_bytes());
        out[4..8].copy_from_slice(&self.length.to_le_bytes());
        out
    }
}

/// `enum class Opcode : uint16_t` (`SynaptixGuard/src/shared/protocol/Opcodes.h:4-63`).
#[repr(u16)]
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Opcode {
    AuthRequest = 100,
    AuthSuccess = 101,
    AuthFailure = 102,
    SessionAuthRequest = 103,
    SessionAuthSuccess = 104,
    Heartbeat = 200,
    CreditsRequest = 300,
    CreditsReply = 301,
    StringsRequest = 400,
    StringsReply = 401,
    MapCountRequest = 500,
    MapCountReply = 501,
    AnimusRankRequest = 600,
    AnimusRankReply = 601,
    ClientConfigRequest = 700,
    ClientConfigReply = 701,
    HideLootNameRequest = 800,
    HideLootNameReply = 801,
    DiscordRpcRequest = 900,
    DiscordRpcReply = 901,
    CameraConfigRequest = 1000,
    CameraConfigReply = 1001,
    MaxStackConfigRequest = 1100,
    MaxStackConfigReply = 1101,
    UIConfigRequest = 1200,
    UIConfigReply = 1201,
    ItemCollectionCatalogRequest = 1300,
    ItemCollectionCatalogReply = 1301,
    NpcBufferConfigRequest = 1400,
    NpcBufferConfigReply = 1401,
    AuctionHouseConfigRequest = 1500,
    AuctionHouseConfigReply = 1501,
    PartySizeConfigRequest = 1600,
    PartySizeConfigReply = 1601,
    BuffExtensionConfigRequest = 1700,
    BuffExtensionConfigReply = 1701,
    AutoReconnectConfigRequest = 1800,
    AutoReconnectConfigReply = 1801,
}

#[derive(Debug, Clone)]
pub struct VerifiedSessionEntry {
    pub account_id: String,
    pub grade: i32,
}

/// Shared registry of active ZoneServer session tokens & static ModSync payloads (`CTR-009` mitigation).
#[derive(Default)]
pub struct ModSyncState {
    pub map_count: u32,
    pub strict_session_auth: bool,
    tokens: RwLock<HashMap<String, VerifiedSessionEntry>>,
}

impl ModSyncState {
    pub fn new(map_count: u32, strict_session_auth: bool) -> Self {
        Self {
            map_count,
            strict_session_auth,
            tokens: RwLock::new(HashMap::new()),
        }
    }

    pub fn register_token(&self, token: String, account_id: String, grade: i32) {
        self.tokens
            .write()
            .insert(token, VerifiedSessionEntry { account_id, grade });
    }

    pub fn revoke_token(&self, token: &str) {
        self.tokens.write().remove(token);
    }

    /// Resolves `SessionAuthRequest (103)` into the exact 36-byte `SessionAuthSuccess (104)` body
    /// (`char accountID[32]` + `i32 grade`, `ModSyncServer.cpp:194-206`), never granting elevated
    /// `grade > 0` unless `token` matches an active server-registered session (`CTR-009`).
    pub fn evaluate_session_auth(&self, body: &[u8]) -> Option<[u8; 36]> {
        let token = read_fixed_cstr(&body[..body.len().min(63)]);
        if token.is_empty() {
            return None;
        }
        let (account_id, grade) = if let Some(entry) = self.tokens.read().get(&token) {
            (entry.account_id.clone(), entry.grade)
        } else if self.strict_session_auth {
            return None;
        } else {
            ("User_Native".to_string(), 0)
        };

        let mut res_body = [0u8; 36];
        res_body[0..32].copy_from_slice(&write_fixed_cstr::<32>(&account_id));
        res_body[32..36].copy_from_slice(&grade.to_le_bytes());
        Some(res_body)
    }
}

pub fn encode_modsync_packet(opcode: u16, body: &[u8]) -> Bytes {
    let hdr = SynPacketHeader::new(opcode, body.len() as u32);
    let mut buf = BytesMut::with_capacity(SYN_HEADER_LEN + body.len());
    buf.put_slice(&hdr.to_bytes());
    buf.put_slice(body);
    buf.freeze()
}

pub async fn serve_modsync(
    listener: TcpListener,
    state: Arc<ModSyncState>,
    mut shutdown_rx: watch::Receiver<bool>,
) {
    let places = Arc::new(Semaphore::new(MAX_CONNECTIONS));
    loop {
        tokio::select! {
            _ = shutdown_rx.changed() => {
                if *shutdown_rx.borrow() {
                    break;
                }
            }
            acc = listener.accept() => {
                let (stream, _) = match acc {
                    Ok(v) => v,
                    Err(e) => {
                        tracing::warn!("ModSync (:10005) accept error: {e}");
                        continue;
                    }
                };
                let Ok(place) = Arc::clone(&places).try_acquire_owned() else {
                    tracing::warn!("ModSync (:10005) is full, connection refused");
                    continue;
                };
                let st = Arc::clone(&state);
                tokio::spawn(async move {
                    let _place = place;
                    let _ = handle_modsync_client(stream, st).await;
                });
            }
        }
    }
}

async fn handle_modsync_client(
    mut stream: TcpStream,
    state: Arc<ModSyncState>,
) -> Result<(), ModSyncError> {
    let _ = stream.set_nodelay(true);
    let mut hdr_buf = [0u8; SYN_HEADER_LEN];

    loop {
        if stream.read_exact(&mut hdr_buf).await.is_err() {
            return Ok(());
        }
        let hdr = SynPacketHeader::from_bytes(&hdr_buf)?;
        if hdr.length > MAX_REQUEST_LEN {
            return Err(ModSyncError::OversizedBody(hdr.length));
        }
        let mut body = vec![0u8; hdr.length as usize];
        if hdr.length > 0 {
            tokio::time::timeout(REQUEST_TIMEOUT, stream.read_exact(&mut body))
                .await
                .map_err(std::io::Error::from)??;
        }

        match hdr.opcode {
            100 => {
                // AuthRequest -> AuthSuccess (empty body)
                let pkt = encode_modsync_packet(Opcode::AuthSuccess as u16, &[]);
                stream.write_all(&pkt).await?;
            }
            103 => {
                // Hardened CTR-009 SessionAuthRequest -> SessionAuthSuccess (36B) or close
                let Some(res_body) = state.evaluate_session_auth(&body) else {
                    let fail = encode_modsync_packet(Opcode::AuthFailure as u16, &[]);
                    let _ = stream.write_all(&fail).await;
                    return Ok(());
                };
                let pkt = encode_modsync_packet(Opcode::SessionAuthSuccess as u16, &res_body);
                stream.write_all(&pkt).await?;
            }
            200 => {
                // Heartbeat (200)
                let pkt = encode_modsync_packet(Opcode::Heartbeat as u16, &[]);
                stream.write_all(&pkt).await?;
            }
            500 => {
                // MapCountRequest -> MapCountReply (4B u32 LE count from Map_Data.spt)
                let count_bytes = state.map_count.to_le_bytes();
                let pkt = encode_modsync_packet(Opcode::MapCountReply as u16, &count_bytes);
                stream.write_all(&pkt).await?;
            }
            req_op if req_op >= 300 && req_op % 2 == 0 => {
                // Fail-open empty reply (`req_op + 1`) for unconfigured optional mod caches
                let pkt = encode_modsync_packet(req_op + 1, &[]);
                stream.write_all(&pkt).await?;
            }
            _ => return Ok(()),
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn syn_packet_header_is_8_bytes_and_validates_0x5359_magic() {
        let hdr = SynPacketHeader::new(Opcode::SessionAuthSuccess as u16, 36);
        let raw = hdr.to_bytes();
        assert_eq!(raw.len(), 8);
        assert_eq!(SynPacketHeader::from_bytes(&raw).unwrap(), hdr);
        assert!(SynPacketHeader::from_bytes(&[0, 0, 100, 0, 0, 0, 0, 0]).is_err());
    }

    #[test]
    fn strict_session_auth_prevents_ctr009_privilege_escalation() {
        let state = ModSyncState::new(77, true);
        // Unregistered token rejected in strict mode
        assert!(state.evaluate_session_auth(b"forged_admin_token\0").is_none());

        state.register_token("valid_tok_123".to_string(), "Nyx".to_string(), 2);
        let res = state.evaluate_session_auth(b"valid_tok_123\0").unwrap();
        assert_eq!(read_fixed_cstr(&res[0..32]), "Nyx");
        assert_eq!(i32::from_le_bytes([res[32], res[33], res[34], res[35]]), 2);
    }
}
