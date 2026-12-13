use std::net::TcpStream;

use synaptix_core::network::responses::{LoginOk, World, WorldEndpoint};

pub enum AuthTransport {
    Native(TcpStream),
    SynaptixHttp { api_url: String, token: String },
}

/// State held between login, world list and enter-world.
pub struct NetSession {
    pub transport: AuthTransport,
    pub account: String,
    pub login: LoginOk,
    pub worlds: Vec<World>,
    pub populations: Vec<u32>,
    /// Filled by `enter_world`; consumed by the launch step (Phase 3).
    pub endpoint: Option<WorldEndpoint>,
}
