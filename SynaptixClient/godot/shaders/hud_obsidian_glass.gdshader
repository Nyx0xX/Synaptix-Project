shader_type canvas_item;

// Zero-Copy Obsidian / Volcanic Basalt HUD glass surface shader (`core-craft-and-anti-slop.md`):
// - Deliberately avoids `hint_screen_texture` so multiple overlapping HUD panels NEVER trigger
//   repeated full-viewport backbuffer copies or per-panel mipchain generation in 4K / 500-player wars.
// - Blends dark metallic vertical gradient + subtle diagonal brushed sheen + razor-sharp `1px`
//   top-edge inner specular highlight directly via hardware alpha blending.

uniform vec4 surface_top : source_color = vec4(0.043, 0.071, 0.125, 0.82);
uniform vec4 surface_bottom : source_color = vec4(0.027, 0.047, 0.082, 0.88);
uniform vec4 top_edge_highlight : source_color = vec4(0.933, 0.961, 0.992, 0.11);
uniform float sheen_strength : hint_range(0.0, 0.12) = 0.025;
uniform float rect_height_px = 148.0;

void fragment() {
	vec4 fill = mix(surface_top, surface_bottom, UV.y);
	float diag_sheen = smoothstep(0.15, 0.85, 1.0 - abs((UV.x * 0.65 + UV.y * 0.35) - 0.42));
	vec3 rgb = fill.rgb + top_edge_highlight.rgb * (diag_sheen * sheen_strength);
	float alpha = fill.a;

	float py = UV.y * max(rect_height_px, 1.0);
	if (py <= 1.15) {
		rgb = mix(rgb, top_edge_highlight.rgb, top_edge_highlight.a);
		alpha = max(alpha, 0.92);
	}
	COLOR = vec4(rgb, alpha * COLOR.a);
}
