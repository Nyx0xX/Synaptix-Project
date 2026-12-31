shader_type spatial;
render_mode unshaded, blend_mix, depth_draw_never, cull_disabled;

// Subtle surface micro-foam & volcanic magma ring shader.
// - Water mode (is_lava < 0.5): ultra-soft translucent white spray crest only (ZERO dark
//   cartoon bullseye trough rings — primary normal ripples live in rf_realistic_water.gdshader).
// - Lava mode (is_lava >= 0.5): glowing molten magma ring.
uniform vec4 ripple_color = vec4(0.94, 0.98, 1.0, 0.42);
uniform float progress : hint_range(0.0, 1.0) = 0.0;
uniform float is_lava = 0.0;
uniform float stretch_factor = 1.0;

#include "res://shaders/atmosphere/rf_atmosphere.gdshaderinc"

void fragment() {
	vec2 p = UV * 2.0 - vec2(1.0);
	p.x /= max(0.75, stretch_factor);
	float r = length(p);
	if (r > 1.0) {
		discard;
	}

	float t = clamp(progress, 0.0, 1.0);
	float fade = pow(1.0 - t, 1.45) * (1.0 - smoothstep(0.78, 1.0, r));
	float lead = mix(0.14, 0.88, t);
	float inner = max(0.05, lead - 0.24);

	float c1 = exp(-pow((r - lead) / 0.042, 2.0));
	float c2 = exp(-pow((r - inner) / 0.055, 2.0)) * 0.45 * smoothstep(0.10, 0.34, t);
	float crest = clamp(c1 + c2, 0.0, 1.0);
	if (is_lava >= 0.5 && atm_mode > 0.5) {
		// The crust breaks open in uneven pieces and closes again. No clean ring.
		float a = texture(atm_weather_tex, p * 0.23 + stretch_factor * 7.0).r;
		float b = texture(atm_weather_tex, p * 0.71 + stretch_factor * 3.0).g;
		float open = smoothstep(0.42, 0.62, a * 0.55 + b * 0.45 + 0.16 * (1.0 - t)) * (1.0 - smoothstep(0.35 + 0.45 * t, 0.62 + 0.45 * t, r));
		crest = open * (0.55 + 0.45 * b);
	}

	float alpha = crest * ripple_color.a * fade;
	if (alpha < 0.01) {
		discard;
	}

	if (is_lava >= 0.5) {
		ALBEDO = atm_mode > 0.5 ? mix(vec3(1.0, 0.16, 0.02), vec3(1.0, 0.62, 0.18), crest * (1.0 - t)) * 1.7 : vec3(1.0, 0.52, 0.12);
		ALPHA = clamp(alpha * 1.75, 0.0, 0.88);
	} else {
		ALBEDO = ripple_color.rgb * atm_particle_light();
		ALPHA = clamp(alpha, 0.0, 0.45);
	}
}
