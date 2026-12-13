/// The token contract (design §4.3). A pack's stylesheets must define every one of these.
pub const REQUIRED_TOKENS: &[&str] = &[
    "--ink-900", "--ink-800", "--ink-700", "--ink-600",
    "--glass", "--glass-deep", "--rule", "--rule-strong",
    "--frost-100", "--frost-200", "--frost-400", "--frost-600",
    "--gold", "--gold-high", "--gold-dim", "--ice", "--violet",
    "--status-ok", "--status-warn", "--status-err",
    "--faction-bellato", "--faction-cora", "--faction-accretia",
    "--font-display", "--font-lore", "--font-tech",
    "--ease-out", "--ease-io", "--dur-fast", "--dur-base", "--dur-slow",
    "--radius", "--chamfer", "--blur",
];

/// Tokens that are declared (`--name:`) somewhere in `css`.
pub fn missing_tokens(css: &str) -> Vec<&'static str> {
    REQUIRED_TOKENS
        .iter()
        .copied()
        .filter(|t| !declares(css, t))
        .collect()
}

fn declares(css: &str, token: &str) -> bool {
    css.match_indices(token).any(|(i, _)| {
        let before_ok = css[..i]
            .chars()
            .next_back()
            .is_none_or(|c| !(c.is_ascii_alphanumeric() || c == '-' || c == '_'));
        let rest = css[i + token.len()..].trim_start();
        before_ok && rest.starts_with(':')
    })
}
