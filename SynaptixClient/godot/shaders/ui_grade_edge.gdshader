shader_type canvas_item;
// Moving border of the two highest item grades: two bright runs that circle the slot. One material per grade is
// shared by every slot, so nothing is redrawn by script; a hidden slot is not drawn at all.
uniform vec4 tone : source_color = vec4(1.0);
uniform float period = 1.5;
uniform float motion = 1.0;

void fragment() {
	vec2 p = UV - 0.5;
	float angle = atan(p.y, p.x);
	float wave = abs(cos(angle - TIME * 6.2831853 / period * motion));
	float energy = wave * wave * wave * wave;
	vec2 px = UV / fwidth(UV);
	vec2 far = (1.0 - UV) / fwidth(UV);
	float edge = min(min(px.x, px.y), min(far.x, far.y));
	float line = 1.0 - step(2.0, edge);
	COLOR = vec4(mix(tone.rgb * 0.45, mix(tone.rgb, vec3(1.0), 0.45), energy), line * tone.a);
}
