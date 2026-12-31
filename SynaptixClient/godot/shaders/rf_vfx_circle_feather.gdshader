shader_type spatial;
render_mode unshaded, blend_add, depth_draw_never, cull_disabled, fog_disabled;

// Only the two force circle textures. Their perimeter is black and alpha
// opaque. Do not use this on tiled UVs, stone meshes or alpha sprites.

uniform sampler2D albedo_tex : source_color, filter_linear_mipmap, repeat_disable;
uniform vec4 tint_color : source_color = vec4(1.0);
uniform float opacity : hint_range(0.0, 1.0) = 1.0;

void fragment() {
	vec4 tex = texture(albedo_tex, UV);
	// Keep the outer texel center dark even under minification. No invented
	// radial_fade or luminance threshold cutting out the authored design.
	vec2 pixels = min(UV, vec2(1.0) - UV) * vec2(textureSize(albedo_tex, 0));
	float edge_fade = smoothstep(0.5, 1.5, min(pixels.x, pixels.y));
	ALBEDO = tex.rgb * tint_color.rgb;
	ALPHA = tex.a * tint_color.a * opacity * edge_fade;
}
