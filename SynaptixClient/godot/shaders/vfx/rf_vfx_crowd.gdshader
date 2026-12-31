shader_type spatial;
// Every aura beyond the full ones, in one draw: a picture of the aura that faces the camera.
render_mode unshaded, blend_add, depth_draw_never, cull_disabled, shadows_disabled, fog_disabled, skip_vertex_transform;
uniform sampler2DArray pictures : filter_linear_mipmap, repeat_disable;
uniform float war = 0.0;         // 1 = only emblem and wings: lighter, and bodies stay in view
varying flat vec2 cfg;           // picture, brightness
void vertex() {
	cfg = INSTANCE_CUSTOM.xy;
	// The picture is 8 m wide, the aura is not. Empty pixels still cost time, so the quad is cut to size.
	bool archon = mod(cfg.x + 0.5, 5.0) < 1.0;
	vec2 cut = archon ? vec2(0.64, 1.0) : vec2(0.40, 0.90);
	float low = mix(0.0, 0.31, war); // 0.31 of the picture = 1.5 m above the ground
	// Rows of the mesh: top, floor line, bottom. The part below the floor line is laid on the ground.
	float from_bottom = UV.y > 0.75 ? low : (UV.y > 0.25 ? max(low, 0.125) : cut.y);
	vec3 o = MODEL_MATRIX[3].xyz;
	UV = vec2((UV.x - 0.5) * cut.x + 0.5, 1.0 - from_bottom);
	VERTEX = vec3(VERTEX.x * cut.x, from_bottom * 8.0 - 1.0, 0.0);
	vec3 tc = normalize(vec3(CAMERA_POSITION_WORLD.x - o.x + 0.0001, 0.0, CAMERA_POSITION_WORLD.z - o.z));
	float under = min(VERTEX.y, 0.0);
	VERTEX.y = max(VERTEX.y, 0.04);
	o -= tc * under * 4.8;           // the pictures look down at 12 degrees: 1 / sin(12)
	VERTEX = (VIEW_MATRIX * vec4(o + vec3(tc.z, 0.0, -tc.x) * VERTEX.x + vec3(0.0, VERTEX.y, 0.0), 1.0)).xyz;
}
void fragment() {
	vec3 c = texture(pictures, vec3(UV, cfg.x)).rgb;
	ALBEDO = c * c * 4.0 * cfg.y * mix(1.0, smoothstep(0.69, 0.64, UV.y), war);
}
