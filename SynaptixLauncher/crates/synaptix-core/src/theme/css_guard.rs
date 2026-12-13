//! Rejects CSS constructs a theme pack must not use. This is a deny-list on top of the
//! WebView CSP (which already blocks remote loads); it keeps hostile packs out early.

const FORBIDDEN: &[&str] = &[
    "@import", "expression(", "javascript:", "vbscript:", "behavior:", "-moz-binding",
    "http:", "https:", "ftp:", "data:", "file:", "//",
];

pub fn check_css(css: &str) -> Result<(), String> {
    let text = strip_comments(css);
    reject_escapes(&text)?;
    let lower = text.to_ascii_lowercase();
    for bad in FORBIDDEN {
        if lower.contains(bad) {
            return Err(format!("forbidden construct '{bad}'"));
        }
    }
    check_urls(&lower)
}

fn strip_comments(css: &str) -> String {
    let mut out = String::with_capacity(css.len());
    let mut rest = css;
    while let Some(start) = rest.find("/*") {
        out.push_str(&rest[..start]);
        out.push(' ');
        match rest[start + 2..].find("*/") {
            Some(end) => rest = &rest[start + 2 + end + 2..],
            None => return out,
        }
    }
    out.push_str(rest);
    out
}

/// A backslash outside a quoted string could spell `@\69mport`; strings may keep them
/// (for `content: "\2022"`).
fn reject_escapes(css: &str) -> Result<(), String> {
    let mut quote: Option<char> = None;
    let mut escaped = false;
    for c in css.chars() {
        match quote {
            Some(_) if escaped => escaped = false,
            Some(_) if c == '\\' => escaped = true,
            Some(q) if c == q => quote = None,
            Some(_) => {}
            None if c == '"' || c == '\'' => quote = Some(c),
            None if c == '\\' => return Err("backslash escape outside a string".into()),
            None => {}
        }
    }
    Ok(())
}

fn check_urls(lower: &str) -> Result<(), String> {
    let mut rest = lower;
    while let Some(i) = rest.find("url(") {
        let after = &rest[i + 4..];
        let end = after.find(')').ok_or("unterminated url(")?;
        let arg = after[..end].trim().trim_matches(|c| c == '"' || c == '\'').trim();
        check_url_arg(arg)?;
        rest = &after[end..];
    }
    Ok(())
}

fn check_url_arg(arg: &str) -> Result<(), String> {
    if arg.is_empty() {
        return Err("empty url()".into());
    }
    if arg.starts_with('#') {
        return Ok(());
    }
    if arg.contains('\\') || arg.contains(':') || arg.starts_with('/') {
        return Err(format!("url('{arg}') is not a pack-relative path"));
    }
    if arg.split('/').any(|s| s == "..") {
        return Err(format!("url('{arg}') leaves the pack"));
    }
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn accepts_relative_urls_and_escaped_content() {
        assert!(check_css(r#"a{background:url("assets/x.webp")} b::before{content:"\2022"}"#).is_ok());
        assert!(check_css("a{fill:url(#grad)}").is_ok());
    }

    #[test]
    fn rejects_hostile_constructs() {
        for css in [
            "@import 'x.css';",
            "a{width:expression(alert(1))}",
            "a{background:url(https://evil.example/x.png)}",
            "a{background:url('/etc/x')}",
            "a{background:url(../x.png)}",
            "a{background:url(data:image/png;base64,AAAA)}",
            "@\\69mport 'x';",
            "a{background:url(javascript:alert(1))}",
            "a{background:url(x.png}",
        ] {
            assert!(check_css(css).is_err(), "should reject: {css}");
        }
    }

    #[test]
    fn comments_cannot_hide_constructs() {
        assert!(check_css("@im/**/port 'x';").is_ok()); // not a valid at-rule, harmless
        assert!(check_css("/* @import */ a{color:red}").is_ok());
    }
}
