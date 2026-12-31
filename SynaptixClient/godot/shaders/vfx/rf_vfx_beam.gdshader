shader_type spatial;
// Vertical light: curtain at the feet, light pillar, outer ribbon of Protection.
render_mode unshaded, blend_add, depth_draw_never, cull_disabled, shadows_disabled, fog_disabled;
#include "res://shaders/vfx/rf_vfx_common.gdshaderinc"
uniform sampler2D noise_tex : filter_linear_mipmap, repeat_enable;
uniform float calm = 0.0;
uniform bool ribbon = false;
uniform float ground_h[16];      // ribbon only: ground height around the circle
instance uniform float race = 0.0;
instance uniform vec4 state = vec4(1.0, 1.0, 0.0, 0.0);
varying flat vec4 cfg;           // energy, streaks, falloff, base glow
varying flat vec4 cfg2;          // band, side, rise, delay
varying float grow;

void vertex() {
	cfg = COLOR * vec4(4.0, 16.0, 4.0, 1.0); cfg2 = CUSTOM0;
	grow = ribbon ? state.z : smoothstep(cfg2.w, cfg2.w + 0.4, state.x);
	if (ribbon) {
		float p = UV.x * 16.0; int i = int(p) % 16;
		VERTEX.xz *= mix(0.18, 1.0, smoothstep(0.0, 1.0, grow));
		VERTEX.y += mix(ground_h[i], ground_h[(i + 1) % 16], fract(p)) * smoothstep(0.3, 1.0, grow);
		// The part next to the camera folds away: it would fill the screen and hide the fight.
		vec3 foot = (MODEL_MATRIX * vec4(VERTEX.x, 0.0, VERTEX.z, 1.0)).xyz;
		VERTEX.y -= UV.y * 0.95 * (1.0 - smoothstep(3.5, 6.0, distance(foot.xz, CAMERA_POSITION_WORLD.xz)));
	} else VERTEX.y *= mix(0.25, 1.0, grow);
}

void fragment() {
	float up = clamp(UV.y, 0.0, 1.0); // MSAA can push it past the edge, and pow() of a negative is NaN
	float n = texture(noise_tex, vec2(UV.x * cfg.y * 1.6, up * 0.10 - TIME * cfg2.z * 0.12)).r;
	float s = smoothstep(0.42, 0.80, n);
	float reach = clamp(1.0 - up / (0.12 + s * 0.95), 0.0, 1.0);
	float f = 1.0 - abs(dot(normalize(NORMAL + 0.0001), normalize(VIEW)));
	float side = mix(1.0, f * f * 1.6 + 0.15, cfg2.y);
	float v = (s * reach * reach * 1.6 + pow(1.0 - up, cfg.z) * cfg.w * exp(-up * 9.0)) * side;
	v += cfg2.x * pow(max(sin(3.14159 * up), 0.0), 1.5) * (0.65 + 0.7 * n);
	int r = int(race + 0.5);
	ALBEDO = mix(VFX_EDGE[r], VFX_CORE[r], clamp(v * 0.7 - 0.35, 0.0, 1.0)) * v * cfg.x * state.y * smoothstep(0.0, 0.3, grow) * mix(1.0, 0.7, calm);
}
