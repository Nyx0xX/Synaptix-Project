use crate::format::SpriteEntry;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum GridLayout {
    /// Uses `(0, 0, width_rf, height_rf)` as a single sprite region.
    SingleLogical,
    /// Uses `(0, 0, actual_width, actual_height)` as a single full texture.
    FullTexture,
    /// Uniform grid of `cell_w x cell_h` tiles spanning `width_rf x height_rf`.
    UniformCell { cell_w: u32, cell_h: u32 },
    /// Fixed number of `cols x rows` evenly subdividing `width_rf x height_rf`.
    FixedGrid { cols: u32, rows: u32 },
}

impl GridLayout {
    pub fn label(self) -> String {
        match self {
            Self::SingleLogical => "Single (Logical)".into(),
            Self::FullTexture => "Full Texture".into(),
            Self::UniformCell { cell_w, cell_h } => format!("Grid {}x{}", cell_w, cell_h),
            Self::FixedGrid { cols, rows } => format!("Fixed {}x{} cells", cols, rows),
        }
    }

    pub fn dimensions(self, width_rf: u32, height_rf: u32, actual_w: u32, actual_h: u32) -> (u32, u32, u32, u32) {
        match self {
            Self::SingleLogical => {
                let w = width_rf.max(1).min(actual_w.max(1));
                let h = height_rf.max(1).min(actual_h.max(1));
                (1, 1, w, h)
            }
            Self::FullTexture => (1, 1, actual_w.max(1), actual_h.max(1)),
            Self::UniformCell { cell_w, cell_h } => {
                let cw = cell_w.max(1);
                let ch = cell_h.max(1);
                let base_w = width_rf.max(1).min(actual_w.max(1));
                let base_h = height_rf.max(1).min(actual_h.max(1));
                let cols = (base_w / cw).max(1);
                let rows = (base_h / ch).max(1);
                (cols, rows, cw.min(base_w), ch.min(base_h))
            }
            Self::FixedGrid { cols, rows } => {
                let c = cols.max(1);
                let r = rows.max(1);
                let base_w = width_rf.max(1).min(actual_w.max(1));
                let base_h = height_rf.max(1).min(actual_h.max(1));
                let cw = (base_w / c).max(1);
                let ch = (base_h / r).max(1);
                (c, r, cw, ch)
            }
        }
    }

    pub fn cell_rects(
        self,
        width_rf: u32,
        height_rf: u32,
        actual_w: u32,
        actual_h: u32,
    ) -> Vec<(u32, u32, u32, u32)> {
        let (cols, rows, cw, ch) = self.dimensions(width_rf, height_rf, actual_w, actual_h);
        let mut rects = Vec::with_capacity((cols * rows) as usize);
        for row in 0..rows {
            for col in 0..cols {
                rects.push((col * cw, row * ch, cw, ch));
            }
        }
        rects
    }
}

/// Automatically detects whether a sprite sheet is a single sprite, a fixed UI grid,
/// or a uniform icon atlas (`64x64`, `32x32`, `16x16`, `128x128`) based on IDA client rules,
/// logical-vs-texture dimensions, and pixel gutter/seam periodicity.
pub fn detect_layout(
    stem_lower: &str,
    sec_idx: usize,
    img_idx: usize,
    entry: &SpriteEntry,
    rgba: &[u8],
) -> GridLayout {
    let wrf = entry.width_rf;
    let hrf = entry.height_rf;
    let aw = entry.actual_width;
    let ah = entry.actual_height;

    if wrf == 0 || hrf == 0 || aw == 0 || ah == 0 {
        return GridLayout::FullTexture;
    }

    // 1. Known IDA client atlas rules
    if (stem_lower == "item" || stem_lower == "unitparts")
        && wrf >= 64
        && hrf >= 64
        && wrf.is_multiple_of(64)
        && hrf.is_multiple_of(64)
    {
        return GridLayout::UniformCell {
            cell_w: 64,
            cell_h: 64,
        };
    }

    if stem_lower == "common" && sec_idx == 13 && img_idx == 0 && wrf.is_multiple_of(8) && hrf.is_multiple_of(5) {
        return GridLayout::FixedGrid { cols: 8, rows: 5 };
    }

    // 2. Logical UI crop smaller than GPU buffer (e.g., loading.spr, windows, buttons, maps)
    if wrf != aw || hrf != ah {
        return GridLayout::SingleLogical;
    }

    // 3. Individual small icons / cursors (e.g., mouse.spr 32x32, 64x64 UI icons)
    if aw <= 64 && ah <= 64 {
        return GridLayout::SingleLogical;
    }

    // 4. Non-PoT full images (e.g., 400x400 Map/Cora2.spr)
    if !aw.is_power_of_two() || !ah.is_power_of_two() {
        return GridLayout::SingleLogical;
    }

    // 5. Pixel gutter & seam periodicity analysis for PoT sheets > 64px
    let candidates: &[u32] = if stem_lower == "emblem" {
        &[32, 64, 16]
    } else {
        &[64, 32, 16, 128]
    };

    let mut best_cell: Option<(u32, f32, f32)> = None;
    for &s in candidates {
        if !wrf.is_multiple_of(s) || !hrf.is_multiple_of(s) {
            continue;
        }
        let cols = wrf / s;
        let rows = hrf / s;
        if cols * rows < 2 {
            continue;
        }
        let (ratio, boundary_empty) = score_grid_periodicity(rgba, aw, ah, s);
        let better = match best_cell {
            None => true,
            Some((_, best_ratio, best_empty)) => (ratio + boundary_empty * 2.0) > (best_ratio + best_empty * 2.0),
        };
        if better {
            best_cell = Some((s, ratio, boundary_empty));
        }
    }

    if let Some((s, ratio, boundary_empty)) = best_cell {
        if stem_lower == "emblem" || ratio > 1.35 || boundary_empty > 0.45 {
            return GridLayout::UniformCell {
                cell_w: s,
                cell_h: s,
            };
        }
    }

    GridLayout::SingleLogical
}

fn is_empty_pixel(rgba: &[u8], tex_w: u32, x: u32, y: u32) -> bool {
    let off = ((y * tex_w + x) * 4) as usize;
    if off + 3 >= rgba.len() {
        return true;
    }
    let r = rgba[off] as u16;
    let g = rgba[off + 1] as u16;
    let b = rgba[off + 2] as u16;
    let a = rgba[off + 3];
    a < 16 || (r + g + b) < 12
}

fn pixel_diff(rgba: &[u8], tex_w: u32, x1: u32, y1: u32, x2: u32, y2: u32) -> f32 {
    let o1 = ((y1 * tex_w + x1) * 4) as usize;
    let o2 = ((y2 * tex_w + x2) * 4) as usize;
    if o1 + 3 >= rgba.len() || o2 + 3 >= rgba.len() {
        return 0.0;
    }
    let dr = (rgba[o1] as i32 - rgba[o2] as i32).abs();
    let dg = (rgba[o1 + 1] as i32 - rgba[o2 + 1] as i32).abs();
    let db = (rgba[o1 + 2] as i32 - rgba[o2 + 2] as i32).abs();
    let da = (rgba[o1 + 3] as i32 - rgba[o2 + 3] as i32).abs();
    (dr + dg + db + da) as f32
}

fn score_grid_periodicity(rgba: &[u8], tex_w: u32, tex_h: u32, s: u32) -> (f32, f32) {
    let cols = tex_w / s;
    let rows = tex_h / s;
    let step = (s / 8).max(1);

    let mut boundary_empty_hits = 0u32;
    let mut boundary_samples = 0u32;
    let mut seam_diff_sum = 0.0f32;
    let mut seam_count = 0u32;
    let mut mid_diff_sum = 0.0f32;
    let mut mid_count = 0u32;

    for c in 1..cols {
        let bx = c * s;
        let mx = bx - s / 2;
        for y in (0..tex_h).step_by(step as usize) {
            boundary_samples += 2;
            if is_empty_pixel(rgba, tex_w, bx - 1, y) {
                boundary_empty_hits += 1;
            }
            if is_empty_pixel(rgba, tex_w, bx, y) {
                boundary_empty_hits += 1;
            }
            seam_diff_sum += pixel_diff(rgba, tex_w, bx - 1, y, bx, y);
            seam_count += 1;
            if mx > 0 {
                mid_diff_sum += pixel_diff(rgba, tex_w, mx - 1, y, mx, y);
                mid_count += 1;
            }
        }
    }

    for r in 1..rows {
        let by = r * s;
        let my = by - s / 2;
        for x in (0..tex_w).step_by(step as usize) {
            boundary_samples += 2;
            if is_empty_pixel(rgba, tex_w, x, by - 1) {
                boundary_empty_hits += 1;
            }
            if is_empty_pixel(rgba, tex_w, x, by) {
                boundary_empty_hits += 1;
            }
            seam_diff_sum += pixel_diff(rgba, tex_w, x, by - 1, x, by);
            seam_count += 1;
            if my > 0 {
                mid_diff_sum += pixel_diff(rgba, tex_w, x, my - 1, x, my);
                mid_count += 1;
            }
        }
    }

    let empty_ratio = if boundary_samples > 0 {
        boundary_empty_hits as f32 / boundary_samples as f32
    } else {
        0.0
    };
    let avg_seam = if seam_count > 0 {
        seam_diff_sum / seam_count as f32
    } else {
        0.0
    };
    let avg_mid = if mid_count > 0 {
        (mid_diff_sum / mid_count as f32).max(1.0)
    } else {
        1.0
    };
    (avg_seam / avg_mid, empty_ratio)
}
