shader_type spatial;
render_mode unshaded, cull_disabled, depth_draw_never, blend_add;

// Pure White / Cool-Silver Wind-Pressure Wave Ring (`TraversalVfxPool`):
// Used for Jump Takeoff (`0.85x`), Double-Jump Mid-Air Burst (`1.15x` double-ring),
// and Hero Impact Shockwave (`2.1x`). Features radial wind streaks and crisp leading-edge
// pressure falloff with zero green tint.

uniform vec4 ring_color : source_color = vec4(0.95, 0.98, 1.0, 0.76);
uniform float progress : hint_range(0.0, 1.0) = 0.0;
uniform float streak_freq : hint_range(4.0, 32.0) = 14.0;

void fragment() {
	vec2 p = UV * 2.0 - vec2(1.0);
	float r = length(p);
	float ang = atan(p.y, p.x);

	float lead_r = mix(0.32, 0.96, 1.0 - pow(1.0 - progress, 2.2));
	float band_w = mix(0.22, 0.10, progress);

	float outer_edge = 1.0 - smoothstep(lead_r - 0.02, lead_r + 0.03, r);
	float inner_wake = smoothstep(lead_r - band_w, lead_r, r);
	float ring_band = outer_edge * inner_wake;

	// Wispy azimuthal wind streaks rotating slightly as the wave expands
	float streak1 = 0.65 + 0.35 * sin(ang * streak_freq + progress * 5.2);
	float streak2 = 0.72 + 0.28 * cos(ang * (streak_freq * 0.5 + 3.0) - progress * 3.8);
	float core_rim = smoothstep(lead_r - 0.045, lead_r, r) * outer_edge;

	float fade = pow(clamp(1.0 - progress, 0.0, 1.0), 1.35);
	float alpha = clamp((ring_band * streak1 * streak2 * 0.78 + core_rim * 0.65) * fade * ring_color.a, 0.0, 1.0);

	ALBEDO = ring_color.rgb * (1.0 + core_rim * 0.45);
	ALPHA = alpha;
}
