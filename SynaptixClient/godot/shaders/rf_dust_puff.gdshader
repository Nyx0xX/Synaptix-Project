shader_type spatial;
render_mode unshaded, cull_disabled, depth_draw_never, blend_mix;

// Billowing Surface-Tinted Dust / Smoke Puff & Water Foam Droplet Shader (`TraversalVfxPool`):
// Camera-facing billboard quad with procedural multi-lobe cloud silhouette and soft radial dissipation.

uniform vec4 puff_color : source_color = vec4(0.77, 0.71, 0.62, 0.58);
uniform float progress : hint_range(0.0, 1.0) = 0.0;
uniform float seed_phase : hint_range(0.0, 6.28318) = 0.0;

#include "res://shaders/atmosphere/rf_atmosphere.gdshaderinc"

void vertex() {
	vec3 scale_v = vec3(
		length(MODEL_MATRIX[0].xyz),
		length(MODEL_MATRIX[1].xyz),
		length(MODEL_MATRIX[2].xyz)
	);
	MODELVIEW_MATRIX = VIEW_MATRIX * mat4(
		vec4(normalize(INV_VIEW_MATRIX[0].xyz) * scale_v.x, 0.0),
		vec4(normalize(INV_VIEW_MATRIX[1].xyz) * scale_v.y, 0.0),
		vec4(normalize(INV_VIEW_MATRIX[2].xyz) * scale_v.z, 0.0),
		MODEL_MATRIX[3]
	);
}

void fragment() {
	vec2 p = UV * 2.0 - vec2(1.0);
	float ang = atan(p.y, p.x) + seed_phase + progress * 0.85;
	float r = length(p);

	// Organic 3-harmonic cloud lobe contour so puffs look like billowing dust/smoke, not rigid circles
	float lobe = 0.82
		+ 0.10 * sin(ang * 3.0 + seed_phase)
		+ 0.06 * cos(ang * 5.0 - progress * 2.4)
		+ 0.04 * sin(ang * 7.0 + 1.3);

	float cloud = 1.0 - smoothstep(0.18, lobe, r);
	float soft_core = 1.0 - smoothstep(0.0, lobe * 0.68, r);
	float env_in = smoothstep(0.0, 0.12, progress);
	float env_out = pow(clamp(1.0 - progress, 0.0, 1.0), 1.45);

	float alpha = clamp((cloud * 0.72 + soft_core * 0.28) * env_in * env_out * puff_color.a, 0.0, 1.0);
	vec3 shaded = puff_color.rgb * mix(0.86, 1.12, clamp(0.5 - p.y * 0.5, 0.0, 1.0));

	ALBEDO = shaded * atm_particle_light();
	ALPHA = alpha;
}
