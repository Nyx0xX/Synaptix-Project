// True below the first surface seen from the sky. Include after rf_atmosphere.gdshaderinc.
bool under_roof(vec3 p) {
	vec2 uv = (p.xz - atm_roof.xy) * atm_roof.z;
	if (atm_roof.z <= 0.0) {
		return false;
	}
	if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))) {
		return atm_roof.w < 0.3;    // deep inside: no weather anywhere
	}
	return p.y < textureLod(atm_roof_tex, uv, 0.0).r;
}
