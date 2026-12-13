/// Failure in the LoginServer exchange. `code()` is a stable key for the UI.
#[derive(Debug, thiserror::Error)]
pub enum NetError {
    #[error("network I/O failed: {0}")]
    Io(#[from] std::io::Error),
    #[error("connection closed: {0}")]
    Closed(&'static str),
    #[error("unexpected packet: {0}")]
    Protocol(&'static str),
    #[error("login rejected (code {0})")]
    Rejected(u8),
}

impl NetError {
    pub fn code(&self) -> &'static str {
        match self {
            Self::Io(_) => "net.io",
            Self::Closed(_) => "net.closed",
            Self::Protocol(_) => "net.protocol",
            Self::Rejected(_) => "net.rejected",
        }
    }
}
