shader_type fog;
// The same steam, mist and dust as real volume for ULTRA and EXTREME.
#include "res://shaders/atmosphere/rf_atmosphere.gdshaderinc"
#include "res://shaders/atmosphere/rf_vent_shape.gdshaderinc"

uniform vec4 look = vec4(0.8, 0.8, 0.8, 0.4);
uniform vec4 flow = vec4(0.1, 0.0, 0.0, 0.0);
uniform float fade = 0.0;

void fog() {
	vec3 q = UVW * 2.0 - 1.0;
	float up = flow.y < 0.0 ? 1.0 - UVW.y : UVW.y;
	vec2 side = q.xz - atm_wind.xy * (atm_wind.z - 0.3) * 0.16 * up * up * abs(flow.y);
	DENSITY = vent_body(side, up, SIZE.y / SIZE.x * 2.0, flow, atm_wind.w) * look.a * fade;
	ALBEDO = look.rgb;
	// Volumes get no light from the sky by themselves.
	EMISSION = look.rgb * atm_particle_light() * 0.42 + vec3(1.0, 0.22, 0.03) * flow.z * exp(-up * 4.5);
}
