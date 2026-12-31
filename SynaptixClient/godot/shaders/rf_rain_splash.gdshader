shader_type spatial;
render_mode unshaded, blend_mix, depth_draw_never, cull_disabled;

// Small crowns where drops land. Heights come from the roof grid, so they also sit on
// roofs, bridges and water. Every splash stays where it started until it is over.
#include "res://shaders/atmosphere/rf_atmosphere.gdshaderinc"

uniform float reach_m = 13.0;
uniform float opacity_scale = 1.0;

varying float v_age;
varying float v_alpha;
varying float v_seed;

vec2 hash22(vec2 p) {
	vec3 q = fract(vec3(p.xyx) * vec3(0.1031, 0.1030, 0.0973));
	q += dot(q, q.yzx + 33.33);
	return fract((q.xx + q.yz) * q.zy);
}

void vertex() {
	float beat = TIME * (3.2 + INSTANCE_CUSTOM.y * 1.6) + INSTANCE_CUSTOM.x * 17.0;
	float turn = mod(floor(beat), 4096.0);
	v_age = fract(beat);
	v_seed = fract(INSTANCE_CUSTOM.x * 7.0 + turn * 0.37);
	float box = reach_m * 2.0;
	vec2 rnd = hash22(vec2(INSTANCE_CUSTOM.x * 811.0 + turn, INSTANCE_CUSTOM.z * 613.0));
	vec2 cam = CAMERA_POSITION_WORLD.xz;
	vec2 at = mod(rnd * box - cam, box) - reach_m + cam;

	// Height between the four nearest cells. Steps between them are walls: no splash there.
	vec2 g = (at - atm_roof.xy) * atm_roof.z * 24.0 - 0.5;
	ivec2 i = ivec2(floor(g));
	vec2 f = fract(g);
	bool ok = atm_roof.z > 0.0 && all(greaterThanEqual(i, ivec2(0))) && all(lessThan(i, ivec2(23)));
	i = clamp(i, ivec2(0), ivec2(22));
	vec4 h = vec4(texelFetch(atm_roof_tex, i, 0).r, texelFetch(atm_roof_tex, i + ivec2(1, 0), 0).r,
		texelFetch(atm_roof_tex, i + ivec2(0, 1), 0).r, texelFetch(atm_roof_tex, i + ivec2(1, 1), 0).r);
	float low = min(min(h.x, h.y), min(h.z, h.w));
	float high = max(max(h.x, h.y), max(h.z, h.w));
	ok = ok && low > -9000.0 && high - low < 1.5;
	vec3 p = vec3(at.x, mix(mix(h.x, h.y, f.x), mix(h.z, h.w, f.x), f.y) + 0.01, at.y);

	vec3 to_cam = CAMERA_POSITION_WORLD - p;
	float dist = length(to_cam);
	vec3 right = normalize(vec3(to_cam.z, 0.0, -to_cam.x) + vec3(0.0001, 0.0, 0.0));
	float size = mix(0.07, 0.15, INSTANCE_CUSTOM.w);
	vec3 world = p + right * (UV.x - 0.5) * size * 1.7 + vec3(0.0, 1.0, 0.0) * (1.0 - UV.y) * size;
	v_alpha = opacity_scale * smoothstep(0.6, 1.8, dist) * (1.0 - smoothstep(reach_m * 0.6, reach_m, dist));
	POSITION = ok ? PROJECTION_MATRIX * VIEW_MATRIX * vec4(world, 1.0) : vec4(2.0, 2.0, 2.0, 1.0);
}

void fragment() {
	// Droplets on five small arcs, plus the burst at the bottom.
	float t = v_age * 1.8;
	if (t > 1.0) {
		discard;
	}
	vec2 q = vec2((UV.x - 0.5) * 2.0, 1.0 - UV.y);
	float a = 0.0;
	for (int k = 0; k < 5; k++) {
		float side = (float(k) - 2.0) * 0.42 + (fract(v_seed * float(k * 3 + 5)) - 0.5) * 0.3;
		float top = 0.25 + 0.7 * fract(v_seed * float(k * 7 + 3));
		vec2 c = vec2(side * t, 4.0 * top * t * (1.0 - t));
		a += (1.0 - smoothstep(0.02, 0.13, length((q - c) * vec2(1.0, 0.7)))) * (0.4 + 0.6 * fract(v_seed * float(k * 5 + 11)));
	}
	a += (1.0 - smoothstep(0.0, 0.22, q.y)) * (1.0 - smoothstep(0.0, 0.25 + t * 0.6, abs(q.x))) * (1.0 - t) * 0.7;
	a = min(a, 1.0) * (1.0 - t * t) * v_alpha;
	if (a < 0.02) {
		discard;
	}
	ALBEDO = vec3(0.92, 0.95, 0.98) * atm_particle_light();
	ALPHA = a * 0.45;
}
