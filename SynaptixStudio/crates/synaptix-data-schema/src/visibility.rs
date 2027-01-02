use schemars::JsonSchema;
use serde::{Deserialize, Serialize};
use std::fmt;

/// Strict deny-by-default visibility classification for every canonical field.
///
/// Any untagged or unrecognized field defaults to [`Visibility::Server`], ensuring
/// server-only combat formulas, drop rates, RNG weights, AI ranges, anti-cheat bounds,
/// and staff/embargo fields can never accidentally leak into client or web builds.
#[derive(
    Debug, Clone, Copy, PartialEq, Eq, PartialOrd, Ord, Hash, Default, Serialize, Deserialize,
    JsonSchema,
)]
#[serde(rename_all = "snake_case")]
pub enum Visibility {
    /// Emitted to `dist/client/` (and `dist/server/`).
    Client,
    /// Emitted to `dist/web/` (public item/catalog stats only) and `dist/server/`.
    Web,
    /// Emitted ONLY to `dist/server/` (strict deny-by-default).
    #[default]
    Server,
    /// Internal staff/GM metadata; emitted ONLY to `dist/server/`.
    Staff,
    /// Pre-release / embargoed content; emitted ONLY to `dist/server/`.
    Embargo,
}

impl Visibility {
    pub const ALL: [Visibility; 5] = [
        Visibility::Client,
        Visibility::Web,
        Visibility::Server,
        Visibility::Staff,
        Visibility::Embargo,
    ];

    pub fn is_client_visible(self) -> bool {
        matches!(self, Self::Client)
    }

    pub fn is_web_visible(self) -> bool {
        matches!(self, Self::Web)
    }

    pub fn is_server_visible(self) -> bool {
        true
    }

    pub fn label(self) -> &'static str {
        match self {
            Self::Client => "Client",
            Self::Web => "Web",
            Self::Server => "Server",
            Self::Staff => "Staff",
            Self::Embargo => "Embargo",
        }
    }
}

impl fmt::Display for Visibility {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.write_str(self.label())
    }
}
