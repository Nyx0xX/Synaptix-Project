shader_type spatial;
render_mode cull_disabled;

// Authentic RF Online 4.15 Volcanic Lava Surface Shader (`Cauldron01` `v_lava_01..04`)
// Uses the authentic converted RF 4.15 lava texture with dual-axis molten UV flow,
// incandescent orange-gold magma veins, subtle heat shimmer, and full Godot fog integration.

uniform sampler2D albedo_tex : source_color, filter_linear_mipmap, repeat_enable;
// R = distance to the next crack, G = noise, BA = slope of the crust
uniform sampler2D crust_tex : filter_linear_mipmap_anisotropic, repeat_enable, hint_default_white;
uniform float flow_speed_a = 0.032;
uniform float flow_speed_b = -0.021;
uniform float emission_strength = 1.85;
#include "res://shaders/atmosphere/rf_atmosphere.gdshaderinc"
uniform vec3 hot_vein_color : source_color = vec3(1.0, 0.56, 0.12);
uniform vec3 deep_crust_color : source_color = vec3(0.28, 0.06, 0.03);


varying vec3 v_world_pos;
varying vec3 v_world_nrm;

void vertex() {
	v_world_pos = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz;
	v_world_nrm = (MODEL_MATRIX * vec4(NORMAL, 0.0)).xyz;
}

// Colour of glowing rock: dark red, orange, then yellow.
vec3 heat_color(float t) {
	return mix(mix(vec3(0.30, 0.012, 0.002), vec3(1.0, 0.085, 0.006), smoothstep(0.05, 0.50, t)), vec3(1.0, 0.31, 0.035), smoothstep(0.50, 1.0, t));
}

void fragment() {
	if (atm_mode > 0.5) {
		// Metres instead of the mesh UV, which stretches one tile over 5 to 155 m.
		vec3 g = normalize(v_world_nrm);
		g *= g.y < 0.0 ? -1.0 : 1.0;
		float steep = 1.0 - smoothstep(0.35, 0.65, g.y);
		vec2 p = steep > 0.5 ? vec2(abs(g.x) > abs(g.z) ? v_world_pos.z : v_world_pos.x, v_world_pos.y) : v_world_pos.xz;
		vec2 run = steep > 0.5 ? vec2(0.0, 0.55) : vec2(-0.10, -0.06) - g.xz * 0.6;
		float dist = distance(CAMERA_POSITION_WORLD, v_world_pos);

		// Large slow fields decide where the lake lies open and where it has cooled over.
		vec2 field = texture(atm_weather_tex, p * 0.0125 - TIME * vec2(0.0011, 0.0007)).rg;
		float pulse = sin(TIME * 0.55 + field.g * 21.0) * 0.5 + 0.5;
		float hot = smoothstep(0.30, 0.95, field.r * 0.75 + field.g * 0.35) * mix(1.0, 0.6, steep);

		// The plates ride on the flow. Two copies fade into each other, so nothing ever stretches.
		vec2 wobble = (texture(crust_tex, p * 0.045 + TIME * 0.006).gg - 0.5) * 0.55;
		float cycle = TIME * 0.055 + field.g * 0.35;
		vec2 turn = fract(vec2(cycle, cycle + 0.5));
		float swap = abs(turn.x * 2.0 - 1.0);
		vec2 q0 = (p + wobble + run * (turn.x - 0.5) * 7.0) / 15.0;
		vec2 q1 = (p + wobble + run * (turn.y - 0.5) * 7.0) / 15.0 + 0.43;
		vec4 plate = mix(texture(crust_tex, q0), texture(crust_tex, q1), swap);
		vec4 small = mix(texture(crust_tex, q0 * 3.1 + 0.2), texture(crust_tex, q1 * 3.1 + 0.2), swap);

		// Temperature: open seams between plates, fine cracks across them, bare melt in the hot fields.
		float seam = 1.0 - smoothstep(0.03, 0.15 + 0.30 * hot, plate.r);
		float crack = (1.0 - smoothstep(0.02, 0.22, small.r)) * smoothstep(0.62, 0.20, plate.r);
		float melt = smoothstep(0.62, 1.15, hot + small.g * 0.35 - plate.r * 0.35);
		float heat = max(max(seam * (0.62 + 0.38 * hot), crack * (0.30 + 0.42 * hot)), melt * (0.55 + 0.35 * small.g));
		// The original RF texture still gives the rock and the melt their pattern.
		vec3 art = texture(albedo_tex, p * 0.085 + wobble * 0.05).rgb;
		float grain = dot(art, vec3(0.299, 0.587, 0.114));
		heat = clamp(heat * (0.80 + 0.22 * pulse) * (0.62 + 1.1 * grain) + 0.10 + 0.22 * hot * (1.0 - plate.r), 0.0, 1.0);
		vec3 rock = mix(vec3(0.018, 0.014, 0.013), vec3(0.060, 0.045, 0.040), small.g) * (0.55 + 0.9 * grain);
		ALBEDO = mix(rock, art * 0.10, heat);

		vec2 slope = ((plate.ba - 0.5) * 0.9 + (small.ba - 0.5) * 0.7) * (1.0 - heat * 0.7) * (1.0 - smoothstep(40.0, 160.0, dist));
		// Relief goes into the colour. Writing NORMAL or a detailed ROUGHNESS makes the engine run
		// this whole shader a second time in its depth pass, 1.5 ms on an integrated GPU.
		ALBEDO *= clamp(1.0 - dot(slope, atm_key_dir.xz) * 1.6, 0.35, 1.8);

		// Glow carries through daylight and leads the scene at night and under storm clouds.
		float dark = 1.0 - atm_bake.x * atm_bake.w;
		EMISSION = heat_color(heat) * pow(heat, 1.6) * emission_strength * mix(1.40, 1.08, dark);
		ROUGHNESS = 0.9;
		SPECULAR = 0.22 * (1.0 - heat);
	} else {
		// Classic look, unchanged.
		vec2 uv_a = UV + vec2(TIME * flow_speed_a, TIME * flow_speed_a * 0.55);
		vec2 uv_b = UV * 1.37 + vec2(TIME * flow_speed_b * 0.7, TIME * flow_speed_b);

		// Subtle heat-wave UV warp driven by authentic texture channels
		vec3 tex_a = texture(albedo_tex, uv_a).rgb;
		vec2 warp = (tex_a.rg - vec2(0.5)) * 0.045;
		vec3 tex_b = texture(albedo_tex, uv_b + warp).rgb;

		vec3 blended = mix(tex_a, tex_b, 0.45);
		float luma = dot(blended, vec3(0.299, 0.587, 0.114));
		float pulse = 0.88 + 0.12 * sin(TIME * 2.1 + (UV.x + UV.y) * 6.2831);

		// Bright molten veins glow orange-gold while cooler crust stays dark volcanic basalt
		float vein_mask = smoothstep(0.22, 0.72, luma);
		vec3 base_col = mix(deep_crust_color, blended * 1.15, vein_mask);
		vec3 magma_glow = mix(blended * vec3(1.15, 0.42, 0.10), hot_vein_color, vein_mask) * (0.45 + 0.85 * vein_mask) * pulse;

		ALBEDO = base_col;
		EMISSION = magma_glow * emission_strength * mix(1.35, 1.0, atm_bake.x);
		ROUGHNESS = mix(0.68, 0.22, vein_mask);
		METALLIC = 0.05;
	}
}
