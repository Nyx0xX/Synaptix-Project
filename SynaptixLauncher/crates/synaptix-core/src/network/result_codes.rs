//! LoginServer result byte → user-facing message (legacy `LauncherConfig.LoginResponses`).

/// `(stable i18n key, English default)`; unknown codes fall back to a generic message.
pub fn describe(code: u8) -> (&'static str, String) {
    let known = match code {
        1 => ("login.unregistered", "Unregistered Account."),
        2 => ("login.wrongAccount", "Wrong Account input."),
        3 => ("login.wrongPassword", "Wrong Password input."),
        4 => ("login.blocked", "Blocked Account."),
        // 5 and 7 differ from the legacy launcher table: in the AccountServer/LoginServer source
        // 5 is "account still logged in from another IP" (it triggers the overlap/push-close path)
        // and 7 is a password mismatch (staff and test accounts).
        5 => ("login.alreadyIn", "Already logged in another computer."),
        7 => ("login.wrongPassword", "Wrong Password input."),
        10 => ("login.database", "Database Error."),
        _ => return ("login.unknown", format!("Login Failed (Error Code: {code})")),
    };
    (known.0, known.1.to_owned())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn known_codes() {
        assert_eq!(describe(3), ("login.wrongPassword", "Wrong Password input.".to_owned()));
        assert_eq!(describe(10).1, "Database Error.");
        assert_eq!(describe(7).0, "login.wrongPassword");
        assert_eq!(describe(5).0, "login.alreadyIn");
    }

    #[test]
    fn unknown_code_is_generic() {
        assert_eq!(describe(99), ("login.unknown", "Login Failed (Error Code: 99)".to_owned()));
        assert_eq!(describe(6).0, "login.unknown");
    }
}
