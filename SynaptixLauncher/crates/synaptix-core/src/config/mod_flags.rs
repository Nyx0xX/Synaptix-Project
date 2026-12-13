//! Client QoL mod flags stored under `<game_dir>\Synaptix\`.
use std::fs;
use std::io::Read;
use std::path::Path;

use serde::{Deserialize, Serialize};

use crate::process::{files, safe_fs};

#[derive(Debug, Clone, Copy, Default, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct ModFlags {
    pub skip_upgrade_anim: bool,
    pub view_range_dots: bool,
    pub font_fix: bool,
    pub window_resize: bool,
    #[serde(default)]
    pub d3d11_renderer: bool,
    #[serde(default)]
    pub war_multicore: bool,
}

fn read_cfg_flag(path: &Path) -> bool {
    let Ok(mut f) = safe_fs::open_read_no_reparse(path) else {
        return false;
    };
    let mut text = String::new();
    f.read_to_string(&mut text).is_ok() && text.trim() == "1"
}

fn write_cfg_flag(path: &Path, on: bool) -> std::io::Result<()> {
    files::write_atomic(path, if on { b"1" } else { b"0" })
}

fn toggle_marker(dir: &Path, name: &str, on: bool) -> std::io::Result<()> {
    let active = dir.join(name);
    let disabled = dir.join(format!("{name}.off"));
    safe_fs::reject_reparse_point(&active)?;
    safe_fs::reject_reparse_point(&disabled)?;
    if on {
        if active.is_file() {
            return Ok(());
        }
        if disabled.is_file() {
            return fs::rename(disabled, active);
        }
        return files::write_atomic(&active, b"");
    }
    if active.is_file() {
        if disabled.is_file() {
            let _ = fs::remove_file(&disabled);
        }
        return fs::rename(active, disabled);
    }
    Ok(())
}

pub fn load(game_dir: &Path) -> ModFlags {
    let dir = game_dir.join("Synaptix");
    if safe_fs::check_ancestors_no_reparse(game_dir, &dir).is_err() {
        return ModFlags::default();
    }
    ModFlags {
        skip_upgrade_anim: read_cfg_flag(&dir.join("upgrade_skip_anim.cfg")),
        view_range_dots: read_cfg_flag(&dir.join("view_range_dots.cfg")),
        font_fix: dir.join("EngineReference.fontfix").is_file(),
        window_resize: dir.join("EngineReference.resize").is_file(),
        d3d11_renderer: dir.join("EngineReference.d3d11").is_file(),
        war_multicore: read_cfg_flag(&dir.join("war_multicore.cfg")),
    }
}

pub fn save(game_dir: &Path, flags: ModFlags) -> std::io::Result<()> {
    let dir = game_dir.join("Synaptix");
    safe_fs::create_dir_all_safe(game_dir, &dir)?;
    write_cfg_flag(&dir.join("upgrade_skip_anim.cfg"), flags.skip_upgrade_anim)?;
    write_cfg_flag(&dir.join("view_range_dots.cfg"), flags.view_range_dots)?;
    toggle_marker(&dir, "EngineReference.fontfix", flags.font_fix)?;
    toggle_marker(&dir, "EngineReference.resize", flags.window_resize)?;
    toggle_marker(&dir, "EngineReference.d3d11", flags.d3d11_renderer)?;
    write_cfg_flag(&dir.join("war_multicore.cfg"), flags.war_multicore)?;
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn round_trips_cfg_and_marker_files() {
        let dir = tempfile::tempdir().unwrap();
        let syn = dir.path().join("Synaptix");
        fs::create_dir_all(&syn).unwrap();
        fs::write(syn.join("upgrade_skip_anim.cfg"), "0").unwrap();
        fs::write(syn.join("view_range_dots.cfg"), "0").unwrap();
        fs::write(syn.join("EngineReference.fontfix"), "").unwrap();

        let initial = load(dir.path());
        assert!(!initial.skip_upgrade_anim && !initial.view_range_dots && initial.font_fix && !initial.window_resize && !initial.d3d11_renderer && !initial.war_multicore);

        let next = ModFlags {
            skip_upgrade_anim: true,
            view_range_dots: true,
            font_fix: false,
            window_resize: true,
            d3d11_renderer: true,
            war_multicore: true,
        };
        save(dir.path(), next).unwrap();
        assert_eq!(load(dir.path()), next);
        assert!(syn.join("EngineReference.fontfix.off").is_file());
        assert!(syn.join("EngineReference.resize").is_file());
        assert!(syn.join("EngineReference.d3d11").is_file());
        assert_eq!(fs::read_to_string(syn.join("upgrade_skip_anim.cfg")).unwrap(), "1");
        assert_eq!(fs::read_to_string(syn.join("war_multicore.cfg")).unwrap(), "1");
    }
}
