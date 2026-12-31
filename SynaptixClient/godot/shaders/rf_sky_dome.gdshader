shader_type spatial;
render_mode unshaded, cull_disabled, depth_draw_never, blend_mix, fog_disabled;

// Reverse Z: CLIP_SPACE_FAR is 0 (Forward+/Mobile) or -1 (Compatibility).
// Keep depth testing on: the transparent sky pass follows opaque world geometry.

uniform sampler2D albedo_tex : source_color, filter_linear_mipmap, repeat_enable;
uniform vec4 albedo_tint : source_color = vec4(1.0, 1.0, 1.0, 1.0);
uniform bool has_albedo_tex = true;
uniform vec2 uv_manual_offset = vec2(0.0, 0.0);
uniform float uv_angle = 0.0;
uniform float uv_scale = 1.0;
uniform vec2 atlas_grid = vec2(1.0);
uniform float layer_alpha = 1.0;
uniform bool force_opaque = false;

void vertex() {
	vec4 clip_pos = PROJECTION_MATRIX * vec4(mat3(MODELVIEW_MATRIX) * VERTEX, 1.0);
	clip_pos.z = CLIP_SPACE_FAR * clip_pos.w;
	POSITION = clip_pos;
	float c = cos(uv_angle);
	float s = sin(uv_angle);
	UV = (mat2(vec2(c, s), vec2(-s, c)) * (UV - 0.5) * uv_scale + 0.5 + uv_manual_offset) / atlas_grid;
}

void fragment() {
	vec4 tex_col = has_albedo_tex ? texture(albedo_tex, UV) : vec4(1.0);
	vec4 out_col = tex_col * albedo_tint;
	ALBEDO = out_col.rgb;
	ALPHA = (force_opaque ? 1.0 : out_col.a) * layer_alpha;
}
