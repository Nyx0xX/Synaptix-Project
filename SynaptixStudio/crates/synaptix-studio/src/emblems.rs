use eframe::egui::{
    self, pos2, Color32, CornerRadius, Mesh, Painter, Pos2, Rect, Shape, Stroke, StrokeKind, Ui,
};
use std::f32::consts::{FRAC_PI_2, TAU};
use std::time::Duration;

/// Returns `true` when the native viewport is visible (not minimized).
pub fn is_window_active(ctx: &egui::Context) -> bool {
    !ctx.input(|i| i.viewport().minimized.unwrap_or(false))
}

/// Schedules a paced animation repaint only while the window is active/visible.
pub fn request_anim_repaint(ctx: &egui::Context, interval_ms: u64) {
    if is_window_active(ctx) {
        ctx.request_repaint_after(Duration::from_millis(interval_ms));
    }
}

/// Returns a physical-pixel-aligned hairline width for razor-sharp 1px strokes on HiDPI / 4K displays.
pub fn hairline(ctx: &egui::Context) -> f32 {
    (1.0 / ctx.pixels_per_point()).clamp(0.25, 1.0)
}

#[inline]
fn lerp_color(a: Color32, b: Color32, t: f32) -> Color32 {
    let t = t.clamp(0.0, 1.0);
    let inv = 1.0 - t;
    Color32::from_rgba_premultiplied(
        (a.r() as f32 * inv + b.r() as f32 * t).round() as u8,
        (a.g() as f32 * inv + b.g() as f32 * t).round() as u8,
        (a.b() as f32 * inv + b.b() as f32 * t).round() as u8,
        (a.a() as f32 * inv + b.a() as f32 * t).round() as u8,
    )
}

#[inline]
fn ease_out_cubic(t: f32) -> f32 {
    let inv = 1.0 - t.clamp(0.0, 1.0);
    1.0 - inv * inv * inv
}

/// Paints a smooth vertical gradient quad using a single 4-vertex / 2-triangle `egui::Mesh`.
pub fn paint_vertical_gradient(painter: &Painter, rect: Rect, top: Color32, bottom: Color32) {
    if rect.width() <= 0.0 || rect.height() <= 0.0 {
        return;
    }
    let mut mesh = Mesh::default();
    mesh.colored_vertex(rect.left_top(), top);
    mesh.colored_vertex(rect.right_top(), top);
    mesh.colored_vertex(rect.right_bottom(), bottom);
    mesh.colored_vertex(rect.left_bottom(), bottom);
    mesh.add_triangle(0, 1, 2);
    mesh.add_triangle(0, 2, 3);
    painter.add(Shape::mesh(mesh));
}

/// Paints a rounded vertical-gradient mesh that conforms strictly to `radius` with zero corner bleed.
fn paint_rounded_vertical_gradient(
    painter: &Painter,
    rect: Rect,
    top: Color32,
    bottom: Color32,
    radius: f32,
) {
    let w = rect.width();
    let h = rect.height();
    if w <= 0.0 || h <= 0.0 {
        return;
    }
    let r = radius.clamp(0.0, (w * 0.5).min(h * 0.5));
    if r <= 0.5 {
        paint_vertical_gradient(painter, rect, top, bottom);
        return;
    }

    const STEPS: usize = 4;
    let corners: [(Pos2, f32); 4] = [
        (pos2(rect.right() - r, rect.top() + r), -FRAC_PI_2),
        (pos2(rect.right() - r, rect.bottom() - r), 0.0),
        (pos2(rect.left() + r, rect.bottom() - r), FRAC_PI_2),
        (pos2(rect.left() + r, rect.top() + r), std::f32::consts::PI),
    ];

    let mut mesh = Mesh::default();
    let center = rect.center();
    let mid_col = lerp_color(top, bottom, 0.5);
    mesh.colored_vertex(center, mid_col);

    for (cc, start_a) in corners {
        for s in 0..=STEPS {
            let a = start_a + FRAC_PI_2 * (s as f32 / STEPS as f32);
            let p = pos2(cc.x + r * a.cos(), cc.y + r * a.sin());
            let frac = ((p.y - rect.top()) / h).clamp(0.0, 1.0);
            mesh.colored_vertex(p, lerp_color(top, bottom, frac));
        }
    }

    let ring_len = mesh.vertices.len().saturating_sub(1);
    if ring_len >= 3 {
        for i in 0..ring_len {
            let v1 = (1 + i) as u32;
            let v2 = (1 + ((i + 1) % ring_len)) as u32;
            mesh.add_triangle(0, v1, v2);
        }
        painter.add(Shape::mesh(mesh));
    }
}

/// Paints a 3D-lit beveled obsidian/metallic surface:
/// rounded antialiased fill + vertical specular sheen + 1px top inner bevel highlight + crisp hairline border.
pub fn paint_metallic_panel(
    painter: &Painter,
    rect: Rect,
    top: Color32,
    bottom: Color32,
    border: Color32,
    bevel_top: Color32,
    radius: f32,
) {
    if rect.width() <= 0.0 || rect.height() <= 0.0 {
        return;
    }

    let r_u8 = radius.round().clamp(0.0, 255.0) as u8;
    let cr = CornerRadius::same(r_u8);

    // Base antialiased rounded silhouette
    painter.rect_filled(rect, cr, bottom);

    // Conforming vertical metallic sheen inset slightly so outer AA edge stays clean
    let sheen_rect = rect.shrink(0.5);
    if sheen_rect.width() > 1.0 && sheen_rect.height() > 1.0 {
        paint_rounded_vertical_gradient(
            painter,
            sheen_rect,
            top,
            bottom,
            (radius - 0.5).max(0.0),
        );
    }

    // Crisp 1px top inner specular highlight
    if bevel_top != Color32::TRANSPARENT {
        let inset_x = radius.max(2.0).min(rect.width() * 0.45);
        if rect.width() > inset_x * 2.0 + 1.0 {
            painter.line_segment(
                [
                    pos2(rect.left() + inset_x, rect.top() + 1.0),
                    pos2(rect.right() - inset_x, rect.top() + 1.0),
                ],
                Stroke::new(1.0, bevel_top),
            );
        }
    }

    // Crisp architectural border
    if border != Color32::TRANSPARENT {
        painter.rect_stroke(rect, cr, Stroke::new(1.0, border), StrokeKind::Inside);
    }
}

/// Computes the 8 vertices of a canonical 4-point star ("shuriken") centered at `center`.
fn build_four_point_star(center: Pos2, outer_r: f32, inner_r: f32, rotation: f32) -> [Pos2; 8] {
    let mut pts = [center; 8];
    for (k, slot) in pts.iter_mut().enumerate() {
        let angle = rotation - FRAC_PI_2 + (k as f32) * (TAU / 8.0);
        let r = if k.is_multiple_of(2) { outer_r } else { inner_r };
        *slot = pos2(center.x + r * angle.cos(), center.y + r * angle.sin());
    }
    pts
}

/// Fills any star-shaped polygon (convex or concave) as a vertex-colored triangle fan from `center`.
fn paint_star_fan(
    painter: &Painter,
    center: Pos2,
    pts: &[Pos2],
    center_col: Color32,
    edge_col: Color32,
) {
    if pts.len() < 3 {
        return;
    }
    let mut mesh = Mesh::default();
    mesh.colored_vertex(center, center_col);
    for &p in pts {
        mesh.colored_vertex(p, edge_col);
    }
    let n = pts.len();
    for i in 0..n {
        let v1 = (1 + i) as u32;
        let v2 = (1 + ((i + 1) % n)) as u32;
        mesh.add_triangle(0, v1, v2);
    }
    painter.add(Shape::mesh(mesh));
}

/// Paints a smooth circular arc polyline from `a0` to `a1` (radians).
fn paint_rad_arc(
    painter: &Painter,
    center: Pos2,
    radius: f32,
    a0: f32,
    a1: f32,
    segments: usize,
    stroke: Stroke,
) {
    let segs = segments.max(2);
    let mut pts = Vec::with_capacity(segs + 1);
    for i in 0..=segs {
        let a = a0 + (a1 - a0) * (i as f32 / segs as f32);
        pts.push(pos2(center.x + radius * a.cos(), center.y + radius * a.sin()));
    }
    painter.line(pts, stroke);
}

/// Paints the canonical **Synaptix Hex Seal** (platform & engineering tool security mark):
/// pointy-top 6-sided metallic shield (`-TAU/4 + k*TAU/6`, outer `r` + inner `0.7r`),
/// dark vertical gradient fill, accent outer stroke (`0.6`), hairline inner stroke (`0.16`),
/// pulsing 4-point star (`outer = 0.5r`, `inner = 0.17r`, `3.2s` sine pulse),
/// plus subtle rotating 4-segment scanning arc (`r * 1.38`, `3.6s` revolution) and
/// soft expanding pulse ring (`4.5s` cadence) when `animated` is enabled.
pub fn paint_synaptix_hex_seal(
    ui: &Ui,
    center: Pos2,
    radius: f32,
    accent: Color32,
    animated: bool,
) {
    if radius <= 1.0 {
        return;
    }
    let ctx = ui.ctx();
    let p = ui.painter();
    let hl = hairline(ctx);
    let t = if animated {
        ctx.input(|i| i.time) as f32
    } else {
        0.0
    };

    let mut hex_outer = [center; 6];
    let mut hex_inner = [center; 6];
    for k in 0..6 {
        let a = -FRAC_PI_2 + (k as f32) * (TAU / 6.0);
        let (sin_a, cos_a) = a.sin_cos();
        hex_outer[k] = pos2(center.x + radius * cos_a, center.y + radius * sin_a);
        hex_inner[k] = pos2(
            center.x + radius * 0.70 * cos_a,
            center.y + radius * 0.70 * sin_a,
        );
    }

    // Restrained ambient halo behind larger animated shields
    if animated && radius >= 14.0 {
        p.circle_filled(center, radius * 1.45, accent.gamma_multiply(0.05));
        p.circle_filled(center, radius * 1.15, accent.gamma_multiply(0.07));
    }

    // Dark obsidian metallic vertical gradient fill inside the outer hexagon
    let shield_top = Color32::from_rgb(0x21, 0x29, 0x3A);
    let shield_bot = Color32::from_rgb(0x0B, 0x0E, 0x15);
    let min_y = center.y - radius;
    let span_y = (radius * 2.0).max(1.0);
    let mut hex_mesh = Mesh::default();
    hex_mesh.colored_vertex(center, lerp_color(shield_top, shield_bot, 0.45));
    for &pt in &hex_outer {
        let frac = ((pt.y - min_y) / span_y).clamp(0.0, 1.0);
        hex_mesh.colored_vertex(pt, lerp_color(shield_top, shield_bot, frac));
    }
    for k in 0..6 {
        hex_mesh.add_triangle(0, (1 + k) as u32, (1 + ((k + 1) % 6)) as u32);
    }
    p.add(Shape::mesh(hex_mesh));

    // Accent outer stroke (0.6 opacity)
    let outer_sw = (radius * 0.055).clamp(1.0, 1.4);
    let mut outer_loop = Vec::with_capacity(7);
    outer_loop.extend_from_slice(&hex_outer);
    outer_loop.push(hex_outer[0]);
    p.line(outer_loop, Stroke::new(outer_sw, accent.gamma_multiply(0.60)));

    // Hairline inner hexagon stroke (0.16 opacity)
    let frost = Color32::from_rgb(0xE6, 0xEA, 0xF2);
    let mut inner_loop = Vec::with_capacity(7);
    inner_loop.extend_from_slice(&hex_inner);
    inner_loop.push(hex_inner[0]);
    p.line(inner_loop, Stroke::new(hl.max(0.75), frost.gamma_multiply(0.16)));

    // Pulsing 4-point center star (outer = 0.5r, inner = 0.17r, 3.2s sine pulse)
    let pulse = if animated {
        0.5 + 0.5 * (t * TAU / 3.2).sin()
    } else {
        0.55
    };
    let star_pts = build_four_point_star(center, radius * 0.50, radius * 0.17, 0.0);

    // Soft core aura under the star
    p.circle_filled(
        center,
        radius * 0.56,
        accent.gamma_multiply(0.10 + 0.10 * pulse),
    );
    let star_core = lerp_color(accent, Color32::WHITE, 0.65 + 0.15 * pulse);
    let star_tip = accent.gamma_multiply(0.82 + 0.14 * pulse);
    paint_star_fan(p, center, &star_pts, star_core, star_tip);

    // Optional rotating 4-segment scanning arc (r * 1.38, 3.6s revolution) + expanding pulse ring (4.5s)
    if animated {
        let a0 = t * TAU / 3.6;
        let arc_r = radius * 1.38;
        let arc_sw = (radius * 0.052).clamp(1.0, 1.35);
        for k in 0..4 {
            let kf = k as f32;
            let seg_start = a0 - 0.35 * (kf + 1.0);
            let seg_end = a0 - 0.35 * kf;
            let alpha = 0.70 * (1.0 - 0.25 * kf);
            paint_rad_arc(
                p,
                center,
                arc_r,
                seg_start,
                seg_end,
                6,
                Stroke::new(arc_sw, accent.gamma_multiply(alpha)),
            );
        }

        let phase = (t % 4.5) / 1.6;
        if phase < 1.0 {
            let ring_r = radius * (1.05 + 0.68 * ease_out_cubic(phase));
            let ring_alpha = 0.32 * (1.0 - phase);
            p.circle_stroke(
                center,
                ring_r,
                Stroke::new(hl.max(0.85), accent.gamma_multiply(ring_alpha)),
            );
        }

        request_anim_repaint(ctx, 33);
    }
}

/// Paints the canonical **Ether Crest** (4-point star / astrolabe sigil):
/// outer subtle track (`0.80 * r`, `0.18` opacity), rotating dashed ring (`44s` ambient or `14s` compact spinner),
/// 4 cardinal ticks, breathing 4-point star (`0°->180°->0°`, `scale 1->1.03`, `9s` ease-in-out),
/// inner ring + solid core + bright center + restrained layered radial glow.
pub fn paint_ether_crest(
    ui: &Ui,
    center: Pos2,
    radius: f32,
    accent: Color32,
    animated: bool,
    compact_spinner: bool,
) {
    if radius <= 1.0 {
        return;
    }
    let ctx = ui.ctx();
    let p = ui.painter();
    let hl = hairline(ctx);
    let t = if animated {
        ctx.input(|i| i.time) as f32
    } else {
        0.0
    };

    let breathe = if animated {
        0.5 - 0.5 * (t * TAU / 9.0).cos()
    } else {
        0.0
    };
    let scale = 1.0 + 0.03 * breathe;
    let opacity = 0.88 + 0.12 * breathe;
    let outer_r = radius * 0.80;

    // Subtle layered radial glow behind the sigil (restrained, no neon bloom)
    if !compact_spinner {
        p.circle_filled(
            center,
            radius * 0.93,
            accent.gamma_multiply(0.055 * (0.8 + 0.2 * breathe)),
        );
        p.circle_filled(
            center,
            radius * 0.56,
            accent.gamma_multiply(0.075 * (0.85 + 0.15 * breathe)),
        );
    } else {
        p.circle_filled(center, radius * 0.85, accent.gamma_multiply(0.08));
    }

    // Outer subtle circular track (0.80 * r, 0.18 opacity)
    let track_sw = (radius * 0.032).clamp(hl, 1.35);
    p.circle_stroke(
        center,
        outer_r,
        Stroke::new(track_sw, accent.gamma_multiply(0.18)),
    );

    // Rotating dashed outer ring (44s ambient, 14s compact spinner)
    let spin_period = if compact_spinner { 14.0 } else { 44.0 };
    let spin = if animated {
        t * TAU / spin_period
    } else {
        0.0
    };
    let dash_sw = (radius * 0.038).clamp(hl.max(0.9), 1.5);
    let dash_col = accent.gamma_multiply(0.48);

    if compact_spinner || radius < 14.0 {
        // Crisp 12-dash ring for compact spinners
        for k in 0..12 {
            let a0 = spin + (k as f32) * (TAU / 12.0);
            let a1 = a0 + (TAU / 12.0) * 0.54;
            paint_rad_arc(p, center, outer_r, a0, a1, 3, Stroke::new(dash_sw, dash_col));
        }
    } else {
        // Canonical double-dash astrolabe ring (36 slots, skipping every 3rd slot)
        for k in 0..36 {
            if k % 3 == 2 {
                continue;
            }
            let a0 = spin + (k as f32) * (TAU / 36.0);
            let a1 = a0 + (TAU / 36.0) * 0.80;
            paint_rad_arc(p, center, outer_r, a0, a1, 3, Stroke::new(dash_sw, dash_col));
        }
    }

    // 4 cardinal ticks at N/E/S/W
    let tick_in = if compact_spinner {
        radius * 0.66
    } else {
        radius * 0.616
    };
    let tick_sw = (radius * 0.036).clamp(hl.max(0.85), 1.4);
    let tick_col = accent.gamma_multiply(0.56);
    for k in 0..4 {
        let a = (k as f32) * FRAC_PI_2;
        let (sin_a, cos_a) = a.sin_cos();
        p.line_segment(
            [
                pos2(center.x + tick_in * cos_a, center.y + tick_in * sin_a),
                pos2(center.x + outer_r * cos_a, center.y + outer_r * sin_a),
            ],
            Stroke::new(tick_sw, tick_col),
        );
    }

    // Breathing 4-point star ("shuriken"): 0° -> 180° -> 0° (or steady spin for compact spinner)
    let star_rot = if animated {
        if compact_spinner {
            t * TAU / 14.0
        } else {
            breathe * TAU * 0.5
        }
    } else {
        0.0
    };
    let star_outer = radius * 0.683 * scale;
    let star_inner = radius * 0.283 * scale;
    let star_pts = build_four_point_star(center, star_outer, star_inner, star_rot);

    paint_star_fan(
        p,
        center,
        &star_pts,
        accent.gamma_multiply(0.20 * opacity),
        accent.gamma_multiply(0.14 * opacity),
    );
    let star_sw = (radius * 0.042).clamp(0.95, 1.9);
    let mut star_loop = Vec::with_capacity(9);
    star_loop.extend_from_slice(&star_pts);
    star_loop.push(star_pts[0]);
    p.line(
        star_loop,
        Stroke::new(star_sw, accent.gamma_multiply(0.92 * opacity)),
    );

    // Inner ring (0.267 * r) for standard crest
    if !compact_spinner && radius >= 12.0 {
        p.circle_stroke(
            center,
            radius * 0.267,
            Stroke::new(track_sw, accent.gamma_multiply(0.52)),
        );
    }

    // Solid core (0.13 * r) + bright center (0.055 * r)
    let core_r = (radius * 0.13).max(1.2);
    let center_r = (radius * 0.055).max(0.7);
    let bright_center = lerp_color(accent, Color32::WHITE, 0.72);
    p.circle_filled(center, core_r, accent.gamma_multiply(0.92));
    p.circle_filled(center, center_r, bright_center.gamma_multiply(0.95));

    if animated {
        request_anim_repaint(ctx, 33);
    }
}
