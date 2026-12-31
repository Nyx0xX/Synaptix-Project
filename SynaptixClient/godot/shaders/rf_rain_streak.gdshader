shader_type spatial;
render_mode unshaded, blend_mix, depth_draw_never, cull_disabled;

// Camera-following layered rain streak shader (AMD iGPU safe).
// Supports authentic RF t_rain02.png (dark RGB, opaque alpha) via luminance-to-alpha
// extraction, plus a clean procedural streak fallback when no texture is bound.
uniform sampler2D rain_tex : filter_linear, repeat_enable;
uniform bool use_rain_tex = false;
uniform vec4 rain_color = vec4(0.84, 0.91, 0.98, 0.72);
uniform float fall_speed = 24.0;
uniform float volume_height = 32.0;
uniform float wind_lean_x = 0.08;
uniform float wind_lean_z = 0.03;
uniform float fade_near = 1.6;
uniform float fade_far = 52.0;
uniform float opacity_scale = 1.0;
uniform float drift = 0.0;             // 1 = drops also travel with the wind
uniform vec2 streak = vec2(1.0);       // width and length factor
uniform float taa_gain = 1.0;          // TAA averages fast thin streaks away; this makes up for it
uniform float quad_width = 0.0;        // metres, 0 = keep thin streaks as they are

#include "res://shaders/atmosphere/rf_atmosphere.gdshaderinc"
#include "res://shaders/atmosphere/rf_roof.gdshaderinc"

varying float v_cam_dist;
varying float v_seed;
varying float v_thin;

void vertex() {
	// INSTANCE_CUSTOM: x = phase [0..1], y = speed mult, z = streak height mult, w = opacity mult
	float phase = INSTANCE_CUSTOM.x;
	float spd_mult = max(0.55, INSTANCE_CUSTOM.y);
	float len_mult = max(0.65, INSTANCE_CUSTOM.z);
	v_seed = INSTANCE_CUSTOM.w;

	// Wrap drop vertically inside camera-centered volume height
	float half_h = volume_height * 0.5;
	float fall_off = mod(phase * volume_height - TIME * fall_speed * spd_mult, volume_height) - half_h;

	vec3 inst_origin = MODEL_MATRIX[3].xyz;
	inst_origin.y += fall_off;
	inst_origin.xz += vec2(wind_lean_x, wind_lean_z) * fall_off * drift;

	// Cylindrical Y-axis billboard facing camera while preserving raindrop vertical slant
	vec3 to_cam = CAMERA_POSITION_WORLD - inst_origin;
	to_cam.y = 0.0;
	float dist_xz = length(to_cam);
	vec3 fwd = (dist_xz > 0.001) ? (to_cam / dist_xz) : vec3(0.0, 0.0, 1.0);
	vec3 up = normalize(vec3(wind_lean_x, 1.0, wind_lean_z));
	vec3 right = normalize(cross(up, fwd));

	// A streak never gets thinner than a pixel. It turns fainter instead, so it does not flicker.
	float wide = streak.x;
	v_thin = 1.0;
	if (quad_width > 0.0) {
		float pixel = 4.2 * length(CAMERA_POSITION_WORLD - inst_origin) / (abs(PROJECTION_MATRIX[1][1]) * VIEWPORT_SIZE.y);
		float need = max(quad_width * wide, pixel);
		v_thin = quad_width * wide / need;
		wide = need / quad_width;
	}
	vec3 world_pos = inst_origin + right * VERTEX.x * wide + up * (VERTEX.y * len_mult * streak.y);
	v_cam_dist = length(CAMERA_POSITION_WORLD - world_pos);
	POSITION = under_roof(inst_origin) ? vec4(2.0, 2.0, 2.0, 1.0) : PROJECTION_MATRIX * VIEW_MATRIX * vec4(world_pos, 1.0);
}

void fragment() {
	float mask = 0.0;
	if (use_rain_tex) {
		vec4 tex = texture(rain_tex, UV);
		// t_rain02.png has RGB mean ~0.08 and A = 1.0; extract luminance cleanly for daylight visibility
		float luma = max(tex.r, max(tex.g, tex.b));
		mask = smoothstep(0.035, 0.24, luma);
	} else {
		float dx = abs(UV.x - 0.5) * 2.0;
		float dy = abs(UV.y - 0.5) * 2.0;
		float core = 1.0 - smoothstep(0.08, 0.72, dx);
		float taper = 1.0 - smoothstep(0.25, 1.0, dy);
		mask = core * taper;
	}

	float near_fade = smoothstep(fade_near * 0.5, fade_near, v_cam_dist);
	float far_fade = 1.0 - smoothstep(fade_far * 0.55, fade_far, v_cam_dist);
	float alpha = mask * rain_color.a * opacity_scale * clamp(v_seed, 0.55, 1.15) * near_fade * far_fade * sqrt(v_thin);

	if (alpha < 0.01) {
		discard;
	}

	ALBEDO = rain_color.rgb * atm_particle_light() * taa_gain;
	ALPHA = clamp(alpha, 0.0, 0.88);
}
