//! Interactive 3D Lit Preview Stage for Synaptix Studio Sprite Inspector.
//!
//! Powered by `eframe::egui_glow::CallbackFn` (`eframe::glow::HasContext`) with a
//! zero-panic software perspective-projected `egui::Mesh` fallback if OpenGL
//! shader compilation or context initialization fails.

use crate::emblems;
use eframe::egui::{
    self, pos2, Color32, CursorIcon, Mesh, Pos2, Rect, Sense, Shape, Stroke, TextureId, Ui,
};
use eframe::egui_glow;
use eframe::glow::{self, HasContext};
use std::f32::consts::TAU;
use std::sync::{Arc, Mutex};

/// Default hero camera yaw (radians) — three-quarter presentation angle.
pub const DEFAULT_YAW: f32 = -0.35;
/// Default hero camera pitch (radians).
pub const DEFAULT_PITCH: f32 = 0.22;
/// Default hero camera distance.
pub const DEFAULT_DIST: f32 = 2.6;

const MIN_PITCH: f32 = -1.15;
const MAX_PITCH: f32 = 1.15;
const MIN_DIST: f32 = 1.5;
const MAX_DIST: f32 = 5.0;
const TURNTABLE_SPEED_RAD_S: f32 = 0.42;

/// Shared CPU-side RGBA texture staging buffer for safe GPU upload on the GL thread.
pub struct StageTextureUpload {
    pub generation: u64,
    pub source_key: u64,
    pub width: u32,
    pub height: u32,
    pub rgba: Vec<u8>,
}

impl Default for StageTextureUpload {
    fn default() -> Self {
        Self {
            generation: 0,
            source_key: 0,
            width: 0,
            height: 0,
            rgba: Vec::new(),
        }
    }
}

/// Interactive state and renderer handle for the 3D Lit Preview Stage.
pub struct Stage3dState {
    pub yaw: f32,
    pub pitch: f32,
    pub dist: f32,
    vel_yaw: f32,
    vel_pitch: f32,
    reset_target: Option<(f32, f32, f32)>,
    pub turntable: bool,
    dragging: bool,
    last_time: Option<f64>,
    backdrop_rgb: [f32; 3],
    backdrop_checker: bool,
    texture_upload: Arc<Mutex<StageTextureUpload>>,
    gl_renderer: Arc<Mutex<GlStageRenderer>>,
}

impl Default for Stage3dState {
    fn default() -> Self {
        Self {
            yaw: DEFAULT_YAW,
            pitch: DEFAULT_PITCH,
            dist: DEFAULT_DIST,
            vel_yaw: 0.0,
            vel_pitch: 0.0,
            reset_target: None,
            turntable: true,
            dragging: false,
            last_time: None,
            backdrop_rgb: [0.067, 0.078, 0.110],
            backdrop_checker: false,
            texture_upload: Arc::new(Mutex::new(StageTextureUpload::default())),
            gl_renderer: Arc::new(Mutex::new(GlStageRenderer::default())),
        }
    }
}

impl Stage3dState {
    /// Smoothly animates the camera back to the default three-quarter hero angle.
    pub fn reset_view(&mut self) {
        self.vel_yaw = 0.0;
        self.vel_pitch = 0.0;
        self.reset_target = Some((DEFAULT_YAW, DEFAULT_PITCH, DEFAULT_DIST));
    }

    /// Configures the substrate color / checkerboard drawn behind transparent sprite pixels on the card face.
    pub fn set_card_backdrop(&mut self, rgb: [f32; 3], checker: bool) {
        self.backdrop_rgb = rgb;
        self.backdrop_checker = checker;
    }

    /// Stages new RGBA pixels for GPU upload only when `source_key` changes.
    pub fn sync_texture(&mut self, source_key: u64, width: u32, height: u32, rgba: &[u8]) {
        if width == 0 || height == 0 {
            return;
        }
        let expected = (width as usize)
            .saturating_mul(height as usize)
            .saturating_mul(4);
        if rgba.len() < expected {
            return;
        }
        if let Ok(mut upload) = self.texture_upload.lock() {
            if upload.source_key == source_key
                && upload.width == width
                && upload.height == height
                && upload.generation > 0
            {
                return;
            }
            upload.source_key = source_key;
            upload.width = width;
            upload.height = height;
            upload.rgba.clear();
            upload.rgba.extend_from_slice(&rgba[..expected]);
            upload.generation = upload.generation.wrapping_add(1).max(1);
        }
    }

    /// Clears staged texture data (e.g. when no document is loaded).
    pub fn clear_texture(&mut self) {
        if let Ok(mut upload) = self.texture_upload.lock() {
            if upload.width != 0 || upload.height != 0 {
                upload.source_key = 0;
                upload.width = 0;
                upload.height = 0;
                upload.rgba.clear();
                upload.generation = upload.generation.wrapping_add(1).max(1);
            }
        }
    }

    /// Returns `true` if the OpenGL path failed and the software `egui::Mesh` fallback is active.
    pub fn is_using_fallback(&self) -> bool {
        self.gl_renderer
            .lock()
            .ok()
            .map(|r| r.failed)
            .unwrap_or(false)
    }

    /// Returns `true` if the 3D stage has ongoing motion (turntable, inertia, or camera reset tween).
    pub fn needs_animation(&self) -> bool {
        self.turntable
            || self.reset_target.is_some()
            || self.vel_yaw.abs() > 0.0015
            || self.vel_pitch.abs() > 0.0015
    }

    /// Deletes all owned OpenGL objects cleanly on shutdown.
    pub fn destroy_gl(&mut self, gl: Option<&glow::Context>) {
        let Some(gl) = gl else { return };
        if let Ok(mut renderer) = self.gl_renderer.lock() {
            renderer.destroy(gl);
        }
    }

    /// Renders the interactive 3D lit inspection stage inside `rect`.
    ///
    /// `fallback_tex` and `fallback_uv` are used only if OpenGL initialization fails and the
    /// software perspective-projected `egui::Mesh` fallback renders instead.
    pub fn paint(
        &mut self,
        ui: &mut Ui,
        rect: Rect,
        aspect_hint: f32,
        fallback_tex: Option<(TextureId, Rect)>,
    ) {
        if rect.width() < 2.0 || rect.height() < 2.0 {
            return;
        }

        let resp = ui.interact(
            rect,
            ui.scope_id().with("synaptix_stage_3d_viewport"),
            Sense::click_and_drag(),
        );

        let now = ui.input(|i| i.time);
        let dt = match self.last_time {
            Some(prev) => ((now - prev) as f32).clamp(0.001, 0.05),
            None => 0.016,
        };
        self.last_time = Some(now);

        if resp.hovered() {
            ui.ctx().set_cursor_icon(if resp.dragged() {
                CursorIcon::Grabbing
            } else {
                CursorIcon::Grab
            });
        }

        // 1. Drag-to-orbit with velocity capture for inertia
        if resp.dragged_by(egui::PointerButton::Primary) {
            let delta = resp.drag_delta();
            self.dragging = true;
            self.reset_target = None;
            let dyaw = -delta.x * 0.0085;
            let dpitch = delta.y * 0.0075;
            self.yaw = wrap_angle(self.yaw + dyaw);
            self.pitch = (self.pitch + dpitch).clamp(MIN_PITCH, MAX_PITCH);
            self.vel_yaw = dyaw / dt.max(0.008);
            self.vel_pitch = dpitch / dt.max(0.008);
        } else {
            self.dragging = false;
        }

        // 2. Scroll-to-zoom camera distance (only when pointer hovers the 3D viewport itself, not HUD overlays)
        if resp.hovered() {
            let scroll_y = ui.input(|i| i.smooth_scroll_delta.y);
            if scroll_y.abs() > 0.1 {
                self.reset_target = None;
                self.dist = (self.dist - scroll_y * 0.0032).clamp(MIN_DIST, MAX_DIST);
            }
        }

        // 3. Double-click to smoothly reset to default hero angle
        if resp.double_clicked() {
            self.reset_view();
        }

        // 4. Advance camera reset tween, inertial damping, or turntable auto-spin
        if let Some((tyaw, tpitch, tdist)) = self.reset_target {
            let alpha = 1.0 - (-dt * 9.5).exp();
            let diff_yaw = shortest_angle_diff(self.yaw, tyaw);
            self.yaw = wrap_angle(self.yaw + diff_yaw * alpha);
            self.pitch += (tpitch - self.pitch) * alpha;
            self.dist += (tdist - self.dist) * alpha;
            if diff_yaw.abs() < 0.002
                && (tpitch - self.pitch).abs() < 0.002
                && (tdist - self.dist).abs() < 0.004
            {
                self.yaw = tyaw;
                self.pitch = tpitch;
                self.dist = tdist;
                self.reset_target = None;
            }
        } else if !self.dragging {
            if self.vel_yaw.abs() > 0.0015 || self.vel_pitch.abs() > 0.0015 {
                self.yaw = wrap_angle(self.yaw + self.vel_yaw * dt);
                self.pitch = (self.pitch + self.vel_pitch * dt).clamp(MIN_PITCH, MAX_PITCH);
                let damp = (-dt * 6.5).exp();
                self.vel_yaw *= damp;
                self.vel_pitch *= damp;
                if self.vel_yaw.abs() <= 0.0015 {
                    self.vel_yaw = 0.0;
                }
                if self.vel_pitch.abs() <= 0.0015 {
                    self.vel_pitch = 0.0;
                }
            } else if self.turntable {
                self.yaw = wrap_angle(self.yaw - TURNTABLE_SPEED_RAD_S * dt);
            }
        }

        // Idle CPU discipline: repaint ONLY while active animation/turntable/inertia is running AND window active
        if self.needs_animation() && emblems::is_window_active(ui.ctx()) {
            emblems::request_anim_repaint(ui.ctx(), 16);
        }

        let card_aspect = aspect_hint.clamp(0.25, 4.0);
        let use_fallback = self.is_using_fallback();

        if use_fallback {
            self.render_software_fallback(ui, rect, card_aspect, fallback_tex);
            return;
        }

        let yaw = self.yaw;
        let pitch = self.pitch;
        let dist = self.dist;
        let backdrop_rgb = self.backdrop_rgb;
        let backdrop_checker = self.backdrop_checker;
        let renderer_arc = Arc::clone(&self.gl_renderer);
        let upload_arc = Arc::clone(&self.texture_upload);

        let callback = egui::PaintCallback {
            rect,
            callback: Arc::new(egui_glow::CallbackFn::new(move |info, painter| {
                let gl = painter.gl();
                if let Ok(mut renderer) = renderer_arc.lock() {
                    renderer.paint(
                        gl,
                        &info,
                        &upload_arc,
                        StageDrawParams {
                            yaw,
                            pitch,
                            dist,
                            card_aspect,
                            backdrop_rgb,
                            backdrop_checker,
                        },
                    );
                }
            })),
        };
        ui.painter().add(callback);
    }

    /// Graceful zero-panic software 3D perspective-projected lit `egui::Mesh` fallback.
    fn render_software_fallback(
        &self,
        ui: &mut Ui,
        rect: Rect,
        card_aspect: f32,
        fallback_tex: Option<(TextureId, Rect)>,
    ) {
        let painter = ui.painter_at(rect);

        // 1. Studio dark slate-obsidian backdrop gradient (#0B0E14 -> #141923)
        emblems::paint_vertical_gradient(
            &painter,
            rect,
            Color32::from_rgb(0x0B, 0x0E, 0x14),
            Color32::from_rgb(0x14, 0x19, 0x23),
        );

        let vp_aspect = (rect.width() / rect.height().max(1.0)).max(0.1);
        let cam = CameraRig::from_orbit(self.yaw, self.pitch, self.dist, vp_aspect);

        // 2. Projected architectural perspective floor grid at y = -0.92
        let floor_y = -0.92;
        let grid_extent = 3;
        let grid_step = 0.65;
        let grid_col = Color32::from_rgba_unmultiplied(0x28, 0x30, 0x41, 110);
        let hairline_w = emblems::hairline(ui.ctx());
        for i in -grid_extent..=grid_extent {
            let offset = i as f32 * grid_step;
            let limit = grid_extent as f32 * grid_step;
            if let (Some(a), Some(b)) = (
                cam.project_to_rect(Vec3::new(-limit, floor_y, offset), rect),
                cam.project_to_rect(Vec3::new(limit, floor_y, offset), rect),
            ) {
                painter.line_segment([a.0, b.0], Stroke::new(hairline_w, grid_col));
            }
            if let (Some(a), Some(b)) = (
                cam.project_to_rect(Vec3::new(offset, floor_y, -limit), rect),
                cam.project_to_rect(Vec3::new(offset, floor_y, limit), rect),
            ) {
                painter.line_segment([a.0, b.0], Stroke::new(hairline_w, grid_col));
            }
        }

        // Subtle studio teal pedestal glow under card
        if let Some((ped_center, _)) = cam.project_to_rect(Vec3::new(0.0, floor_y, 0.0), rect) {
            let glow_r = (rect.height() * 0.14).clamp(24.0, 96.0);
            painter.circle_filled(
                ped_center,
                glow_r,
                Color32::from_rgba_unmultiplied(0x2E, 0xC4, 0xB6, 16),
            );
            painter.circle_filled(
                ped_center,
                glow_r * 0.55,
                Color32::from_rgba_unmultiplied(0x05, 0x07, 0x0A, 115),
            );
        }

        // 3. Build convex beveled slab mesh, backface-cull & painter-sort triangles
        let (verts, indices) = build_beveled_slab_mesh(card_aspect);
        let key_dir = Vec3::new(0.55, 0.72, 0.85).normalized();
        let rim_dir = Vec3::new(-0.65, 0.45, -0.75).normalized();

        struct ProjectedTri {
            depth: f32,
            p: [Pos2; 3],
            uv: [Pos2; 3],
            col: [Color32; 3],
            textured: bool,
        }

        let mut tris: Vec<ProjectedTri> = Vec::with_capacity(indices.len() / 3);
        for tri in indices.chunks_exact(3) {
            let (Some(v0), Some(v1), Some(v2)) = (
                verts.get(tri[0] as usize),
                verts.get(tri[1] as usize),
                verts.get(tri[2] as usize),
            ) else {
                continue;
            };
            let Some((s0, z0)) = cam.project_to_rect(Vec3::from_arr(v0.pos), rect) else {
                continue;
            };
            let Some((s1, z1)) = cam.project_to_rect(Vec3::from_arr(v1.pos), rect) else {
                continue;
            };
            let Some((s2, z2)) = cam.project_to_rect(Vec3::from_arr(v2.pos), rect) else {
                continue;
            };

            // Screen-space signed area (Y-down in egui -> CW in screen space corresponds to CCW in Y-up NDC)
            let cross = (s1.x - s0.x) * (s2.y - s0.y) - (s1.y - s0.y) * (s2.x - s0.x);
            if cross >= 0.0 {
                continue;
            }

            let is_front = v0.face_kind < 0.5;
            let shade = |v: &StageVertex| -> Color32 {
                let pos = Vec3::from_arr(v.pos);
                let n = Vec3::from_arr(v.normal).normalized();
                let view = (cam.eye - pos).normalized();
                let ndotl = n.dot(key_dir).max(0.0);
                let rim = n.dot(rim_dir).max(0.0);
                let fresnel = (1.0 - n.dot(view).max(0.0)).powf(3.0);
                let half_v = (key_dir + view).normalized();
                let spec = n.dot(half_v).max(0.0).powf(28.0);

                if is_front && fallback_tex.is_some() {
                    let lift = (0.78 + 0.24 * ndotl + 0.10 * spec).clamp(0.0, 1.0);
                    let r = (lift * 255.0).clamp(0.0, 255.0) as u8;
                    let g = ((lift + 0.05 * fresnel) * 255.0).clamp(0.0, 255.0) as u8;
                    let b = ((lift + 0.05 * fresnel) * 255.0).clamp(0.0, 255.0) as u8;
                    Color32::from_rgb(r, g, b)
                } else {
                    let base = if v.face_kind < 1.5 {
                        [0.10, 0.13, 0.18]
                    } else {
                        [0.075, 0.095, 0.135]
                    };
                    let r = base[0] * (0.45 + 0.65 * ndotl) + 0.06 * rim + 0.18 * spec + 0.04 * fresnel;
                    let g = base[1] * (0.45 + 0.65 * ndotl) + 0.24 * rim + 0.20 * spec + 0.12 * fresnel;
                    let b = base[2] * (0.45 + 0.65 * ndotl) + 0.22 * rim + 0.21 * spec + 0.11 * fresnel;
                    Color32::from_rgb(
                        (r.clamp(0.0, 1.0) * 255.0) as u8,
                        (g.clamp(0.0, 1.0) * 255.0) as u8,
                        (b.clamp(0.0, 1.0) * 255.0) as u8,
                    )
                }
            };

            let map_uv = |uv: [f32; 2]| -> Pos2 {
                if let Some((_, uv_rect)) = fallback_tex {
                    pos2(
                        uv_rect.left() + uv[0] * uv_rect.width(),
                        uv_rect.top() + uv[1] * uv_rect.height(),
                    )
                } else {
                    pos2(uv[0], uv[1])
                }
            };

            tris.push(ProjectedTri {
                depth: (z0 + z1 + z2) / 3.0,
                p: [s0, s1, s2],
                uv: [map_uv(v0.uv), map_uv(v1.uv), map_uv(v2.uv)],
                col: [shade(v0), shade(v1), shade(v2)],
                textured: is_front && fallback_tex.is_some(),
            });
        }

        // Draw far-to-near
        tris.sort_by(|a, b| b.depth.total_cmp(&a.depth));

        let mut solid_mesh = Mesh::default();
        let mut tex_mesh = fallback_tex.map(|(tid, _)| Mesh::with_texture(tid));

        for t in &tris {
            if t.textured {
                if let Some(tm) = tex_mesh.as_mut() {
                    let base = tm.vertices.len() as u32;
                    for i in 0..3 {
                        tm.vertices.push(egui::epaint::Vertex {
                            pos: t.p[i],
                            uv: t.uv[i],
                            color: t.col[i],
                        });
                    }
                    tm.indices.extend_from_slice(&[base, base + 1, base + 2]);
                }
            } else {
                let base = solid_mesh.vertices.len() as u32;
                for i in 0..3 {
                    solid_mesh.vertices.push(egui::epaint::Vertex {
                        pos: t.p[i],
                        uv: egui::epaint::WHITE_UV,
                        color: t.col[i],
                    });
                }
                solid_mesh
                    .indices
                    .extend_from_slice(&[base, base + 1, base + 2]);
            }
        }

        if !solid_mesh.indices.is_empty() {
            painter.add(Shape::mesh(solid_mesh));
        }
        if let Some(tm) = tex_mesh {
            if !tm.indices.is_empty() {
                painter.add(Shape::mesh(tm));
            }
        }
    }
}

struct StageDrawParams {
    yaw: f32,
    pitch: f32,
    dist: f32,
    card_aspect: f32,
    backdrop_rgb: [f32; 3],
    backdrop_checker: bool,
}

#[derive(Default)]
struct GlStageRenderer {
    initialized: bool,
    failed: bool,
    backdrop_program: Option<glow::Program>,
    card_program: Option<glow::Program>,
    backdrop_vao: Option<glow::VertexArray>,
    backdrop_vbo: Option<glow::Buffer>,
    card_vao: Option<glow::VertexArray>,
    card_vbo: Option<glow::Buffer>,
    card_ebo: Option<glow::Buffer>,
    card_index_count: i32,
    mesh_aspect: f32,
    texture: Option<glow::Texture>,
    uploaded_gen: u64,
    has_texture_data: bool,
}

impl GlStageRenderer {
    fn ensure_init(&mut self, gl: &glow::Context, initial_aspect: f32) -> bool {
        if self.failed {
            return false;
        }
        if self.initialized {
            return true;
        }

        match self.init_gl(gl, initial_aspect) {
            Ok(()) => {
                self.initialized = true;
                true
            }
            Err(_) => {
                self.destroy(gl);
                self.failed = true;
                false
            }
        }
    }

    fn init_gl(&mut self, gl: &glow::Context, initial_aspect: f32) -> Result<(), String> {
        let backdrop_prog = compile_program_with_fallback(
            gl,
            BACKDROP_VERT_330,
            BACKDROP_FRAG_330,
            BACKDROP_VERT_140,
            BACKDROP_FRAG_140,
            &[(0, "a_pos")],
        )?;
        let card_prog = compile_program_with_fallback(
            gl,
            CARD_VERT_330,
            CARD_FRAG_330,
            CARD_VERT_140,
            CARD_FRAG_140,
            &[
                (0, "a_pos"),
                (1, "a_normal"),
                (2, "a_uv"),
                (3, "a_face_kind"),
            ],
        )?;

        unsafe {
            // Backdrop fullscreen triangle
            let b_vao = gl.create_vertex_array()?;
            let b_vbo = gl.create_buffer()?;
            let tri: [f32; 6] = [-1.0, -1.0, 3.0, -1.0, -1.0, 3.0];
            let tri_bytes = f32_slice_to_bytes(&tri);

            gl.bind_vertex_array(Some(b_vao));
            gl.bind_buffer(glow::ARRAY_BUFFER, Some(b_vbo));
            gl.buffer_data_u8_slice(glow::ARRAY_BUFFER, &tri_bytes, glow::STATIC_DRAW);
            gl.enable_vertex_attrib_array(0);
            gl.vertex_attrib_pointer_f32(0, 2, glow::FLOAT, false, 8, 0);
            gl.bind_vertex_array(None);
            gl.bind_buffer(glow::ARRAY_BUFFER, None);

            // Card beveled slab VAO / VBO / EBO
            let c_vao = gl.create_vertex_array()?;
            let c_vbo = gl.create_buffer()?;
            let c_ebo = gl.create_buffer()?;

            self.backdrop_program = Some(backdrop_prog);
            self.card_program = Some(card_prog);
            self.backdrop_vao = Some(b_vao);
            self.backdrop_vbo = Some(b_vbo);
            self.card_vao = Some(c_vao);
            self.card_vbo = Some(c_vbo);
            self.card_ebo = Some(c_ebo);
        }

        self.upload_card_geometry(gl, initial_aspect);
        Ok(())
    }

    fn upload_card_geometry(&mut self, gl: &glow::Context, aspect: f32) {
        let (Some(vao), Some(vbo), Some(ebo)) = (self.card_vao, self.card_vbo, self.card_ebo)
        else {
            return;
        };
        let (verts, indices) = build_beveled_slab_mesh(aspect);
        let v_bytes = vertices_to_bytes(&verts);
        let i_bytes = u16_slice_to_bytes(&indices);
        let stride = (9 * std::mem::size_of::<f32>()) as i32;

        unsafe {
            gl.bind_vertex_array(Some(vao));
            gl.bind_buffer(glow::ARRAY_BUFFER, Some(vbo));
            gl.buffer_data_u8_slice(glow::ARRAY_BUFFER, &v_bytes, glow::DYNAMIC_DRAW);

            gl.bind_buffer(glow::ELEMENT_ARRAY_BUFFER, Some(ebo));
            gl.buffer_data_u8_slice(glow::ELEMENT_ARRAY_BUFFER, &i_bytes, glow::DYNAMIC_DRAW);

            gl.enable_vertex_attrib_array(0);
            gl.vertex_attrib_pointer_f32(0, 3, glow::FLOAT, false, stride, 0);
            gl.enable_vertex_attrib_array(1);
            gl.vertex_attrib_pointer_f32(1, 3, glow::FLOAT, false, stride, 12);
            gl.enable_vertex_attrib_array(2);
            gl.vertex_attrib_pointer_f32(2, 2, glow::FLOAT, false, stride, 24);
            gl.enable_vertex_attrib_array(3);
            gl.vertex_attrib_pointer_f32(3, 1, glow::FLOAT, false, stride, 32);

            gl.bind_vertex_array(None);
            gl.bind_buffer(glow::ARRAY_BUFFER, None);
            gl.bind_buffer(glow::ELEMENT_ARRAY_BUFFER, None);
        }

        self.card_index_count = indices.len() as i32;
        self.mesh_aspect = aspect;
    }

    fn sync_gpu_texture(&mut self, gl: &glow::Context, upload_arc: &Arc<Mutex<StageTextureUpload>>) {
        let Ok(upload) = upload_arc.lock() else {
            return;
        };
        if upload.generation == self.uploaded_gen {
            return;
        }
        self.uploaded_gen = upload.generation;

        if let Some(old) = self.texture.take() {
            unsafe { gl.delete_texture(old) };
        }
        self.has_texture_data = false;

        if upload.width == 0 || upload.height == 0 || upload.rgba.is_empty() {
            return;
        }

        let Ok(tex) = (unsafe { gl.create_texture() }) else {
            return;
        };

        let is_pixel_art = upload.width <= 128 && upload.height <= 128;
        let mag_filter = if is_pixel_art {
            glow::NEAREST as i32
        } else {
            glow::LINEAR as i32
        };

        unsafe {
            gl.active_texture(glow::TEXTURE0);
            gl.bind_texture(glow::TEXTURE_2D, Some(tex));
            gl.pixel_store_i32(glow::UNPACK_ALIGNMENT, 1);
            gl.tex_parameter_i32(
                glow::TEXTURE_2D,
                glow::TEXTURE_MIN_FILTER,
                glow::LINEAR as i32,
            );
            gl.tex_parameter_i32(glow::TEXTURE_2D, glow::TEXTURE_MAG_FILTER, mag_filter);
            gl.tex_parameter_i32(
                glow::TEXTURE_2D,
                glow::TEXTURE_WRAP_S,
                glow::CLAMP_TO_EDGE as i32,
            );
            gl.tex_parameter_i32(
                glow::TEXTURE_2D,
                glow::TEXTURE_WRAP_T,
                glow::CLAMP_TO_EDGE as i32,
            );
            gl.tex_image_2d(
                glow::TEXTURE_2D,
                0,
                glow::RGBA8 as i32,
                upload.width as i32,
                upload.height as i32,
                0,
                glow::RGBA,
                glow::UNSIGNED_BYTE,
                glow::PixelUnpackData::Slice(Some(&upload.rgba)),
            );
            gl.bind_texture(glow::TEXTURE_2D, None);
        }

        self.texture = Some(tex);
        self.has_texture_data = true;
    }

    fn paint(
        &mut self,
        gl: &glow::Context,
        info: &egui::PaintCallbackInfo,
        upload_arc: &Arc<Mutex<StageTextureUpload>>,
        params: StageDrawParams,
    ) {
        if !self.ensure_init(gl, params.card_aspect) {
            return;
        }
        if (self.mesh_aspect - params.card_aspect).abs() > 0.0005 {
            self.upload_card_geometry(gl, params.card_aspect);
        }
        self.sync_gpu_texture(gl, upload_arc);

        let vp = info.viewport_in_pixels();
        if vp.width_px <= 0 || vp.height_px <= 0 {
            return;
        }
        let vp_aspect = (vp.width_px as f32 / vp.height_px as f32).max(0.1);
        let cam = CameraRig::from_orbit(params.yaw, params.pitch, params.dist, vp_aspect);
        let mvp = cam.view_proj;

        unsafe {
            gl.disable(glow::DEPTH_TEST);
            gl.disable(glow::BLEND);

            // Pass 1: Studio dark slate-obsidian backdrop + perspective floor grid + pedestal glow
            if let (Some(prog), Some(vao)) = (self.backdrop_program, self.backdrop_vao) {
                gl.disable(glow::CULL_FACE);
                gl.use_program(Some(prog));
                gl.bind_vertex_array(Some(vao));

                if let Some(loc) = gl.get_uniform_location(prog, "u_cam_pos") {
                    gl.uniform_3_f32(Some(&loc), cam.eye.x, cam.eye.y, cam.eye.z);
                }
                if let Some(loc) = gl.get_uniform_location(prog, "u_cam_right") {
                    gl.uniform_3_f32(Some(&loc), cam.right.x, cam.right.y, cam.right.z);
                }
                if let Some(loc) = gl.get_uniform_location(prog, "u_cam_up") {
                    gl.uniform_3_f32(Some(&loc), cam.up.x, cam.up.y, cam.up.z);
                }
                if let Some(loc) = gl.get_uniform_location(prog, "u_cam_fwd") {
                    gl.uniform_3_f32(Some(&loc), cam.fwd.x, cam.fwd.y, cam.fwd.z);
                }
                if let Some(loc) = gl.get_uniform_location(prog, "u_aspect") {
                    gl.uniform_1_f32(Some(&loc), vp_aspect);
                }
                if let Some(loc) = gl.get_uniform_location(prog, "u_tan_half_fov") {
                    gl.uniform_1_f32(Some(&loc), cam.tan_half_fov);
                }

                gl.draw_arrays(glow::TRIANGLES, 0, 3);
            }

            // Pass 2: Convex Beveled Obsidian 3D Inspection Card with Back-Face Culling
            if let (Some(prog), Some(vao)) = (self.card_program, self.card_vao) {
                gl.enable(glow::CULL_FACE);
                gl.cull_face(glow::BACK);
                gl.front_face(glow::CCW);

                gl.use_program(Some(prog));
                gl.bind_vertex_array(Some(vao));

                if let Some(loc) = gl.get_uniform_location(prog, "u_mvp") {
                    gl.uniform_matrix_4_f32_slice(Some(&loc), false, &mvp);
                }
                if let Some(loc) = gl.get_uniform_location(prog, "u_cam_pos") {
                    gl.uniform_3_f32(Some(&loc), cam.eye.x, cam.eye.y, cam.eye.z);
                }
                if let Some(loc) = gl.get_uniform_location(prog, "u_has_tex") {
                    gl.uniform_1_f32(Some(&loc), if self.has_texture_data { 1.0 } else { 0.0 });
                }
                if let Some(loc) = gl.get_uniform_location(prog, "u_backdrop_rgb") {
                    gl.uniform_3_f32(
                        Some(&loc),
                        params.backdrop_rgb[0],
                        params.backdrop_rgb[1],
                        params.backdrop_rgb[2],
                    );
                }
                if let Some(loc) = gl.get_uniform_location(prog, "u_checker") {
                    gl.uniform_1_f32(Some(&loc), if params.backdrop_checker { 1.0 } else { 0.0 });
                }
                if let Some(loc) = gl.get_uniform_location(prog, "u_tex") {
                    gl.uniform_1_i32(Some(&loc), 0);
                }

                gl.active_texture(glow::TEXTURE0);
                gl.bind_texture(glow::TEXTURE_2D, self.texture);

                gl.draw_elements(glow::TRIANGLES, self.card_index_count, glow::UNSIGNED_SHORT, 0);

                gl.bind_texture(glow::TEXTURE_2D, None);
            }

            // Restore clean GL state for egui_glow
            gl.disable(glow::CULL_FACE);
            gl.bind_vertex_array(None);
            gl.bind_buffer(glow::ARRAY_BUFFER, None);
            gl.bind_buffer(glow::ELEMENT_ARRAY_BUFFER, None);
            gl.use_program(None);
        }
    }

    fn destroy(&mut self, gl: &glow::Context) {
        unsafe {
            if let Some(p) = self.backdrop_program.take() {
                gl.delete_program(p);
            }
            if let Some(p) = self.card_program.take() {
                gl.delete_program(p);
            }
            if let Some(v) = self.backdrop_vao.take() {
                gl.delete_vertex_array(v);
            }
            if let Some(b) = self.backdrop_vbo.take() {
                gl.delete_buffer(b);
            }
            if let Some(v) = self.card_vao.take() {
                gl.delete_vertex_array(v);
            }
            if let Some(b) = self.card_vbo.take() {
                gl.delete_buffer(b);
            }
            if let Some(b) = self.card_ebo.take() {
                gl.delete_buffer(b);
            }
            if let Some(t) = self.texture.take() {
                gl.delete_texture(t);
            }
        }
        self.initialized = false;
        self.has_texture_data = false;
        self.uploaded_gen = 0;
    }
}

fn compile_program_with_fallback(
    gl: &glow::Context,
    vert_330: &str,
    frag_330: &str,
    vert_140: &str,
    frag_140: &str,
    attribs: &[(u32, &str)],
) -> Result<glow::Program, String> {
    if let Ok(prog) = compile_and_link(gl, vert_330, frag_330, &[]) {
        return Ok(prog);
    }
    compile_and_link(gl, vert_140, frag_140, attribs)
}

fn compile_and_link(
    gl: &glow::Context,
    vert_src: &str,
    frag_src: &str,
    attribs: &[(u32, &str)],
) -> Result<glow::Program, String> {
    unsafe {
        let program = gl.create_program()?;
        let vs = gl.create_shader(glow::VERTEX_SHADER)?;
        gl.shader_source(vs, vert_src);
        gl.compile_shader(vs);
        if !gl.get_shader_compile_status(vs) {
            let log = gl.get_shader_info_log(vs);
            gl.delete_shader(vs);
            gl.delete_program(program);
            return Err(format!("Vertex shader compile error: {log}"));
        }

        let fs = gl.create_shader(glow::FRAGMENT_SHADER)?;
        gl.shader_source(fs, frag_src);
        gl.compile_shader(fs);
        if !gl.get_shader_compile_status(fs) {
            let log = gl.get_shader_info_log(fs);
            gl.delete_shader(vs);
            gl.delete_shader(fs);
            gl.delete_program(program);
            return Err(format!("Fragment shader compile error: {log}"));
        }

        gl.attach_shader(program, vs);
        gl.attach_shader(program, fs);
        for &(loc, name) in attribs {
            gl.bind_attrib_location(program, loc, name);
        }
        gl.link_program(program);
        gl.detach_shader(program, vs);
        gl.detach_shader(program, fs);
        gl.delete_shader(vs);
        gl.delete_shader(fs);

        if !gl.get_program_link_status(program) {
            let log = gl.get_program_info_log(program);
            gl.delete_program(program);
            return Err(format!("Program link error: {log}"));
        }
        Ok(program)
    }
}

// ============================================================================
// Pure-Rust 3D Math & Convex Beveled Obsidian Card Mesh Builder
// ============================================================================

#[derive(Clone, Copy, Debug)]
struct Vec3 {
    x: f32,
    y: f32,
    z: f32,
}

impl Vec3 {
    const fn new(x: f32, y: f32, z: f32) -> Self {
        Self { x, y, z }
    }

    const fn from_arr(a: [f32; 3]) -> Self {
        Self {
            x: a[0],
            y: a[1],
            z: a[2],
        }
    }

    const fn to_arr(self) -> [f32; 3] {
        [self.x, self.y, self.z]
    }

    fn dot(self, o: Self) -> f32 {
        self.x * o.x + self.y * o.y + self.z * o.z
    }

    fn cross(self, o: Self) -> Self {
        Self {
            x: self.y * o.z - self.z * o.y,
            y: self.z * o.x - self.x * o.z,
            z: self.x * o.y - self.y * o.x,
        }
    }

    fn length(self) -> f32 {
        self.dot(self).sqrt()
    }

    fn normalized(self) -> Self {
        let len = self.length();
        if len > 1e-6 {
            Self::new(self.x / len, self.y / len, self.z / len)
        } else {
            Self::new(0.0, 0.0, 1.0)
        }
    }
}

impl std::ops::Sub for Vec3 {
    type Output = Self;
    fn sub(self, rhs: Self) -> Self {
        Self::new(self.x - rhs.x, self.y - rhs.y, self.z - rhs.z)
    }
}

impl std::ops::Add for Vec3 {
    type Output = Self;
    fn add(self, rhs: Self) -> Self {
        Self::new(self.x + rhs.x, self.y + rhs.y, self.z + rhs.z)
    }
}

struct CameraRig {
    eye: Vec3,
    right: Vec3,
    up: Vec3,
    fwd: Vec3,
    tan_half_fov: f32,
    view_proj: [f32; 16],
}

impl CameraRig {
    fn from_orbit(yaw: f32, pitch: f32, dist: f32, aspect: f32) -> Self {
        let cp = pitch.cos();
        let sp = pitch.sin();
        let cy = yaw.cos();
        let sy = yaw.sin();

        let eye = Vec3::new(dist * cp * sy, dist * sp, dist * cp * cy);
        let fwd = (Vec3::new(0.0, 0.0, 0.0) - eye).normalized();
        let world_up = Vec3::new(0.0, 1.0, 0.0);
        let right = fwd.cross(world_up).normalized();
        let up = right.cross(fwd).normalized();

        let fov_y = 38.0_f32.to_radians();
        let tan_half_fov = (fov_y * 0.5).tan();
        let f = 1.0 / tan_half_fov.max(1e-4);
        let near = 0.1_f32;
        let far = 40.0_f32;

        // Column-major view matrix
        let view: [f32; 16] = [
            right.x,
            up.x,
            -fwd.x,
            0.0,
            right.y,
            up.y,
            -fwd.y,
            0.0,
            right.z,
            up.z,
            -fwd.z,
            0.0,
            -right.dot(eye),
            -up.dot(eye),
            fwd.dot(eye),
            1.0,
        ];

        // Column-major perspective matrix
        let proj: [f32; 16] = [
            f / aspect.max(0.1),
            0.0,
            0.0,
            0.0,
            0.0,
            f,
            0.0,
            0.0,
            0.0,
            0.0,
            (far + near) / (near - far),
            -1.0,
            0.0,
            0.0,
            (2.0 * far * near) / (near - far),
            0.0,
        ];

        Self {
            eye,
            right,
            up,
            fwd,
            tan_half_fov,
            view_proj: mul_mat4(&proj, &view),
        }
    }

    fn project_to_rect(&self, p: Vec3, rect: Rect) -> Option<(Pos2, f32)> {
        let m = &self.view_proj;
        let cx = m[0] * p.x + m[4] * p.y + m[8] * p.z + m[12];
        let cy = m[1] * p.x + m[5] * p.y + m[9] * p.z + m[13];
        let cz = m[2] * p.x + m[6] * p.y + m[10] * p.z + m[14];
        let cw = m[3] * p.x + m[7] * p.y + m[11] * p.z + m[15];
        if cw <= 0.05 {
            return None;
        }
        let inv_w = 1.0 / cw;
        let ndc_x = cx * inv_w;
        let ndc_y = cy * inv_w;
        let ndc_z = cz * inv_w;
        let sx = rect.left() + (ndc_x * 0.5 + 0.5) * rect.width();
        let sy = rect.top() + (0.5 - ndc_y * 0.5) * rect.height();
        Some((pos2(sx, sy), ndc_z))
    }
}

fn mul_mat4(a: &[f32; 16], b: &[f32; 16]) -> [f32; 16] {
    let mut out = [0.0_f32; 16];
    for col in 0..4 {
        for row in 0..4 {
            out[col * 4 + row] = a[row] * b[col * 4]
                + a[4 + row] * b[col * 4 + 1]
                + a[8 + row] * b[col * 4 + 2]
                + a[12 + row] * b[col * 4 + 3];
        }
    }
    out
}

#[derive(Clone, Copy)]
struct StageVertex {
    pos: [f32; 3],
    normal: [f32; 3],
    uv: [f32; 2],
    face_kind: f32,
}

/// Builds a convex beveled obsidian 3D inspection card slab preserving the sprite aspect ratio.
///
/// Every polygon's winding is verified against its outward normal so `GL_CULL_FACE` (`BACK`, `CCW`)
/// produces exact occlusion without requiring a hardware depth buffer.
fn build_beveled_slab_mesh(aspect: f32) -> (Vec<StageVertex>, Vec<u16>) {
    let aspect = aspect.clamp(0.25, 4.0);
    let max_half = 0.72_f32;
    let (hx, hy) = if aspect >= 1.0 {
        (max_half, (max_half / aspect).max(0.20))
    } else {
        ((max_half * aspect).max(0.20), max_half)
    };
    let hz = 0.052_f32;
    let b = 0.026_f32.min(hx * 0.22).min(hy * 0.22).min(hz * 0.75);
    let ix = hx - b;
    let iy = hy - b;
    let iz = hz - b;

    let mut verts = Vec::with_capacity(96);
    let mut indices = Vec::with_capacity(144);

    // Front artwork face (face_kind = 0.0, UV row 0 = top)
    push_quad(
        &mut verts,
        &mut indices,
        [
            Vec3::new(-ix, -iy, hz),
            Vec3::new(ix, -iy, hz),
            Vec3::new(ix, iy, hz),
            Vec3::new(-ix, iy, hz),
        ],
        [[0.0, 1.0], [1.0, 1.0], [1.0, 0.0], [0.0, 0.0]],
        Vec3::new(0.0, 0.0, 1.0),
        0.0,
    );

    // Back machined obsidian face (face_kind = 2.0)
    push_quad(
        &mut verts,
        &mut indices,
        [
            Vec3::new(ix, -iy, -hz),
            Vec3::new(-ix, -iy, -hz),
            Vec3::new(-ix, iy, -hz),
            Vec3::new(ix, iy, -hz),
        ],
        [[0.0, 1.0], [1.0, 1.0], [1.0, 0.0], [0.0, 0.0]],
        Vec3::new(0.0, 0.0, -1.0),
        2.0,
    );

    // Four flat outer rims (face_kind = 2.0)
    let unit_uv = [[0.0, 0.0], [1.0, 0.0], [1.0, 1.0], [0.0, 1.0]];
    push_quad(
        &mut verts,
        &mut indices,
        [
            Vec3::new(hx, -iy, iz),
            Vec3::new(hx, -iy, -iz),
            Vec3::new(hx, iy, -iz),
            Vec3::new(hx, iy, iz),
        ],
        unit_uv,
        Vec3::new(1.0, 0.0, 0.0),
        2.0,
    );
    push_quad(
        &mut verts,
        &mut indices,
        [
            Vec3::new(-hx, -iy, -iz),
            Vec3::new(-hx, -iy, iz),
            Vec3::new(-hx, iy, iz),
            Vec3::new(-hx, iy, -iz),
        ],
        unit_uv,
        Vec3::new(-1.0, 0.0, 0.0),
        2.0,
    );
    push_quad(
        &mut verts,
        &mut indices,
        [
            Vec3::new(-ix, hy, iz),
            Vec3::new(ix, hy, iz),
            Vec3::new(ix, hy, -iz),
            Vec3::new(-ix, hy, -iz),
        ],
        unit_uv,
        Vec3::new(0.0, 1.0, 0.0),
        2.0,
    );
    push_quad(
        &mut verts,
        &mut indices,
        [
            Vec3::new(-ix, -hy, -iz),
            Vec3::new(ix, -hy, -iz),
            Vec3::new(ix, -hy, iz),
            Vec3::new(-ix, -hy, iz),
        ],
        unit_uv,
        Vec3::new(0.0, -1.0, 0.0),
        2.0,
    );

    // 4 Front chamfer bevels (face_kind = 1.0)
    push_quad(
        &mut verts,
        &mut indices,
        [
            Vec3::new(-ix, iy, hz),
            Vec3::new(ix, iy, hz),
            Vec3::new(ix, hy, iz),
            Vec3::new(-ix, hy, iz),
        ],
        unit_uv,
        Vec3::new(0.0, 1.0, 1.0).normalized(),
        1.0,
    );
    push_quad(
        &mut verts,
        &mut indices,
        [
            Vec3::new(-ix, -hy, iz),
            Vec3::new(ix, -hy, iz),
            Vec3::new(ix, -iy, hz),
            Vec3::new(-ix, -iy, hz),
        ],
        unit_uv,
        Vec3::new(0.0, -1.0, 1.0).normalized(),
        1.0,
    );
    push_quad(
        &mut verts,
        &mut indices,
        [
            Vec3::new(ix, -iy, hz),
            Vec3::new(hx, -iy, iz),
            Vec3::new(hx, iy, iz),
            Vec3::new(ix, iy, hz),
        ],
        unit_uv,
        Vec3::new(1.0, 0.0, 1.0).normalized(),
        1.0,
    );
    push_quad(
        &mut verts,
        &mut indices,
        [
            Vec3::new(-hx, -iy, iz),
            Vec3::new(-ix, -iy, hz),
            Vec3::new(-ix, iy, hz),
            Vec3::new(-hx, iy, iz),
        ],
        unit_uv,
        Vec3::new(-1.0, 0.0, 1.0).normalized(),
        1.0,
    );

    // 4 Back chamfer bevels (face_kind = 1.0)
    push_quad(
        &mut verts,
        &mut indices,
        [
            Vec3::new(ix, iy, -hz),
            Vec3::new(-ix, iy, -hz),
            Vec3::new(-ix, hy, -iz),
            Vec3::new(ix, hy, -iz),
        ],
        unit_uv,
        Vec3::new(0.0, 1.0, -1.0).normalized(),
        1.0,
    );
    push_quad(
        &mut verts,
        &mut indices,
        [
            Vec3::new(ix, -hy, -iz),
            Vec3::new(-ix, -hy, -iz),
            Vec3::new(-ix, -iy, -hz),
            Vec3::new(ix, -iy, -hz),
        ],
        unit_uv,
        Vec3::new(0.0, -1.0, -1.0).normalized(),
        1.0,
    );
    push_quad(
        &mut verts,
        &mut indices,
        [
            Vec3::new(hx, -iy, -iz),
            Vec3::new(ix, -iy, -hz),
            Vec3::new(ix, iy, -hz),
            Vec3::new(hx, iy, -iz),
        ],
        unit_uv,
        Vec3::new(1.0, 0.0, -1.0).normalized(),
        1.0,
    );
    push_quad(
        &mut verts,
        &mut indices,
        [
            Vec3::new(-ix, -iy, -hz),
            Vec3::new(-hx, -iy, -iz),
            Vec3::new(-hx, iy, -iz),
            Vec3::new(-ix, iy, -hz),
        ],
        unit_uv,
        Vec3::new(-1.0, 0.0, -1.0).normalized(),
        1.0,
    );

    // 4 Side corner edge bevels (face_kind = 1.0)
    push_quad(
        &mut verts,
        &mut indices,
        [
            Vec3::new(hx, iy, iz),
            Vec3::new(hx, iy, -iz),
            Vec3::new(ix, hy, -iz),
            Vec3::new(ix, hy, iz),
        ],
        unit_uv,
        Vec3::new(1.0, 1.0, 0.0).normalized(),
        1.0,
    );
    push_quad(
        &mut verts,
        &mut indices,
        [
            Vec3::new(-ix, hy, iz),
            Vec3::new(-ix, hy, -iz),
            Vec3::new(-hx, iy, -iz),
            Vec3::new(-hx, iy, iz),
        ],
        unit_uv,
        Vec3::new(-1.0, 1.0, 0.0).normalized(),
        1.0,
    );
    push_quad(
        &mut verts,
        &mut indices,
        [
            Vec3::new(ix, -hy, iz),
            Vec3::new(ix, -hy, -iz),
            Vec3::new(hx, -iy, -iz),
            Vec3::new(hx, -iy, iz),
        ],
        unit_uv,
        Vec3::new(1.0, -1.0, 0.0).normalized(),
        1.0,
    );
    push_quad(
        &mut verts,
        &mut indices,
        [
            Vec3::new(-hx, -iy, iz),
            Vec3::new(-hx, -iy, -iz),
            Vec3::new(-ix, -hy, -iz),
            Vec3::new(-ix, -hy, iz),
        ],
        unit_uv,
        Vec3::new(-1.0, -1.0, 0.0).normalized(),
        1.0,
    );

    // 8 Corner chamfer triangles (face_kind = 1.0)
    for sx in [-1.0_f32, 1.0] {
        for sy in [-1.0_f32, 1.0] {
            for sz in [-1.0_f32, 1.0] {
                let pz = Vec3::new(sx * ix, sy * iy, sz * hz);
                let px = Vec3::new(sx * hx, sy * iy, sz * iz);
                let py = Vec3::new(sx * ix, sy * hy, sz * iz);
                let n = Vec3::new(sx, sy, sz).normalized();
                push_tri(&mut verts, &mut indices, [pz, px, py], n, 1.0);
            }
        }
    }

    (verts, indices)
}

fn push_quad(
    verts: &mut Vec<StageVertex>,
    indices: &mut Vec<u16>,
    p: [Vec3; 4],
    uv: [[f32; 2]; 4],
    normal: Vec3,
    face_kind: f32,
) {
    let base = verts.len() as u16;
    let n = normal.to_arr();
    for i in 0..4 {
        verts.push(StageVertex {
            pos: p[i].to_arr(),
            normal: n,
            uv: uv[i],
            face_kind,
        });
    }
    let tri_n = (p[1] - p[0]).cross(p[2] - p[0]);
    if tri_n.dot(normal) >= 0.0 {
        indices.extend_from_slice(&[base, base + 1, base + 2, base, base + 2, base + 3]);
    } else {
        indices.extend_from_slice(&[base, base + 2, base + 1, base, base + 3, base + 2]);
    }
}

fn push_tri(
    verts: &mut Vec<StageVertex>,
    indices: &mut Vec<u16>,
    p: [Vec3; 3],
    normal: Vec3,
    face_kind: f32,
) {
    let base = verts.len() as u16;
    let n = normal.to_arr();
    for pos in p {
        verts.push(StageVertex {
            pos: pos.to_arr(),
            normal: n,
            uv: [0.5, 0.5],
            face_kind,
        });
    }
    let tri_n = (p[1] - p[0]).cross(p[2] - p[0]);
    if tri_n.dot(normal) >= 0.0 {
        indices.extend_from_slice(&[base, base + 1, base + 2]);
    } else {
        indices.extend_from_slice(&[base, base + 2, base + 1]);
    }
}

fn f32_slice_to_bytes(vals: &[f32]) -> Vec<u8> {
    let mut out = Vec::with_capacity(vals.len() * 4);
    for &v in vals {
        out.extend_from_slice(&v.to_ne_bytes());
    }
    out
}

fn u16_slice_to_bytes(vals: &[u16]) -> Vec<u8> {
    let mut out = Vec::with_capacity(vals.len() * 2);
    for &v in vals {
        out.extend_from_slice(&v.to_ne_bytes());
    }
    out
}

fn vertices_to_bytes(verts: &[StageVertex]) -> Vec<u8> {
    let mut out = Vec::with_capacity(verts.len() * 36);
    for v in verts {
        for f in [
            v.pos[0],
            v.pos[1],
            v.pos[2],
            v.normal[0],
            v.normal[1],
            v.normal[2],
            v.uv[0],
            v.uv[1],
            v.face_kind,
        ] {
            out.extend_from_slice(&f.to_ne_bytes());
        }
    }
    out
}

fn wrap_angle(a: f32) -> f32 {
    let mut r = (a + std::f32::consts::PI).rem_euclid(TAU) - std::f32::consts::PI;
    if r <= -std::f32::consts::PI {
        r += TAU;
    }
    r
}

fn shortest_angle_diff(from: f32, to: f32) -> f32 {
    wrap_angle(to - from)
}

// ============================================================================
// GLSL Shaders (#version 330 core primary + #version 140 fallback)
// ============================================================================

const BACKDROP_VERT_330: &str = r#"#version 330 core
layout(location = 0) in vec2 a_pos;
out vec2 v_ndc;
void main() {
    v_ndc = a_pos;
    gl_Position = vec4(a_pos, 0.0, 1.0);
}
"#;

const BACKDROP_VERT_140: &str = r#"#version 140
in vec2 a_pos;
out vec2 v_ndc;
void main() {
    v_ndc = a_pos;
    gl_Position = vec4(a_pos, 0.0, 1.0);
}
"#;

const BACKDROP_FRAG_330: &str = r#"#version 330 core
in vec2 v_ndc;
out vec4 frag_color;

uniform vec3 u_cam_pos;
uniform vec3 u_cam_right;
uniform vec3 u_cam_up;
uniform vec3 u_cam_fwd;
uniform float u_aspect;
uniform float u_tan_half_fov;

void main() {
    vec2 uv = v_ndc * 0.5 + 0.5;
    // Studio slate-obsidian gradient (#0B0E14 top -> #141923 bottom)
    vec3 col_top = vec3(0.043, 0.055, 0.078);
    vec3 col_bot = vec3(0.078, 0.098, 0.137);
    vec3 col = mix(col_bot, col_top, smoothstep(0.0, 1.0, uv.y));

    // Subtle radial studio backdrop falloff
    float rad = length(v_ndc * vec2(1.0, 0.85));
    col *= (1.0 - 0.22 * smoothstep(0.35, 1.45, rad));

    // Ray-plane intersection with studio floor y = -0.92
    vec3 ray_dir = normalize(
        u_cam_fwd
        + u_cam_right * (v_ndc.x * u_aspect * u_tan_half_fov)
        + u_cam_up * (v_ndc.y * u_tan_half_fov)
    );

    float floor_y = -0.92;
    if (ray_dir.y < -0.001 && u_cam_pos.y > floor_y) {
        float t = (floor_y - u_cam_pos.y) / ray_dir.y;
        if (t > 0.0 && t < 28.0) {
            vec3 hit = u_cam_pos + ray_dir * t;
            float dist_origin = length(hit.xz);

            // Architectural perspective grid (major + minor)
            vec2 g = hit.xz * 2.0;
            vec2 fw = max(fwidth(g), vec2(0.002));
            vec2 grid_dist = abs(fract(g - 0.5) - 0.5) / fw;
            float line = 1.0 - min(min(grid_dist.x, grid_dist.y), 1.0);

            vec2 major_g = hit.xz * 0.5;
            vec2 major_fw = max(fwidth(major_g), vec2(0.002));
            vec2 major_dist = abs(fract(major_g - 0.5) - 0.5) / major_fw;
            float major_line = 1.0 - min(min(major_dist.x, major_dist.y), 1.0);

            float fade = exp(-dist_origin * 0.38) * smoothstep(22.0, 4.0, t);
            vec3 grid_col = vec3(0.157, 0.188, 0.255);
            vec3 major_col = vec3(0.212, 0.255, 0.345);
            col = mix(col, grid_col, line * 0.28 * fade);
            col = mix(col, major_col, major_line * 0.42 * fade);

            // Restrained Studio Teal (#2EC4B6) pedestal ring + ambient glow
            vec3 teal = vec3(0.180, 0.769, 0.714);
            float ped_glow = exp(-dist_origin * dist_origin * 1.45);
            float ped_ring = smoothstep(0.03, 0.0, abs(dist_origin - 0.88)) * 0.18;
            col += teal * (ped_glow * 0.075 + ped_ring) * smoothstep(14.0, 2.0, t);

            // Soft contact shadow directly under the floating card
            float shadow = exp(-dist_origin * dist_origin * 4.2);
            col *= (1.0 - 0.42 * shadow);
        }
    }

    frag_color = vec4(col, 1.0);
}
"#;

const BACKDROP_FRAG_140: &str = r#"#version 140
in vec2 v_ndc;
out vec4 frag_color;

uniform vec3 u_cam_pos;
uniform vec3 u_cam_right;
uniform vec3 u_cam_up;
uniform vec3 u_cam_fwd;
uniform float u_aspect;
uniform float u_tan_half_fov;

void main() {
    vec2 uv = v_ndc * 0.5 + 0.5;
    vec3 col_top = vec3(0.043, 0.055, 0.078);
    vec3 col_bot = vec3(0.078, 0.098, 0.137);
    vec3 col = mix(col_bot, col_top, smoothstep(0.0, 1.0, uv.y));
    float rad = length(v_ndc * vec2(1.0, 0.85));
    col *= (1.0 - 0.22 * smoothstep(0.35, 1.45, rad));

    vec3 ray_dir = normalize(
        u_cam_fwd
        + u_cam_right * (v_ndc.x * u_aspect * u_tan_half_fov)
        + u_cam_up * (v_ndc.y * u_tan_half_fov)
    );
    float floor_y = -0.92;
    if (ray_dir.y < -0.001 && u_cam_pos.y > floor_y) {
        float t = (floor_y - u_cam_pos.y) / ray_dir.y;
        if (t > 0.0 && t < 28.0) {
            vec3 hit = u_cam_pos + ray_dir * t;
            float dist_origin = length(hit.xz);
            vec2 g = abs(fract(hit.xz * 2.0 - 0.5) - 0.5);
            float line = 1.0 - smoothstep(0.0, 0.035, min(g.x, g.y));
            float fade = exp(-dist_origin * 0.40) * smoothstep(20.0, 3.0, t);
            col = mix(col, vec3(0.18, 0.22, 0.30), line * 0.32 * fade);
            vec3 teal = vec3(0.180, 0.769, 0.714);
            col += teal * exp(-dist_origin * dist_origin * 1.45) * 0.07;
            col *= (1.0 - 0.42 * exp(-dist_origin * dist_origin * 4.2));
        }
    }

    frag_color = vec4(col, 1.0);
}
"#;

const CARD_VERT_330: &str = r#"#version 330 core
layout(location = 0) in vec3 a_pos;
layout(location = 1) in vec3 a_normal;
layout(location = 2) in vec2 a_uv;
layout(location = 3) in float a_face_kind;

uniform mat4 u_mvp;

out vec3 v_world_pos;
out vec3 v_normal;
out vec2 v_uv;
out float v_face_kind;

void main() {
    v_world_pos = a_pos;
    v_normal = a_normal;
    v_uv = a_uv;
    v_face_kind = a_face_kind;
    gl_Position = u_mvp * vec4(a_pos, 1.0);
}
"#;

const CARD_VERT_140: &str = r#"#version 140
in vec3 a_pos;
in vec3 a_normal;
in vec2 a_uv;
in float a_face_kind;

uniform mat4 u_mvp;

out vec3 v_world_pos;
out vec3 v_normal;
out vec2 v_uv;
out float v_face_kind;

void main() {
    v_world_pos = a_pos;
    v_normal = a_normal;
    v_uv = a_uv;
    v_face_kind = a_face_kind;
    gl_Position = u_mvp * vec4(a_pos, 1.0);
}
"#;

const CARD_FRAG_330: &str = r#"#version 330 core
in vec3 v_world_pos;
in vec3 v_normal;
in vec2 v_uv;
in float v_face_kind;

out vec4 frag_color;

uniform vec3 u_cam_pos;
uniform sampler2D u_tex;
uniform float u_has_tex;
uniform vec3 u_backdrop_rgb;
uniform float u_checker;

void main() {
    vec3 N = normalize(v_normal);
    vec3 V = normalize(u_cam_pos - v_world_pos);

    // 3-point studio lighting
    vec3 L_key  = normalize(vec3(0.55, 0.72, 0.85));
    vec3 L_fill = normalize(vec3(-0.62, -0.25, 0.55));
    vec3 L_rim  = normalize(vec3(-0.68, 0.42, -0.78));

    float ndotl_key  = max(dot(N, L_key), 0.0);
    float ndotl_fill = max(dot(N, L_fill), 0.0);
    float ndotl_rim  = max(dot(N, L_rim), 0.0);

    vec3 H_key = normalize(L_key + V);
    vec3 H_rim = normalize(L_rim + V);
    float fresnel = pow(1.0 - max(dot(N, V), 0.0), 3.2);

    vec3 teal = vec3(0.180, 0.769, 0.714);
    vec3 key_col = vec3(0.96, 0.98, 1.00);
    vec3 fill_col = vec3(0.42, 0.50, 0.64);

    if (v_face_kind < 0.5) {
        // Front artwork face with thin recessed obsidian bezel frame
        vec2 edge_d = min(v_uv, 1.0 - v_uv);
        float border_px = min(edge_d.x, edge_d.y);
        float in_frame = smoothstep(0.018, 0.024, border_px);
        float inner_hairline = smoothstep(0.005, 0.0, abs(border_px - 0.020));

        // Calibrated substrate behind transparent sprite pixels
        vec3 sub_col = u_backdrop_rgb;
        if (u_checker > 0.5) {
            vec2 chk = floor(v_uv * 16.0);
            float parity = mod(chk.x + chk.y, 2.0);
            sub_col = mix(vec3(0.118, 0.133, 0.169), vec3(0.165, 0.188, 0.235), parity);
        }

        vec3 art_col = sub_col;
        if (u_has_tex > 0.5) {
            // Map inside bezel so sprite pixels are never cropped by frame
            vec2 art_uv = clamp((v_uv - 0.022) / 0.956, 0.0, 1.0);
            vec4 texel = texture(u_tex, art_uv);
            art_col = mix(sub_col, texel.rgb, texel.a);
        }

        // Preserve accurate sprite color while adding calibrated directional key shading & satin sheen
        float key_shade = 0.78 + 0.26 * ndotl_key + 0.06 * ndotl_fill;
        float spec_art = pow(max(dot(N, H_key), 0.0), 42.0) * 0.14;
        vec3 lit_art = art_col * key_shade + key_col * spec_art + teal * (fresnel * 0.075);

        // Obsidian outer bezel material
        vec3 bezel_base = vec3(0.082, 0.102, 0.141);
        float spec_bezel = pow(max(dot(N, H_key), 0.0), 36.0) * 0.26;
        vec3 lit_bezel = bezel_base * (0.42 + 0.65 * ndotl_key + 0.20 * ndotl_fill)
            + key_col * spec_bezel
            + teal * (ndotl_rim * 0.14 + fresnel * 0.14);

        vec3 col = mix(lit_bezel, lit_art, in_frame);
        col += vec3(0.24, 0.30, 0.40) * inner_hairline * 0.32;
        frag_color = vec4(clamp(col, 0.0, 1.0), 1.0);
    } else if (v_face_kind < 1.5) {
        // 45-degree anodized obsidian chamfer bevels — crisp specular + teal rim sheen
        vec3 base = vec3(0.105, 0.132, 0.182);
        float spec_key = pow(max(dot(N, H_key), 0.0), 48.0) * 0.42;
        float spec_rim = pow(max(dot(N, H_rim), 0.0), 28.0) * 0.28;
        vec3 col = base * (0.38 + 0.72 * ndotl_key)
            + base * fill_col * (0.28 * ndotl_fill)
            + key_col * spec_key
            + teal * (0.24 * ndotl_rim + spec_rim + 0.18 * fresnel);
        frag_color = vec4(clamp(col, 0.0, 1.0), 1.0);
    } else {
        // Side rims & machined obsidian back plate
        vec3 base = vec3(0.068, 0.084, 0.118);
        // Subtle machined hairline frame + brushed grain on back face
        if (N.z < -0.5) {
            vec2 edge_d = min(v_uv, 1.0 - v_uv);
            float d = min(edge_d.x, edge_d.y);
            float frame_line = smoothstep(0.006, 0.0, abs(d - 0.065));
            float grain = 0.008 * sin(v_uv.y * 180.0);
            base += vec3(grain);
            base = mix(base, teal * 0.45, frame_line * 0.38);
        }
        float spec_key = pow(max(dot(N, H_key), 0.0), 32.0) * 0.22;
        vec3 col = base * (0.40 + 0.65 * ndotl_key)
            + base * fill_col * (0.24 * ndotl_fill)
            + key_col * spec_key
            + teal * (0.18 * ndotl_rim + 0.14 * fresnel);
        frag_color = vec4(clamp(col, 0.0, 1.0), 1.0);
    }
}
"#;

const CARD_FRAG_140: &str = r#"#version 140
in vec3 v_world_pos;
in vec3 v_normal;
in vec2 v_uv;
in float v_face_kind;

out vec4 frag_color;

uniform vec3 u_cam_pos;
uniform sampler2D u_tex;
uniform float u_has_tex;
uniform vec3 u_backdrop_rgb;
uniform float u_checker;

void main() {
    vec3 N = normalize(v_normal);
    vec3 V = normalize(u_cam_pos - v_world_pos);

    vec3 L_key  = normalize(vec3(0.55, 0.72, 0.85));
    vec3 L_fill = normalize(vec3(-0.62, -0.25, 0.55));
    vec3 L_rim  = normalize(vec3(-0.68, 0.42, -0.78));

    float ndotl_key  = max(dot(N, L_key), 0.0);
    float ndotl_fill = max(dot(N, L_fill), 0.0);
    float ndotl_rim  = max(dot(N, L_rim), 0.0);
    vec3 H_key = normalize(L_key + V);
    float fresnel = pow(1.0 - max(dot(N, V), 0.0), 3.2);
    vec3 teal = vec3(0.180, 0.769, 0.714);

    if (v_face_kind < 0.5) {
        vec2 edge_d = min(v_uv, 1.0 - v_uv);
        float border_px = min(edge_d.x, edge_d.y);
        float in_frame = smoothstep(0.018, 0.024, border_px);
        vec3 sub_col = u_backdrop_rgb;
        if (u_checker > 0.5) {
            vec2 chk = floor(v_uv * 16.0);
            float parity = mod(chk.x + chk.y, 2.0);
            sub_col = mix(vec3(0.118, 0.133, 0.169), vec3(0.165, 0.188, 0.235), parity);
        }
        vec3 art_col = sub_col;
        if (u_has_tex > 0.5) {
            vec2 art_uv = clamp((v_uv - 0.022) / 0.956, 0.0, 1.0);
            vec4 texel = texture(u_tex, art_uv);
            art_col = mix(sub_col, texel.rgb, texel.a);
        }
        float spec = pow(max(dot(N, H_key), 0.0), 36.0) * 0.12;
        vec3 lit_art = art_col * (0.78 + 0.26 * ndotl_key) + vec3(spec) + teal * (fresnel * 0.07);
        vec3 lit_bezel = vec3(0.085, 0.105, 0.145) * (0.45 + 0.60 * ndotl_key) + teal * (fresnel * 0.14);
        frag_color = vec4(clamp(mix(lit_bezel, lit_art, in_frame), 0.0, 1.0), 1.0);
    } else if (v_face_kind < 1.5) {
        vec3 base = vec3(0.105, 0.132, 0.182);
        float spec = pow(max(dot(N, H_key), 0.0), 40.0) * 0.36;
        vec3 col = base * (0.38 + 0.70 * ndotl_key + 0.20 * ndotl_fill) + vec3(spec) + teal * (0.22 * ndotl_rim + 0.18 * fresnel);
        frag_color = vec4(clamp(col, 0.0, 1.0), 1.0);
    } else {
        vec3 base = vec3(0.068, 0.084, 0.118);
        float spec = pow(max(dot(N, H_key), 0.0), 28.0) * 0.20;
        vec3 col = base * (0.40 + 0.65 * ndotl_key + 0.18 * ndotl_fill) + vec3(spec) + teal * (0.16 * ndotl_rim + 0.14 * fresnel);
        frag_color = vec4(clamp(col, 0.0, 1.0), 1.0);
    }
}
"#;
