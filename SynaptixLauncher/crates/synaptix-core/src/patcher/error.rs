/// Failure in the patch trust chain or transfer. `code()` is a stable key for the UI.
#[derive(Debug, thiserror::Error)]
pub enum PatchError {
    #[error("unsafe path '{path}': {why}")]
    Path { path: String, why: &'static str },
    #[error("invalid manifest: {0}")]
    Manifest(String),
    #[error("manifest signature is not valid")]
    Signature,
    #[error("file error: {0}")]
    Io(String),
    #[error("'{0}' does not match the manifest after download")]
    Hash(String),
    #[error("download failed: {0}")]
    Http(String),
    #[error("patching was cancelled")]
    Cancelled,
}

impl PatchError {
    pub fn path(path: &str, why: &'static str) -> Self {
        Self::Path { path: path.to_owned(), why }
    }

    pub fn manifest(why: impl Into<String>) -> Self {
        Self::Manifest(why.into())
    }

    pub fn io(e: &std::io::Error) -> Self {
        Self::Io(e.to_string())
    }

    pub fn code(&self) -> &'static str {
        match self {
            Self::Path { .. } => "patch.path",
            Self::Manifest(_) => "patch.manifest",
            Self::Signature => "patch.signature",
            Self::Io(_) => "patch.io",
            Self::Hash(_) => "patch.hash",
            Self::Http(_) => "patch.http",
            Self::Cancelled => "patch.cancelled",
        }
    }
}
