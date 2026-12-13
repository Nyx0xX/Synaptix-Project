//! Legacy LoginServer protocol: framing, field encryption, request builders, response parsers.
//! Packet code is pure; `client` runs the conversation over any `Read + Write` stream.
pub mod client;
pub mod crypto;
pub mod error;
pub mod frame;
pub mod online_count;
pub mod packets;
pub mod ping;
pub mod responses;
pub mod result_codes;
pub mod synaptix_account;
pub mod synaptix_auth;
pub mod synaptix_recovery;
pub mod synaptix_security;

pub use error::NetError;
