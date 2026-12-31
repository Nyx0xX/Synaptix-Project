shader_type spatial;
render_mode unshaded, blend_premul_alpha, depth_draw_never, cull_disabled, shadows_disabled, fog_disabled;

// RF blend 2 and 3 add light. Black in the texture means "nothing here".
uniform sampler2D glow_tex : source_color, filter_linear_mipmap, repeat_enable;
uniform float gain = 0.9;           // from the original material
// How much of the background a bright glow hides. Pure adding turned the blue bars white in front of sunlit rock.
uniform float cover = 0.95;
uniform vec2 fade_m = vec2(700.0, 1200.0);

void fragment() {
	vec3 c = texture(glow_tex, UV).rgb;
	float fade = 1.0 - smoothstep(fade_m.x, fade_m.y, length(VERTEX));
	// The textures are teal. The gates are known as blue, because the client lights them with the sky. Orange lamps stay orange.
	vec3 hue = mix(vec3(1.0), vec3(0.62, 0.80, 1.22), clamp((c.b - c.r) * 3.0, 0.0, 1.0));
	vec3 core = c * c * c * 0.9;      // brighter in the middle of a beam
	ALBEDO = (c * 0.34 + core) * hue * gain * fade;
	ALPHA = clamp(max(c.r, max(c.g, c.b)) * 2.2, 0.0, 1.0) * cover * gain * fade;
}
