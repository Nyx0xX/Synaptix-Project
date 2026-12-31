//! Test log of the network line: packet numbers, sizes, phases and refusal codes.
//! It never writes account data, passwords, keys or tokens. A packet body is written only when it
//! is at most `BODY_LIMIT` bytes long (a result code) and outside `SECRET_TYPES`.
use std::collections::VecDeque;
use std::fs::{self, File};
use std::io::{self, Write};
use std::path::Path;
use std::time::Instant;

use serde_json::Value;

use crate::adapter::NetworkEvent;

pub const BODY_LIMIT: usize = 8;
/// Enter world, login and keepalive/speed check: bodies of these hold keys.
pub const SECRET_TYPES: [u8; 3] = [1, 21, 101];
const PACKET_LINE_LIMIT: u64 = 400_000;
/// Event fields that may be written. Everything else in an event is left out.
const FIELDS: [&str; 18] = [
    "phase", "detail", "message", "ret_code", "ret", "code", "err_code", "result", "failure_code",
    "reason", "slot_index", "map_index", "map_code", "portal_index", "count", "bag_count", "grade", "serial",
];
/// Events that arrive many times a second; the packet lines already show them.
const QUIET: [&str; 6] = [
    "RemoteActorMoved", "ActorAppeared", "ActorGone", "PlayerGone", "TelemetrySnapshot", "BuffUpdated",
];

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct PacketTrace {
    pub sent: bool,
    pub msg_type: u8,
    pub sub_type: u8,
    pub len: usize,
    pub body: Vec<u8>,
}

impl PacketTrace {
    pub fn new(sent: bool, msg_type: u8, sub_type: u8, payload: &[u8]) -> Self {
        let keep = payload.len() <= BODY_LIMIT && !SECRET_TYPES.contains(&msg_type);
        Self {
            sent,
            msg_type,
            sub_type,
            len: payload.len(),
            body: if keep { payload.to_vec() } else { Vec::new() },
        }
    }
}

pub struct NetLog {
    out: File,
    start: Instant,
    packets: u64,
    recent: VecDeque<String>,
}

impl NetLog {
    /// Opens `path` anew; the last log stays beside it as `*.prev.log`.
    pub fn create(path: &Path, header: &str) -> io::Result<Self> {
        if let Some(dir) = path.parent() {
            fs::create_dir_all(dir)?;
        }
        if path.exists() {
            let _ = fs::rename(path, path.with_extension("prev.log"));
        }
        let mut out = File::create(path)?;
        writeln!(out, "# Synaptix network log. {header}")?;
        writeln!(out, "# time since start | C> sent, S> received | [type,sub] body bytes | short bodies in hex")?;
        Ok(Self { out, start: Instant::now(), packets: 0, recent: VecDeque::new() })
    }

    fn line(&mut self, text: &str) {
        let ms = self.start.elapsed().as_millis();
        let _ = writeln!(self.out, "{:>8}.{:03} {text}", ms / 1000, ms % 1000);
    }

    pub fn note(&mut self, text: &str) {
        let short: String = text.chars().filter(|c| !c.is_control()).take(200).collect();
        self.line(&format!("note {short}"));
    }

    pub fn packet(&mut self, p: &PacketTrace) {
        self.packets += 1;
        if self.packets > PACKET_LINE_LIMIT {
            return;
        }
        let dir = if p.sent { "C>" } else { "S>" };
        let body: String = p.body.iter().map(|b| format!(" {b:02x}")).collect();
        let text = format!("{dir} [{},{}] {}{}", p.msg_type, p.sub_type, p.len, if body.is_empty() { String::new() } else { format!(" |{body}") });
        self.line(&text);
    }

    pub fn event(&mut self, ev: &NetworkEvent) {
        if let Some(text) = describe(ev) {
            // The same refusal again and again would bury the rest.
            if self.recent.contains(&text) {
                return;
            }
            self.line(&format!("event {text}"));
            self.recent.push_back(text);
            if self.recent.len() > 4 {
                self.recent.pop_front();
            }
        }
    }
}

/// Name of the event and its allowed fields, also one level down (`{"result": {...}}`).
pub fn describe(ev: &NetworkEvent) -> Option<String> {
    let value = serde_json::to_value(ev).ok()?;
    let (name, body) = value.as_object()?.iter().next()?;
    if QUIET.contains(&name.as_str()) {
        return None;
    }
    let mut out = name.clone();
    collect(body, 0, &mut out);
    Some(out)
}

fn collect(value: &Value, depth: u8, out: &mut String) {
    let Some(map) = value.as_object() else { return };
    for (key, v) in map {
        match v {
            Value::Object(_) if depth == 0 && key != "handoff" => collect(v, 1, out),
            Value::String(s) if FIELDS.contains(&key.as_str()) => {
                let short: String = s.chars().filter(|c| !c.is_control()).take(160).collect();
                out.push_str(&format!(" {key}={short}"));
            }
            Value::Number(_) | Value::Bool(_) if FIELDS.contains(&key.as_str()) => {
                out.push_str(&format!(" {key}={v}"));
            }
            _ => {}
        }
    }
}
