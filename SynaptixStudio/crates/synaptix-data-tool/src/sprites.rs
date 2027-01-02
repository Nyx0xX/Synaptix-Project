use crate::io_util::{write_atomic_bytes, write_atomic_lf};
use image::codecs::png::PngEncoder;
use image::codecs::webp::WebPEncoder;
use image::{ExtendedColorType, ImageEncoder};
use serde::{Deserialize, Serialize};
use std::fs;
use std::io;
use std::path::{Path, PathBuf};
use std::time::Instant;
use synaptix_data_schema::{AtlasFrame, AtlasRect, SpriteAtlasMeta};
use synaptix_sprite::format::MAX_TEXTURE_DIM;
use synaptix_sprite::{SpriteDocument, SpriteEntry};
use thiserror::Error;

#[derive(Debug, Error)]
pub enum SpriteExportError {
    #[error("I/O error: {0}")]
    Io(#[from] io::Error),
    #[error("sprite export error: {0}")]
    Message(String),
}

#[derive(Debug, Clone)]
pub struct SpriteExportOptions {
    pub source_dir: PathBuf,
    pub out_dir: PathBuf,
    /// When true, also emits a strictly lossless WebP alongside each lossless PNG.
    /// Lossy WebP is NEVER emitted for icons/sprites.
    pub webp_lossless: bool,
    pub dry_run: bool,
    /// Emit concise progress and timing lines to stderr (stdout remains pure JSON).
    pub progress: bool,
}

#[derive(Debug, Clone, Default, Serialize, Deserialize)]
pub struct SpriteExportSummary {
    pub files_scanned: usize,
    pub sheets_exported: usize,
    pub frames_exported: usize,
    pub webp_exported: usize,
    #[serde(default)]
    pub errors_skipped: usize,
    #[serde(default)]
    pub elapsed_ms: u64,
    pub skipped: Vec<String>,
    pub dry_run: bool,
}

/// Strictly read-only `.spr` exporter producing lossless `PNG` sprite sheets,
/// canonical `JSON` atlas metadata, and optional strictly lossless `WebP`.
pub fn export_sprites(opts: &SpriteExportOptions) -> Result<SpriteExportSummary, SpriteExportError> {
    let started = Instant::now();
    if !opts.source_dir.is_dir() {
        return Err(SpriteExportError::Message(format!(
            "source directory does not exist: {}",
            opts.source_dir.display()
        )));
    }

    let mut spr_files = Vec::new();
    collect_spr_files(&opts.source_dir, &mut spr_files)?;
    spr_files.sort();

    let total_files = spr_files.len();
    if opts.progress {
        let mode = if opts.dry_run {
            "dry-run sprite export"
        } else {
            "sprite export"
        };
        eprintln!(
            "[synaptix-data] Starting {mode} from {} ({total_files} .spr files, webp_lossless={})...",
            opts.source_dir.display(),
            opts.webp_lossless
        );
    }

    let mut summary = SpriteExportSummary {
        files_scanned: total_files,
        dry_run: opts.dry_run,
        ..SpriteExportSummary::default()
    };

    if !opts.dry_run {
        fs::create_dir_all(&opts.out_dir)?;
    }

    let mut last_log = started;

    for (file_idx, spr_path) in spr_files.iter().enumerate() {
        let Some(rel_subdir) = classify_sprite_subdir(&opts.source_dir, spr_path) else {
            summary.errors_skipped += 1;
            summary.skipped.push(format!(
                "{}: skipped redundant common/common duplicate",
                spr_path.display()
            ));
            continue;
        };
        let source_name = relative_forward_path(&opts.source_dir, spr_path);
        let stem = spr_path
            .file_stem()
            .and_then(|s| s.to_str())
            .unwrap_or("sprite");
        let sheet_out_dir = opts.out_dir.join(&rel_subdir);

        let raw_bytes = match fs::read(spr_path) {
            Ok(b) => b,
            Err(err) => {
                summary.errors_skipped += 1;
                summary.skipped.push(format!("{source_name}: read error: {err}"));
                continue;
            }
        };

        // Parse lazily so `--dry-run` avoids expensive pixel decoding while still validating headers.
        let mut doc = match SpriteDocument::from_bytes(spr_path.clone(), "spr", &raw_bytes) {
            Ok(d) => d,
            Err(err) => {
                summary.errors_skipped += 1;
                summary.skipped.push(format!("{source_name}: {err}"));
                continue;
            }
        };

        for (sec_idx, section) in doc.sections.iter_mut().enumerate() {
            for (img_idx, entry) in section.images.iter_mut().enumerate() {
                let expected_rgba = match validate_entry_header(entry) {
                    Ok(n) => n,
                    Err(reason) => {
                        summary.errors_skipped += 1;
                        summary.skipped.push(format!(
                            "{source_name} sec={sec_idx} img={img_idx}: {reason}"
                        ));
                        continue;
                    }
                };

                let w = entry.actual_width;
                let h = entry.actual_height;

                let rgba_opt = if opts.dry_run {
                    None
                } else {
                    let _ = entry.ensure_detected(stem, sec_idx, img_idx);
                    match entry.ensure_decoded() {
                        Ok(bytes) => {
                            if bytes.len() != expected_rgba {
                                summary.errors_skipped += 1;
                                summary.skipped.push(format!(
                                    "{source_name} sec={sec_idx} img={img_idx}: RGBA length mismatch (expected {expected_rgba}, got {})",
                                    bytes.len()
                                ));
                                continue;
                            }
                            Some(bytes.to_vec())
                        }
                        Err(err) => {
                            summary.errors_skipped += 1;
                            summary.skipped.push(format!(
                                "{source_name} sec={sec_idx} img={img_idx}: {err}"
                            ));
                            continue;
                        }
                    }
                };

                let rects = entry.cell_rects();
                let frames: Vec<AtlasFrame> = if rects.is_empty() {
                    vec![AtlasFrame {
                        frame_id: 0,
                        rect: AtlasRect { x: 0, y: 0, w, h },
                        section: sec_idx as u32,
                        legacy_index: img_idx as u32,
                    }]
                } else {
                    rects
                        .into_iter()
                        .enumerate()
                        .map(|(fi, (x, y, cw, ch))| AtlasFrame {
                            frame_id: fi as u32,
                            rect: AtlasRect {
                                x,
                                y,
                                w: cw,
                                h: ch,
                            },
                            section: sec_idx as u32,
                            legacy_index: img_idx as u32,
                        })
                        .collect()
                };

                let base_name = if rel_subdir == Path::new("items") && sec_idx == 0 {
                    native_item_sheet_name(img_idx)
                        .map(|n| format!("{img_idx:02}_{n}"))
                        .unwrap_or_else(|| format!("{stem}_s{sec_idx:02}_i{img_idx:03}"))
                } else {
                    format!("{stem}_s{sec_idx:02}_i{img_idx:03}")
                };
                let png_file = format!("{base_name}.png");
                let webp_file = if opts.webp_lossless {
                    Some(format!("{base_name}.webp"))
                } else {
                    None
                };

                let atlas_meta = SpriteAtlasMeta {
                    schema_version: 1,
                    source_name: source_name.clone(),
                    png_file: png_file.clone(),
                    webp_lossless_file: webp_file.clone(),
                    sheet_width: w,
                    sheet_height: h,
                    section: sec_idx as u32,
                    legacy_index: img_idx as u32,
                    frames,
                };

                summary.sheets_exported += 1;
                summary.frames_exported += atlas_meta.frames.len();
                if opts.webp_lossless {
                    summary.webp_exported += 1;
                }

                if let Some(rgba) = rgba_opt {
                    fs::create_dir_all(&sheet_out_dir)?;

                    let mut png_bytes = Vec::new();
                    PngEncoder::new(&mut png_bytes)
                        .write_image(&rgba, w, h, ExtendedColorType::Rgba8)
                        .map_err(|e| SpriteExportError::Message(format!("PNG encode error: {e}")))?;
                    write_atomic_bytes(&sheet_out_dir.join(&png_file), &png_bytes)?;

                    if let Some(ref wf) = webp_file {
                        let mut webp_bytes = Vec::new();
                        // Strictly lossless WebP — NEVER lossy WebP on icons/sprites!
                        WebPEncoder::new_lossless(&mut webp_bytes)
                            .write_image(&rgba, w, h, ExtendedColorType::Rgba8)
                            .map_err(|e| {
                                SpriteExportError::Message(format!(
                                    "Lossless WebP encode error: {e}"
                                ))
                            })?;
                        write_atomic_bytes(&sheet_out_dir.join(wf), &webp_bytes)?;
                    }

                    let mut meta_json = serde_json::to_string_pretty(&atlas_meta)
                        .map_err(|e| SpriteExportError::Message(e.to_string()))?;
                    meta_json.push('\n');
                    write_atomic_lf(
                        &sheet_out_dir.join(format!("{base_name}.atlas.json")),
                        &meta_json,
                    )?;
                }
            }
        }

        if opts.progress
            && ((file_idx + 1).is_multiple_of(10)
                || file_idx + 1 == total_files
                || last_log.elapsed().as_millis() >= 500)
        {
            last_log = Instant::now();
            eprintln!(
                "[synaptix-data] [{}/{}] {} | sheets={} frames={} skipped={} elapsed={}ms",
                file_idx + 1,
                total_files,
                source_name,
                summary.sheets_exported,
                summary.frames_exported,
                summary.errors_skipped,
                started.elapsed().as_millis(),
            );
        }
    }

    summary.elapsed_ms = u64::try_from(started.elapsed().as_millis()).unwrap_or(u64::MAX);
    if opts.progress {
        eprintln!(
            "[synaptix-data] Sprite export finished in {}ms: {} files, {} sheets, {} frames, {} webp, {} skipped.",
            summary.elapsed_ms,
            summary.files_scanned,
            summary.sheets_exported,
            summary.frames_exported,
            summary.webp_exported,
            summary.errors_skipped,
        );
    }

    Ok(summary)
}

/// Validates sprite entry header metadata without decoding pixels so `--dry-run` stays fast
/// and corrupt/unsupported `.spr` entries never panic.
fn validate_entry_header(entry: &SpriteEntry) -> Result<usize, String> {
    if !entry.format.is_supported() {
        return Err(format!("unsupported D3D format: {}", entry.format.label()));
    }
    let w = entry.actual_width;
    let h = entry.actual_height;
    if w == 0 || h == 0 || w > MAX_TEXTURE_DIM || h > MAX_TEXTURE_DIM {
        return Err(format!("invalid dimensions: {w}x{h}"));
    }
    let expected_payload = entry
        .format
        .expected_payload_len(w, h)
        .ok_or_else(|| format!("overflow computing payload length for {w}x{h}"))?;
    if entry.raw_data.len() < expected_payload {
        return Err(format!(
            "truncated payload: expected >= {expected_payload} bytes, got {}",
            entry.raw_data.len()
        ));
    }
    (w as usize)
        .checked_mul(h as usize)
        .and_then(|px| px.checked_mul(4))
        .ok_or_else(|| format!("overflow computing RGBA buffer size for {w}x{h}"))
}

fn relative_forward_path(root: &Path, path: &Path) -> String {
    let rel = path.strip_prefix(root).unwrap_or(path);
    rel.components()
        .map(|c| c.as_os_str().to_string_lossy().to_string())
        .collect::<Vec<_>>()
        .join("/")
}

/// Returns the canonical native table/group name for `item.spr` section 0 sheet index,
/// derived from `RF_Online_415.bin.c` `sub_747400` / `synaptix-sprite::resolve_item_icon_sheet`.
pub fn native_item_sheet_name(sheet_idx: usize) -> Option<&'static str> {
    match sheet_idx {
        0 => Some("WeaponItem"),
        1 => Some("Skill"),
        2 => Some("Force"),
        3 => Some("ForceItem"),
        4 => Some("BulletItem"),
        5 => Some("PotionAndBoxItem"),
        6 => Some("BagItem"),
        7 => Some("OreItem"),
        8 => Some("ResourceItem"),
        9 => Some("MakeToolItem"),
        10 => Some("BatteryItem"),
        11 => Some("UnitKeyItem"),
        12 => Some("BootyItem"),
        13 => Some("HelmetItem"),
        14 => Some("UpperItem"),
        15 => Some("LowerItem"),
        16 => Some("GauntletItem"),
        17 => Some("ShoeItem"),
        18 => Some("ShieldItem"),
        19 => Some("JewelryAndCloak"),
        20 => Some("MapItem"),
        21 => Some("TownItem"),
        22 => Some("BattleDungeonItem"),
        23 => Some("AnimusItem"),
        24 => Some("ClassSkill"),
        25 => Some("GuardTowerItem"),
        26 => Some("UnitParts"),
        27 => Some("RaceBuff"),
        28 => Some("ClassBuff"),
        29 => Some("TrapItem"),
        30 => Some("SiegeKitItem"),
        31 => Some("TicketItem"),
        32 => Some("MasteryBuff"),
        33 => Some("UnmannedMiner"),
        34 => Some("RadarItem"),
        35 => Some("NPCLinkItem"),
        36 => Some("CouponItem"),
        37 => Some("BootyItem_Overflow"),
        _ => None,
    }
}

fn classify_npc_race(stem_lower: &str) -> &'static str {
    if stem_lower == "acc" || stem_lower.starts_with("acc_") {
        "acc"
    } else if stem_lower == "bel" || stem_lower.starts_with("bel_") {
        "bel"
    } else if stem_lower == "cor" || stem_lower.starts_with("cor_") {
        "cor"
    } else {
        "other"
    }
}

fn classify_map_group(stem_lower: &str) -> &'static str {
    if stem_lower.starts_with("acc_")
        || stem_lower.starts_with("acccamp")
        || stem_lower.starts_with("bel_")
        || stem_lower.starts_with("belacamp")
        || stem_lower.starts_with("cor_")
        || stem_lower.starts_with("coracamp")
        || stem_lower == "cora"
        || stem_lower.starts_with("cora2")
    {
        "hq"
    } else if stem_lower.starts_with("dungeon")
        || stem_lower.starts_with("medicallab")
        || stem_lower.starts_with("sologate")
        || matches!(
            stem_lower,
            "cauldron_tower"
                | "lbyrinth"
                | "bastiellar_lotron"
                | "elf_relics"
                | "elf_skya02"
                | "ka_eletrio_tielen"
                | "lumenion_nortir"
                | "medikeill_horon"
                | "mustion_disel"
                | "tpactiell"
                | "exit"
        )
    {
        "dungeons"
    } else {
        "fields"
    }
}

fn classify_ui_group(stem_lower: &str) -> &'static str {
    match stem_lower {
        "inventory" | "trunk" | "exchange" | "trade" | "shop" | "cashshop" | "itemcombine"
        | "itemmake" | "itemrankup" | "oreproc" | "socketstate" => "inventory_items",
        "skillwindow" | "forcewindow" | "summon" | "macro" | "pvp" | "revive" | "cribattle"
        | "wartimer" | "unit" | "unitparts" => "combat_skills",
        "guild" | "post" | "patriarch" | "journal" | "dungeon" | "maploading" | "mining"
        | "farming" | "unmannedminer" | "login" => "world_social",
        _ => "hud",
    }
}

/// Maps a legacy `.spr` path under `source_root` into a clean semantic category + `<stem>`
/// subfolder under `SynaptixData/masters/sprites/`.
///
/// Returns `None` for redundant nested `common/common/...` mirrors when the corresponding
/// `common/...` file exists in `source_root`.
pub fn classify_sprite_subdir(source_root: &Path, spr_path: &Path) -> Option<PathBuf> {
    let rel = spr_path.strip_prefix(source_root).unwrap_or(spr_path);
    let parts: Vec<String> = rel
        .components()
        .map(|c| c.as_os_str().to_string_lossy().to_string())
        .collect();
    let stem = spr_path
        .file_stem()
        .and_then(|s| s.to_str())
        .unwrap_or("sprite")
        .to_string();
    let stem_lower = stem.to_ascii_lowercase();

    if parts.len() >= 3
        && parts[0].eq_ignore_ascii_case("common")
        && parts[1].eq_ignore_ascii_case("common")
    {
        let mut dedup_candidate = source_root.join("common");
        for seg in &parts[2..] {
            dedup_candidate.push(seg);
        }
        if dedup_candidate.is_file() {
            return None;
        }
    }

    let mut start = 0usize;
    while parts
        .get(start)
        .is_some_and(|s| s.eq_ignore_ascii_case("common"))
        && parts
            .get(start + 1)
            .is_some_and(|s| s.eq_ignore_ascii_case("common"))
    {
        start += 1;
    }
    let norm = &parts[start..];

    let first_lower = norm.first().map(|s| s.to_ascii_lowercase());
    let second_lower = norm.get(1).map(|s| s.to_ascii_lowercase());

    match (first_lower.as_deref(), second_lower.as_deref()) {
        (Some("en-ph"), _) => Some(PathBuf::from("locales").join("en-ph").join(stem)),
        (Some("ru-ru"), _) => Some(PathBuf::from("locales").join("ru-ru").join(stem)),
        (Some("common"), Some("map")) => Some(
            PathBuf::from("maps")
                .join(classify_map_group(&stem_lower))
                .join(stem),
        ),
        (Some("common"), Some("worldmap")) => Some(PathBuf::from("worldmap").join(stem)),
        (Some("common"), Some("npc")) => Some(
            PathBuf::from("npc")
                .join(classify_npc_race(&stem_lower))
                .join(stem),
        ),
        _ if stem_lower == "item" => Some(PathBuf::from("items")),
        _ => Some(
            PathBuf::from("ui")
                .join(classify_ui_group(&stem_lower))
                .join(stem),
        ),
    }
}

fn collect_spr_files(dir: &Path, out: &mut Vec<PathBuf>) -> io::Result<()> {
    for entry in fs::read_dir(dir)? {
        let entry = entry?;
        let path = entry.path();
        if path.is_dir() {
            collect_spr_files(&path, out)?;
        } else if path.is_file() {
            let ext = path
                .extension()
                .and_then(|e| e.to_str())
                .map(str::to_ascii_lowercase);
            if matches!(ext.as_deref(), Some("spr")) {
                out.push(path);
            }
        }
    }
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn classify_sprite_subdir_groups_and_isolates_locales() {
        let root = Path::new("src_sprites");
        assert_eq!(
            classify_sprite_subdir(root, Path::new("src_sprites/item.spr")),
            Some(PathBuf::from("items"))
        );
        assert_eq!(native_item_sheet_name(0), Some("WeaponItem"));
        assert_eq!(native_item_sheet_name(3), Some("ForceItem"));
        assert_eq!(native_item_sheet_name(4), Some("BulletItem"));
        assert_eq!(native_item_sheet_name(5), Some("PotionAndBoxItem"));
        assert_eq!(
            classify_sprite_subdir(root, Path::new("src_sprites/inventory.spr")),
            Some(PathBuf::from("ui").join("inventory_items").join("inventory"))
        );
        assert_eq!(
            classify_sprite_subdir(root, Path::new("src_sprites/main.spr")),
            Some(PathBuf::from("ui").join("hud").join("main"))
        );
        assert_eq!(
            classify_sprite_subdir(root, Path::new("src_sprites/common/Map/Acc_Base.spr")),
            Some(PathBuf::from("maps").join("hq").join("Acc_Base"))
        );
        assert_eq!(
            classify_sprite_subdir(
                root,
                Path::new("src_sprites/common/common/Map/bastiellar_lotron.spr")
            ),
            Some(
                PathBuf::from("maps")
                    .join("dungeons")
                    .join("bastiellar_lotron")
            )
        );
        assert_eq!(
            classify_sprite_subdir(root, Path::new("src_sprites/common/Map/Elan_Field.spr")),
            Some(PathBuf::from("maps").join("fields").join("Elan_Field"))
        );
        assert_eq!(
            classify_sprite_subdir(root, Path::new("src_sprites/common/worldmap/wm01.spr")),
            Some(PathBuf::from("worldmap").join("wm01"))
        );
        assert_eq!(
            classify_sprite_subdir(root, Path::new("src_sprites/common/npc/acc_armor.spr")),
            Some(PathBuf::from("npc").join("acc").join("acc_armor"))
        );
        assert_eq!(
            classify_sprite_subdir(root, Path::new("src_sprites/common/npc/bel_weapon.spr")),
            Some(PathBuf::from("npc").join("bel").join("bel_weapon"))
        );
        assert_eq!(
            classify_sprite_subdir(root, Path::new("src_sprites/common/npc/cor_sundries.spr")),
            Some(PathBuf::from("npc").join("cor").join("cor_sundries"))
        );
        assert_eq!(
            classify_sprite_subdir(root, Path::new("src_sprites/en-ph/system.spr")),
            Some(PathBuf::from("locales").join("en-ph").join("system"))
        );
        assert_eq!(
            classify_sprite_subdir(root, Path::new("src_sprites/ru-ru/system.spr")),
            Some(PathBuf::from("locales").join("ru-ru").join("system"))
        );
    }
}
