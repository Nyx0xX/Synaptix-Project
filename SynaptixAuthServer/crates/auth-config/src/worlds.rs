use std::collections::HashSet;
use std::net::SocketAddrV4;
use std::path::Path;

use auth_proto::login_wire::{
    world_list_frame_size, LOGIN_MAX_FRAME_SIZE, MAX_WORLD_LIST_ENTRIES, MAX_WORLD_NAME_BYTES,
};
use thiserror::Error;
use toml_edit::{ArrayOfTables, DocumentMut, Item, Table};

use crate::{stores::write_atomic, AuthServerConfig, WorldEntryConfig};

#[derive(Debug, Error)]
pub enum WorldRegistryError {
    #[error("{0}")]
    Invalid(&'static str),
    #[error("{0}")]
    Conflict(&'static str),
    #[error("The legacy client world list cannot fit another world")]
    Full,
    #[error("This daemon has no writable world configuration")]
    NotConfigured,
    #[error("Could not read or save the world configuration")]
    Storage,
}

pub fn usable_gate(gate: SocketAddrV4) -> bool {
    gate.port() != 0
        && !gate.ip().is_unspecified()
        && !gate.ip().is_multicast()
        && !gate.ip().is_broadcast()
}

pub fn validate_worlds(worlds: &[WorldEntryConfig]) -> Result<(), WorldRegistryError> {
    use WorldRegistryError::*;
    if worlds.len() > MAX_WORLD_LIST_ENTRIES
        || world_list_frame_size(worlds.iter().map(|w| w.name.len())) > LOGIN_MAX_FRAME_SIZE
    {
        return Err(Full);
    }
    let mut names = HashSet::new();
    let mut gates = HashSet::new();
    for (index, world) in worlds.iter().enumerate() {
        if usize::from(world.code) != index {
            return Err(Invalid("World codes must be ordered and contiguous, starting at 0"));
        }
        if world.name.is_empty()
            || world.name.len() > MAX_WORLD_NAME_BYTES
            || world.name.trim() != world.name
            || !world.name.bytes().all(|b| b.is_ascii_graphic() || b == b' ')
        {
            return Err(Invalid("World name must be 1-32 printable ASCII characters with no leading or trailing spaces"));
        }
        if !names.insert(world.name.to_ascii_lowercase()) {
            return Err(Conflict("A world with this name already exists"));
        }
        if world.db_name.is_empty()
            || world.db_name.len() > 31
            || !world.db_name.bytes().all(|b| b.is_ascii_alphanumeric() || matches!(b, b'_' | b'-'))
        {
            return Err(Invalid("World database name must be 1-31 letters, digits, underscores or hyphens"));
        }
        if world.db_ip.is_empty()
            || world.db_ip.len() > 16
            || !world.db_ip.bytes().all(|b| b.is_ascii_alphanumeric() || matches!(b, b'.' | b'-'))
        {
            return Err(Invalid("World database address must be an IPv4 address or short hostname (up to 16 characters)"));
        }
        if let Some(gate) = world.gate {
            if !usable_gate(gate) {
                return Err(Invalid("Game gate must be a usable IPv4 address and nonzero TCP port"));
            }
            if !gates.insert(gate) {
                return Err(Conflict("A world with this game gate already exists"));
            }
        }
    }
    Ok(())
}

/// Preserve comments and unrelated settings, and never overwrite out-of-band world edits.
pub fn append_world_toml(
    path: &Path,
    current: &[WorldEntryConfig],
    world: &WorldEntryConfig,
) -> Result<(), WorldRegistryError> {
    use WorldRegistryError::*;
    let raw = std::fs::read_to_string(path).map_err(|_| Storage)?;
    let on_disk: AuthServerConfig = toml::from_str(&raw).map_err(|_| Storage)?;
    if on_disk.worlds != current {
        return Err(Conflict("World configuration was edited on disk; restart before adding a world"));
    }
    let mut doc: DocumentMut = raw.parse().map_err(|_| Storage)?;
    let table = |entry| {
        toml_edit::ser::to_document(entry).map(DocumentMut::into_table).map_err(|_| Storage)
    };
    match doc.get_mut("worlds") {
        Some(Item::ArrayOfTables(rows)) => rows.push(table(world)?),
        Some(Item::Value(toml_edit::Value::Array(rows))) => rows.push(table(world)?.into_inline_table()),
        None => {
            let mut rows = ArrayOfTables::new();
            for entry in current.iter().chain(std::iter::once(world)) {
                let row: Table = table(entry)?;
                rows.push(row);
            }
            doc["worlds"] = Item::ArrayOfTables(rows);
        }
        _ => return Err(Storage),
    }
    write_atomic(path, doc.to_string().as_bytes()).map_err(|_| Storage)
}
