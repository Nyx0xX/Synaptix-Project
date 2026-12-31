shader_type spatial;
render_mode blend_mix, depth_draw_opaque, cull_back, diffuse_burley, specular_schlick_ggx;

// R3M flag 0x40. BSP pair 47 supplies both the original mask UV and
// the layer UV prior to its centered 8.8 scale. Only the atlas uses UV2.

uniform sampler2D base_tex : source_color, filter_linear_mipmap_anisotropic, repeat_enable;
uniform sampler2D layer1_tex : source_color, filter_linear_mipmap_anisotropic, repeat_enable;
uniform sampler2D mask1_tex : source_color, filter_linear_mipmap_anisotropic, repeat_enable;
uniform sampler2D layer2_tex : source_color, filter_linear_mipmap_anisotropic, repeat_enable;
uniform sampler2D mask2_tex : source_color, filter_linear_mipmap_anisotropic, repeat_enable;
uniform sampler2D layer3_tex : source_color, filter_linear_mipmap_anisotropic, repeat_enable;
uniform sampler2D mask3_tex : source_color, filter_linear_mipmap_anisotropic, repeat_enable;
uniform sampler2D lightmap_atlas_tex : filter_linear, repeat_disable;
uniform sampler2D detail_tex : filter_linear_mipmap_anisotropic, repeat_enable;

uniform vec4 albedo_tint : source_color = vec4(1.0);
uniform float has_layer1 = 0.0;
uniform float has_layer2 = 0.0;
uniform float has_layer3 = 0.0;
uniform vec4 uv_scales = vec4(1.0);
uniform int lighting_mode = 1;
uniform float lightmap_strength : hint_range(0.0, 1.0) = 1.0;
uniform float detail_strength : hint_range(0.0, 1.0) = 0.0;
uniform float detail_world_scale : hint_range(0.05, 4.0) = 0.45;
uniform float roughness_val : hint_range(0.0, 1.0) = 0.88;
uniform float metallic_val : hint_range(0.0, 1.0) = 0.03;

#include "res://shaders/atmosphere/rf_atmosphere.gdshaderinc"

varying vec3 v_world_pos;

void vertex() {
	v_world_pos = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz;
}

vec2 layer_uv(vec2 uv, float scale) {
	return (uv - vec2(0.5)) * scale + vec2(0.5);
}

void fragment() {
	vec3 col = texture(base_tex, layer_uv(UV, uv_scales.x)).rgb * albedo_tint.rgb;

	if (has_layer1 > 0.5) {
		vec4 m1 = texture(mask1_tex, UV);
		float w1 = clamp(m1.a, 0.0, 1.0);
		vec3 c1 = texture(layer1_tex, layer_uv(UV, uv_scales.y)).rgb;
		col = mix(col, c1 * m1.rgb, w1);
	}
	if (has_layer2 > 0.5) {
		vec4 m2 = texture(mask2_tex, UV);
		float w2 = clamp(m2.a, 0.0, 1.0);
		vec3 c2 = texture(layer2_tex, layer_uv(UV, uv_scales.z)).rgb;
		col = mix(col, c2 * m2.rgb, w2);
	}
	if (has_layer3 > 0.5) {
		vec4 m3 = texture(mask3_tex, UV);
		float w3 = clamp(m3.a, 0.0, 1.0);
		vec3 c3 = texture(layer3_tex, layer_uv(UV, uv_scales.w)).rgb;
		col = mix(col, c3 * m3.rgb, w3);
	}

	vec3 baked_lgt = vec3(1.0);
	if (lighting_mode == 1) {
		baked_lgt = texture(lightmap_atlas_tex, UV2).rgb * 2.0;
	} else if (lighting_mode == 2) {
		baked_lgt = COLOR.rgb * 2.0;
	}

	vec3 det_rgb = texture(detail_tex, v_world_pos.xz * detail_world_scale).rgb;
	float cam_dist = length(CAMERA_POSITION_WORLD - v_world_pos);
	float fade = 1.0 - smoothstep(14.0, 58.0, cam_dist);
	float det_mod = mix(1.0, clamp(det_rgb.g * 2.0, 0.72, 1.30), detail_strength * fade);

	vec3 ground_light = mix(vec3(1.0), atm_relight(baked_lgt), lightmap_strength) * atm_cloud_shadow(v_world_pos);
	vec3 col_out = col * ground_light * det_mod;
	float rough_out = roughness_val;
	atm_ground(col_out, rough_out, ground_light, normalize((INV_VIEW_MATRIX * vec4(NORMAL, 0.0)).xyz), v_world_pos);
	ALBEDO = col_out;
	ROUGHNESS = rough_out;
	METALLIC = metallic_val;
}
