//! Log-line redaction. Credential-bearing lines are removed before
//! entering view state or clipboard export. This is defense-in-depth, not proof
//! that every third-party runtime log has been audited for arbitrary secrets.
pub(crate) fn redact_line(line: &str) -> String {
    let folded = line.to_ascii_lowercase();
    const MARKERS: &[&str] = &[
        "token",
        "password",
        "passwd",
        "api_key",
        "apikey",
        "api key",
        "authorization",
        "auth_code",
        "authcode",
        "client_secret",
        "bearer",
        "cookie",
        "--code",
        "?code=",
        "&code=",
        "?state=",
        "&state=",
    ];
    if MARKERS.iter().any(|marker| folded.contains(marker)) {
        "[redacted credential-bearing diagnostic]".into()
    } else if let Some((end, _)) = line.char_indices().nth(4096) {
        format!("{}…", &line[..end])
    } else {
        line.to_owned()
    }
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn credential_lines_are_redacted_and_unrelated_diagnostics_are_preserved() {
        assert_eq!(redact_line("DXMT frame complete"), "DXMT frame complete");
        for line in [
            "api_key=fixture",
            "Authorization: Bearer fixture-private",
            "https://example.invalid/?code=fixture-private",
        ] {
            assert_eq!(
                redact_line(line),
                "[redacted credential-bearing diagnostic]"
            );
        }
    }
}
