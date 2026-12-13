//! Server â†’ client packet parsers. Offsets mirror the legacy launcher; those the legacy code
//! never verified against the server are marked `[U]` in the spec and checked in Phase 2.
use super::crypto::CryptKey;
use super::result_codes::describe;
use super::NetError;

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct LoginOk {
    pub account_serial: u32,
    pub billing_type: u32,
    pub is_adult: bool,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct World {
    pub code: u8,
    /// Server flag `m_bOpen`; for native LoginServer, `code` is the list position.
    pub open: bool,
    pub name: String,
    /// `m_byType` (3 = adult-only per the LoginServer source).
    pub kind: u8,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct WorldEndpoint {
    pub ip: [u8; 4],
    pub port: u16,
    pub master_keys: [u32; 4],
}

fn u16_at(p: &[u8], i: usize) -> u16 {
    u16::from_le_bytes([p[i], p[i + 1]])
}

fn u32_at(p: &[u8], i: usize) -> u32 {
    u32::from_le_bytes([p[i], p[i + 1], p[i + 2], p[i + 3]])
}

/// Opcode `15 0D`: plus key at 4, xor key at 5..7.
pub fn parse_crypt_key(p: &[u8]) -> Result<CryptKey, NetError> {
    if p.len() >= 7 && p[2] == 0x15 && p[3] == 0x0D {
        Ok(CryptKey { plus: p[4], xor: u16_at(p, 5) })
    } else {
        Err(NetError::Protocol("crypt key response"))
    }
}

/// Opcode `15 04`: result at 4 (0 and 6 succeed); on success serial@5, billing@10, adult@17.
pub fn parse_login(p: &[u8]) -> Result<LoginOk, NetError> {
    if p.len() < 5 {
        return Err(NetError::Protocol("login response too short"));
    }
    match p[4] {
        0 | 6 if p.len() >= 18 => Ok(LoginOk {
            account_serial: u32_at(p, 5),
            billing_type: u32_at(p, 10),
            is_adult: p[17] > 0,
        }),
        0 | 6 => Ok(LoginOk { account_serial: 0, billing_type: 0, is_adult: false }),
        code => Err(NetError::Rejected(code)),
    }
}

/// Message for a rejected login, from [`describe`].
pub fn rejection_message(err: &NetError) -> Option<(&'static str, String)> {
    match err {
        NetError::Rejected(code) => Some(describe(*code)),
        _ => None,
    }
}

/// Return code of a long-layout world list (byte 4; 0 = ok). A non-zero code means the server
/// refused to list worlds, which must not be shown as "no worlds". Short frames carry no code.
pub fn world_list_status(p: &[u8]) -> Option<u8> {
    (p.len() >= 8 && p[2] == 0x15 && p[3] == 0x06 && p[4] != 0).then(|| p[4])
}

/// Opcode `15 06`: count@7, entries from 8 as `[open][len][name + NUL][type]`.
/// Frames of 5..8 bytes use the short layout (count@4, entries from 5).
pub fn parse_world_list(p: &[u8]) -> Vec<World> {
    if p.len() < 4 || p[2] != 0x15 || p[3] != 0x06 {
        return Vec::new();
    }
    let (count, mut at) = if p.len() >= 8 {
        (p[7], 8)
    } else if p.len() >= 5 {
        (p[4], 5)
    } else {
        (0, 0)
    };
    let mut worlds = Vec::new();
    for idx in 0..count {
        if at + 2 > p.len() {
            break;
        }
        let name_len = usize::from(p[at + 1]);
        if at + 2 + name_len > p.len() {
            break;
        }
        let raw = &p[at + 2..at + 2 + name_len];
        let name: String = raw.iter().map(|&b| char::from(b)).collect();
        let kind = p.get(at + 2 + name_len).copied().unwrap_or(0);
        worlds.push(World { code: idx, open: p[at] != 0, name: name.trim_end_matches('\0').to_owned(), kind });
        at += 2 + name_len + 1;
    }
    worlds
}

/// Opcode `15 08` with status 0 and â‰¥27 bytes: ip@5, port@9, four master keys @11/15/19/23.
pub fn parse_enter_world(p: &[u8]) -> Result<WorldEndpoint, NetError> {
    if p.len() < 27 || p[2] != 0x15 || p[3] != 0x08 || p[4] != 0 {
        return Err(NetError::Protocol("enter world response"));
    }
    Ok(WorldEndpoint {
        ip: [p[5], p[6], p[7], p[8]],
        port: u16_at(p, 9),
        master_keys: [u32_at(p, 11), u32_at(p, 15), u32_at(p, 19), u32_at(p, 23)],
    })
}

#[cfg(test)]
#[path = "responses_tests.rs"]
mod tests;
