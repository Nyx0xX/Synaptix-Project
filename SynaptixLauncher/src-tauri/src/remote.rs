//! Signed remote config: cached copy at startup, refresh in the background, and the
//! faction-count loop. Everything here fails soft; the launcher works without any of it.
use std::time::Duration;

use synaptix_core::config::paths::remote_cache_dir;
use synaptix_core::config::remote::{self, RemoteConfig, Source};
use synaptix_core::config::remote_fetch::{fetch_signed, fetch_status_text};
use synaptix_core::network::online_count::parse_counts;
use tauri::{AppHandle, Emitter, Manager};

use crate::app_state::AppState;
use crate::commands::auth_cmd::settings;

const KEY_FILE: &str = include_str!("../remote_pubkey.hex");
const FACTION_PERIOD: Duration = Duration::from_secs(30);
const CONFIG_EVERY_N_ROUNDS: u32 = 20; // 10 minutes

/// The embedded public key, or `None` while the file only holds comments.
pub fn public_key() -> Option<&'static str> {
    KEY_FILE
        .lines()
        .map(str::trim)
        .find(|l| !l.is_empty() && !l.starts_with('#'))
        .filter(|k| k.len() == 64 && k.bytes().all(|b| b.is_ascii_hexdigit()))
}

/// Cache only, no network: usable before the window exists (theme choice).
pub fn load_cached() -> Option<RemoteConfig> {
    let (cfg, source) = remote::resolve(None, &remote_cache_dir()?, public_key()?);
    (source == Source::Cache).then_some(cfg)
}

fn effective_remote_url(state: &AppState) -> Option<String> {
    let auth_cfg = synaptix_core::config::auth_mode::load(&state.exe_dir);
    if auth_cfg.mode == synaptix_core::config::auth_mode::AuthMode::SynaptixAuth {
        return Some(format!("{}/launcher/remote.json", auth_cfg.api_url.trim_end_matches('/')));
    }
    settings(state).remote_url
}

fn refresh_config(app: &AppHandle) {
    let state = app.state::<AppState>();
    let (Some(key), Some(dir)) = (public_key(), remote_cache_dir()) else {
        log::info!("[Remote] disabled: no public key is built into this launcher");
        return;
    };
    let fetched = effective_remote_url(&state).and_then(|url| fetch_signed(&url));
    let (cfg, source) = remote::resolve(fetched, &dir, key);
    log::info!("[Remote] config from {source:?}: {} news, {} gate(s)", cfg.news.len(), cfg.gates.len());
    *state.remote.lock().expect("remote lock") = cfg.clone();
    let _ = app.emit("remote://updated", ());
    if source == Source::Fresh {
        crate::self_update::apply_if_offered(app, &cfg); // only a config that was just downloaded and verified
    }
}

fn refresh_factions(app: &AppHandle) {
    let state = app.state::<AppState>();
    let url = state.remote.lock().expect("remote lock").race_online_url.clone();
    let counts = url.and_then(|u| fetch_status_text(&u)).map(|t| parse_counts(&t)).unwrap_or_default();
    *state.factions.lock().expect("factions lock") = counts;
    let _ = app.emit("status://factions", counts);
}

/// Background worker: config now and every 10 minutes, faction counts every 30 seconds.
pub fn start(app: AppHandle) {
    std::thread::spawn(move || {
        let mut round = 0u32;
        loop {
            if round.is_multiple_of(CONFIG_EVERY_N_ROUNDS) {
                refresh_config(&app);
            }
            refresh_factions(&app);
            round = round.wrapping_add(1);
            std::thread::sleep(FACTION_PERIOD);
        }
    });
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn shipped_key_file_is_either_empty_or_a_valid_key() {
        assert!(public_key().is_none_or(|k| k.len() == 64 && k.bytes().all(|b| b.is_ascii_hexdigit())));
    }
}
