//! Local C-backend transport. Requests run on the background executor, never the UI thread.
//! Mutating requests are sent exactly once: a timeout must not repeat an install/launch.
use serde_json::{Value, json};
use std::time::Duration;
use ureq::Agent;

#[derive(Clone)]
pub struct BackendClient {
    base_url: String,
    agent: Agent,
    client_token: Option<std::sync::Arc<str>>,
}

// These errors deliberately exclude response bodies, request bodies, URLs and
// provider messages: any of those may contain API keys or authorization codes.
#[derive(Clone, Debug, Eq, PartialEq)]
pub enum BackendError {
    Transport,
    Http(u16),
    InvalidJson,
    Rejected,
    InvalidRoute,
    InvalidInput,
}
impl std::fmt::Display for BackendError {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        match self {
            Self::Transport => f.write_str(t!(
                "Local backend unavailable or request timed out; refresh status before retrying"
            )),
            Self::Http(code) => f.write_str(&t!("Backend returned HTTP {0}", code)),
            Self::InvalidJson => f.write_str(t!("Backend returned invalid response data")),
            Self::Rejected => f.write_str(t!(
                "Backend rejected the operation; inspect redacted backend diagnostics"
            )),
            Self::InvalidRoute => f.write_str(t!("Invalid backend route")),
            Self::InvalidInput => f.write_str(t!("Invalid operation input")),
        }
    }
}
impl std::error::Error for BackendError {}

impl BackendClient {
    /// Client for the backend's owner-only socket, `<home>/run/backend.sock`.
    pub fn for_socket(socket: &std::path::Path) -> Self {
        Self {
            base_url: crate::unix_transport::BASE_URL.to_owned(),
            agent: crate::unix_transport::agent(socket, Duration::from_secs(30)),
            client_token: None,
        }
    }
    pub(crate) fn with_client_token(mut self, token: String) -> Result<Self, BackendError> {
        if token.len() != 64
            || !token
                .bytes()
                .all(|byte| byte.is_ascii_digit() || matches!(byte, b'a'..=b'f'))
        {
            return Err(BackendError::InvalidInput);
        }
        self.client_token = Some(token.into());
        Ok(self)
    }
    pub(crate) fn token(&self) -> Option<&str> {
        self.client_token.as_deref()
    }
    pub fn request(
        &self,
        method: &str,
        path: &str,
        body: Option<&Value>,
        timeout: Duration,
    ) -> Result<Value, BackendError> {
        if !path.starts_with('/')
            || path.starts_with("//")
            || path.contains(['?', '#', '\\'])
            || path.chars().any(char::is_control)
            || !matches!(method, "GET" | "POST")
        {
            return Err(BackendError::InvalidRoute);
        }
        let url = format!("{}{path}", self.base_url);
        let response = match method {
            "GET" => {
                let mut request = self.agent.get(&url);
                if let Some(token) = self.client_token.as_deref() {
                    request = request.header("X-MetalSharp-Client-Token", token);
                }
                request
                    .config()
                    .timeout_global(Some(timeout))
                    .build()
                    .call()
            }
            "POST" => {
                // C HTTP server expects Content-Length, not chunked transfer.
                let payload = serde_json::to_vec(body.unwrap_or(&json!({})))
                    .map_err(|_| BackendError::InvalidInput)?;
                let mut request = self.agent.post(&url);
                if let Some(token) = self.client_token.as_deref() {
                    request = request.header("X-MetalSharp-Client-Token", token);
                }
                request
                    .header("Content-Type", "application/json")
                    .config()
                    .timeout_global(Some(timeout))
                    .build()
                    .send(payload.as_slice())
            }
            _ => unreachable!(),
        };
        let mut response = response.map_err(|_| BackendError::Transport)?;
        let status = response.status().as_u16();
        if !(200..300).contains(&status) {
            return Err(BackendError::Http(status));
        }
        let value: Value = response
            .body_mut()
            .with_config()
            .limit(16 * 1024 * 1024)
            .read_json()
            .map_err(|_| BackendError::InvalidJson)?;
        if value.get("ok").and_then(Value::as_bool) == Some(false) {
            return Err(BackendError::Rejected);
        }
        Ok(value.get("data").cloned().unwrap_or(value))
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::{
        io::{Read, Write},
        thread,
    };
    fn server(reply: &'static str) -> (BackendClient, thread::JoinHandle<String>) {
        server_response(reply, 200, "")
    }
    fn server_response(
        reply: &'static str,
        status: u16,
        headers: &str,
    ) -> (BackendClient, thread::JoinHandle<String>) {
        let headers = headers.to_owned();
        let (socket, path) = crate::unix_transport::test_listener();
        let client = BackendClient::for_socket(&path);
        let thread = thread::spawn(move || {
            let (mut stream, _) = socket.accept().unwrap();
            stream
                .set_read_timeout(Some(Duration::from_secs(2)))
                .unwrap();
            let mut bytes = Vec::new();
            loop {
                let mut buf = [0; 2048];
                let n = stream.read(&mut buf).unwrap();
                bytes.extend_from_slice(&buf[..n]);
                if let Some(end) = bytes.windows(4).position(|w| w == b"\r\n\r\n") {
                    let header = String::from_utf8_lossy(&bytes[..end]).to_ascii_lowercase();
                    let len: usize = header
                        .lines()
                        .find_map(|line| {
                            line.strip_prefix("content-length:")
                                .and_then(|v| v.trim().parse().ok())
                        })
                        .unwrap_or(0);
                    if bytes.len() >= end + 4 + len {
                        break;
                    }
                }
                if n == 0 {
                    break;
                }
            }
            write!(
                stream,
                "HTTP/1.1 {status} Fixture\r\n{headers}Content-Length: {}\r\nConnection: close\r\n\r\n{}",
                reply.len(),
                reply
            )
            .unwrap();
            String::from_utf8(bytes).unwrap()
        });
        (client, thread)
    }
    fn post(client: &BackendClient, path: &str, body: Value) -> Result<Value, BackendError> {
        client.request("POST", path, Some(&body), Duration::from_secs(600))
    }
    #[test]
    fn mutation_failure_is_not_replayed_and_redirects_are_not_followed() {
        let (client, thread) = server_response(r#"{"error":"secret-fixture"}"#, 500, "");
        assert_eq!(
            post(&client, "/setup/install-all", json!({})).unwrap_err(),
            BackendError::Http(500)
        );
        assert!(
            thread
                .join()
                .unwrap()
                .starts_with("POST /setup/install-all ")
        );
        let (client, thread) =
            server_response("", 302, "Location: https://example.invalid/untrusted\r\n");
        assert_eq!(
            post(
                &client,
                "/steam/save-api-key",
                json!({"key":"secret-fixture"})
            )
            .unwrap_err(),
            BackendError::Http(302)
        );
        assert!(
            thread
                .join()
                .unwrap()
                .starts_with("POST /steam/save-api-key ")
        );
    }
    #[test]
    fn post_body_is_sent_only_as_json_body() {
        let (c, t) = server(r#"{"ok":true,"sync":{"steam_id_detected":false}}"#);
        post(&c, "/steam/save-api-key", json!({"key":"fixture-key"})).unwrap();
        let request = t.join().unwrap();
        assert!(request.starts_with("POST /steam/save-api-key HTTP/1.1"));
        assert!(
            !request
                .split("\r\n\r\n")
                .next()
                .unwrap()
                .contains("fixture-key")
        );
        assert!(request.contains(r#""key":"fixture-key""#));
    }
    #[test]
    fn backend_errors_do_not_expose_secrets() {
        let (c, t) = server(r#"{"ok":false,"error":"secret-fixture-key"}"#);
        let e = post(
            &c,
            "/steam/save-api-key",
            json!({"key":"secret-fixture-key"}),
        )
        .unwrap_err();
        assert_eq!(e, BackendError::Rejected);
        assert!(!e.to_string().contains("secret"));
        t.join().unwrap();
    }
    #[test]
    fn direct_and_wrapped_responses_parse() {
        for body in [
            r#"{"ok":true,"games":[{"appid":10,"name":"Fixture"}]}"#,
            r#"{"data":{"games":[{"appid":10,"name":"Fixture"}]}}"#,
        ] {
            let (c, t) = server(body);
            let library = c
                .request("GET", "/steam/library", None, Duration::from_secs(30))
                .unwrap();
            assert_eq!(library["games"][0]["appid"], 10);
            t.join().unwrap();
        }
    }
    #[test]
    fn rejects_unrestricted_routes_and_methods() {
        let c = BackendClient::for_socket(std::path::Path::new("/nonexistent/backend.sock"));
        for p in [
            "https://example.com",
            "//example.com",
            "/status?code=secret",
            "/x\r\nHost: evil",
        ] {
            assert_eq!(
                c.request("GET", p, None, Duration::from_secs(30))
                    .unwrap_err(),
                BackendError::InvalidRoute
            );
        }
        assert_eq!(
            c.request("DELETE", "/status", None, Duration::from_secs(30))
                .unwrap_err(),
            BackendError::InvalidRoute
        );
    }
    #[test]
    fn empty_post_uses_length_delimited_json() {
        let (c, t) = server(r#"{"ok":true}"#);
        c.request("POST", "/setup/install-all", None, Duration::from_secs(600))
            .unwrap();
        let request = t.join().unwrap();
        assert!(request.starts_with("POST /setup/install-all "));
        assert!(request.to_ascii_lowercase().contains("content-length: 2"));
        assert!(!request.to_ascii_lowercase().contains("transfer-encoding"));
    }
    #[test]
    fn client_token_is_sent_as_a_header_and_must_be_64_hex() {
        assert_eq!(
            BackendClient::for_socket(std::path::Path::new("/nonexistent/backend.sock"))
                .with_client_token("A".repeat(64))
                .err(),
            Some(BackendError::InvalidInput)
        );
        let (c, t) = server(r#"{"ok":true}"#);
        let c = c.with_client_token("a".repeat(64)).unwrap();
        c.request("GET", "/status", None, Duration::from_secs(30))
            .unwrap();
        assert!(
            t.join()
                .unwrap()
                .to_lowercase()
                .contains(&format!("x-metalsharp-client-token: {}", "a".repeat(64)))
        );
    }
}
