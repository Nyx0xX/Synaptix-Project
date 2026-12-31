shader_type spatial;
// Rising sparks and thin light rays. The whole motion is a function of time and a per-spark seed, so it needs
// no particle system and no CPU work.
render_mode unshaded, blend_add, depth_draw_never, cull_disabled, shadows_disabled, fog_disabled, skip_vertex_transform;
#include "res://shaders/vfx/rf_vfx_common.gdshaderinc"
instance uniform float race = 0.0;
instance uniform vec4 state = vec4(1.0, 1.0, 0.0, 0.0);
varying flat float life;
varying flat float ray;

void vertex() {
	vec4 s = COLOR;                 // seeds
	vec4 k = CUSTOM0;               // radius, height, size, drift outwards
	ray = step(0.5, UV2.x);
	float len = mix(2.4, 3.8, s.r) * mix(1.0, 0.65, ray);
	float p = fract(TIME / len + s.g);
	float a = s.b * 6.2831853;
	float r = k.x * mix(0.45, 1.0, s.a) + k.w * p;
	vec3 o = MODEL_MATRIX[3].xyz + vec3(cos(a) * r, 0.05 + k.y * p * mix(0.5, 1.0, s.r), sin(a) * r);
	o.xz += vec2(sin(TIME * 1.3 + s.g * 40.0), cos(TIME * 1.1 + s.b * 40.0)) * 0.10 * p * (1.0 - ray);
	life = smoothstep(0.0, 0.18, p) * (1.0 - smoothstep(0.55, 1.0, p)) * state.x * state.y;
	vec3 vo = (VIEW_MATRIX * vec4(o, 1.0)).xyz;
	float size = k.z * mix(0.35, 1.0, s.a);
	// Never thinner than about one pixel: smaller sparks would flicker.
	float px = -vo.z * 2.0 / (abs(PROJECTION_MATRIX[1][1]) * VIEWPORT_SIZE.y);
	float wide = max(size, px * 3.0); life *= size / wide;
	vec3 up = (VIEW_MATRIX * vec4(0.0, 1.0, 0.0, 0.0)).xyz;
	VERTEX = ray > 0.5 ? vo + vec3(VERTEX.x * wide * 1.4, 0.0, 0.0) + up * (VERTEX.y + 0.5) * k.y * 1.6 : vo + vec3(VERTEX.xy * wide, 0.0);
}

void fragment() {
	vec2 q = clamp(UV * 2.0 - 1.0, -1.0, 1.0);
	int r = int(race + 0.5);
	float v;
	if (ray > 0.5) v = (exp(-q.x * q.x * 9.0) * pow(1.0 - abs(q.y), 1.4) + exp(-q.x * q.x * 160.0) * pow(1.0 - abs(q.y), 2.0) * 1.5) * 0.35;
	else { float d = dot(q, q); v = (exp(-d * 26.0) * 2.2 + exp(-d * 5.0) * 0.22 * smoothstep(1.0, 0.25, d)) * 1.5; }
	ALBEDO = mix(VFX_EDGE[r], VFX_CORE[r], clamp(v * 0.45, 0.0, 1.0)) * v * life;
}
