// Sky body shared by the quarter and half resolution variants.
// Rule: no built-in clock, light or camera position here. Each would re-render the
// ambient cubemap every frame. Animation arrives through global values instead.
uniform bool lean_deck = true;          // LOW to HIGH: closed decks without the volume march, steady sampling
#include "res://shaders/atmosphere/rf_atmosphere.gdshaderinc"
#include "res://shaders/atmosphere/rf_clouds.gdshaderinc"

global uniform vec3 atm_sun_dir;
global uniform vec3 atm_moon_dir;
global uniform mat3 atm_star_basis;
global uniform vec4 atm_flash;          // bolt direction x distance in km (xyz), shape seed
global uniform vec4 atm_sky;            // sky gain, haze, night, dither phase

uniform sampler3D scatter_r : repeat_disable, filter_linear;
uniform sampler3D scatter_m : repeat_disable, filter_linear;
uniform vec3 zenith_tint = vec3(1.0);
uniform vec3 horizon_tint = vec3(1.0);
uniform vec3 fog_tint = vec3(1.0);
uniform float fog_share = 0.3;
uniform vec3 cloud_tint = vec3(1.0);
uniform vec3 giant_dir = vec3(0.6, 0.5, 0.6);
uniform int cloud_steps = 14;
uniform int light_steps = 3;
uniform vec3 night_glow = vec3(0.0);
uniform float star_gain = 1.0;
uniform bool bolt_on = true;
uniform float radiance_epoch = 0.0;

float hash13(vec3 p) {
	p = fract(p * 0.1031);
	p += dot(p, p.zyx + 31.32);
	return fract((p.x + p.y) * p.z);
}

#include "res://shaders/atmosphere/rf_wonders.gdshaderinc"

// Dust, ash and storm darkness. AtmosphereDirector._sky_color repeats this for the fog.
vec3 weather_veil(vec3 col, float y) {
	const vec3 L = vec3(0.2126, 0.7152, 0.0722);
	float low = exp(-y * 2.2);
	col = mix(col, vec3(0.96, 1.0, 1.10) * dot(col, L), 0.72 * smoothstep(0.7, 1.0, atm_cloud.x));
	col = mix(col, vec3(1.10, 0.75, 0.42) * dot(col, L), atm_mood.z * (0.66 + 0.3 * low));
	col = mix(col, vec3(1.05, 0.66, 0.46) * dot(col, L), atm_mood.y * 0.85);
	col *= (1.0 - 0.45 * atm_mood.y * low) * max(0.12, 1.0 - 0.52 * smoothstep(0.7, 1.0, atm_cloud.x) - 0.45 * atm_mood.x);
	// Chip War: red air, then the dark of the eclipse with a sunset all around the horizon.
	col = mix(col, vec3(2.30, 0.27, 0.12) * dot(col, L), atm_omen.x * 0.92) * (1.0 - 0.42 * atm_omen.x) * (1.0 - 0.66 * atm_omen.y);
	// Afterwards the air keeps the colour of the winner for a while.
	col *= mix(vec3(1.0), war_light * 1.35, 0.55 * atm_omen.z * (1.0 - atm_omen.y));
	return col + vec3(0.200, 0.046, 0.018) * atm_omen.y * exp(-y * 5.0);
}

vec3 scatter_uv(vec3 dir) {
	vec2 a = normalize(dir.xz + vec2(1e-5));
	vec2 b = normalize(atm_sun_dir.xz + vec2(1e-5));
	float s = atm_sun_dir.y;
	vec3 uv = vec3(sqrt(clamp(dir.y, 0.0, 1.0)), sign(s) * sqrt(abs(s)) * 0.5 + 0.5, acos(clamp(dot(a, b), -1.0, 1.0)) / PI);
	vec3 n = vec3(64.0, 64.0, 24.0);
	return (uv * (n - 1.0) + 0.5) / n;
}

vec3 sky_light(vec3 dir) {
	vec3 uv = scatter_uv(dir);
	vec3 r = texture(scatter_r, uv).rgb;
	vec3 m = texture(scatter_m, uv).rgb;
	float s = atm_sun_dir.y;
	float c = dot(dir, atm_sun_dir);
	float mie = min(hg(c, 0.78), 3.0);
	vec3 col = (r + m * mie * atm_sky.y) * atm_sky.x;
	float up = sqrt(clamp(dir.y, 0.0, 1.0));
	float l = dot(col, vec3(0.2126, 0.7152, 0.0722));
	float day = smoothstep(-0.02, 0.38, s);
	col = mix(col, fog_tint * l, fog_share * (1.0 - up * 0.75) * mix(0.25, 1.0, day));
	col *= mix(horizon_tint, zenith_tint, up);
	// Twilight arch: gold at the horizon, rose above it, strongest towards the sun.
	float dusk = smoothstep(-0.24, -0.03, s) * (1.0 - smoothstep(0.06, 0.34, s));
	if (dusk > 0.0) {
		float side = 0.5 + 0.5 * dot(normalize(dir.xz + vec2(1e-5)), normalize(atm_sun_dir.xz + vec2(1e-5)));
		float y = max(dir.y, 0.0);
		vec3 arch = vec3(1.00, 0.27, 0.035) * exp(-y * 10.0) * pow(side, 3.0) * 0.72
			+ vec3(0.90, 0.17, 0.16) * exp(-y * 4.2) * pow(side, 2.0) * 0.26
			+ vec3(0.42, 0.20, 0.42) * exp(-pow((y - 0.16) * 6.5, 2.0)) * (1.0 - side * 0.7) * 0.16;
		col += arch * dusk;
	}
	vec3 night = mix(vec3(0.020, 0.030, 0.052), vec3(0.0055, 0.0095, 0.024), up) * (1.0 - 0.8 * atm_omen.x);
	col = weather_veil(col, max(dir.y, 0.0));
	return col + night * mix(horizon_tint, zenith_tint, up) + night_glow * exp(-max(dir.y, 0.0) * 5.0);
}

vec3 stars(vec3 dir) {
	vec3 d = atm_star_basis * dir;
	vec3 p = d * 95.0;
	vec3 id = floor(p);
	float h = hash13(id);
	vec3 col = vec3(0.0);
	if (h > 0.972) {
		vec3 o = vec3(hash13(id + 7.1), hash13(id + 13.7), hash13(id + 29.3)) * 0.5 + 0.25;
		vec3 s = normalize(id + o);
		float r = length(cross(d, s)) * 1000.0;
		float mag = pow(hash13(id + 3.3), 7.0);
		vec3 tint = mix(vec3(1.0, 0.80, 0.62), vec3(0.70, 0.82, 1.0), hash13(id + 51.0));
		col += tint * exp(-r * r * mix(1.6, 0.55, mag)) * mix(0.30, 4.0, mag);
	}
	float lat = dot(d, normalize(vec3(0.42, 0.50, -0.76)));
	float n1 = textureLod(noise_tex, d * 0.85, 0.0).r;
	float n2 = textureLod(noise_tex, d * 2.3 + 0.37, 0.0).r;
	float band = exp(-lat * lat * 26.0);
	float dust = smoothstep(0.35, 0.75, n2) * exp(-lat * lat * 160.0);
	vec3 way = mix(vec3(0.42, 0.50, 0.78), vec3(0.92, 0.74, 0.62), exp(-lat * lat * 90.0));
	col += way * band * (0.35 + 0.9 * n1 * n1) * (1.0 - 0.75 * dust) * 0.055;
	return col * star_gain;
}

// Lit sphere in the sky. Returns surface light and disc mask.
vec4 disc(vec3 dir, vec3 c, float radius, out vec3 n) {
	n = vec3(0.0);
	float k = dot(dir, c);
	if (k < cos(radius * 1.15)) {
		return vec4(0.0);
	}
	vec3 q = (dir - c * k) / sin(radius);
	float r2 = dot(q, q);
	n = q - c * sqrt(max(0.0, 1.0 - r2));
	return vec4(1.0, 1.0, 1.0, 1.0 - smoothstep(0.985, 1.0, sqrt(r2)));
}

vec3 bodies(vec3 dir, float clear_view, inout float hide) {
	vec3 col = vec3(0.0);
	vec3 n;
	vec4 g = disc(dir, giant_dir, 0.140, n);
	if (g.a > 0.0) {
		vec3 axis = normalize(vec3(0.28, 0.93, 0.22));
		float lat = dot(n, axis);
		float swirl = textureLod(noise_tex, n * vec3(0.55, 1.6, 0.55) + atm_wind.w * 0.0004, 0.0).r - 0.5;
		float b = lat * 9.0 + swirl * 1.7;
		vec3 band = mix(vec3(0.80, 0.70, 0.56), vec3(0.52, 0.31, 0.20), smoothstep(-0.5, 0.7, sin(b) + 0.5 * sin(b * 2.3 + 1.0)));
		vec3 east = normalize(cross(axis, giant_dir));
		vec2 e = vec2(dot(n, east) - 0.28, (lat + 0.30) * 2.0);
		band = mix(band, vec3(0.62, 0.20, 0.12), smoothstep(0.24, 0.10, length(e)));
		float lit = clamp(dot(n, atm_sun_dir) * 1.15 + 0.08, 0.0, 1.0);
		float rim = pow(1.0 - clamp(-dot(n, dir), 0.0, 1.0), 3.0);
		col += (band * lit * 0.62 + vec3(0.35, 0.50, 0.80) * rim * lit * 0.5) * g.a;
		hide *= 1.0 - g.a;
	}
	vec4 m = disc(dir, atm_moon_dir, 0.0192, n);
	if (m.a > 0.0) {
		float crater = textureLod(noise_tex, n * 0.9 + 0.2, 0.0).g * 0.45 + textureLod(noise_tex, n * 0.35, 0.0).r * 0.55;
		float lit = smoothstep(-0.05, 0.35, dot(n, atm_sun_dir));
		col = mix(col, vec3(0.86, 0.90, 1.0) * mix(0.45, 1.15, crater) * lit * 1.15, m.a);
		hide *= 1.0 - m.a;
	}
	float mg = max(dot(dir, atm_moon_dir), 0.0);
	float full = 0.5 - 0.5 * dot(atm_moon_dir, atm_sun_dir);
	col += vec3(0.42, 0.55, 0.85) * (pow(mg, 900.0) * 0.16 + pow(mg, 60.0) * 0.018) * full * atm_sky.z;
	vec3 dust_dir = normalize(giant_dir + vec3(-0.34, 0.22, 0.10));
	vec4 s = disc(dir, dust_dir, 0.0096, n);
	s.a *= 1.0 - smoothstep(0.0, 0.15, atm_omen.y);
	if (s.a > 0.0) {
		col = mix(col, vec3(0.80, 0.58, 0.42) * smoothstep(-0.05, 0.4, dot(n, atm_sun_dir)), s.a);
		hide *= 1.0 - s.a;
	}
	return col * clear_view;
}

vec3 sun_discs(vec3 dir) {
	float above = smoothstep(-0.012, 0.012, dir.y);
	vec3 low = mix(vec3(1.0, 0.42, 0.16), vec3(1.0, 0.97, 0.92), smoothstep(0.0, 0.35, atm_sun_dir.y));
	float a = acos(clamp(dot(dir, atm_sun_dir), -1.0, 1.0));
	float edge = 1.0 - smoothstep(0.0064, 0.0074, a);
	float limb = sqrt(max(0.0, 1.0 - pow(min(a / 0.0074, 1.0), 2.0)));
	vec3 col = low * (edge * mix(5.0, 10.0, limb) + exp(-a * 42.0) * 0.55 + exp(-a * 9.0) * 0.07);
	vec3 side = normalize(cross(atm_sun_dir, vec3(0.31, 0.90, 0.30)));
	vec3 twin = normalize(atm_sun_dir + side * 0.158);
	float b = acos(clamp(dot(dir, twin), -1.0, 1.0));
	col += low * vec3(0.72, 0.86, 1.0) * ((1.0 - smoothstep(0.0019, 0.0026, b)) * 7.0 + exp(-b * 110.0) * 0.35);
	return col * above * smoothstep(-0.10, 0.02, atm_sun_dir.y);
}

float wave(float x, float s) {
	float i = floor(x);
	float f = x - i;
	f = f * f * (3.0 - 2.0 * f);
	return mix(hash13(vec3(i, s, 3.7)), hash13(vec3(i + 1.0, s, 3.7)), f) - 0.5;
}

// Sideways offset of the lightning channel at a height, both in kilometres.
float channel(float y, float s) {
	return wave(y * 1.3, s) * 0.85 + wave(y * 4.0, s + 1.0) * 0.30 + wave(y * 13.0, s + 2.0) * 0.10 + wave(y * 37.0, s + 3.0) * 0.035;
}

float strand(float x, float y, float at, float slope, float km) {
	float d = abs(x - at) / sqrt(1.0 + slope * slope);
	float w = 0.0011 * km;
	return exp(-d * d / (w * w)) * 5.0 + exp(-d / 0.05) * 0.35 + exp(-d / 0.28) * 0.08;
}

// One trunk and up to four branches, from the cloud base to the ground.
vec3 bolt(vec3 dir) {
	float km = length(atm_flash.xz);
	vec2 b = atm_flash.xz / max(km, 0.01);
	float f = dot(dir.xz, b);
	if (!bolt_on || f < 0.2) {
		return vec3(0.0);
	}
	float x = dot(dir.xz, vec2(-b.y, b.x)) / f * km;
	float y = dir.y / f * km;
	if (y > 2.0 || y < -0.5 || abs(x) > 2.2) {
		return vec3(0.0);
	}
	float s = atm_flash.w;
	float e = 0.01;
	float at = channel(y, s);
	float glow = strand(x, y, at, (channel(y + e, s) - at) / e, km);
	for (int i = 0; i < 4; i++) {
		float k = float(i);
		float top = 1.25 - k * 0.27 - hash13(vec3(s, k, 1.0)) * 0.15;
		float len = 0.35 + hash13(vec3(s, k, 2.0)) * 0.45;
		float down = (top - y) / len;
		if (down < 0.0 || down > 1.0) {
			continue;
		}
		float lean = (hash13(vec3(s, k, 4.0)) > 0.5 ? 1.0 : -1.0) * (0.5 + hash13(vec3(s, k, 5.0)) * 0.8);
		float q = channel(top, s) + lean * (top - y) + (wave(y * 9.0, s + k * 7.0) * 0.16 + wave(y * 31.0, s + k * 9.0) * 0.05) * min(down * 5.0, 1.0);
		glow += strand(x, y, q, lean, km) * (1.0 - down) * 0.45;
	}
	return vec3(0.74, 0.82, 1.0) * glow * (1.0 - smoothstep(1.35, 1.75, y)) * exp(-km * 0.12);
}

vec4 cirrus(vec3 dir) {
	if (dir.y < 0.03) {
		return vec4(0.0);
	}
	vec2 p = dir.xz * shell_distance(dir.y, 8.0) / 46.0 + atm_cloud_off.xy * 0.6 + atm_cloud_off.zw;
	vec2 warp = vec2(textureLod(noise_tex, vec3(p * 0.7, 0.3), 0.0).r - 0.5) * 0.35;
	float a = textureLod(noise_tex, vec3((p + warp) * vec2(0.8, 3.1), 0.7), 0.0).r;
	float f = textureLod(noise_tex, vec3((p + warp) * vec2(2.4, 9.0), 0.1), 0.0).r;
	float m = smoothstep(0.52, 1.0, a * 0.7 + f * 0.3 + atm_cloud.z * 0.22) * atm_cloud.z * smoothstep(0.03, 0.22, dir.y);
	float c = dot(dir, atm_key_dir);
	vec3 l = atm_key_color * (0.26 + hg(c, 0.7) * 0.6) + atm_horizon_color * 0.45;
	return vec4(l * m, m * 0.8);
}

// 1 once rain, snow or ash clouds cover the whole sky.
float deck_closed() {
	return smoothstep(1.02, 1.12, atm_cloud.x);
}

// Underside of a closed deck. rgb = light, a = the same relief as a factor around 1.
vec4 deck_underside(vec3 dir, vec3 tint, out vec3 seams) {
	seams = vec3(0.0);
	float t = shell_distance(max(dir.y, 0.02), ATM_CLOUD_BASE_KM);
	vec2 uv = dir.xz * t / ATM_WEATHER_KM + atm_cloud_off.xy + atm_cloud_off.zw;
	float lod = max(log2(t / 2.2), 0.0);
	vec2 warp = textureLod(atm_weather_tex, uv * 1.7, lod).rg - 0.5;
	vec2 at = uv * 2.6 + warp * 0.045;
	float big = textureLod(atm_weather_tex, at, lod).r;
	float mid = textureLod(atm_weather_tex, uv * 7.7 + warp * 0.10, lod + 1.2).r;
	float fine = textureLod(atm_weather_tex, uv * 23.0 + warp * 0.22, lod + 2.6).r;
	float thick = big * 0.52 + mid * 0.31 + fine * 0.17;
	// Slopes that face the light side catch a little more of it.
	float lee = textureLod(atm_weather_tex, at + atm_key_dir.xz * 0.035, lod).r;
	float relief = mix(1.42, 0.60, smoothstep(0.30, 0.72, thick)) + (lee - big) * 0.9;
	relief = mix(1.0, relief, 0.75 + 0.55 * clamp(atm_mood.x, -0.6, 0.6));
	relief = clamp(relief, 0.35, 1.8);
	vec3 light = (atm_horizon_color * 0.62 + atm_key_color * 0.012) * tint * relief;
	// Blood sky: the thin seams of the deck glow, brightest far away where they pile up.
	if (atm_omen.x > 0.01) {
		float seam = textureLod(atm_weather_tex, uv * 4.3 + warp * 0.30 + 0.17, lod).g;
		float crack = exp(-pow((seam - 0.5) * 15.0, 2.0)) * smoothstep(0.62, 0.36, thick);
		crack += smoothstep(0.42, 0.24, thick) * 0.5;
		light *= 1.0 - 0.38 * atm_omen.x;
		seams = vec3(1.0, 0.085, 0.030) * crack * atm_omen.x * 0.62;
	}
	return vec4(light, relief);
}

void sky() {
	vec3 dir = EYEDIR;
	if (cloud_sea < 0.5 && dir.y < -0.35) {
		// Far below the horizon there is only one colour, so nothing else is worked out.
		COLOR = max(atm_horizon_color * 0.55, vec3(0.0)) + radiance_epoch * 1e-7;
		if (AT_QUARTER_RES_PASS || AT_HALF_RES_PASS) {
			ALPHA = 1.0;
		}
	} else if (AT_QUARTER_RES_PASS || AT_HALF_RES_PASS) {
		vec2 px = FRAGCOORD.xy + atm_sky.w * 5.588238;
		// A per-pixel dither sticks to the screen while clouds and camera move, so the sky seems to shiver.
		// Only ULTRA and EXTREME have the steps and the resolution to hide it.
		float j = lean_deck ? 0.5 : fract(52.9829189 * fract(dot(px, vec2(0.06711056, 0.00583715))));
		vec4 c = lean_deck && (deck_closed() >= 1.0 || atm_mood.z >= 0.99) ? vec4(0.0, 0.0, 0.0, 1.0) : AT_CUBEMAP_PASS
			? march_clouds(dir, 6, 2, 0.5, cloud_tint)
			: march_clouds(dir, cloud_steps, light_steps, j, cloud_tint);
		if (cloud_sea > 0.5 && dir.y < 0.0) {
			c = vec4(sea_of_clouds(dir, AT_CUBEMAP_PASS ? 4 : cloud_steps, j, cloud_tint), 0.0);
		} else if (c.a > 0.02) {
			// Twice the steps on LOW to HIGH, so that fewer curtain crossings are missed without a dither.
			c.rgb += aurora(dir, AT_CUBEMAP_PASS ? 5 : lean_deck ? min(aurora_steps * 2, 16) : aurora_steps, j) * c.a;
		}
		COLOR = c.rgb;
		ALPHA = c.a;
	} else {
		vec3 d = vec3(dir.x, max(dir.y, 0.0), dir.z);
		vec3 air_light = sky_light(d);
		vec3 col = air_light;
		vec3 low_sun = vec3(0.0);
		vec3 pale_sun = vec3(0.0);
		float cover = 0.0;
		vec4 clouds = CLOUD_BUFFER;
		float closed = deck_closed();
		if (closed > 0.0) {
			vec3 seams;
			vec4 deck = deck_underside(d, cloud_tint, seams);
			vec3 solid = lean_deck ? deck.rgb : clouds.rgb * deck.a + deck.rgb * clouds.a;
			solid = solid * (lean_deck ? 1.0 : 1.0 - 0.30 * atm_omen.x) + seams;
			clouds = mix(clouds, vec4(solid, 0.0), closed);
		}
		float a = sun_angle(dir);
		float hole = sky_gap(d, a);
		if (hole > 0.0) {
			// Cloud edges around the opening catch the light behind them.
			vec3 rim = mix(war_light, vec3(1.0, 0.16, 0.06), atm_omen.y) * hole * (1.0 - hole) * (1.0 - hole) * 1.5 * exp(-a * 3.2) * (clouds.rgb / max(dot(atm_horizon_color, vec3(0.33)), 0.02) + 0.35);
			clouds = mix(clouds, vec4(0.0, 0.0, 0.0, 1.0), hole);
			clouds.rgb += rim * (1.0 - clouds.a);
		}
		if (!AT_CUBEMAP_PASS && clouds.a <= 0.0) {
			// Closed clouds: only the sun can still show, low over the horizon or as a pale disc in sand.
			if (dir.y < 0.14 || atm_mood.z > 0.0) {
				vec3 sun = sun_discs(dir) * (1.0 - 0.75 * max(atm_mood.z, atm_mood.y));
				pale_sun = sun * 0.4;
				sun *= 1.0 - smoothstep(0.6, 0.95, atm_omen.y) * smoothstep(0.03, 0.10, a);
				low_sun = sun * (1.0 - smoothstep(0.04, 0.14, dir.y));
			}
		} else if (!AT_CUBEMAP_PASS) {
			float air = smoothstep(-0.01, 0.10, dir.y);
			float hide = 1.0;
			vec3 b = bodies(dir, air, hide);
			if (atm_sky.z > 0.01) {
				col += stars(dir) * hide * atm_sky.z * smoothstep(0.0, 0.28, dir.y);
			}
			vec3 sun = sun_discs(dir) * hide;
			sun *= 1.0 - 0.75 * max(atm_mood.z, atm_mood.y);
			pale_sun = sun * 0.4;
			b *= 1.0 - 0.8 * max(atm_mood.z, atm_mood.y);
			col += b * mix(0.42, 1.0, atm_sky.z);
			if (atm_sky.z > 0.2 && !fireballs) {
				col += meteor(dir) * atm_sky.z;
			}
			if (debris > 0.0) {
				col += orbital_glints(dir) * hide * debris * mix(0.15, 1.0, atm_sky.z) * smoothstep(0.02, 0.2, dir.y);
			}
			if (atm_omen.y > 0.002) {
				vec3 corona = eclipse(dir, a, cover) * air;
				col += stars(dir) * smoothstep(0.7, 1.0, atm_omen.y) * 0.5 * smoothstep(0.05, 0.4, dir.y);
				sun *= 1.0 - smoothstep(0.6, 0.95, atm_omen.y) * smoothstep(0.03, 0.10, a);
				col = (col + sun) * (1.0 - cover) + corona * (1.0 - cover);
			} else {
				col += sun;
			}
			// Close to the horizon the sun burns through the far cloud banks.
			low_sun = sun * (1.0 - smoothstep(0.04, 0.14, dir.y));
		}
		if (closed < 1.0) {
			vec4 ci = cirrus(dir) * (1.0 - 0.85 * atm_mood.z) * (1.0 - closed) * (1.0 - hole);
			col = col * (1.0 - ci.a) + ci.rgb;
		}
		// Haze replaces distant cloud light, but stars and moons stay hidden behind it.
		// Lava glow also lights the underside of the clouds.
		float seen = cloud_haze(dir.y) * (1.0 - 0.7 * atm_mood.z);
		vec3 deck_light = clouds.rgb + night_glow * (1.0 - clouds.a) * 0.75;
		col = col * clouds.a + mix(air_light * (1.0 - clouds.a), deck_light, seen) + low_sun * (1.0 - clouds.a);
		// A wall of blown sand stands in front of the clouds. Ash only blurs the horizon.
		// At full strength it hides them all, so the march can be skipped. The sun stays a pale disc.
		float sand = smoothstep(0.0, 0.98, atm_mood.z);
		col = mix(col, air_light + pale_sun, sand);
		// Dense air hides the lower sky, so far hills do not glow in front of dark clouds.
		// Rain hangs below the clouds as darker curtains.
		if (atm_mood.w > 0.01) {
			float y = max(dir.y, 0.0);
			vec2 az = normalize(dir.xz + vec2(1e-5));
			float shaft = textureLod(atm_weather_tex, az * 0.23 + atm_cloud_off.xy * 3.0 + y * 0.03, 1.0).r;
			shaft = smoothstep(0.42, 0.72, shaft) * closed * max(atm_wet.x - atm_wet.z, 0.0);
			col = mix(col, atm_horizon_color, atm_mood.w * exp(-pow(y * 3.8, 1.6)));
			col *= 1.0 - 0.26 * shaft * exp(-y * 3.4) * smoothstep(0.0, 0.05, y);
		}
		if (atm_omen.z > 0.01) {
			col += sun_shafts(dir, a, hole) * smoothstep(-0.02, 0.05, dir.y);
		}
		// The disc is the darkest thing in the sky, with no haze or beams in front of it.
		col = mix(col, vec3(0.006, 0.002, 0.002), cover * clouds.a);
		if (fireballs && !AT_CUBEMAP_PASS) {
			col += meteor(dir);
		}
		// Never in the cubemap: a flash would stay baked into the ambient light.
		if (!AT_CUBEMAP_PASS && atm_wet.w > 0.003) {
			vec3 from = normalize(vec3(atm_flash.x, length(atm_flash.xz) * 0.35, atm_flash.z));
			float near = exp(-acos(clamp(dot(dir, from), -1.0, 1.0)) * 2.2);
			float folds = textureLod(atm_weather_tex, dir.xz / (max(dir.y, 0.0) + 0.18) * 0.09, 0.0).r;
			folds = mix(0.5, folds, smoothstep(0.0, 0.10, dir.y));
			col += vec3(0.62, 0.72, 1.0) * atm_wet.w * (0.04 + near * 1.2) * (0.35 + 1.3 * folds * folds) * mix(0.15, 1.0, max(1.0 - clouds.a, smoothstep(0.7, 1.0, atm_cloud.x))) * smoothstep(-0.25, 0.10, dir.y) * mix(vec3(1.0), vec3(1.5, 0.34, 0.24), atm_omen.x * 0.8);
			col += bolt(dir) * atm_wet.w * 1.6 * mix(vec3(1.0), vec3(1.5, 0.50, 0.40), atm_omen.x * 0.8);
		}
		if (dir.y < 0.0) {
			col = cloud_sea > 0.5 ? mix(col, CLOUD_BUFFER.rgb, smoothstep(0.0, 0.03, -dir.y)) : mix(col, atm_horizon_color * 0.55, smoothstep(0.0, 0.35, -dir.y));
		}
		COLOR = max(col, vec3(0.0)) + radiance_epoch * 1e-7;
	}
}
