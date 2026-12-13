//! News, links and faction counts as the UI wants them, from the verified remote config.
use serde::Serialize;
use synaptix_core::network::online_count::FactionCounts;
use tauri::State;

use crate::app_state::AppState;

#[derive(Serialize)]
pub struct NewsDto {
    id: String,
    tag: String,
    date: String,
    title: String,
    body: String,
    url: String,
}

#[derive(Serialize, Default)]
pub struct LinksDto {
    website: String,
    discord: String,
    support: String,
    register: String,
    forgot: String,
}

#[tauri::command]
pub fn get_news(state: State<'_, AppState>) -> Vec<NewsDto> {
    let cfg = state.remote.lock().expect("remote lock");
    cfg.news
        .iter()
        .enumerate()
        .map(|(i, n)| NewsDto {
            id: i.to_string(),
            tag: n.tag.clone(),
            date: n.date.clone(),
            title: n.title.clone(),
            body: n.body.clone(),
            url: n.url.clone(),
        })
        .collect()
}

#[tauri::command]
pub fn get_links(state: State<'_, AppState>) -> LinksDto {
    let c = state.remote.lock().expect("remote lock");
    let pick = |v: &Option<String>| v.clone().unwrap_or_default();
    LinksDto {
        website: pick(&c.website_url),
        discord: pick(&c.discord_url),
        support: pick(&c.support_url),
        register: pick(&c.register_url),
        forgot: pick(&c.forgot_url),
    }
}

#[tauri::command]
pub fn get_factions(state: State<'_, AppState>) -> FactionCounts {
    *state.factions.lock().expect("factions lock")
}
