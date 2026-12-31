shader_type spatial;
render_mode unshaded, blend_mix, depth_draw_never, cull_disabled, shadows_disabled, skip_vertex_transform;
// Small upright sheet of steam, mist or dust for MEDIUM and HIGH. FogVents places and fades it.
// It reads no depth: the copy of the depth buffer alone would cost more than all sheets together.
// The foot of every shape fades out instead, so nothing ends in a line on the ground.
#include "res://shaders/atmosphere/rf_atmosphere.gdshaderinc"
#include "res://shaders/atmosphere/rf_vent_shape.gdshaderinc"

uniform vec4 look = vec4(0.8, 0.8, 0.8, 0.4);     // colour, strength
uniform vec4 flow = vec4(0.1, 0.0, 0.0, 0.0);     // speed, 1 = plume, -1 = pours down, 0 = bank, glow from below, seed
uniform float fade = 0.0;

varying flat vec4 v_light;                        // light, strength after all fades
varying flat float v_tall;
varying vec2 v_at;                                // x -1 to 1, y 0 at the ground to 1

void vertex() {
	vec3 mid = MODEL_MATRIX[3].xyz;
	vec2 size = vec2(length(MODEL_MATRIX[0].xyz), length(MODEL_MATRIX[1].xyz));
	vec3 way = CAMERA_POSITION_WORLD - mid;
	float dist = length(way);
	vec2 flat_way = way.xz / max(length(way.xz), 0.01);
	// A sheet right in front of the camera would fill the screen, so it is gone before that.
	float strength = look.a * fade * smoothstep(size.x * 0.55, size.x * 1.25, dist) * (1.0 - smoothstep(60.0, 80.0, dist));
	vec3 world = mid + vec3(flat_way.y, 0.0, -flat_way.x) * VERTEX.x * size.x + vec3(0.0, VERTEX.y * size.y, 0.0);
	if (strength < 0.004) {
		world = mid;
	}
	v_tall = size.y / size.x * 2.0;
	v_at = vec2(VERTEX.x * 2.0, VERTEX.y + 0.5);
	// Mist and dust near the ground take less light than a rising plume.
	v_light = vec4(atm_particle_light() * mix(0.62, 1.0, abs(flow.y)) * mix(0.40, 1.0, atm_open_sky(mid + vec3(0.0, 1.0, 0.0))), strength);
	VERTEX = (VIEW_MATRIX * vec4(world, 1.0)).xyz;
}

void fragment() {
	float up = flow.y < 0.0 ? 1.0 - v_at.y : v_at.y;
	float lean = (atm_wind.z - 0.3) * 0.16 * up * up * abs(flow.y);
	float body = vent_body(vec2(v_at.x - lean, 0.0), up, v_tall, flow, atm_wind.w);
	// Nothing may touch the edge of the sheet.
	float alpha = body * v_light.a * (1.0 - smoothstep(0.75, 1.0, abs(v_at.x)));
	if (alpha < 0.004) {
		discard;
	}
	ALPHA = alpha;
	ALBEDO = look.rgb * v_light.rgb * (0.78 + 0.30 * body) + vec3(1.0, 0.22, 0.03) * flow.z * exp(-up * 4.5);
}
