// Volumetric cloud layer, 1.5 to 3.8 km. Distances in kilometres.
uniform sampler3D noise_tex : repeat_enable, filter_linear_mipmap;

const float CLOUD_TOP_KM = 3.8;
const float PLANET_KM = 6360.0;

float shell_distance(float dir_y, float h) {
	float b = PLANET_KM * dir_y;
	return -b + sqrt(b * b + 2.0 * PLANET_KM * h + h * h);
}

// x = density, y = smooth outer hull, negative outside. Detail only carves into the hull.
vec2 cloud_density(vec3 p, float h, float lod, bool detail) {
	vec2 uv = p.xz / ATM_WEATHER_KM + atm_cloud_off.xy + atm_cloud_off.zw;
	// One fetch each for bend and weather: this runs for every sample.
	vec2 bend = textureLod(noise_tex, vec3(uv * 9.0, h * 0.35), 0.0).rg - 0.5;
	vec2 weather = textureLod(atm_weather_tex, uv + bend * 0.022, 0.0).rg;
	float edge = 1.0 - atm_cloud.x;
	float cov = smoothstep(edge - 0.06, edge + 0.22, weather.r);
	if (cov <= 0.01) {
		// Outside the footprint the value falls with distance, so the march slows down in time.
		return vec2(0.0, -0.45 - 10.0 * max(edge - 0.06 - weather.r, 0.0));
	}
	// Thin cover stays low: rounded tops instead of narrow spires.
	float tall = mix(0.55, 1.0, weather.g) * mix(0.42, 1.0, smoothstep(0.0, 0.8, cov));
	float shape = smoothstep(0.0, 0.16, h) * (1.0 - smoothstep(0.35 * tall, tall, h));
	vec3 q = p + vec3(atm_cloud_off.x, 0.0, atm_cloud_off.y) * ATM_WEATHER_KM;
	float n = textureLod(noise_tex, q * 0.23, lod).r;
	// Far clouds get a wider edge on LOW to HIGH: a hard edge finer than a buffer texel flickers.
	float hull = (cov * shape - (1.0 - n) * 0.74) / (0.30 + (lean_deck ? 0.09 * lod : 0.0));
	float d = clamp(hull, 0.0, 1.0);
	if (detail && d > 0.0) {
		float e = mix(textureLod(noise_tex, q * 0.95, lod).g, textureLod(noise_tex, q * 2.7, lod).g, 0.35);
		d = clamp(d - (1.0 - e) * 0.85 * (1.0 - d * 0.85), 0.0, 1.0);
	}
	return vec2(d * atm_cloud.y, hull);
}

vec3 cloud_point(vec3 dir, float t, out float h) {
	vec3 p = dir * t;
	p.y += t * t * (1.0 - dir.y * dir.y) / (2.0 * PLANET_KM);
	h = clamp((p.y - ATM_CLOUD_BASE_KM) / (CLOUD_TOP_KM - ATM_CLOUD_BASE_KM), 0.0, 1.0);
	return p;
}

float hg(float c, float g) {
	float k = 1.0 + g * g - 2.0 * g * c;
	return (1.0 - g * g) / (12.566 * k * sqrt(k));
}

// Share of cloud light left after the haze in front of it. A closed deck fades sooner.
float cloud_haze(float dir_y) {
	float deck = smoothstep(0.7, 1.0, atm_cloud.x);
	return exp(-shell_distance(max(dir_y, 0.0), ATM_CLOUD_BASE_KM) / mix(48.0, 20.0, deck)) * smoothstep(0.02, 0.12, dir_y);
}

// Returns premultiplied light and transmittance.
vec4 march_clouds(vec3 dir, int steps, int light_steps, float jitter, vec3 tint) {
	if (dir.y < 0.02 || atm_cloud.x < 0.01) {
		return vec4(0.0, 0.0, 0.0, 1.0);
	}
	float t0 = shell_distance(dir.y, ATM_CLOUD_BASE_KM);
	float t1 = min(shell_distance(dir.y, CLOUD_TOP_KM), t0 + 9.0);
	float dt = (t1 - t0) / float(steps);
	// LOW to HIGH march at a quarter of the screen: the noise is filtered to the size of one texel there.
	float lod = lean_deck ? clamp(log2(t0 / 1.5), 0.0, 4.0) : clamp(log2(t0 / 12.0), 0.0, 2.0);
	float c = dot(dir, atm_key_dir);
	float phase = mix(hg(c, 0.72), hg(c, -0.18), 0.45) * 12.566;
	float deck = smoothstep(0.7, 1.0, atm_cloud.x);
	float trans = 1.0;
	vec3 light = vec3(0.0);
	// Steps shorten close to the smooth hull so thin edges are not skipped. Bisection finds
	// its exact surface and fine steps follow from there. Sample depth is then continuous
	// between pixels, so clouds show no slices.
	float t = t0 + mix(0.3, 0.7, jitter) * dt;
	float seg = dt;
	float last_clear = t0;
	float prev = 0.0;
	bool inside = false;
	int budget = steps * 3;
	for (int i = 0; i < budget; i++) {
		if (t > t1) {
			break;
		}
		float h;
		vec3 p = cloud_point(dir, t, h);
		if (!inside) {
			float gap = cloud_density(p, h, lod, false).y;
			if (gap <= 0.0) {
				last_clear = t;
				t += dt * clamp(-gap, 0.25, 1.0);
				continue;
			}
			float a = last_clear;
			float b = t;
			for (int k = 0; k < 4; k++) {
				float m = 0.5 * (a + b);
				vec3 mp = cloud_point(dir, m, h);
				if (cloud_density(mp, h, lod, false).y > 0.0) {
					b = m;
				} else {
					a = m;
				}
			}
			t = b;
			seg = dt * 0.14;
			prev = 0.0;
			inside = true;
			p = cloud_point(dir, t, h);
		}
		vec2 dens = cloud_density(p, h, lod, true);
		float d = 0.5 * (dens.x + prev);
		prev = dens.x;
		if (dens.y <= 0.0) {
			inside = false;
			last_clear = t;
		}
		if (d <= 0.003) {
			t += seg;
			seg = min(seg * 1.35, dt * 0.45);
			continue;
		}
		float od = 0.0;
		float ls = 0.16;
		vec3 lp = p;
		for (int j = 0; j < light_steps; j++) {
			lp += atm_key_dir * ls;
			float lh = (lp.y - ATM_CLOUD_BASE_KM) / (CLOUD_TOP_KM - ATM_CLOUD_BASE_KM);
			if (lh < 1.0 && lh > 0.0) {
				od += cloud_density(lp, lh, lod + 0.5, false).x * ls;
			}
			ls *= 1.8;
		}
		od *= 13.0;
		float direct = exp(-od) * phase * 0.36 + exp(-od * 0.26) * 0.34 + exp(-od * 0.06) * 0.09;
		direct *= mix(1.0, 1.0 - exp(-d * 6.0), 0.45);
		vec3 amb = mix(atm_horizon_color * 0.42, atm_zenith_color * 1.1 + atm_horizon_color * 0.24, h);
		vec3 src = (atm_key_color * direct + amb * mix(mix(0.5, 0.85, deck), 1.0, h)) * tint;
		float step_t = exp(-d * seg * 11.0);
		light += trans * (1.0 - step_t) * src;
		trans *= step_t;
		if (trans < 0.02) {
			trans = 0.0;
			break;
		}
		t += seg;
		seg = min(seg * 1.35, dt * 0.45);
	}
	return vec4(light, trans);
}
