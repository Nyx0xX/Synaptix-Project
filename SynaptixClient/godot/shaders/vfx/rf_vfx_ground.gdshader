shader_type spatial;
// Light on the ground, laid over slopes and stairs with the depth buffer. Draws the small circle under an aura
// and the shared circle of the two race skills: Protection = calm closed edge, Touch/Roar = waves going out.
render_mode unshaded, blend_add, depth_draw_never, depth_test_disabled, cull_front, shadows_disabled, fog_disabled;
#include "res://shaders/vfx/rf_vfx_common.gdshaderinc"
uniform sampler2D depth_tex : hint_depth_texture, filter_nearest, repeat_disable;
uniform sampler2DArray shapes : filter_linear_mipmap, repeat_disable;
uniform sampler2D noise_tex : filter_linear_mipmap, repeat_enable;
uniform float calm = 0.0;
uniform bool skill = false;
instance uniform float race = 0.0;
instance uniform vec4 state = vec4(1.0, 1.0, 0.0, 0.0);  // appear, brightness, protection, touch/roar
instance uniform vec4 look = vec4(6.0, 0.0, 0.1, 0.8);   // radius in metres, shape, turn speed, shape size
varying flat vec3 origin;

void vertex() { origin = MODEL_MATRIX[3].xyz; }
float ln(float d, float w, float px) { return 1.0 - smoothstep(w, w + px, abs(d)); }

void fragment() {
	float z = textureLod(depth_tex, SCREEN_UV, 0.0).r;
	vec4 h = INV_PROJECTION_MATRIX * vec4(SCREEN_UV * 2.0 - 1.0, z, 1.0);
	vec3 vp = h.xyz / h.w;
	vec3 w = (INV_VIEW_MATRIX * vec4(vp, 1.0)).xyz - origin;
	float R = look.x;
	vec2 q = w.xz / R;
	float r = length(q);
	vec3 nrm = normalize(cross(dFdy(w), dFdx(w)));
	// Only the ground: not walls, and not bodies that stand in the circle.
	float keep = step(r, 1.0) * smoothstep(0.30, 0.55, abs(nrm.y)) * (1.0 - smoothstep(0.20, 0.45, w.y - r * R * 0.5)) * smoothstep(-0.7, -0.4, w.y + r * R * 0.5);
	if (keep <= 0.0) discard;
	vec3 view_dir = normalize((INV_VIEW_MATRIX * vec4(normalize(vp), 0.0)).xyz);
	// Pixel size from the distance, so edges of objects cannot upset it.
	float px = -vp.z * 2.0 / (abs(PROJECTION_MATRIX[1][1]) * VIEWPORT_SIZE.y) / R;
	px = min(px / max(abs(view_dir.y), 0.12), 0.05);
	float ang = atan(q.y, q.x);
	float n = skill ? textureLod(noise_tex, q * 0.55 + vec2(TIME * 0.015, -TIME * 0.01), 1.0).r : 0.5;
	float c = cos(TIME * look.z), s = sin(TIME * look.z);
	vec2 cu = vec2(c * q.x - s * q.y, s * q.x + c * q.y) / look.w * 0.5 + 0.5;
	float tx = clamp(px / look.w * 512.0 * 0.8, 0.4, 14.0);
	float d = (textureLod(shapes, vec3(cu, look.y), log2(max(tx * 1.2, 1.0))).r - 0.5) * 64.0;
	float on = step(abs(cu.x - 0.5), 0.5) * step(abs(cu.y - 0.5), 0.5) * smoothstep(r, r + 0.15, state.x * 1.2);
	float inside = smoothstep(-tx, tx, d) * on;
	float rim = inside * (1.0 - smoothstep(1.5, 4.0 + tx, d));
	float v; float m;
	if (!skill) {
		float glow = (1.0 - inside) * pow(clamp(1.0 + d / 30.0, 0.0, 1.0), 3.2) * on;
		v = rim * 0.75 + inside * 0.35 * (0.6 + n) + glow * 0.28 + exp(-r * r * 7.0) * 0.16 * state.x;
		m = clamp(rim * 0.8, 0.0, 1.0);
	} else {
		float pr = state.z, ro = state.w;
		float wave = 0.0; float wash = 0.0;
		for (int k = 0; k < 2; k++) {
			float x = fract(TIME * 0.30 + float(k) * 0.5); float e = r - x * 0.92;
			float f = (1.0 - x) * smoothstep(0.0, 0.12, x);
			wave += ln(e, 0.004, 0.012 + px) * f; wash += smoothstep(-0.20, 0.0, e) * step(e, 0.0) * f;
		}
		v = (rim * 0.75 + inside * 0.26 * (0.5 + n)) * (0.80 + ro * wash * 1.6 * (1.0 - calm));
		m = rim * 0.35;
		float pool = (exp(-r * r * 90.0) * 1.1 + exp(-r * r * 16.0) * 0.28) * state.x;
		v += pool; m += pool * 0.45;
		float ph = fract((ang - TIME * 0.8) / 6.2831853), ph2 = fract(ph + 0.5);
		float sw = ln(r - 0.735, 0.022, px) * (smoothstep(0.55, 0.92, ph) * smoothstep(1.0, 0.97, ph) + smoothstep(0.55, 0.92, ph2) * smoothstep(1.0, 0.97, ph2));
		v += ro * (wave * 1.3 * (1.0 - calm * 0.6) + wash * 0.34 * (0.4 + n) + sw * 0.55); m += ro * wave * 0.4;
		// The closed edge opens outwards when it starts and shrinks to the feet when it ends, as in the original.
		float re = 0.945 * mix(0.18, 1.0, smoothstep(0.0, 1.0, pr)); float amt = smoothstep(0.0, 0.25, pr);
		float seg = abs(fract(ang * 0.95492966) - 0.5);
		float edge = ln(r - re, 0.007, px) + ln(r - re + 0.04, 0.0015, px) * 0.8 + ln(r - re + 0.02, 0.019, px) * step(0.44, seg) * 1.1;
		float body = smoothstep(re - 0.345, re, r) * step(r, re) * (0.35 + 0.75 * n);
		v += amt * (edge * 0.75 + body * 0.26); m += amt * edge * 0.30;
		v *= 1.5;
	}
	int ri = int(race + 0.5);
	ALBEDO = mix(VFX_EDGE[ri], VFX_CORE[ri], clamp(m, 0.0, 0.85)) * v * keep * state.y * mix(1.0, 0.7, calm);
}
