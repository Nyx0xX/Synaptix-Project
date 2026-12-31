shader_type spatial;
render_mode unshaded, blend_mix, depth_draw_never, cull_disabled;

// Snow, blown sand and ash. Uses the rain MultiMesh, but every flake keeps its place in the
// world and wraps around the camera, so walking does not drag the weather along.
#include "res://shaders/atmosphere/rf_atmosphere.gdshaderinc"
#include "res://shaders/atmosphere/rf_roof.gdshaderinc"

uniform vec4 flake_color = vec4(0.95, 0.97, 1.0, 0.9);
uniform vec3 velocity = vec3(0.8, -1.4, 0.6);
uniform vec3 box = vec3(28.0, 20.0, 28.0);
uniform float size_m = 0.045;
uniform float stretch = 1.0;            // length along the flight direction
uniform float wobble = 0.5;
uniform float ember_share = 0.0;
uniform float opacity_scale = 1.0;
uniform float taa_gain = 1.0;           // see rf_rain_streak
uniform float veil = 0.0;               // 1 = large soft sheets of blown sand

varying float v_alpha;
varying float v_ember;
varying vec2 v_cut;

void vertex() {
	vec4 c = INSTANCE_CUSTOM;
	vec3 rnd = fract(vec3(c.x * 7.13 + c.y * 31.7, c.x * 13.7 + c.z * 23.9, c.x * 29.3 + c.w * 41.1));
	float pace = c.y;
	vec3 p = rnd * box + velocity * pace * TIME;
	p += vec3(sin(TIME * 0.9 + c.x * 40.0), 0.0, cos(TIME * 0.7 + c.w * 40.0)) * wobble;
	p = mod(p - CAMERA_POSITION_WORLD, box) - box * 0.5 + CAMERA_POSITION_WORLD;
	v_ember = step(1.0 - ember_share, rnd.z);

	vec3 to_cam = CAMERA_POSITION_WORLD - p;
	float dist = length(to_cam);
	vec3 fwd = to_cam / max(dist, 0.001);
	vec3 along = stretch > 1.05 ? normalize(velocity) : vec3(0.0, 1.0, 0.0);
	vec3 right = normalize(cross(along, fwd) + vec3(0.0001, 0.0, 0.0));
	vec3 up = stretch > 1.05 ? along : cross(fwd, right);
	// Never smaller than two pixels. Faint instead, so far flakes do not flicker.
	float want = size_m * c.z * mix(1.0, 0.6, v_ember);
	float shown = max(want, 4.0 * dist / (abs(PROJECTION_MATRIX[1][1]) * VIEWPORT_SIZE.y));
	vec2 q = (UV - 0.5) * shown;
	vec3 world = p + right * q.x + up * q.y * stretch;

	vec3 edge = abs(p - CAMERA_POSITION_WORLD) / (box * 0.5);
	float fade = 1.0 - smoothstep(0.75, 1.0, max(edge.x, max(edge.y, edge.z)));
	v_alpha = fade * mix(smoothstep(0.5, 1.6, dist), smoothstep(4.0, 12.0, dist), veil) * mix(1.0, smoothstep(2.5, 6.0, dist), v_ember) * clamp(c.w, 0.6, 1.1) * want / shown;
	v_cut = rnd.xy;
	POSITION = under_roof(p) ? vec4(2.0, 2.0, 2.0, 1.0) : PROJECTION_MATRIX * VIEW_MATRIX * vec4(world, 1.0);
}

void fragment() {
	float r = length(UV * 2.0 - 1.0);
	float a = (1.0 - smoothstep(0.25, 1.0, r)) * v_alpha * flake_color.a * opacity_scale;
	if (veil > 0.5) {
		a *= smoothstep(0.35, 0.75, texture(atm_weather_tex, v_cut + UV * vec2(0.09, 0.05)).r);
	}
	if (a < 0.01) {
		discard;
	}
	ALBEDO = mix(flake_color.rgb * atm_particle_light() * mix(taa_gain, 1.0, veil), vec3(3.2, 0.95, 0.18), v_ember);
	ALPHA = min(a, 0.95);
}
