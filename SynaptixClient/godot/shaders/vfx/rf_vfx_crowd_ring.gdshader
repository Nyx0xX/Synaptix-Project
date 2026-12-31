shader_type spatial;
// Race skill circle of players that do not get the full effect. Plain rings, one draw for all.
render_mode unshaded, blend_add, depth_draw_never, cull_disabled, shadows_disabled, fog_disabled;
#include "res://shaders/vfx/rf_vfx_common.gdshaderinc"
varying flat vec4 cfg;           // race, protection, touch/roar, brightness
void vertex() { cfg = INSTANCE_CUSTOM; }
void fragment() {
	vec2 q = UV * 2.0 - 1.0; float r = length(q); float px = fwidth(r) * 1.3;
	float e = 1.0 - smoothstep(0.012, 0.012 + px, abs(r - 0.94)); float x = fract(TIME * 0.45);
	// Touch/Roar: a wave that crosses the band. Protection: the closed edge.
	float w = (1.0 - smoothstep(0.010, 0.025 + px, abs(r - 0.80 - x * 0.18))) * sin(3.14159 * x);
	float v = cfg.y * (e + smoothstep(0.80, 0.94, r) * step(r, 0.94) * 0.35) + cfg.z * w;
	int i = int(cfg.x + 0.5);
	ALBEDO = mix(VFX_EDGE[i], VFX_CORE[i], clamp(e * cfg.y * 0.4, 0.0, 1.0)) * v * cfg.w;
}
