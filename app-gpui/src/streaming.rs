//! Typed Sunshine status. This module never installs, launches or pairs by itself.
use serde::Deserialize;

#[derive(Clone, Default, Deserialize)]
pub struct StreamingStatus {
    pub installed: bool,
    pub running: bool,
    pub version: String,
    pub creds_valid: bool,
    pub creds_username: String,
    pub web_url: String,
    pub installing: bool,
    pub pairing_count: usize,
    pub pairings_summary: String,
    pub progress_status: Option<String>,
    pub progress_detail: Option<String>,
}
impl StreamingStatus {
    pub fn sanitize(mut self) -> Self {
        self.progress_status = self
            .progress_status
            .map(|line| crate::diagnostics::redact_line(&line));
        self.progress_detail = self
            .progress_detail
            .map(|line| crate::diagnostics::redact_line(&line));
        self.pairings_summary = crate::diagnostics::redact_line(&self.pairings_summary)
            .chars()
            .take(1024)
            .collect();
        self.creds_username = self.creds_username.chars().take(128).collect();
        self.version = self.version.chars().take(128).collect();
        self
    }
}
#[cfg(test)]
mod tests {
    use super::*;
    use serde_json::json;
    #[test]
    fn status_decodes_nullable_c_contract_and_redacts_before_storage() {
        let status = serde_json::from_value::<StreamingStatus>(
            json!({"ok":true,"installed":true,"running":true,"version":"v1","creds_configured":true,"creds_valid":false,"creds_username":"fixture","web_url":"https://localhost:47990","installing":false,"pairing_count":2,"pairings_summary":"fixture device","progress_status":null,"progress_detail":"Authorization: private-fixture"}),
        )
        .unwrap()
        .sanitize();
        assert!(status.installed && status.running);
        assert!(!status.creds_valid);
        assert_eq!(status.pairing_count, 2);
        assert!(status.progress_status.is_none());
        assert!(!status.progress_detail.unwrap().contains("private-fixture"));
    }
}
