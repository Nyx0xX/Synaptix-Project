use std::path::PathBuf;

/// Failure while discovering, validating or loading a theme pack.
/// `code()` is a stable key the UI maps to a themeable message.
#[derive(Debug, thiserror::Error)]
pub enum ThemeError {
    #[error("theme '{0}' not found")]
    NotFound(String),
    #[error("cannot read {path}: {source}")]
    Io { path: PathBuf, source: std::io::Error },
    #[error("theme.json is not valid schema 1: {0}")]
    Manifest(String),
    #[error("rule '{rule}' violated: {detail}")]
    Rule { rule: &'static str, detail: String },
}

impl ThemeError {
    pub fn rule(rule: &'static str, detail: impl Into<String>) -> Self {
        Self::Rule { rule, detail: detail.into() }
    }

    pub fn io(path: impl Into<PathBuf>, source: std::io::Error) -> Self {
        Self::Io { path: path.into(), source }
    }

    pub fn code(&self) -> &'static str {
        match self {
            Self::NotFound(_) => "theme.notFound",
            Self::Io { .. } => "theme.io",
            Self::Manifest(_) => "theme.manifest",
            Self::Rule { rule, .. } => rule,
        }
    }
}
