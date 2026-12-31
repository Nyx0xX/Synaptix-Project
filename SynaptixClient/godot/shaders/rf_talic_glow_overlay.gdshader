shader_type spatial;
render_mode blend_add, depth_draw_never, cull_disabled, unshaded, shadows_disabled, fog_disabled;

// Talic rim glow for +4..+7, drawn over the weapon's own material (`material_overlay`).
// Both sides are drawn: some mirrored weapon files (dsword_001) lost the glow with cull_back.
// Same formula as rf_weapon_talic_glow.gdshader, but textures, cutouts and roughness stay untouched.

uniform sampler2D albedo_tex : source_color, hint_default_white, filter_linear_mipmap_anisotropic;
uniform float cutoff = 0.0;
uniform int talic_level : hint_range(0, 7) = 0;
uniform vec4 talic_color : source_color = vec4(0.847, 0.690, 0.396, 1.0);
uniform float pulse_speed : hint_range(0.0, 6.0) = 2.0;

void fragment() {
	// Holes in the weapon must not glow.
	if (cutoff > 0.0 && texture(albedo_tex, UV).a < cutoff) {
		discard;
	}
	float tier_factor = clamp(float(talic_level - 3) / 4.0, 0.0, 1.0);
	// abs(): 255 of the 576 weapon files have normals that point inwards. Without it they glow all over.
	float ndotv = clamp(abs(dot(NORMAL, VIEW)), 0.0, 1.0);
	float fresnel = pow(1.0 - ndotv, mix(4.2, 2.8, tier_factor));
	float wave = 0.80 + 0.20 * sin(TIME * pulse_speed + UV.y * 8.0);
	ALBEDO = talic_color.rgb * tier_factor * (0.85 + 1.55 * tier_factor) * fresnel * wave;
}
