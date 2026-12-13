//! Windows system tray icon and menu (`Show` / `Quit`) for `AfterLaunch::Tray`.
use tauri::image::Image;
use tauri::menu::{MenuBuilder, MenuItemBuilder};
use tauri::tray::{MouseButton, MouseButtonState, TrayIconBuilder, TrayIconEvent};
use tauri::{AppHandle, Manager};

fn fallback_icon() -> Image<'static> {
    let mut rgba = Vec::with_capacity(16 * 16 * 4);
    for y in 0..16 {
        for x in 0..16 {
            let border = x == 0 || y == 0 || x == 15 || y == 15;
            let diamond = (x as i32 - 7).abs() + (y as i32 - 7).abs() <= 4;
            if border || diamond {
                rgba.extend_from_slice(&[212, 175, 55, 255]);
            } else {
                rgba.extend_from_slice(&[18, 22, 30, 255]);
            }
        }
    }
    Image::new_owned(rgba, 16, 16)
}

fn show_main_window(app: &AppHandle) {
    if let Some(win) = app.get_webview_window("main") {
        let _ = win.unminimize();
        let _ = win.show();
        let _ = win.set_focus();
    }
}

pub fn init(app: &AppHandle) {
    let Ok(show_item) = MenuItemBuilder::with_id("show", "Open Synaptix Launcher").build(app) else {
        return;
    };
    let Ok(quit_item) = MenuItemBuilder::with_id("quit", "Quit").build(app) else {
        return;
    };
    let Ok(menu) = MenuBuilder::new(app).items(&[&show_item, &quit_item]).build() else {
        return;
    };
    let icon = app
        .default_window_icon()
        .map(|i| Image::new_owned(i.rgba().to_vec(), i.width(), i.height()))
        .unwrap_or_else(fallback_icon);
    let builder = TrayIconBuilder::new()
        .icon(icon)
        .tooltip("Reforged Faith Online")
        .menu(&menu)
        .on_menu_event(|app, event| match event.id().as_ref() {
            "show" => show_main_window(app),
            "quit" => app.exit(0),
            _ => {}
        })
        .on_tray_icon_event(|tray, event| {
            if let TrayIconEvent::Click {
                button: MouseButton::Left,
                button_state: MouseButtonState::Up,
                ..
            } = event
            {
                show_main_window(tray.app_handle());
            }
        });
    if let Err(e) = builder.build(app) {
        log::warn!("[Tray] failed to initialize tray icon: {e}");
    }
}
