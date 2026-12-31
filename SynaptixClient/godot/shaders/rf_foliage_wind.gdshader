shader_type spatial;
render_mode cull_disabled, depth_draw_opaque, diffuse_burley, specular_schlick_ggx;

// Zero-CPU GPU Wind Sway Shader for Static RF 4.15 Foliage & Grass MultiMeshInstance3D Batches:
// - Keeps the mesh base anchored while displacing upper tips quadratically
//   using per-instance world position phase (`MODEL_MATRIX[3].xz`) so thousands of blades sway out-of-phase.

uniform sampler2D albedo_tex : source_color, filter_linear_mipmap_anisotropic, repeat_enable;
uniform vec4 albedo_tint : source_color = vec4(1.0);
uniform float alpha_scissor : hint_range(0.05, 0.95) = 0.42;
uniform float sway_amplitude : hint_range(0.0, 0.5) = 0.085;
uniform float sway_speed : hint_range(0.0, 8.0) = 1.85;
uniform float sway_base_y = 0.0;
uniform float sway_height_ref = 1.60;
uniform vec2 fade_range = vec2(0.0);
varying float coverage;
varying vec2 v_weather;                // rain and snow on this spot
#include "res://shaders/atmosphere/rf_atmosphere.gdshaderinc"
uniform float roughness_val : hint_range(0.0, 1.0) = 0.84;

void vertex() {
	float h_norm = clamp((VERTEX.y - sway_base_y) / max(0.001, sway_height_ref), 0.0, 1.0);
	float distance_m = distance(CAMERA_POSITION_WORLD, MODEL_MATRIX[3].xyz);
	coverage = fade_range.y > fade_range.x
		? clamp((fade_range.y - distance_m) / (fade_range.y - fade_range.x), 0.0, 1.0)
		: 1.0;
	float h_quad = h_norm * h_norm;
	float phase = TIME * sway_speed + MODEL_MATRIX[3].x * 0.43 + MODEL_MATRIX[3].z * 0.37;
	float gust = sin(phase) + 0.35 * sin(phase * 2.17 + 1.1);
	float sway = sway_amplitude * min(atm_wind.z, 1.8);
	VERTEX.x += gust * sway * h_quad;
	VERTEX.z += cos(phase * 0.83 + 0.6) * (sway * 0.65) * h_quad;
	v_weather = vec2(0.0);
	if (!IN_SHADOW_PASS && atm_wet.x + atm_wet.z > 0.004) {
		// Measured above the plant, so its own leaves do not count as a roof.
		vec3 top = (MODEL_MATRIX * vec4(0.0, sway_base_y + sway_height_ref, 0.0, 1.0)).xyz;
		v_weather = vec2(atm_wet.x, atm_wet.z * smoothstep(0.15, 0.9, h_norm)) * atm_open_sky(top);
	}
}

void fragment() {
	vec4 tex_c = texture(albedo_tex, UV) * albedo_tint * COLOR;
	// Dither per-instance fade without switching opaque cutouts to alpha blending.
	float threshold = fract(52.982 * fract(dot(floor(FRAGCOORD.xy), vec2(0.06711, 0.00584))));
	if (tex_c.a < alpha_scissor || coverage <= threshold) {
		discard;
	}
	float frost = clamp(v_weather.y * 1.5 - 0.35 * tex_c.g, 0.0, 0.85);
	tex_c.rgb = mix(tex_c.rgb * (1.0 - 0.28 * v_weather.x), vec3(0.80, 0.84, 0.90), frost);
	ALBEDO = tex_c.rgb;
	ROUGHNESS = mix(roughness_val, 0.5, v_weather.x * (1.0 - frost));
	METALLIC = 0.0;
	if (atm_mode > 0.5) {
		BACKLIGHT = tex_c.rgb * 0.30;
	}
}
