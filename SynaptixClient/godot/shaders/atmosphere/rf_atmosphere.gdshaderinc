// Shared atmosphere values. AtmosphereDirector writes them once per frame.
global uniform float atm_mode;          // 0 = Classic look, 1 = Procedural
global uniform vec3 atm_key_dir;        // towards the sun or moon light
global uniform vec3 atm_key_color;      // linear, includes energy
global uniform vec3 atm_horizon_color;  // linear
global uniform vec3 atm_zenith_color;   // linear
global uniform vec4 atm_cloud;          // coverage, density, cirrus, ground shadow strength
global uniform vec4 atm_cloud_off;      // xy = wind drift, zw = camera position, in weather-map UV
global uniform vec4 atm_wind;           // direction x, z, gust gain, clock
global uniform vec4 atm_bake;           // baked daylight weight, night floor, rain, sun share
global uniform vec4 atm_wet;            // wetness, puddles, snow cover, lightning flash
global uniform vec4 atm_mood;           // extra darkness, ash, dust, closeness of the fog
global uniform vec4 atm_omen;           // blood sky, eclipse, opening around the sun, aurora
global uniform vec4 atm_roof;           // roof grid corner x, z, 1 / size (0 = no grid), open sky at camera
global uniform sampler2D atm_roof_tex : filter_nearest, repeat_disable;
global uniform sampler2D atm_weather_tex : repeat_enable, filter_linear_mipmap;

const float ATM_WEATHER_KM = 32.0;
const float ATM_CLOUD_BASE_KM = 1.5;

float atm_coverage(vec2 uv, float lod) {
	float f = textureLod(atm_weather_tex, uv, lod).r;
	float edge = 1.0 - atm_cloud.x;
	return smoothstep(edge - 0.06, edge + 0.22, f);
}

// Shadow of the visible cloud layer on the ground, 1 = lit.
float atm_cloud_shadow(vec3 world_pos) {
	if (atm_mode < 0.5 || atm_cloud.w <= 0.001) {
		return 1.0;
	}
	vec2 off = atm_key_dir.xz / max(atm_key_dir.y, 0.14) * (ATM_CLOUD_BASE_KM + 0.4);
	vec2 uv = (world_pos.xz * 0.001 + off) / ATM_WEATHER_KM + atm_cloud_off.xy;
	return 1.0 - atm_cloud.w * atm_bake.w * atm_coverage(uv, 1.0);
}

// Baked lightmap to current time of day. At noon this returns the bake unchanged.
vec3 atm_relight(vec3 baked) {
	if (atm_mode < 0.5) {
		return baked;
	}
	float l = dot(baked, vec3(0.2126, 0.7152, 0.0722));
	float flat_light = mix(atm_bake.y, 1.0, smoothstep(0.0, 0.6, l));
	return mix(vec3(flat_light), baked, atm_bake.x);
}

// Light level for unshaded rain, dust and spray, close to 1 at noon.
vec3 atm_particle_light() {
	if (atm_mode < 0.5) {
		return vec3(1.0);
	}
	vec3 l = atm_key_color * 0.22 * atm_bake.w + atm_horizon_color * 0.75 + atm_zenith_color * 0.6;
	return clamp(l, vec3(0.05), vec3(1.1)) + vec3(0.70, 0.80, 1.0) * atm_wet.w * 0.8;
}

// 1 = open to the sky, 0 = under a roof. Outside the grid the camera's own cover counts.
float atm_open_sky(vec3 p) {
	vec2 uv = (p.xz - atm_roof.xy) * atm_roof.z;
	vec2 rim = min(uv, 1.0 - uv);
	float inside = atm_roof.z > 0.0 ? smoothstep(0.02, 0.12, min(rim.x, rim.y)) : 0.0;
	if (inside <= 0.0) {
		return atm_roof.w;
	}
	vec4 above = textureGather(atm_roof_tex, uv, 0) - p.y;
	// The margin keeps slopes from counting as their own roof.
	vec4 open = 1.0 - smoothstep(vec4(1.6), vec4(3.0), above);
	vec2 f = fract(uv * 24.0 - 0.5);
	return mix(atm_roof.w, mix(mix(open.w, open.z, f.x), mix(open.x, open.y, f.x), f.y), inside);
}

vec2 atm_cover_at(vec2 uv, float y) {
	vec4 above = textureGather(atm_roof_tex, uv, 0) - y;
	vec4 open = 1.0 - smoothstep(vec4(1.6), vec4(3.0), above);
	vec4 side = smoothstep(vec4(12.0), vec4(45.0), above);
	vec2 f = fract(uv * 24.0 - 0.5);
	return vec2(mix(mix(open.w, open.z, f.x), mix(open.x, open.y, f.x), f.y), mix(mix(side.w, side.z, f.x), mix(side.x, side.y, f.x), f.y));
}

// x = open to the sky, y = covered so high up that light still comes in from the side, like under a bridge.
vec2 atm_cover(vec3 p) {
	if (atm_roof.z <= 0.0) {
		return vec2(atm_roof.w);
	}
	vec2 uv = (p.xz - atm_roof.xy) * atm_roof.z;
	vec2 rim = min(uv, 1.0 - uv);
	float inside = smoothstep(0.02, 0.30, min(rim.x, rim.y));
	vec2 here = inside > 0.0 ? atm_cover_at(uv, p.y) : vec2(0.0);
	if (inside >= 1.0) {
		return here;
	}
	// Outside the grid the place of the camera stands in for the unknown.
	vec2 there = atm_cover_at((atm_cloud_off.zw * ATM_WEATHER_KM * 1000.0 - atm_roof.xy) * atm_roof.z, p.y);
	return mix(vec2(atm_roof.w, there.y), here, inside);
}

// Rings of falling drops on still water. xy = slope, z = brightness of the ring. One cell per layer:
// the drop stays far enough inside its cell that no neighbour has to be looked at.
vec3 atm_drops(vec2 p, float clock) {
	vec2 id = floor(p);
	vec2 h = fract(id * vec2(0.1031, 0.1030));
	h += dot(h, h.yx + 33.33);
	float turn = clock * (0.9 + 0.5 * fract(h.x * h.y)) + fract((h.x + h.y) * h.x) * 7.0;
	h = fract((h.xx + h.yx + floor(turn) * vec2(0.618, 0.755)) * h.xy);
	float age = fract(turn);
	vec2 d = p - id - 0.5 - (h - 0.5) * 0.36;
	float r = length(d) + 1e-4;
	float x = r - age * 0.30;
	float env = exp(-x * x * 700.0) * (1.0 - age) * (1.0 - age);
	float wave = sin(x * 46.0) * env;
	return vec3(d / r * wave, env);
}

// Rain, snow and blown sand on surfaces that face up. `light` is the baked light already in `albedo`.
void atm_ground(inout vec3 albedo, inout float rough, vec3 light, vec3 nrm, vec3 world_pos) {
	if (atm_wet.x + atm_wet.z + atm_mood.z < 0.004) {
		return;
	}
	float sky = atm_open_sky(world_pos);
	float up = smoothstep(0.35, 0.85, nrm.y) * sky;
	// Two sizes that never repeat together: about 200 m and 30 m.
	vec2 broad = texture(atm_weather_tex, world_pos.xz * 0.0049).rg;
	// HIGH and below: the small patches fade out by 55 m, and nothing is read for them behind that.
	float detail = atm_wet.y > 0.9 ? 1.0 : 1.0 - smoothstep(32.0, 55.0, distance(world_pos.xz, atm_cloud_off.zw * ATM_WEATHER_KM * 1000.0));
	vec2 mid = broad.gr;
	if (detail > 0.0) {
		mid = mix(mid, texture(atm_weather_tex, world_pos.zx * 0.031 + broad * 0.35).rg, detail);
	}
	float wet = atm_wet.x * sky * mix(0.35, 1.0, up);
	float pool = broad.r * 0.45 + mid.r * 0.55;
	float puddle = atm_wet.y * smoothstep(0.35, 1.0, atm_wet.x) * smoothstep(0.55, 0.66, pool) * smoothstep(0.970, 0.994, nrm.y) * sky;
	// Bright stones and grass tips stand out of thin snow, hollows fill first.
	const vec3 L = vec3(0.2126, 0.7152, 0.0722);
	float grain = clamp(dot(albedo, L) / max(dot(light, L), 0.02) * 2.2, 0.0, 1.0);
	albedo *= mix(1.0, mix(0.72, 0.58, pool), wet) * mix(1.0, 0.70, puddle);
	rough = mix(mix(rough, mix(0.62, 0.36, pool), wet * up), 0.07, puddle);
	if (puddle * atm_bake.z > 0.02) {
		// Drops break the mirror of the puddle. Too small to see further away.
		float near = 1.0 - smoothstep(9.0, 20.0, distance(world_pos.xz, atm_cloud_off.zw * ATM_WEATHER_KM * 1000.0));
		if (near > 0.0) {
			float ring = (atm_drops(world_pos.xz * 1.5, atm_wind.w).z + atm_drops(world_pos.zx * 2.6 + 0.37, atm_wind.w * 1.1).z) * puddle * atm_bake.z * near;
			rough = mix(rough, 0.42, clamp(ring * 1.5, 0.0, 1.0));
			albedo += light * 0.09 * ring;
		}
	}
	if (atm_wet.z > 0.004) {
		float bare = broad.r * 0.34 + mid.g * 0.26 + grain * 0.24 + (1.0 - smoothstep(0.45, 0.92, nrm.y)) * 0.55;
		float cover = smoothstep(bare - 0.16, bare + 0.12, atm_wet.z * 0.98) * smoothstep(0.30, 0.62, nrm.y) * sky * smoothstep(0.0, 0.12, atm_wet.z);
		// Wind ripples and small lumps, faded out before they turn into noise far away.
		float lump = 0.5;
		if (detail > 0.0) {
			lump = mix(lump, texture(atm_weather_tex, vec2(dot(world_pos.xz, atm_wind.xy) * 0.42, dot(world_pos.xz, vec2(-atm_wind.y, atm_wind.x)) * 0.13)).r, detail);
		}
		float shade = clamp(0.5 + (mid.r - 0.5) * 0.9 + (lump - 0.5) * 1.1 + (grain - 0.5) * 0.35, 0.0, 1.0);
		vec3 snow = mix(vec3(0.66, 0.73, 0.84), vec3(1.0, 1.0, 1.0), shade);
		albedo = mix(albedo, snow * light, cover * 0.94);
		rough = mix(rough, 0.82, cover);
	}
	if (atm_mood.z > 0.02) {
		// Sand drifting over the ground with the wind: soft wisps, never hard lines.
		vec2 w = atm_wind.xy;
		vec2 q = vec2(dot(world_pos.xz, w), dot(world_pos.xz, vec2(-w.y, w.x)));
		float a = texture(atm_weather_tex, vec2(q.x * 0.014 - atm_wind.w * 0.10, q.y * 0.050)).r;
		float b = 0.5;
		if (detail > 0.0) {
			b = mix(b, texture(atm_weather_tex, vec2(q.x * 0.041 - atm_wind.w * 0.27, q.y * 0.130)).g, detail);
		}
		float wisp = smoothstep(0.02, 0.80, a * b) * smoothstep(0.55, 0.9, nrm.y) * sky;
		// Based on the ground itself, so the sand always has the colour of its map.
		albedo = mix(albedo, albedo * 1.45 + vec3(0.040, 0.026, 0.014) * light, wisp * atm_mood.z);
	}
}
