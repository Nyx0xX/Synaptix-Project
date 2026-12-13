//! Structured audit events, log ring buffer, and live WebSocket broadcast bus.

use std::collections::VecDeque;
use std::fs::OpenOptions;
use std::io::Write;
use std::path::PathBuf;

use chrono::Utc;
use parking_lot::Mutex;
use serde::{Deserialize, Serialize};
use tokio::sync::broadcast;

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct LogEntry {
    pub timestamp: String,
    pub level: String,
    pub category: String,
    pub message: String,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct AuditEvent {
    pub timestamp: String,
    pub kind: String,
    pub account_id: Option<String>,
    pub ip: Option<String>,
    pub detail: String,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(tag = "type", content = "data")]
pub enum LivePushEvent {
    Log(LogEntry),
    Audit(AuditEvent),
    StateChanged { reason: String },
}

pub struct EventBus {
    logs: Mutex<VecDeque<LogEntry>>,
    max_logs: usize,
    audit_path: PathBuf,
    audit_max_bytes: u64,
    audit_write: Mutex<()>,
    tx: broadcast::Sender<LivePushEvent>,
}

impl EventBus {
    /// `audit_max_bytes == 0` disables rotation.
    pub fn new(audit_path: impl Into<PathBuf>, max_logs: usize, audit_max_bytes: u64) -> Self {
        let (tx, _) = broadcast::channel(512);
        Self {
            logs: Mutex::new(VecDeque::with_capacity(max_logs)),
            max_logs,
            audit_path: audit_path.into(),
            audit_max_bytes,
            audit_write: Mutex::new(()),
            tx,
        }
    }

    /// Renames a full audit log to `<name>.1` (replacing the previous `.1`), so the
    /// file on disk is bounded at roughly twice `audit_max_bytes`.
    fn rotate_audit_if_needed(&self) {
        if self.audit_max_bytes == 0 {
            return;
        }
        let too_big = std::fs::metadata(&self.audit_path)
            .map(|m| m.len() >= self.audit_max_bytes)
            .unwrap_or(false);
        if too_big {
            let mut rotated = self.audit_path.as_os_str().to_owned();
            rotated.push(".1");
            let _ = std::fs::rename(&self.audit_path, PathBuf::from(rotated));
        }
    }

    pub fn subscribe(&self) -> broadcast::Receiver<LivePushEvent> {
        self.tx.subscribe()
    }

    pub fn push_log(&self, level: &str, category: &str, message: impl Into<String>) {
        let entry = LogEntry {
            timestamp: Utc::now().format("%Y-%m-%d %H:%M:%S%.3f").to_string(),
            level: level.to_owned(),
            category: category.to_owned(),
            message: message.into(),
        };
        {
            let mut logs = self.logs.lock();
            if logs.len() >= self.max_logs {
                logs.pop_front();
            }
            logs.push_back(entry.clone());
        }
        let _ = self.tx.send(LivePushEvent::Log(entry));
    }

    pub fn push_audit(
        &self,
        kind: &str,
        account_id: Option<&str>,
        ip: Option<String>,
        detail: impl Into<String>,
    ) {
        let detail = detail.into();
        let ev = AuditEvent {
            timestamp: Utc::now().format("%Y-%m-%d %H:%M:%S%.3f").to_string(),
            kind: kind.to_owned(),
            account_id: account_id.map(str::to_owned),
            ip,
            detail: detail.clone(),
        };
        self.push_log("AUDIT", kind, &detail);
        if let Some(parent) = self.audit_path.parent() {
            if !parent.as_os_str().is_empty() {
                let _ = std::fs::create_dir_all(parent);
            }
        }
        if let Ok(line) = serde_json::to_string(&ev) {
            let _guard = self.audit_write.lock();
            self.rotate_audit_if_needed();
            if let Ok(mut f) = OpenOptions::new()
                .create(true)
                .append(true)
                .open(&self.audit_path)
            {
                let _ = writeln!(f, "{line}");
            }
        }
        let _ = self.tx.send(LivePushEvent::Audit(ev));
    }

    pub fn notify_state_changed(&self, reason: &str) {
        let _ = self.tx.send(LivePushEvent::StateChanged {
            reason: reason.to_owned(),
        });
    }

    pub fn recent_logs(&self, limit: usize) -> Vec<LogEntry> {
        let logs = self.logs.lock();
        let skip = logs.len().saturating_sub(limit);
        logs.iter().skip(skip).cloned().collect()
    }
}
