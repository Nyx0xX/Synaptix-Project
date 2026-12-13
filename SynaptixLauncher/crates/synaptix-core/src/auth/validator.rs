//! The wire fields are 13 ASCII bytes. Anything longer or non-ASCII would be silently cut or
//! turned into `?` by the encoder, so the user is told instead of logging in as someone else.
use crate::network::crypto::FIELD_LEN;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum CredentialError {
    AccountEmpty,
    PasswordEmpty,
    AccountTooLong,
    PasswordTooLong,
    BadCharacters,
}

impl CredentialError {
    /// Stable key into `copy.json`.
    pub fn code(self) -> &'static str {
        match self {
            Self::AccountEmpty => "login.accountEmpty",
            Self::PasswordEmpty => "login.passwordEmpty",
            Self::AccountTooLong => "login.accountTooLong",
            Self::PasswordTooLong => "login.passwordTooLong",
            Self::BadCharacters => "login.badCharacters",
        }
    }
}

fn printable_ascii(s: &str) -> bool {
    s.bytes().all(|b| (0x20..0x7F).contains(&b))
}

pub fn validate(account: &str, password: &str) -> Result<(), CredentialError> {
    if account.is_empty() {
        return Err(CredentialError::AccountEmpty);
    }
    if password.is_empty() {
        return Err(CredentialError::PasswordEmpty);
    }
    if account.len() > FIELD_LEN {
        return Err(CredentialError::AccountTooLong);
    }
    if password.len() > FIELD_LEN {
        return Err(CredentialError::PasswordTooLong);
    }
    if !printable_ascii(account) || !printable_ascii(password) {
        return Err(CredentialError::BadCharacters);
    }
    Ok(())
}

/// Modern validation for `SynaptixAuth` HTTP mode (allows passwords up to 64 ASCII chars).
pub fn validate_for_synaptix_auth(account: &str, password: &str) -> Result<(), CredentialError> {
    if account.is_empty() {
        return Err(CredentialError::AccountEmpty);
    }
    if password.is_empty() {
        return Err(CredentialError::PasswordEmpty);
    }
    if account.len() > FIELD_LEN {
        return Err(CredentialError::AccountTooLong);
    }
    if password.len() > 64 {
        return Err(CredentialError::PasswordTooLong);
    }
    if !printable_ascii(account) || !printable_ascii(password) {
        return Err(CredentialError::BadCharacters);
    }
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;
    use CredentialError::*;

    #[test]
    fn accepts_ordinary_credentials_up_to_the_field_width() {
        assert!(validate("tester", "p@ss w0rd").is_ok());
        assert!(validate(&"a".repeat(13), &"b".repeat(13)).is_ok());
    }

    #[test]
    fn rejects_each_problem_with_its_own_code() {
        assert_eq!(validate("", "x"), Err(AccountEmpty));
        assert_eq!(validate("x", ""), Err(PasswordEmpty));
        assert_eq!(validate(&"a".repeat(14), "x"), Err(AccountTooLong));
        assert_eq!(validate("x", &"b".repeat(14)), Err(PasswordTooLong));
        assert_eq!(validate("usér", "x"), Err(BadCharacters));
        assert_eq!(validate("x", "tab\there"), Err(BadCharacters));
        assert_eq!(BadCharacters.code(), "login.badCharacters");
    }
}
