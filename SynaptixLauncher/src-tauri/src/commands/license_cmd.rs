use synaptix_core::license::{check_launcher_license, LicenseGateStatus};
use tauri::State;

use crate::app_state::{AppState, CmdError};

/// Evaluates the SynaptixLicense v1 customer gate on a blocking thread and caches it in `AppState`.
pub(crate) async fn ensure_license_checked(
    state: &AppState,
    force_refresh: bool,
) -> Result<LicenseGateStatus, CmdError> {
    if !force_refresh {
        if let Some(cached) = state.license.lock().unwrap_or_else(|e| e.into_inner()).clone() {
            return Ok(cached);
        }
    }

    let customer_id = crate::settings_source::license_customer_id();
    let exe_dir = state.exe_dir.clone();
    let status = tauri::async_runtime::spawn_blocking(move || {
        check_launcher_license(customer_id.as_deref(), Some(&exe_dir))
    })
    .await
    .map_err(|e| CmdError { code: "net.task".into(), message: e.to_string() })?;

    if status.allowed {
        log::info!(
            "[License] allowed outcome={} cached={} customer={}",
            status.outcome,
            status.cached,
            status.customer_id.as_deref().unwrap_or("<none>")
        );
    } else {
        log::warn!(
            "[License] blocked outcome={} customer={} msg={}",
            status.outcome,
            status.customer_id.as_deref().unwrap_or("<none>"),
            status.message
        );
    }

    *state.license.lock().unwrap_or_else(|e| e.into_inner()) = Some(status.clone());
    Ok(status)
}

/// Rust-side launch guard: blocks game launch across all client engines if license is not allowed.
pub(crate) async fn enforce_launch_gate(state: &AppState) -> Result<(), CmdError> {
    let status = ensure_license_checked(state, false).await?;
    if !status.allowed {
        let message = if status.message.trim().is_empty() {
            "Launcher license is not active.".to_owned()
        } else {
            status.message
        };
        return Err(CmdError { code: "license.blocked".into(), message });
    }
    Ok(())
}

#[tauri::command]
pub async fn check_license(
    state: State<'_, AppState>,
    force_refresh: Option<bool>,
) -> Result<LicenseGateStatus, CmdError> {
    ensure_license_checked(&state, force_refresh.unwrap_or(false)).await
}

#[cfg(test)]
mod tests {
    use std::path::PathBuf;

    use super::*;

    #[test]
    fn launch_gate_blocks_when_cached_license_is_disallowed() {
        let state = AppState::new(PathBuf::from("."), PathBuf::from("."));
        *state.license.lock().unwrap() = Some(LicenseGateStatus {
            allowed: false,
            outcome: "launcher_disabled".into(),
            customer_id: Some("cust-demo".into()),
            display_name: Some("Demo Server".into()),
            message: "Server maintenance in progress.".into(),
            cached: false,
            expires_at: None,
            revision: Some(2),
        });
        let err = tauri::async_runtime::block_on(enforce_launch_gate(&state)).unwrap_err();
        assert_eq!(err.code, "license.blocked");
        assert_eq!(err.message, "Server maintenance in progress.");
    }
}
