//! Launcher self-update policy (R-B7). The legacy launcher used `!=`, so a downgrade also
//! triggered an update; here only a strictly newer version is ever installed. The signed
//! download/install itself needs the updater signing key and is wired in the shell.

/// `major.minor.patch` (a leading `v` and a `-pre`/`+build` suffix are tolerated).
fn parse(version: &str) -> Option<(u64, u64, u64)> {
    let core = version.trim().trim_start_matches(['v', 'V']).split(['-', '+']).next()?;
    let mut parts = core.split('.');
    let mut next = || parts.next().map_or(Some(0), |p| p.parse::<u64>().ok());
    let v = (next()?, next()?, next()?);
    parts.next().is_none().then_some(v)
}

/// True only when `offered` parses and is strictly greater than `current`.
/// Anything unparsable is refused rather than guessed at.
pub fn should_install(current: &str, offered: &str) -> bool {
    matches!((parse(current), parse(offered)), (Some(c), Some(o)) if o > c)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn only_a_strictly_newer_version_installs() {
        assert!(should_install("0.1.0", "0.1.1"));
        assert!(should_install("0.9.9", "0.10.0"));
        assert!(should_install("1.2.3", "v2.0"));
        assert!(!should_install("0.1.0", "0.1.0"));
        assert!(!should_install("0.2.0", "0.1.9"));
        assert!(!should_install("1.0.0", "0.9.9"));
    }

    #[test]
    fn unparsable_versions_are_refused() {
        assert!(!should_install("0.1.0", ""));
        assert!(!should_install("0.1.0", "latest"));
        assert!(!should_install("0.1.0", "1.2.3.4"));
        assert!(!should_install("garbage", "1.0.0"));
    }

    #[test]
    fn suffixes_do_not_confuse_the_comparison() {
        assert!(should_install("0.1.0", "0.2.0-beta.1"));
        assert!(!should_install("0.2.0+build5", "0.2.0"));
    }
}
