// Rare sights: aurora, sea of clouds, eclipse, meteors and orbital debris.
uniform int aurora_steps = 8;
uniform float aurora_violet = 0.35;     // 0 = green and cyan, 1 = mostly violet
uniform float cloud_sea = 0.0;          // 1 on maps that float above the clouds
uniform float debris = 0.0;
uniform float meteors = 0.3;
uniform bool fireballs = false;
uniform vec3 war_light = vec3(1.0, 0.69, 0.35);

const float ECLIPSE_RADIUS = 0.034;

// Ground track of one curtain, in units of 100 km.
float curtain(float x, float i, float offset) {
	float clock = atm_wind.w;
	return offset + 0.42 * sin(x * 0.8 + i * 2.1 + clock * 0.02) + 0.17 * sin(x * 2.3 + i * 4.0 + clock * 0.05) + 0.075 * sin(x * 5.3 - clock * 0.08 + i) + 0.012 * sin(x * 11.7 + clock * 0.1);
}

// Three curtains of light, 100 to 225 km up. The view ray is walked upwards and every crossing
// with a curtain is solved exactly, so there is no noise. Folds give several crossings.
vec3 aurora(vec3 dir, int steps, float jitter) {
	if (dir.y < 0.03 || atm_omen.w < 0.004) {
		return vec3(0.0);
	}
	// Arrays, not vectors: reading a vector with a loop counter makes the AMD compiler complain.
	const float OFFSET[3] = float[3](1.15, 2.30, -1.50);
	const float GAIN[3] = float[3](1.0, 0.8, 0.9);
	float clock = atm_wind.w;
	vec3 low = mix(vec3(0.10, 1.0, 0.52), vec3(0.16, 0.72, 0.95), aurora_violet);
	vec3 high = mix(vec3(0.34, 0.30, 1.0), vec3(0.85, 0.22, 0.95), aurora_violet);
	float s0 = 1.0 / (dir.y + 0.16);
	float a = (dir.x * 0.8776 + dir.z * 0.4794) * s0;
	float b = (dir.x * 0.4794 - dir.z * 0.8776) * s0;
	vec3 sum = vec3(0.0);
	for (int i = 0; i < 3; i++) {
		float n = float(i);
		// A curtain sways at most 0.68 to each side, so only that part of the ray is searched.
		float reach = b * sign(OFFSET[i]);
		float m0 = max(1.0, (abs(OFFSET[i]) - 0.68) / max(reach, 1e-3));
		float m1 = min(2.25, (abs(OFFSET[i]) + 0.68) / max(reach, 1e-3));
		if (reach <= 0.0 || m0 >= m1) {
			continue;
		}
		float dk = (m1 - m0) / float(steps);
		float start = m0;
		float before = b * m0 - curtain(a * m0, n, OFFSET[i]);
		for (int j = 0; j <= steps; j++) {
			float m = min(start + (float(j) + jitter) * dk, m1);
			float f = b * m - curtain(a * m, n, OFFSET[i]);
			if (before * f < 0.0) {
				float w = before / (before - f);
				float mid = mix(m0, m, w);
				w = clamp(w - (b * mid - curtain(a * mid, n, OFFSET[i])) / (f - before), 0.0, 1.0);
				float k = (mix(m0, m, w) - 1.0) / 1.25;
				float x = a * mix(m0, m, w);
				// Seen edge-on a fold is brighter, up to a limit.
				float slope = abs(f - before) / (max(m - m0, 1e-4) * s0);
				float rays = textureLod(atm_weather_tex, vec2(x * 0.33 + 0.1 * n, 0.21 * n + clock * 0.0008), 0.0).r * 0.6
					+ textureLod(atm_weather_tex, vec2(x * 1.3 - clock * 0.001, 0.4 + 0.3 * n), 0.0).r * 0.4;
				float area = 0.25 + smoothstep(0.25, 0.7, textureLod(atm_weather_tex, vec2(x * 0.045 + clock * 0.0002, 0.13 + n * 0.31), 0.0).g);
				float fall = smoothstep(0.0, 0.05, k) * exp(-k * (4.6 - 2.6 * rays)) * (1.0 - smoothstep(0.85, 1.0, k));
				sum += mix(low, high, smoothstep(0.03, 0.6, k)) * GAIN[i] * fall * (0.12 + 1.5 * rays * rays) * area * smoothstep(0.0, 0.5, slope) / max(slope, 0.28);
			}
			before = f;
			m0 = m;
		}
	}
	return sum * 0.30 * atm_omen.w * smoothstep(0.03, 0.20, dir.y);
}

float sea_height(vec2 uv, float lod, float detail) {
	float a = textureLod(atm_weather_tex, uv, lod).r;
	float b = 1.0 - textureLod(atm_weather_tex, uv * 2.7 + 0.21, lod + 1.0).g;
	float c = textureLod(atm_weather_tex, uv * 7.1 + 0.63, lod + 1.5).r;
	return clamp(smoothstep(0.12, 0.80, a) * 0.66 + sqrt(1.0 - b * b) * 0.24 * smoothstep(0.1, 0.5, a) + c * 0.10 * detail, 0.0, 1.0);
}

// Cloud tops below the map, as a height field. Distances in kilometres.
vec3 sea_of_clouds(vec3 dir, int steps, float jitter, vec3 tint) {
	const float TOP = 0.50;
	const float DEEP = 0.42;
	const float SPAN = 11.0;
	float down = max(-dir.y, 0.012);
	float t = TOP / down;
	float dt = DEEP / down / float(steps);
	float lod = clamp(log2(t / 5.0), 0.0, 5.0);
	vec2 home = atm_cloud_off.zw * ATM_WEATHER_KM / SPAN + atm_cloud_off.xy * 1.6;
	float last = t;
	float before = 1.0;
	t += dt * mix(0.2, 1.0, jitter);
	for (int i = 0; i <= steps; i++) {
		float gap = 1.0 - (t * down - TOP) / DEEP - sea_height(home + dir.xz * t / SPAN, lod, 1.0);
		if (gap <= 0.0) {
			t = mix(last, t, before / max(before - gap, 1e-4));
			break;
		}
		before = gap;
		last = t;
		t += dt;
	}
	vec2 uv = home + dir.xz * t / SPAN;
	float h = sea_height(uv, lod, 1.0);
	// Slope towards the light, near and far, gives soft sides and long shadows.
	vec2 to = atm_key_dir.xz / max(atm_key_dir.y, 0.25);
	float near = sea_height(uv + to * 0.008, lod, 1.0);
	float far = sea_height(uv + to * 0.030, lod, 0.0);
	float lit = clamp(0.60 + (h - near) * 3.0 + (h - far) * 1.3, 0.05, 1.25);
	float open = mix(0.30, 1.0, h);
	vec3 col = (atm_key_color * lit * 0.34 + atm_horizon_color * 0.34 * open + atm_zenith_color * 0.60 * open) * tint;
	return mix(atm_horizon_color, col, exp(-t / 22.0) * smoothstep(0.004, 0.06, -dir.y));
}

float sun_angle(vec3 dir) {
	return acos(clamp(dot(dir, atm_sun_dir), -1.0, 1.0));
}

// 1 inside the torn opening that shows the sun during a Chip War.
float sky_gap(vec3 dir, float a) {
	if (atm_omen.z < 0.002) {
		return 0.0;
	}
	vec2 uv = dir.xz / (max(dir.y, 0.0) + 0.35);
	float tear = textureLod(atm_weather_tex, uv * 0.36 + atm_cloud_off.xy * 2.0, 0.0).r * 0.62 + textureLod(atm_weather_tex, uv * 1.3, 1.0).g * 0.38 - 0.5;
	tear += (textureLod(atm_weather_tex, uv * 3.1 + 0.3, 1.0).r - 0.5) * 0.10;
	return smoothstep(-0.02, 0.30, atm_omen.z * 0.42 - a + tear * 0.62);
}

// Dust moon in front of the sun. Returns extra light, `cover` hides whatever is behind the disc.
vec3 eclipse(vec3 dir, float a, out float cover) {
	cover = 0.0;
	float e = atm_omen.y;
	if (e < 0.002 || a > 0.9) {
		return vec3(0.0);
	}
	vec3 side = normalize(cross(atm_sun_dir, vec3(0.31, 0.90, 0.30)));
	vec3 up = cross(side, atm_sun_dir);
	vec3 centre = normalize(atm_sun_dir + (side * 0.8 + up * 0.6) * (1.0 - smoothstep(0.0, 0.92, e)) * 0.16);
	float b = acos(clamp(dot(dir, centre), -1.0, 1.0));
	cover = (1.0 - smoothstep(ECLIPSE_RADIUS * 0.985, ECLIPSE_RADIUS * 1.015, b)) * smoothstep(0.05, 0.5, e);
	float full = smoothstep(0.72, 1.0, e);
	float r = max(b - ECLIPSE_RADIUS, 0.0);
	float x = atan(dot(dir - centre, side), dot(dir - centre, up)) / TAU;
	float turn = atm_wind.w * 0.0006;
	float broad = textureLod(atm_weather_tex, vec2(x * 1.0 + turn, b * 0.5), 1.0).r;
	float fine = textureLod(atm_weather_tex, vec2(x * 5.0 - turn, b * 0.8 + 0.4), 0.0).r;
	float rays = smoothstep(0.25, 0.85, broad * 0.6 + fine * 0.4);
	vec3 hot = vec3(1.0, 0.82, 0.62);
	vec3 red = mix(vec3(1.0, 0.45, 0.22), vec3(1.0, 0.13, 0.05), atm_omen.x);
	vec3 col = hot * exp(-r * 260.0) * 2.4 + mix(red, hot, 0.35) * exp(-r * 60.0) * (0.5 + rays) * 1.3;
	col += red * (exp(-r * 17.0) * rays * 0.85 + exp(-r * 5.5) * 0.17);
	return col * full;
}

// Long beams out of the opening while the clouds are still closed around it.
vec3 sun_shafts(vec3 dir, float a, float hole) {
	float gain = atm_omen.z * (1.0 - smoothstep(0.0, 0.6, atm_omen.y)) * smoothstep(-0.02, 0.14, atm_sun_dir.y) * smoothstep(1.4, 0.8, a);
	if (gain < 0.01 || a > 1.4) {
		return vec3(0.0);
	}
	vec3 side = normalize(cross(atm_sun_dir, vec3(0.0, 1.0, 0.0)));
	vec3 up = cross(side, atm_sun_dir);
	float x = atan(dot(dir, side), -dot(dir, up));
	float beam = textureLod(atm_weather_tex, vec2(x * 0.30 + atm_wind.w * 0.0007, 0.31), 2.0).r * 0.6 + textureLod(atm_weather_tex, vec2(x * 1.1 - atm_wind.w * 0.001, 0.77), 2.0).r * 0.4;
	beam = smoothstep(0.30, 0.90, beam) * smoothstep(1.45, 0.35, abs(x)) * smoothstep(0.04, 0.30, a);
	// A wide glow carries most of the light, the beams only shape it.
	return war_light * gain * (beam * exp(-a * 1.5) * 0.50 * (1.0 - hole * 0.5) + exp(-a * 5.0) * 0.30 + exp(-a * 1.7) * 0.20);
}

vec3 meteor(vec3 dir) {
	vec3 col = vec3(0.0);
	for (int i = 0; i < 2; i++) {
		float period = 7.0 + float(i) * 4.3;
		float slot = floor(atm_wind.w / period);
		float age = fract(atm_wind.w / period) * period;
		vec3 seed = vec3(slot, float(i) * 17.0, 5.0);
		float life = fireballs ? 2.6 : 0.9;
		if (age > life || hash13(seed) > meteors * 0.40) {
			continue;
		}
		float az = hash13(seed + 3.1) * TAU;
		vec3 from = normalize(vec3(sin(az), 0.55 + hash13(seed + 5.3) * 0.8, cos(az)));
		vec3 way = normalize(cross(from, vec3(0.0, 1.0, 0.0)) * (hash13(seed + 9.7) - 0.5) * 1.6 + vec3(0.0, -1.0, 0.0));
		way = normalize(way - from * dot(way, from));
		float len = fireballs ? 0.55 : 0.40;
		vec3 q = dir - from * dot(dir, from);
		float along = dot(q, way) - age / life * len;
		// Round in front of the head, a thin line behind it.
		float across = length(vec2(length(q - way * dot(q, way)), max(along, 0.0)));
		float tail = fireballs ? 0.10 : 0.16;
		float body = exp(min(along, 0.0) / tail * 3.0);
		float glow = exp(-across * across * 6.0e5) * 2.2 + (fireballs ? exp(-across * 90.0) * 0.25 : 0.0);
		vec3 tint = fireballs ? mix(vec3(1.0, 0.24, 0.05), vec3(1.0, 0.75, 0.40), body) : vec3(0.80, 0.90, 1.0);
		col += tint * body * glow * step(0.0, dot(dir, from)) * sin(PI * clamp(age / life, 0.0, 1.0));
	}
	return col * smoothstep(0.02, 0.12, dir.y);
}

// Wreckage in orbit that catches the sun, in one slowly moving belt.
vec3 orbital_glints(vec3 dir) {
	float turn = atm_wind.w * 0.0009;
	vec3 axis = normalize(vec3(0.35, 0.62, -0.70));
	float lat = dot(dir, axis);
	if (abs(lat) > 0.12) {
		return vec3(0.0);
	}
	vec3 u = normalize(cross(axis, vec3(0.0, 1.0, 0.0)));
	vec2 p = vec2((atan(dot(dir, cross(axis, u)), dot(dir, u)) + turn) * 26.0, lat * 26.0);
	vec2 id = floor(p);
	float h = hash13(vec3(id, 3.0));
	if (h < 0.62) {
		return vec3(0.0);
	}
	vec2 o = vec2(hash13(vec3(id, 11.0)), hash13(vec3(id, 23.0))) * 0.6 + 0.2;
	float r = length(p - id - o) / 26.0 * 1000.0;
	float blink = pow(0.5 + 0.5 * sin(atm_wind.w * (0.5 + h * 1.4) + h * 90.0), 10.0);
	return mix(vec3(0.70, 0.90, 1.0), vec3(1.0, 0.86, 0.64), hash13(vec3(id, 31.0))) * exp(-r * r * 0.9) * (0.12 + 2.6 * blink) * exp(-lat * lat * 260.0);
}
