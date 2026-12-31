shader_type spatial;
// Emblem, wings, crest and halo of one aura in a single draw. Edges come from distance fields, so they stay
// sharp at any screen size. Faces the camera around the vertical axis.
render_mode unshaded, blend_add, depth_draw_never, cull_disabled, shadows_disabled, fog_disabled, skip_vertex_transform;
#include "res://shaders/vfx/rf_vfx_common.gdshaderinc"
uniform sampler2DArray shapes : filter_linear_mipmap, repeat_enable;
uniform sampler2D noise_tex : filter_linear_mipmap, repeat_enable;
uniform float detail = 1.0;      // 0 = no moving energy, for LOW
uniform float calm = 0.0;        // 1 = reduced flashing
instance uniform float race = 0.0;
instance uniform vec4 state = vec4(1.0, 1.0, 0.0, 0.0); // appear, brightness, -, -
varying flat vec4 cfg;           // palette, energy, fill, halo
varying flat vec3 cfg2;          // line gain, flow, layer
varying float a;
varying flat float strip;

void vertex() {
	vec3 o = MODEL_MATRIX[3].xyz;
	float delay = CUSTOM0.w;
	a = smoothstep(delay, delay + 0.35, state.x);
	strip = step(50.0, UV2.y);
	vec3 pivot = o + normalize(MODEL_MATRIX[2].xyz) * CUSTOM0.x;
	vec3 to_cam = CAMERA_POSITION_WORLD - pivot;
	float dist = length(to_cam);
	to_cam = normalize(vec3(to_cam.x + 0.0001, 0.0, to_cam.z));
	vec3 right = vec3(to_cam.z, 0.0, -to_cam.x);
	vec3 w = pivot + right * VERTEX.x * mix(0.72, 1.0, a) + vec3(0.0, VERTEX.y - (1.0 - a) * 0.22, 0.0) + to_cam * UV2.y;
	if (strip > 0.5) {
		float c = cos(TIME * 0.5), s = sin(TIME * 0.5);
		w = o + vec3(c * VERTEX.x + s * VERTEX.z, VERTEX.y, c * VERTEX.z - s * VERTEX.x);
	}
	VERTEX = (VIEW_MATRIX * vec4(w, 1.0)).xyz;
	cfg = vec4(COLOR.r, COLOR.g * 4.0, COLOR.b, COLOR.a);
	cfg2 = vec3(CUSTOM0.y, CUSTOM0.z, UV2.x);
	cfg.y *= state.y * a * smoothstep(0.7, 2.2, dist);
}

void fragment() {
	int r = int(race + 0.5);
	vec3 core = cfg.x < 0.5 ? VFX_CORE[r] : VFX_EDGE[r];
	vec3 edge = cfg.x < 0.5 ? VFX_EDGE[r] : VFX_DEEP[r];
	float d = (texture(shapes, vec3(UV, cfg2.z)).r - 0.5) * 64.0;
	float px = clamp((abs(dFdx(UV.x)) + abs(dFdy(UV.y))) * 512.0, 0.35, 14.0);
	float inside = smoothstep(-px, px, d);
	float rim = inside * (1.0 - smoothstep(1.2, 3.6 + px, d));
	float engrave = inside * (1.0 - smoothstep(0.0, px + 0.8, abs(d - 7.0))) * 0.55;
	float glow = (1.0 - inside) * pow(clamp(1.0 + d / 30.0, 0.0, 1.0), 3.2);
	float e = 1.0; float cut_n = 0.5;
	if (detail > 0.5) {
		cut_n = texture(noise_tex, UV * 1.7 + vec2(0.02, 0.16) * TIME).r;
		e = mix(1.0, smoothstep(0.32, 0.78, cut_n) * 2.0, cfg2.y);
	}
	float sheen = pow(max(0.0, sin((UV.x + UV.y * 0.6) * 3.2 - TIME * 0.9)), 14.0) * (1.0 - calm);
	float bevel = exp(-max(d, 0.0) * 0.10);
	float v = rim * cfg2.x * (0.7 + 0.6 * e) + engrave * e + inside * cfg.z * (0.55 + 0.9 * e + 1.6 * bevel + 2.2 * sheen) + glow * cfg.w * (0.6 + 0.4 * e);
	// Appears from the bottom up with a bright front, and leaves the same way.
	float front = a * 1.35 - (1.0 - UV.y) - cut_n * 0.25 + 0.05;
	v *= smoothstep(0.0, 0.06, front);
	v += inside * exp(-abs(front) * 26.0) * step(a, 0.995) * 1.5;
	ALBEDO = mix(edge, core, clamp(rim * 0.85 + engrave, 0.0, 1.0)) * v * cfg.y * mix(1.0, 0.65, calm);
}
