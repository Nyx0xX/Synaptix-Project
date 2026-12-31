shader_type spatial;
render_mode unshaded, cull_disabled, depth_draw_never, blend_add;

// Luminous Tapered Combat-Only Blade Trail Shader (`BladeTrail3D`):
// Replaces the untextured solid-white default `Trail3D` strip with a razor-tapered,
// translucent Talic-tinted slash ribbon (`blend_add`, `depth_draw_never`, `cull_disabled`).
// Bound EXCLUSIVELY to melee weapon combat swings (never emitted during Double-Jump or Dodge Roll).

uniform vec4 trail_color : source_color = vec4(0.92, 0.78, 0.46, 0.84);
uniform float edge_sharpness : hint_range(0.5, 4.0) = 1.65;

void fragment() {
	// Soft cross-ribbon taper (`0` at outer edges, `1` along blade spine) + lifetime tail fade
	float width_fade = pow(clamp(sin(clamp(UV.x, 0.0, 1.0) * 3.14159265), 0.0, 1.0), edge_sharpness);
	float tail_fade = pow(clamp(1.0 - UV.y, 0.0, 1.0), 1.35);
	float head_soft = smoothstep(0.0, 0.06, UV.y);

	float core_gleam = pow(width_fade, 3.0) * tail_fade;
	vec3 col = mix(trail_color.rgb, vec3(1.0, 0.99, 0.96), clamp(core_gleam * 0.62, 0.0, 1.0));
	float alpha = clamp(width_fade * tail_fade * head_soft * trail_color.a * COLOR.a, 0.0, 1.0);

	ALBEDO = col * COLOR.rgb;
	ALPHA = alpha;
}
