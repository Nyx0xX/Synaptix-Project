// Shape of one puff of steam, mist or dust, shared by the sheets and the volumes.
// side -1 to 1, up 0 at the source to 1, tall = height in half widths, flow as in FogVents.
float vent_body(vec2 side, float up, float tall, vec4 flow, float clock) {
	up = clamp(up, 0.0, 1.0);      // MSAA can hand over a little less or more, and pow() of less than zero is a white ball on screen
	float is_plume = abs(flow.y);
	// Most of a sheet or box is empty for certain, whatever the noise says. Nothing is read there.
	float rim = clamp(1.0 - dot(side, side), 0.0, 1.0);
	float bank = rim * smoothstep(0.0, 0.30, up) * (1.0 - smoothstep(0.25, 1.0, up));
	float wide = 0.16 + 0.58 * pow(up, 0.7);
	float foot = smoothstep(0.0, 0.14, up) * pow(1.0 - up, 0.9);
	float gap = max(length(side) - 0.64 * up, 0.0) / wide;
	if (mix(bank, exp(-gap * gap * 1.3) * foot, is_plume) < 0.12) {
		return 0.0;
	}
	float rise = clock * flow.x;
	// Mist lies in flat layers, a plume boils upward.
	vec2 p = vec2(side.x + side.y * 0.7, up * tall * mix(1.9, 1.0, is_plume) + side.y * 0.3);
	p.x -= clock * 0.012 * (1.0 - is_plume);
	vec2 big = textureLod(atm_weather_tex, vec2(p.x * 0.20 + flow.w, rise - p.y * 0.20), 0.0).rg;
	float mid = textureLod(atm_weather_tex, vec2(p.x * 0.55 - flow.w, rise * 2.1 - p.y * 0.55) + (big - 0.5) * 0.18, 0.0).r;
	float fine = textureLod(atm_weather_tex, vec2(p.x * 1.27 + flow.w, rise * 3.3 - p.y * 1.27) + (mid - 0.5) * 0.10, 0.0).g;
	float puff = big.r * 0.42 + mid * 0.36 + fine * 0.22;
	vec2 off = side + (big.yx - 0.5) * 0.9 * up;
	float plume = exp(-dot(off, off) / (wide * wide) * 1.3) * foot;
	float shape = mix(bank, plume, is_plume);
	return clamp(shape * 1.9 - (1.0 - puff) * 1.15, 0.0, 1.0) * smoothstep(0.0, 0.25, shape);
}
