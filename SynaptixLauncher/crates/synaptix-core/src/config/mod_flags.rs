//! Client QoL mod flags stored under `<game_dir>\Synaptix\`.
use std::fs;
use std::path::Path;

use serde::{Deserialize, Serialize};

#[derive(Debug, Clone, Copy, Default, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct ModFlags {
    pub skip_upgrade_anim: bool,
    pub view_range_dots: bool,
    pub font_fix: bool,
    pub window_resize: bool,
}

fn read_cfg_flag(path: &Path) -> bool {
    fs::read_to_string(path)
        .map(|s| s.trim() == "1")
        .unwrap_or(false)
}

fn write_cfg_flag(path: &Path, on: bool) -> std::io::Result<()> {
    fs::write(path, if on { "1" } else { "0" })
}

fn toggle_marker(dir: &Path, name: &str, on: bool) -> std::io::Result<()> {
    let active = dir.join(name);
    let disabled = dir.join(format!("{name}.off"));
    if on {
        if active.is_file() {
            return Ok(());
        }
        if disabled.is_file() {
            return fs::rename(disabled, active);
        }
        return fs::write(active, "");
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
    ModFlags {
        skip_upgrade_anim: read_cfg_flag(&dir.join("upgrade_skip_anim.cfg")),
        view_range_dots: read_cfg_flag(&dir.join("view_range_dots.cfg")),
        font_fix: dir.join("EngineReference.fontfix").is_file(),
        window_resize: dir.join("EngineReference.resize").is_file(),
    }
}

pub fn save(game_dir: &Path, flags: ModFlags) -> std::io::Result<()> {
    let dir = game_dir.join("Synaptix");
    fs::create_dir_all(&dir)?;
    write_cfg_flag(&dir.join("upgrade_skip_anim.cfg"), flags.skip_upgrade_anim)?;
    write_cfg_flag(&dir.join("view_range_dots.cfg"), flags.view_range_dots)?;
    toggle_marker(&dir, "EngineReference.fontfix", flags.font_fix)?;
    toggle_marker(&dir, "EngineReference.resize", flags.window_resize)?;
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
        assert!(!initial.skip_upgrade_anim && !initial.view_range_dots && initial.font_fix && !initial.window_resize);

        let next = ModFlags {
            skip_upgrade_anim: true,
            view_range_dots: true,
            font_fix: false,
            window_resize: true,
        };
        save(dir.path(), next).unwrap();
        assert_eq!(load(dir.path()), next);
        assert!(syn.join("EngineReference.fontfix.off").is_file());
        assert!(syn.join("EngineReference.resize").is_file());
        assert_eq!(fs::read_to_string(syn.join("upgrade_skip_anim.cfg")).unwrap(), "1");
    }
}
