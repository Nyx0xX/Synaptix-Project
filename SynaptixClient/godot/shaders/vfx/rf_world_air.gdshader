shader_type spatial;
// Everything of a gate or a death that stands in the air, one mesh per effect. UV2.x picks the part:
// 0 thread of light, 1 veil, 2 mote, 3 wisp. The motion is a function of time, so there is no CPU work.
render_mode unshaded, blend_add, depth_draw_never, cull_disabled, shadows_disabled, fog_disabled, skip_vertex_transform;
uniform bool death = false;
instance uniform vec3 tint = vec3(0.5, 0.7, 1.0);          // linear
instance uniform vec4 state = vec4(0.0);                   // gate: near, travel, arrival. death: age, brightness
varying flat float part;
varying flat float alpha;
varying float facing;

float wave(vec2 p) { return 0.5 + 0.5 * sin(p.x + 1.7 * sin(p.y)) * sin(p.y * 0.8 + 1.3 * sin(p.x * 1.6)); }

void vertex() {
	part = UV2.x;
	vec4 s = COLOR;
	vec3 base = MODEL_MATRIX[3].xyz;
	vec3 right = normalize(INV_VIEW_MATRIX[0].xyz);
	float near = state.x, travel = death ? 0.0 : state.y, arrive = death ? 0.0 : state.z;
	float age = state.x;
	float px = max(-(VIEW_MATRIX * vec4(base, 1.0)).z, 0.1) * 2.0 / (abs(PROJECTION_MATRIX[1][1]) * VIEWPORT_SIZE.y);
	vec3 pos = base;
	alpha = 1.0;
	facing = 1.0;
	if (part < 0.5) {
		// The thread tells a new player from far away that something is here. Never thinner than 2 pixels.
		float wide = max(0.22, px * 2.5);
		pos += right * VERTEX.x * wide + vec3(0.0, VERTEX.y, 0.0);
		alpha = (0.34 - 0.18 * near) + 0.9 * travel + 0.8 * arrive;
	} else if (part < 1.5) {
		float grow = clamp(near + arrive, 0.0, 1.0);
		float shrink = 1.0 - 0.45 * travel;
		vec3 local = vec3(VERTEX.x * shrink, VERTEX.y * mix(0.2, 1.0, grow) * (1.0 + 0.8 * travel), VERTEX.z * shrink);
		pos += local;
		vec3 n = normalize(vec3(VERTEX.x, 0.0, VERTEX.z));
		facing = abs(dot(n, normalize(CAMERA_POSITION_WORLD - pos)));
		alpha = grow * grow * (0.55 + 0.9 * travel + 0.6 * arrive);
	} else if (part < 2.5) {
		float size;
		if (!death) {
			float p = fract(TIME * (0.11 + 0.09 * s.r) * (1.0 + 2.5 * travel) + s.g);
			float busy = max(max(near, travel), arrive);
			float shown = step(s.a, mix(0.16, 1.0, busy));
			float rad = mix(0.35 + 1.1 * s.a, (1.55 - 1.35 * p) * mix(0.6, 1.0, s.r), busy);
			rad = mix(rad, 0.2 + 2.3 * (1.0 - arrive), arrive);
			float ang = s.b * 6.2831853 + TIME * (0.25 + 0.55 * near + 3.0 * travel) + p * 2.5 * busy;
			pos += vec3(cos(ang) * rad, 0.15 + p * mix(1.3, 2.6, busy) + travel * p * 1.5, sin(ang) * rad);
			alpha = shown * smoothstep(0.0, 0.2, p) * (1.0 - smoothstep(0.65, 1.0, p)) * (0.55 + 0.45 * busy);
			size = 0.045 + 0.055 * s.r;
		} else {
			float p = clamp((age - s.g * 0.35) / 0.65, 0.0, 1.0);
			float ang = s.b * 6.2831853 + p * (2.0 + 2.0 * s.r);
			float rad = mix(0.75, 0.15, p) * (0.4 + 0.6 * s.a);
			pos += vec3(cos(ang) * rad, 0.1 + p * p * (1.2 + 1.6 * s.r), sin(ang) * rad);
			alpha = sin(3.14159 * p) * state.y;
			size = 0.035 + 0.05 * s.r;
		}
		float wide = max(size, px * 3.0);
		alpha *= size / wide;
		vec3 up = normalize(INV_VIEW_MATRIX[1].xyz);
		pos += (right * VERTEX.x + up * VERTEX.y) * wide * 2.0;
	} else {
		// The wisp: what leaves the body, rising and thinning out.
		float rise = smoothstep(0.12, 1.0, age);
		float y = UV.y * 1.5 + rise * 1.9 - 0.35;
		float sway = sin(y * 3.0 + TIME * 3.0 + s.r * 6.0) * 0.16 * (0.3 + UV.y);
		float wide = mix(0.42, 0.06, UV.y) * (1.0 - 0.45 * rise);
		pos += right * (VERTEX.x * wide + sway + (s.r - 0.5) * 0.3) + vec3(0.0, max(y, 0.05), 0.0);
		alpha = smoothstep(0.10, 0.28, age) * (1.0 - smoothstep(0.55, 1.0, age)) * state.y;
	}
	if (!death && state.w > 0.5) {
		alpha *= arrive;
	}
	VERTEX = (VIEW_MATRIX * vec4(pos, 1.0)).xyz;
}

void fragment() {
	float u = clamp(UV.x, 0.0, 1.0), h = clamp(UV.y, 0.0, 1.0);
	float x = u * 2.0 - 1.0;
	float v = 0.0;
	float white = 0.0;
	if (part < 0.5) {
		float fade = pow(max(1.0 - h, 0.0), 1.6) * smoothstep(0.0, 0.04, h);
		float run = 0.7 + 0.3 * wave(vec2(h * 26.0 - TIME * 1.4, h * 9.0));
		v = (exp(-x * x * 16.0) * 0.9 + exp(-x * x * 3.0) * 0.18) * fade * run;
		white = exp(-x * x * 40.0) * fade * 0.35;
	} else if (part < 1.5) {
		float a = u * 6.2831853;
		float flow = wave(vec2(a * 5.0 + sin(h * 4.0 - TIME) * 1.5, h * 7.0 - TIME * 1.6)) * wave(vec2(a * 9.0 - TIME * 0.4, h * 3.0 - TIME * 0.9));
		float edge = 1.0 - facing * 0.85;
		v = (pow(max(flow, 0.0), 2.0) * 1.3 + 0.10) * pow(max(1.0 - h, 0.0), 1.8) * smoothstep(0.0, 0.08, h) * edge;
		white = v * 0.25;
	} else if (part < 2.5) {
		vec2 q = vec2(x, h * 2.0 - 1.0);
		float d = dot(q, q);
		v = exp(-d * 7.0) * 1.4 * step(d, 1.0);
		white = exp(-d * 24.0) * 0.6;
	} else {
		float body = exp(-x * x * 4.0) * sin(3.14159 * h);
		float curl = wave(vec2(x * 3.0 + h * 5.0, h * 9.0 - TIME * 4.0));
		v = body * (0.35 + 0.65 * curl) * 0.75;
		white = exp(-x * x * 14.0) * sin(3.14159 * h) * 0.35;
	}
	ALBEDO = mix(tint, vec3(1.0), clamp(white, 0.0, 0.8)) * v * alpha;
}
