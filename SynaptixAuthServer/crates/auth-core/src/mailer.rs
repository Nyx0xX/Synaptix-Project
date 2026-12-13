//! Hybrid Mailer: sends real TLS/STARTTLS emails via `lettre` when `[smtp]` is enabled,
//! or records messages to a local Dev Outbox JSONL + ring buffer when SMTP is unconfigured.

use std::collections::VecDeque;
use std::fs::{self, OpenOptions};
use std::io::Write;
use std::path::Path;
use std::sync::atomic::{AtomicU64, Ordering};

use auth_config::SmtpSection;
use chrono::Utc;
use lettre::message::Mailbox;
use lettre::transport::smtp::authentication::Credentials;
use lettre::{AsyncSmtpTransport, AsyncTransport, Message, Tokio1Executor};
use parking_lot::RwLock;
use serde::{Deserialize, Serialize};

const MAX_OUTBOX_ENTRIES: usize = 100;

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct MailOutboxEntry {
    pub id: u64,
    pub timestamp: String,
    pub to_email: String,
    pub account_id: Option<String>,
    pub purpose: String,
    pub subject: String,
    pub code: Option<String>,
    pub body: String,
    pub delivered_via: String,
}

pub struct Mailer {
    next_id: AtomicU64,
    outbox: RwLock<VecDeque<MailOutboxEntry>>,
}

impl Mailer {
    pub fn new() -> Self {
        Self {
            next_id: AtomicU64::new(1),
            outbox: RwLock::new(VecDeque::with_capacity(MAX_OUTBOX_ENTRIES)),
        }
    }

    pub fn recent_outbox(&self, limit: usize) -> Vec<MailOutboxEntry> {
        let cap = limit.clamp(1, MAX_OUTBOX_ENTRIES);
        self.outbox.read().iter().rev().take(cap).cloned().collect()
    }

    pub async fn send_code_email(
        &self,
        cfg: &SmtpSection,
        to_email: &str,
        account_id: Option<&str>,
        purpose: &str,
        subject: &str,
        code: Option<&str>,
        body: &str,
    ) -> Result<(), String> {
        let mut delivered_via = "DEV_OUTBOX".to_owned();
        let mut smtp_err: Option<String> = None;

        if cfg.enabled {
            if cfg.host.trim().is_empty() {
                smtp_err = Some("SMTP enabled but host is empty".to_owned());
                delivered_via = "SMTP_FAILED".to_owned();
            } else {
                match self.send_smtp(cfg, to_email, subject, body).await {
                    Ok(()) => {
                        delivered_via = "SMTP".to_owned();
                    }
                    Err(e) => {
                        tracing::warn!("SMTP delivery to '{to_email}' failed ({e})");
                        smtp_err = Some(e);
                        delivered_via = "SMTP_FAILED".to_owned();
                    }
                }
            }
        }

        let entry = MailOutboxEntry {
            id: self.next_id.fetch_add(1, Ordering::Relaxed),
            timestamp: Utc::now().format("%Y-%m-%d %H:%M:%S UTC").to_string(),
            to_email: to_email.to_owned(),
            account_id: account_id.map(str::to_owned),
            purpose: purpose.to_owned(),
            subject: subject.to_owned(),
            // Whenever SMTP is enabled, never store plaintext OTPs or bodies in the
            // outbox or JSONL log — even on SMTP error.
            code: if cfg.enabled { None } else { code.map(str::to_owned) },
            body: if cfg.enabled {
                if smtp_err.is_some() {
                    "(SMTP delivery failed; body redacted)".to_owned()
                } else {
                    "(delivered by SMTP; body not retained)".to_owned()
                }
            } else {
                body.to_owned()
            },
            delivered_via,
        };

        {
            let mut guard = self.outbox.write();
            if guard.len() >= MAX_OUTBOX_ENTRIES {
                guard.pop_front();
            }
            guard.push_back(entry.clone());
        }

        if !cfg.outbox_log_path.trim().is_empty() {
            let p = Path::new(&cfg.outbox_log_path);
            if let Some(parent) = p.parent() {
                if !parent.as_os_str().is_empty() {
                    let _ = fs::create_dir_all(parent);
                }
            }
            if let Ok(line) = serde_json::to_string(&entry) {
                if let Ok(mut f) = OpenOptions::new().create(true).append(true).open(p) {
                    let _ = writeln!(f, "{line}");
                }
            }
        }

        match smtp_err {
            Some(e) => Err(e),
            None => Ok(()),
        }
    }

    async fn send_smtp(
        &self,
        cfg: &SmtpSection,
        to_email: &str,
        subject: &str,
        body: &str,
    ) -> Result<(), String> {
        let from_mb: Mailbox = format!("{} <{}>", cfg.from_name, cfg.from_email)
            .parse()
            .map_err(|e| format!("invalid from mailbox: {e}"))?;
        let to_mb: Mailbox = to_email
            .parse()
            .map_err(|e| format!("invalid recipient mailbox: {e}"))?;

        let msg = Message::builder()
            .from(from_mb)
            .to(to_mb)
            .subject(subject)
            .body(body.to_owned())
            .map_err(|e| format!("build message failed: {e}"))?;

        let mut builder = if cfg.use_starttls {
            AsyncSmtpTransport::<Tokio1Executor>::starttls_relay(&cfg.host)
                .map_err(|e| format!("starttls relay init: {e}"))?
        } else {
            AsyncSmtpTransport::<Tokio1Executor>::relay(&cfg.host)
                .map_err(|e| format!("tls relay init: {e}"))?
        };
        builder = builder.port(cfg.port);
        if !cfg.username.trim().is_empty() {
            builder = builder.credentials(Credentials::new(
                cfg.username.clone(),
                cfg.password.clone(),
            ));
        }

        let mailer = builder.build();
        mailer
            .send(msg)
            .await
            .map_err(|e| format!("smtp send: {e}"))?;
        Ok(())
    }
}

impl Default for Mailer {
    fn default() -> Self {
        Self::new()
    }
}
