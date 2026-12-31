shader_type spatial;
// Light on the floor of a gate or under a fallen body, laid over slopes and stairs with the depth buffer.
render_mode unshaded, blend_add, depth_draw_never, depth_test_disabled, cull_front, shadows_disabled, fog_disabled;
uniform sampler2D depth_tex : hint_depth_texture, filter_nearest, repeat_disable;
uniform bool death = false;
instance uniform vec3 tint = vec3(0.5, 0.7, 1.0);          // linear
instance uniform float radius = 2.6;
instance uniform vec4 state = vec4(0.0);                   // gate: near, travel, arrival. death: age, brightness
varying flat vec3 origin;

void vertex() { origin = MODEL_MATRIX[3].xyz; }
float ln(float d, float w, float px) { return 1.0 - smoothstep(w, w + px, abs(d)); }
float hash(float n) { return fract(sin(n * 91.345) * 43758.5453); }

void fragment() {
	float z = textureLod(depth_tex, SCREEN_UV, 0.0).r;
	vec4 h = INV_PROJECTION_MATRIX * vec4(SCREEN_UV * 2.0 - 1.0, z, 1.0);
	vec3 vp = h.xyz / h.w;
	vec3 w = (INV_VIEW_MATRIX * vec4(vp, 1.0)).xyz - origin;
	vec2 q = w.xz / radius;
	float r = length(q);
	vec3 nrm = normalize(cross(dFdy(w), dFdx(w)));
	// Only the floor: not walls, and not bodies that stand on it.
	float keep = step(r, 1.0) * smoothstep(0.30, 0.55, abs(nrm.y)) * (1.0 - smoothstep(0.20, 0.45, w.y - r * radius * 0.5)) * smoothstep(-0.7, -0.4, w.y + r * radius * 0.5);
	if (keep <= 0.0) discard;
	vec3 view_dir = normalize((INV_VIEW_MATRIX * vec4(normalize(vp), 0.0)).xyz);
	float px = -vp.z * 2.0 / (abs(PROJECTION_MATRIX[1][1]) * VIEWPORT_SIZE.y) / radius;
	px = min(px / max(abs(view_dir.y), 0.12), 0.06);
	float ang = atan(q.y, q.x) / 6.2831853;
	float v = 0.0;
	float white = 0.0;
	if (!death) {
		float near = state.x, travel = state.y, arrive = state.z;
		float breathe = 0.85 + 0.15 * sin(TIME * 1.3);
		// Far: a quiet pool of light with a broken ring turning slowly.
		v = exp(-r * r * 4.5) * 0.30 * breathe;
		float gap = smoothstep(0.30, 0.42, abs(fract(ang * 3.0 - TIME * 0.035) - 0.5));
		v += ln(r - 0.60, 0.004, px) * (0.45 * (1.0 - gap) + 0.08);
		v *= state.w > 0.5 ? arrive : 1.0;     // the arrival burst has no standing light
		// Near: the edge of the gate, ticks, runes and arms that are drawn into the middle.
		if (near > 0.001) {
			float s = near * (1.0 - 0.35 * travel);
			float rr = r / mix(1.0, 0.62, travel * travel);
			float edge = ln(rr - 0.60, 0.006, px) * 0.95 + ln(rr - 0.555, 0.0015, px) * 0.6 + ln(rr - 0.90, 0.002, px) * 0.7;
			float tick = ln(fract((ang + TIME * 0.015) * 48.0) - 0.5, 0.07, px * 48.0 / max(r, 0.1) / 6.0) * step(0.84, rr) * step(rr, 0.89);
			float sector = floor((ang - TIME * 0.025) * 14.0);
			float cell = fract((ang - TIME * 0.025) * 14.0);
			float a = hash(sector), b = hash(sector + 37.0), c = hash(sector + 71.0);
			float glyph = ln(rr - 0.69 - 0.11 * a, 0.004, px) * step(0.2, cell) * step(cell, 0.8)
				+ ln(cell - 0.22 - 0.5 * b, 0.022, px * 8.0) * step(0.68, rr) * step(rr, 0.70 + 0.11 * c)
				+ ln(rr - 0.74, 0.004, px) * step(0.5 - 0.2 * c, cell) * step(cell, 0.5 + 0.2 * b);
			float spin = ang * 5.0 + r * 3.2 + TIME * (0.35 + 1.8 * travel);
			float arm = pow(clamp(1.0 - abs(fract(spin) - 0.5) * 2.0, 0.0, 1.0), 7.0) * smoothstep(0.56, 0.20, rr) * smoothstep(0.03, 0.22, rr);
			v += s * (edge + tick * 0.5 + glyph * 0.55 + arm * 0.55);
			white += s * edge * 0.35;
			v += travel * exp(-r * r * 9.0) * 1.2;
			white += travel * exp(-r * r * 30.0);
		}
		if (arrive > 0.001) {
			float front = r - (1.0 - arrive) * 0.95;
			v += arrive * (ln(front, 0.012, px + 0.03) * 1.4 + exp(-r * r * 12.0) * 0.8);
		}
		v *= smoothstep(1.0, 0.86, r);
	} else {
		float age = state.x;
		float out_r = 1.0 - pow(1.0 - clamp(age * 2.2, 0.0, 1.0), 3.0);
		float fade = 1.0 - smoothstep(0.45, 1.0, age);
		v = ln(r - 0.85 * out_r, 0.008, px + 0.02) * (1.0 - clamp(age * 1.8, 0.0, 1.0)) * 0.9;
		v += exp(-r * r * 9.0) * 0.55 * smoothstep(0.0, 0.08, age) * fade;
		float spoke = ln(fract(ang * 9.0 + hash(floor(ang * 9.0)) * 0.3) - 0.5, 0.02, px * 9.0 / max(r, 0.1) / 6.0);
		v += spoke * smoothstep(0.75 * out_r, 0.25 * out_r, r) * fade * 0.35;
		v *= state.y * smoothstep(1.0, 0.86, r);
	}
	ALBEDO = mix(tint, vec3(1.0), clamp(white, 0.0, 0.8)) * v * keep;
}
