shader_type canvas_item;
// Snow (v1) or embers (v2). The specks are drawn once; the vertex shader moves them, so they cost no script time per frame.

uniform vec2 area = vec2(1920.0, 1080.0);
uniform float rise = 0.0;
uniform vec4 speck : source_color = vec4(0.933, 0.961, 0.992, 1.0);
varying float fade;

void vertex() {
	vec4 seed = COLOR;
	float t = fract(seed.g + TIME / mix(9.0, 18.0, seed.b));
	float x = seed.r + sin(TIME * 0.4 + seed.a * 6.283) * 0.012 + t * 0.03;
	float y = mix(t * 0.86, 1.0 - t * 0.72, rise);
	VERTEX = vec2(fract(x), y) * area + VERTEX * mix(1.5, 3.2, seed.a);
	fade = smoothstep(0.0, 0.12, t) * (1.0 - smoothstep(0.7, 1.0, t));
}

void fragment() {
	float d = length(UV * 2.0 - 1.0);
	COLOR = vec4(speck.rgb, speck.a * fade * (1.0 - smoothstep(0.35, 1.0, d)));
}
