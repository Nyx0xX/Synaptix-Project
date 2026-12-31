shader_type spatial;
render_mode blend_mix, depth_draw_opaque, cull_back, diffuse_burley, specular_schlick_ggx;

// RF Online AoP 4.15 Authentic Map Shader (Zero Extra Draw Calls):
// - Combines base diffuse texture (`UV`) + single-atlas `*Lgt.r3t` baked lightmap (`UV2`, `D3DTOP_MODULATE2X`)
//   + triplanar world-space turf/stone micro-detail grain fading smoothly over camera distance.

uniform sampler2D albedo_tex : source_color, filter_linear_mipmap_anisotropic, repeat_enable;
uniform sampler2D lightmap_atlas_tex : filter_linear, repeat_disable;
uniform sampler2D detail_tex : filter_linear_mipmap_anisotropic, repeat_enable;
uniform vec4 albedo_tint : source_color = vec4(1.0);
uniform int lighting_mode = 1;
uniform float lightmap_strength : hint_range(0.0, 1.0) = 1.0;
uniform float detail_strength : hint_range(0.0, 1.0) = 0.0;
uniform float detail_world_scale : hint_range(0.05, 4.0) = 0.45;
uniform float roughness_val : hint_range(0.0, 1.0) = 0.82;
uniform float metallic_val : hint_range(0.0, 1.0) = 0.08;

#include "res://shaders/atmosphere/rf_atmosphere.gdshaderinc"

varying vec3 v_world_pos;
varying vec3 v_world_nrm;

void vertex() {
	v_world_pos = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz;
	v_world_nrm = normalize((MODEL_MATRIX * vec4(NORMAL, 0.0)).xyz);
}

void fragment() {
	vec4 base_c = texture(albedo_tex, UV) * albedo_tint;
	vec3 baked_lgt = vec3(1.0);
	if (lighting_mode == 1) {
		baked_lgt = texture(lightmap_atlas_tex, UV2).rgb * 2.0;
	} else if (lighting_mode == 2) {
		baked_lgt = COLOR.rgb * 2.0;
	}

	vec3 an = abs(normalize(v_world_nrm));
	vec3 w = max(an - vec3(0.2), vec3(0.0001));
	w /= (w.x + w.y + w.z);
	vec3 det_xz = texture(detail_tex, v_world_pos.xz * detail_world_scale).rgb;
	vec3 det_xy = texture(detail_tex, v_world_pos.xy * detail_world_scale).rgb;
	vec3 det_zy = texture(detail_tex, v_world_pos.zy * detail_world_scale).rgb;
	vec3 det_rgb = det_xz * w.y + det_xy * w.z + det_zy * w.x;

	float cam_dist = length(CAMERA_POSITION_WORLD - v_world_pos);
	float fade = 1.0 - smoothstep(14.0, 58.0, cam_dist);
	float det_mod = mix(1.0, clamp(det_rgb.g * 2.0, 0.68, 1.34), detail_strength * fade);

	vec3 ground_light = mix(vec3(1.0), atm_relight(baked_lgt), lightmap_strength) * atm_cloud_shadow(v_world_pos);
	vec3 col_out = base_c.rgb * ground_light * det_mod;
	float rough_out = roughness_val;
	atm_ground(col_out, rough_out, ground_light, normalize((INV_VIEW_MATRIX * vec4(NORMAL, 0.0)).xyz), v_world_pos);
	ALBEDO = col_out;
	ROUGHNESS = rough_out;
	METALLIC = metallic_val;
}
