//! A password that is wiped from memory when dropped and never printed.
use std::fmt;

use zeroize::Zeroizing;

/// Owns the secret text. `Debug` is redacted so a stray `{:?}` or log line cannot leak it.
pub struct Secret(Zeroizing<String>);

impl Secret {
    pub fn new(text: String) -> Self {
        Self(Zeroizing::new(text))
    }

    pub fn expose(&self) -> &str {
        &self.0
    }

    pub fn is_empty(&self) -> bool {
        self.0.is_empty()
    }
}

impl fmt::Debug for Secret {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.write_str("Secret(***)")
    }
}

/// A login pair; the account is not secret, the password is.
#[derive(Debug)]
pub struct Credentials {
    pub account: String,
    pub password: Secret,
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn debug_output_never_contains_the_password() {
        let c = Credentials { account: "tester".into(), password: Secret::new("hunter2".into()) };
        let shown = format!("{c:?}");
        assert!(shown.contains("tester"));
        assert!(!shown.contains("hunter2"));
    }

    #[test]
    fn exposes_the_text_for_the_wire_only_on_request() {
        let s = Secret::new("abc".into());
        assert_eq!(s.expose(), "abc");
        assert!(!s.is_empty());
    }
}
