shader_type spatial;
render_mode blend_mix, depth_draw_opaque, cull_back, diffuse_burley, specular_schlick_ggx;

// Forward+ 4K PBR shader for RF Online AoP 4.15 equipment & weapons (`_NOR`, `_SEQ`, `_REF` sidecars)
// with authentic `+4..+7` Talic elemental Fresnel rim resonance.
// Note: `hint_default_white` ensures untextured fallback surfaces preserve metallic `albedo_tint`
// instead of sampling `(0, 0, 0, 1)` black!

uniform sampler2D albedo_tex : source_color, hint_default_white, filter_linear_mipmap_anisotropic;
uniform sampler2D normal_tex : hint_normal, filter_linear_mipmap_anisotropic;
uniform sampler2D specular_mask_tex : hint_default_white, filter_linear_mipmap_anisotropic;

uniform vec4 albedo_tint : source_color = vec4(1.0);
uniform float metallic_base : hint_range(0.0, 1.0) = 0.58;
uniform float roughness_base : hint_range(0.04, 1.0) = 0.30;
uniform float normal_scale : hint_range(0.0, 2.0) = 1.0;

// Talic upgrade tier (0..7) & elemental color (Ignis=Cinder, Favor=Frost, Keen=Gold, Sovereign=Pale Gold)
uniform int talic_level : hint_range(0, 7) = 6;
uniform vec4 talic_color : source_color = vec4(0.847, 0.690, 0.396, 1.0);
uniform float pulse_speed : hint_range(0.0, 6.0) = 1.85;

void fragment() {
	vec4 base = texture(albedo_tex, UV) * albedo_tint;
	float spec_mask = texture(specular_mask_tex, UV).r;

	ALBEDO = base.rgb;
	METALLIC = clamp(metallic_base * spec_mask, 0.0, 1.0);
	ROUGHNESS = clamp(roughness_base, 0.04, 1.0);
	NORMAL_MAP = texture(normal_tex, UV).rgb;
	NORMAL_MAP_DEPTH = normal_scale;

	if (talic_level >= 4) {
		float tier_factor = float(talic_level - 3) / 4.0; // +4 -> 0.25 .. +7 -> 1.0
		float ndotv = clamp(dot(NORMAL, VIEW), 0.0, 1.0);
		// Tight edge-grazing Fresnel exponent keeps the weapon's diffuse texture sharp & metallic in the interior
		float fresnel = pow(1.0 - ndotv, mix(4.2, 2.8, tier_factor));
		float wave = 0.80 + 0.20 * sin(TIME * pulse_speed + UV.y * 8.0);
		float energy = tier_factor * (0.85 + 1.55 * tier_factor) * fresnel * wave;
		EMISSION = talic_color.rgb * energy;
	}
}
