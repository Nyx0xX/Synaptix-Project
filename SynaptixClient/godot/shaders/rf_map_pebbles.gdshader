shader_type spatial;
render_mode blend_mix, depth_draw_opaque, cull_back, diffuse_burley, specular_schlick_ggx;
// Loose stones on the floor of a remastered map. One instance is a patch of nine stones without collision.
// COLOR: colour of the ground there, a = share of sky. INSTANCE_CUSTOM: baked light there, a = random number.
uniform sampler2DArray lib_col : filter_linear_mipmap, repeat_enable;
uniform float hall_gain = 1.0;
uniform float fade_from = 44.0;
uniform float fade_to = 60.0;

#include "res://shaders/atmosphere/rf_atmosphere.gdshaderinc"

varying flat vec4 v_ground;
varying flat vec4 v_baked;
varying vec3 v_world;

void vertex() {
	vec3 at = MODEL_MATRIX[3].xyz;
	// They sink into the ground with distance, so there is no edge where they begin.
	VERTEX.y -= 0.12 * smoothstep(fade_from, fade_to, distance(CAMERA_POSITION_WORLD, at));
	v_world = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz;
	v_ground = COLOR;
	v_baked = INSTANCE_CUSTOM;
}

void fragment() {
	vec3 baked = v_baked.rgb * 2.0;
	vec3 grain = texture(lib_col, vec3(UV * 1.7 + v_baked.a * 7.0, 0.0)).rgb * 2.0;
	vec3 albedo = v_ground.rgb * grain * 1.15;
	float ao = mix(0.35, 1.0, smoothstep(0.0, 0.7, UV2.x));       // dark where it touches the ground
	vec3 wn = normalize((INV_VIEW_MATRIX * vec4(NORMAL, 0.0)).xyz);
	float side = clamp(0.62 + 0.45 * dot(wn, vec3(0.42, 0.80, 0.43)), 0.35, 1.15);
	vec3 light = atm_relight(baked) * atm_cloud_shadow(v_world) * side * ao;
	vec3 lamp = (baked + vec3(0.040, 0.046, 0.050)) * hall_gain * (1.0 - v_ground.a) * side * ao;
	EMISSION = albedo * lamp;
	albedo *= light;
	float rough = 0.88;
	atm_ground(albedo, rough, light, wn, v_world);
	ALBEDO = albedo;
	ROUGHNESS = rough;
	SPECULAR = 0.35 * v_ground.a;
	AO = ao;
}
