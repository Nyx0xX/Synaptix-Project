//! Asynchronous Discord Webhook alert dispatcher subscribing to `EventBus`.

use std::sync::Arc;
use std::time::Duration;

use serde_json::json;

use crate::engine::AuthEngine;
use crate::events::{AuditEvent, LivePushEvent};

pub fn spawn_alert_worker(engine: Arc<AuthEngine>) -> tokio::task::JoinHandle<()> {
    let mut rx = engine.events.subscribe();
    tokio::spawn(async move {
        loop {
            match rx.recv().await {
                Ok(LivePushEvent::Audit(ev)) => {
                    let alerts_cfg = engine.config.read().alerts.clone();
                    if !alerts_cfg.enabled || alerts_cfg.discord_webhook_url.trim().is_empty() {
                        continue;
                    }
                    let should_send = match ev.kind.as_str() {
                        "WORLD_OPEN" | "WORLD_CLOSE" | "WORLD_START" => alerts_cfg.notify_zone_events,
                        "BRUTE_FORCE_BAN" => alerts_cfg.notify_brute_force_ban,
                        "DEV_IP_GUARD_BLOCK" => alerts_cfg.notify_dev_ip_block,
                        "STAFF_LOGIN" => alerts_cfg.notify_staff_login,
                        "ACCOUNT_BANNED" => true,
                        _ => false,
                    };
                    if should_send {
                        let url = alerts_cfg.discord_webhook_url;
                        let _ = tokio::task::spawn_blocking(move || {
                            let _ = send_discord_embed(&url, &ev);
                        })
                        .await;
                    }
                }
                Ok(_) => {}
                Err(tokio::sync::broadcast::error::RecvError::Lagged(_)) => {}
                Err(tokio::sync::broadcast::error::RecvError::Closed) => break,
            }
        }
    })
}

pub fn build_discord_payload(ev: &AuditEvent) -> serde_json::Value {
    let color = match ev.kind.as_str() {
        "BRUTE_FORCE_BAN" | "DEV_IP_GUARD_BLOCK" | "WORLD_CLOSE" | "ACCOUNT_BANNED" => 0xE74C3C,
        "STAFF_LOGIN" => 0xF39C12,
        "WORLD_OPEN" | "WORLD_START" => 0x2ECC71,
        _ => 0x3498DB,
    };
    json!({
        "username": "Synaptix-AuthServer",
        "embeds": [{
            "title": format!("[{}] Security / Ops Alert", ev.kind),
            "description": ev.detail,
            "color": color,
            "fields": [
                {
                    "name": "Account",
                    "value": ev.account_id.as_deref().unwrap_or("-"),
                    "inline": true
                },
                {
                    "name": "IP",
                    "value": ev.ip.as_deref().unwrap_or("-"),
                    "inline": true
                },
                {
                    "name": "Timestamp (UTC)",
                    "value": ev.timestamp,
                    "inline": true
                }
            ]
        }]
    })
}

fn send_discord_embed(webhook_url: &str, ev: &AuditEvent) -> Result<(), String> {
    let payload = serde_json::to_vec(&build_discord_payload(ev)).map_err(|e| e.to_string())?;
    let agent: ureq::Agent = ureq::Agent::config_builder()
        .timeout_global(Some(Duration::from_secs(5)))
        .http_status_as_error(false)
        .build()
        .into();
    agent
        .post(webhook_url.trim())
        .header("Content-Type", "application/json")
        .send(&payload[..])
        .map_err(|e| e.to_string())?;
    Ok(())
}
