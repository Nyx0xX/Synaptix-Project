shader_type canvas_item;
// One shared material for every glass panel. The blurred world comes from `ui_blur_effect.gd`, made once per frame, so no
// panel ever asks for a screen copy. UV marks which part is drawn: x < -5 glass, y > 15 pulsing heat, y > 5 slow drift.

uniform sampler2D blur_tex : filter_linear, repeat_disable;
uniform float blur_on = 0.0;
uniform float motion = 1.0;
uniform vec4 fallback = vec4(0.016, 0.027, 0.051, 0.4);
varying vec4 tint;

void vertex() {
	tint = COLOR;
}

void fragment() {
	if (UV.x < -5.0) {
		vec3 world = textureLod(blur_tex, SCREEN_UV, 0.0).rgb;
		COLOR = vec4(mix(fallback.rgb, world, blur_on), mix(fallback.a, 1.0, blur_on));
	} else {
		vec2 uv = UV;
		float heat = 1.0;
		if (uv.y > 15.0) {
			uv.y -= 20.0;
			heat = 0.86 + 0.14 * sin(TIME * 1.3 + uv.x * 9.0) * motion;
		} else if (uv.y > 5.0) {
			uv.y -= 10.0;
			uv.x += sin(TIME * 0.13) * 0.09 * motion;
		}
		vec4 c = texture(TEXTURE, uv) * tint;
		COLOR = vec4(c.rgb, c.a * heat);
	}
}
