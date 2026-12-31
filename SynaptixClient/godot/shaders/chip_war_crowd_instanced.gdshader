shader_type spatial;
render_mode blend_mix, depth_draw_opaque, cull_back, diffuse_burley, specular_schlick_ggx;

// Milestone 3 — 500-Player Chip War GPU-Instanced Warrior Shader (`MultiMesh` Tier-2 Crowd):
// - Zero CPU `Skeleton3D` or `Node3D` cost for `65..500+` warriors (`WarSimulationBots`).
// - `COLOR.rgb` carries per-instance faction / squad armor albedo tint.
// - `INSTANCE_CUSTOM` carries `(anim_phase_rad, stride_amp, talic_energy, hit_flash)`:
//   GPU vertex shader drives procedural upper-torso combat sway & stride bobbing at 120+ FPS.

uniform sampler2D albedo_tex : source_color, filter_linear_mipmap_anisotropic;
uniform bool use_albedo_tex = false;
uniform vec4 base_tint : source_color = vec4(0.75, 0.80, 0.88, 1.0);
uniform vec4 talic_rim_color : source_color = vec4(0.847, 0.690, 0.396, 1.0);
uniform float metallic_val : hint_range(0.0, 1.0) = 0.72;
uniform float roughness_val : hint_range(0.04, 1.0) = 0.32;

varying vec3 v_custom;

void vertex() {
	float phase = INSTANCE_CUSTOM.x + TIME * (3.2 + INSTANCE_CUSTOM.y * 2.6);
	float stride = INSTANCE_CUSTOM.y;
	float height_mask = clamp(VERTEX.y / 1.75, 0.0, 1.0);

	// Subtle GPU-driven combat stride bob + torso twist (zero CPU bone matrix uploads)
	VERTEX.y += abs(sin(phase)) * 0.055 * stride;
	float sway = sin(phase) * 0.075 * stride * height_mask;
	VERTEX.x += sway;
	VERTEX.z += cos(phase) * 0.045 * stride * (1.0 - height_mask);

	v_custom = INSTANCE_CUSTOM.xyz;
}

void fragment() {
	vec3 tex_rgb = use_albedo_tex ? texture(albedo_tex, UV).rgb : vec3(1.0);
	vec3 inst_rgb = COLOR.rgb * base_tint.rgb * tex_rgb;
	ALBEDO = inst_rgb;
	METALLIC = metallic_val;
	ROUGHNESS = roughness_val;

	float ndotv = clamp(dot(NORMAL, VIEW), 0.0, 1.0);
	float fresnel = pow(1.0 - ndotv, 3.2);
	float talic_energy = clamp(v_custom.z, 0.0, 2.5);
	EMISSION = talic_rim_color.rgb * fresnel * talic_energy;
}
