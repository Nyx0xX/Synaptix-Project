shader_type spatial;
render_mode blend_mix, depth_draw_never, cull_disabled, specular_schlick_ggx;

// AAA Forward+ Realistic RF Water Shader (AMD Radeon iGPU safe, Vulkan 1.3 clean).
// - Properly assigns view-space NORMAL in fragment() so Godot PBR specular, sun glints,
//   and environment reflections respond physically to every wave, raindrop, wake, and splash.
// - Uses linearized DEPTH_TEXTURE + subtle SCREEN_TEXTURE refraction for crystal-clear
//   shallow edges fading naturally into deeper teal/emerald river water + shoreline foam.
// - World-space multi-octave rotated wave normals prevent UV stretching across riverbeds.
// - Real-time raindrop micro-ripples, player wake, and 16-slot ripple buffer.
// - Procedural sky mode has its own surface below. Classic keeps the look it always had.
uniform sampler2D albedo_tex : source_color, filter_linear_mipmap, repeat_enable;
uniform sampler2D DEPTH_TEXTURE : hint_depth_texture, filter_nearest;
uniform sampler2D SCREEN_TEXTURE : hint_screen_texture, filter_linear_mipmap;
uniform sampler2D wave_tex : filter_linear_mipmap, repeat_enable, hint_default_black;

uniform bool has_albedo_tex = true;
uniform vec3 shallow_color : source_color = vec3(0.18, 0.48, 0.52);
uniform vec3 deep_color : source_color = vec3(0.04, 0.16, 0.24);
uniform vec3 sky_reflect_color : source_color = vec3(0.58, 0.78, 0.94);
uniform vec3 foam_color : source_color = vec3(0.92, 0.97, 1.0);
uniform vec3 sun_direction = vec3(0.45, 0.65, 0.61);
uniform vec3 sun_color : source_color = vec3(1.0, 0.96, 0.88);

uniform float depth_absorption = 0.72;
uniform float refraction_strength = 0.018;
uniform float shore_foam_depth = 0.38;
uniform float wave_scale = 0.52;
uniform float wave_speed = 0.58;
uniform float wave_strength = 0.22;
uniform float fresnel_power = 4.2;
uniform float rain_intensity = 0.0;
uniform float daylight = 1.0;           // 0 deep in a cave, where covered water mirrors no sky

// Player wake: xyz = world pos, w = horizontal speed (m/s)
uniform vec4 player_wake_pos_speed = vec4(0.0, -9999.0, 0.0, 0.0);
// 16-slot live splash/footstep ripple ring buffer: xyz = world pos, w = start on the ripple_now clock (< 0 = inactive)
uniform vec4 ripple_events[16];
// Written by MapLoader every frame. The shader's own TIME runs seconds behind and restarts every hour.
uniform float ripple_now = 0.0;
uniform float ripple_last = -10.0;
// Path of the player through the water, newest first: x, z, distance of the wave from the path, strength.
uniform vec4 wake_trail[8];
uniform float wake_reach = 0.0;
// Looks along the mirrored ray for banks and trees: 0 LOW, 1 MEDIUM and HIGH, 2 ULTRA and EXTREME.
uniform int bank_steps = 1;

#include "res://shaders/atmosphere/rf_atmosphere.gdshaderinc"

varying vec3 v_world_pos;
varying vec3 v_world_nrm;

float _hash21(vec2 p) {
	p = fract(p * vec2(127.1, 311.7));
	p += dot(p, p + 34.53);
	return fract(p.x * p.y);
}

// Multi-octave rotated analytic wave field (world-space, never repetitive diagonal sine stripes)
vec3 _wave_octave(vec2 p, float t, vec2 dir, float freq) {
	float phase = dot(p, dir) * freq + t;
	float s = sin(phase);
	float c = cos(phase);
	return vec3(dir.x * c * freq, dir.y * c * freq, s);
}

vec3 _fbm_waves(vec2 wp, float t) {
	vec2 p = wp * wave_scale;
	vec3 w1 = _wave_octave(p, t * 1.15, normalize(vec2(0.84, 0.54)), 1.00) * 0.42;
	vec3 w2 = _wave_octave(p, t * 1.48, normalize(vec2(-0.62, 0.78)), 1.57) * 0.28;
	vec3 w3 = _wave_octave(p, t * 1.92, normalize(vec2(0.28, -0.96)), 2.43) * 0.18;
	vec3 w4 = _wave_octave(p, t * 2.55, normalize(vec2(-0.91, -0.41)), 3.71) * 0.12;
	return w1 + w2 + w3 + w4;
}

// Subtle crisp raindrop micro-ripples in world space (normal-perturbed, NOT giant bright circles)
vec3 _rain_ripples(vec2 wp, float t, float intensity) {
	if (intensity <= 0.01) {
		return vec3(0.0);
	}
	vec2 uv = wp * 1.35;
	vec2 cell = floor(uv);
	vec2 f = fract(uv);

	vec2 grad = vec2(0.0);
	float micro_foam = 0.0;
	for (int j = -1; j <= 1; j++) {
		for (int i = -1; i <= 1; i++) {
			vec2 nb = vec2(float(i), float(j));
			vec2 cid = cell + nb;
			float rnd = _hash21(cid);
			float cycle = fract(t * (1.15 + rnd * 0.55) + rnd * 6.2831);
			vec2 center = nb + vec2(0.18 + 0.64 * _hash21(cid + 17.3), 0.18 + 0.64 * _hash21(cid + 41.9));
			vec2 diff = f - center;
			float dist = length(diff);
			float radius = cycle * 0.44;
			float env = exp(-pow((dist - radius) * 32.0, 2.0)) * (1.0 - cycle);
			if (env > 0.004 && dist > 0.001) {
				float osc = sin((dist - radius) * 42.0);
				grad += (diff / dist) * osc * env;
				micro_foam += max(0.0, osc) * env * 0.14;
			}
		}
	}
	return vec3(grad * intensity * 0.48, clamp(micro_foam * intensity, 0.0, 0.22));
}

void vertex() {
	vec4 wp = MODEL_MATRIX * vec4(VERTEX, 1.0);
	v_world_pos = wp.xyz;
	v_world_nrm = (MODEL_MATRIX * vec4(NORMAL, 0.0)).xyz;
}

// Slope of a still sheet of water moved by the wind. Three sizes that never line up again.
vec2 wind_waves(vec2 p, float clock) {
	vec2 w = atm_wind.xy;
	vec2 q = vec2(dot(p, w), dot(p, vec2(-w.y, w.x)));
	vec2 a = texture(wave_tex, q / 21.0 - vec2(clock * 0.034, clock * 0.006)).rg;
	vec2 b = texture(wave_tex, vec2(q.x, -q.y) / 8.3 - vec2(clock * 0.061, -clock * 0.023) + 0.31).rg * vec2(1.0, -1.0);
	vec2 c = texture(wave_tex, q.yx / 2.9 - vec2(clock * 0.027, clock * 0.118) + 0.67).gr;
	vec2 s = a * 0.50 + b * 0.42 + c * 0.34;
	return vec2(s.x * w.x - s.y * w.y, s.x * w.y + s.y * w.x);
}

// Crest that opens behind a walking player and follows the way they came.
vec3 player_trail(vec2 p) {
	vec3 best = vec3(0.0);
	for (int i = 0; i < 7; i++) {
		vec4 a = wake_trail[i];
		vec4 b = wake_trail[i + 1];
		vec2 ab = b.xy - a.xy;
		float h = clamp(dot(p - a.xy, ab) / max(dot(ab, ab), 1e-4), 0.0, 1.0);
		vec2 d = p - a.xy - ab * h;
		float r = length(d) + 1e-4;
		vec2 m = mix(a.zw, b.zw, h);
		float width = 0.10 + m.x * 0.13;
		float x = (r - m.x) / width;
		float env = exp(-x * x) * m.y;
		if (env > best.z) {
			best = vec3(d / r * -sin(x * 2.6), env);
		}
	}
	return vec3(best.xy * best.z, best.z);
}

// Sky as a flat mirror would show it, from the same values that draw the real one.
vec3 mirrored_sky(vec3 r, vec3 p) {
	r = normalize(vec3(r.x, abs(r.y) + 0.004, r.z));
	vec3 col = mix(atm_horizon_color, atm_zenith_color, sqrt(r.y));
	float side = max(dot(r, atm_key_dir), 0.0);
	col += atm_key_color * atm_bake.w * (0.10 * pow(side, 6.0) + 0.25 * pow(side, 48.0));
	float t = ATM_CLOUD_BASE_KM / max(r.y, 0.05);
	float cover = atm_coverage((p.xz * 0.001 + r.xz * t) / ATM_WEATHER_KM + atm_cloud_off.xy, 1.0 + log2(t)) * smoothstep(0.02, 0.22, r.y);
	float closed = smoothstep(0.75, 1.05, atm_cloud.x);
	vec3 cloud = atm_horizon_color * 0.62 + atm_key_color * mix(0.17, 0.012, closed);
	return mix(col, cloud, cover * mix(0.85, 0.55, closed)) + vec3(0.62, 0.72, 1.0) * atm_wet.w * 0.18;
}

// Distance of whatever lies behind the water, along the view axis.
float water_bed(vec2 uv, mat4 proj) {
	return proj[3][2] / max(textureLod(DEPTH_TEXTURE, uv, 0.0).r + proj[2][2], 1e-6);
}

void fragment() {
	if (atm_mode > 0.5) {
		vec3 view = CAMERA_POSITION_WORLD - v_world_pos;
		float dist = length(view);
		view /= dist;
		vec3 g = normalize(v_world_nrm);
		g *= g.y < 0.0 ? -1.0 : 1.0;
		float fall = 1.0 - smoothstep(0.40, 0.72, g.y);
		vec2 p = v_world_pos.xz;
		vec2 cover = atm_cover(v_world_pos);
		cover.y *= daylight;
		float open_sky = cover.x;
		vec2 patches = texture(atm_weather_tex, p * 0.0061 + ripple_now * 0.0004).rg;

		// 1. Slope of the surface: wind, rain, steps, wake
		vec2 slope = vec2(0.0);
		float foam = 0.0;
		if (fall < 1.0) {
			float wind = mix(0.35, atm_wind.z, open_sky);
			slope = wind_waves(p, ripple_now) * (0.028 + 0.042 * wind) * mix(0.55, 1.35, patches.r);
			float rain = rain_intensity * open_sky * (1.0 - smoothstep(12.0, 30.0, dist));
			if (rain > 0.01) {
				// Rings of about 30 and 15 cm, each with a faint bright edge.
				vec3 d = atm_drops(p * 0.95, ripple_now) + atm_drops(p.yx * 1.9 + 0.4, ripple_now * 1.13).yxz * 0.8;
				slope += d.xy * rain * 0.85;
				foam += d.z * rain * 0.17;
			}
			if (ripple_now - ripple_last < 1.65) {
				for (int k = 0; k < 16; k++) {
					vec4 ev = ripple_events[k];
					float age = ripple_now - ev.w;
					vec2 d = p - ev.xz;
					float r = length(d) + 1e-4;
					if (ev.w < 0.0 || age < 0.0 || age > 1.65 || r > 2.6 || abs(v_world_pos.y - ev.y) > 0.9) {
						continue;
					}
					// The ring widens, breaks up and dies like a small wave, not like a drawn circle.
					float x = (r - 0.10 - age * 1.15) / (0.10 + age * 0.20);
					float env = exp(-x * x) * exp(-age * 2.4) * (1.0 - age / 1.65) * (0.45 + 1.1 * texture(atm_weather_tex, p * 0.37 + ev.xz).g);
					slope += d / r * -sin(x * 2.4) * env * 0.34;
					foam += env * smoothstep(0.35, 0.0, age) * 0.20;
				}
			}
			if (wake_reach > 0.0 && distance(p, wake_trail[0].xy) < wake_reach && abs(v_world_pos.y - player_wake_pos_speed.y) < 0.9) {
				vec3 wake = player_trail(p);
				float rag = texture(atm_weather_tex, p * 0.43).r * 0.5 + texture(atm_weather_tex, p * 1.9).g * 0.5;
				slope += wake.xy * 0.62 * (0.4 + rag);
				foam += wake.z * wake.z * smoothstep(0.30, 0.85, rag) * 0.26;
			}
			slope *= 1.0 - fall;
		}
		vec3 n = normalize(g + vec3(-slope.x, 0.0, -slope.y));

		// 2. How much water lies behind this pixel
		// Same ray for water and ground, so the distance grows with the depth along the view axis.
		float path = dist * (water_bed(SCREEN_UV, PROJECTION_MATRIX) / -VERTEX.z - 1.0);
		float deep = path * mix(max(view.y, 0.02), 1.0, fall);
		float near = 1.0 - smoothstep(35.0, 80.0, dist);
		vec3 scene = vec3(0.0);
		if (near > 0.0 && path < 14.0) {
			vec2 uv = clamp(SCREEN_UV + slope * 0.30 * clamp(deep, 0.0, 1.0) / (1.0 + dist * 0.12), vec2(0.002), vec2(0.998));
			// Something in front of the water must not be smeared into it.
			float bent_path = dist * (water_bed(uv, PROJECTION_MATRIX) / -VERTEX.z - 1.0);
			if (bent_path > 0.0) {
				path = bent_path;
			} else {
				uv = SCREEN_UV;
			}
			scene = textureLod(SCREEN_TEXTURE, uv, 0.0).rgb;
		}
		// Red light is lost first, so shallow water is clear and deep water turns blue-green.
		vec3 through = exp(-max(path, 0.0) * depth_absorption * vec3(1.05, 0.52, 0.42)) * 0.94;

		// 3. Foam along the shore, moving in and out, and white water on falls
		float band = shore_foam_depth * 0.42 * (0.62 + 0.38 * sin(ripple_now * 0.8 + patches.g * 17.0));
		float lip = 1.0 - smoothstep(0.0, band, deep);
		float rough_edge = 0.0;
		// Open water in calm weather needs none of this.
		if (lip > 0.0 || atm_wind.z > 1.55) {
			rough_edge = texture(atm_weather_tex, p * 0.19 + slope * 0.4).g * 0.6 + texture(atm_weather_tex, p * 0.83 - ripple_now * 0.012).r * 0.4;
		}
		foam += smoothstep(0.78, 1.12, lip * lip * 0.60 + rough_edge * 0.68) * 0.70 * step(0.0, deep) * (1.0 - fall);
		foam += smoothstep(1.55, 2.2, atm_wind.z) * open_sky * smoothstep(1.0, 3.0, deep) * smoothstep(0.70, 0.95, rough_edge * 0.6 + patches.r * 0.45) * 0.30;
		if (fall > 0.0) {
			vec2 pick = g.xz * g.xz;
			pick /= max(pick.x + pick.y, 1e-4);
			float across = dot(vec2(p.y, p.x), step(pick.yx, pick.xy));
			// Strands of three widths at three speeds. A slight bend keeps a tall fall from repeating.
			across += (texture(atm_weather_tex, vec2(across * 0.031, v_world_pos.y * 0.0083)).r - 0.5) * 0.9;
			float y = v_world_pos.y;
			float streak = texture(atm_weather_tex, vec2(across * 0.13, y * 0.011 + ripple_now * 0.09)).r * 0.30
				+ texture(atm_weather_tex, vec2(across * 0.61 + 0.3, y * 0.037 + ripple_now * 0.31)).g * 0.34
				+ texture(atm_weather_tex, vec2(across * 1.90 + 0.7, y * 0.090 + ripple_now * 0.80)).g * 0.36;
			foam += fall * mix(0.26, 0.88, smoothstep(0.32, 0.66, streak));
			n = normalize(n + vec3(streak - 0.5, 0.0, 0.5 - streak) * 0.7 * fall);
		}
		foam = clamp(foam, 0.0, 0.88);

		// 4. Mirror. The engine adds sun and lamps with their shadows, the sky comes from the shared values.
		float ndv = clamp(dot(n, view), 0.0, 1.0);
		float mirror = 0.02 + 0.98 * pow(1.0 - ndv, 5.0);
		vec3 r = reflect(-view, n);
		r.y = abs(r.y);
		// A bridge far above the water hides little of the sky a low view sees. In a cave there is none.
		vec3 seen = mirrored_sky(r, v_world_pos) * mix(mix(0.10, 0.65, cover.y), 1.0, open_sky);
		float far = 1.0 - smoothstep(140.0, 260.0, dist);
		// Seen from above, water mirrors too little to be worth two more looks at the screen.
		far *= smoothstep(0.055, 0.085, mirror);
		if (far > 0.0 && fall < 0.5 && bank_steps > 0) {
			// Banks and trees: look along the mirrored ray, then once more at the distance found there.
			vec3 ray = (VIEW_MATRIX * vec4(r, 0.0)).xyz;
			float go = 60.0;
			vec3 hit = vec3(0.0);
			vec2 at = vec2(-1.0);
			for (int i = 0; i < bank_steps; i++) {
				vec4 c = PROJECTION_MATRIX * vec4(VERTEX + ray * go, 1.0);
				at = c.w > 0.0 ? c.xy / c.w * 0.5 + 0.5 : vec2(-1.0);
				float away = water_bed(at, PROJECTION_MATRIX);
				hit = vec3((at * 2.0 - 1.0) * away / vec2(PROJECTION_MATRIX[0][0], PROJECTION_MATRIX[1][1]), -away);
				go = clamp(length(hit) - dist, 1.0, 400.0);
			}
			vec2 rim = min(at, 1.0 - at);
			vec3 way = hit - VERTEX;
			float along = dot(way, ray);
			// Only what really lies near the ray counts, and never the open sky or things in front.
			float ok = smoothstep(0.0, 0.08, min(rim.x, rim.y)) * far * (1.0 - smoothstep(0.10, 0.30, length(way - ray * along) / max(along, 0.1))) * step(0.5, along) * (1.0 - smoothstep(250.0, 390.0, length(hit)));
			if (ok > 0.0) {
				seen = mix(seen, textureLod(SCREEN_TEXTURE, at, 1.0).rgb, ok);
			}
		}
		RADIANCE = vec4(seen, 1.0);
		NORMAL = normalize((VIEW_MATRIX * vec4(n, 0.0)).xyz);
		SPECULAR = 0.354 * (1.0 - foam);
		ROUGHNESS = mix(clamp(0.05 + 0.13 * smoothstep(5.0, 220.0, dist) + 0.05 * rain_intensity, 0.0, 0.3), 0.85, foam);

		// 5. Close by the refracted scene is emitted. Further away plain blending shows it, already with its fog.
		vec3 tint = has_albedo_tex ? mix(deep_color, texture(albedo_tex, p * 0.07 + slope * 0.3).rgb * 0.5, 0.22) : deep_color;
		vec3 clear = through * (1.0 - mirror) * (1.0 - foam);
		float solid = max(1.0 - dot(clear, vec3(0.3333)) * (1.0 - near), 0.05);
		ALBEDO = mix(mix(tint, shallow_color, 0.22 + through.g * 0.34) * (1.0 - through.g), foam_color * 0.85, foam) * atm_cloud_shadow(v_world_pos) * mix(mix(0.40, 1.0, cover.y), 1.0, open_sky) / solid;
		EMISSION = scene * clear * near / solid;
		ALPHA = solid * smoothstep(0.0, 0.05, path);
	} else {
		// Classic look, unchanged.
		float t = TIME * wave_speed;
		vec2 wp_xz = v_world_pos.xz;

		// 1. World-space multi-octave wave gradient
		vec3 w_sum = _fbm_waves(wp_xz, t);
		vec2 n_grad = w_sum.xy * wave_strength;
		float crest_foam = smoothstep(0.62, 0.96, w_sum.z) * 0.08;

		// 2. Raindrop micro-ripples
		vec3 rain_r = _rain_ripples(wp_xz, TIME, clamp(rain_intensity, 0.0, 1.0));
		n_grad += rain_r.xy;
		crest_foam += rain_r.z;

		// 3. Player wading Kelvin V-wake
		float p_speed = player_wake_pos_speed.w;
		if (p_speed > 0.12 && abs(v_world_pos.y - player_wake_pos_speed.y) < 1.8) {
			vec2 to_p = wp_xz - player_wake_pos_speed.xz;
			float p_dist = length(to_p);
			if (p_dist < 4.2 && p_dist > 0.06) {
				float wake_env = exp(-p_dist * 0.95) * clamp(p_speed * 0.22, 0.15, 0.95);
				float wake_wave = sin(p_dist * 11.5 - TIME * 8.2) * wake_env;
				n_grad += (to_p / p_dist) * wake_wave * 0.58;
				crest_foam += max(0.0, wake_wave) * 0.24;
			}
		}

		// 4. 16-slot normal-perturbed splash & footstep ripples
		for (int k = 0; k < 16; k++) {
			vec4 ev = ripple_events[k];
			if (ev.w < 0.0) {
				continue;
			}
			float age = ripple_now - ev.w;
			if (age < 0.0 || age > 1.65) {
				continue;
			}
			if (abs(v_world_pos.y - ev.y) > 1.8) {
				continue;
			}
			vec2 d_xz = wp_xz - ev.xz;
			float dist = length(d_xz);
			float radius = 0.22 + age * 1.95;
			float env = exp(-pow((dist - radius) * 3.4, 2.0)) * pow(1.0 - age / 1.65, 1.35);
			if (env > 0.004 && dist > 0.01) {
				float osc = sin((dist - radius) * 18.0);
				n_grad += (d_xz / dist) * osc * env * 0.78;
				crest_foam += max(0.0, osc) * env * 0.28;
			}
		}

		// 5. Assign real perturbed view-space NORMAL so Godot PBR specular & sky reflections react physically!
		vec3 world_n = normalize(vec3(-n_grad.x, 1.0, -n_grad.y));
		NORMAL = normalize((VIEW_MATRIX * vec4(world_n, 0.0)).xyz);

		// 6. Linearized water column depth from DEPTH_TEXTURE
		float raw_depth = texture(DEPTH_TEXTURE, SCREEN_UV).r;
		vec3 ndc = vec3(SCREEN_UV * 2.0 - 1.0, raw_depth);
		vec4 view_scene = INV_PROJECTION_MATRIX * vec4(ndc, 1.0);
		view_scene.xyz /= max(view_scene.w, 0.0001);
		float water_depth = max(0.0, (-view_scene.z) - (-VERTEX.z));

		// 7. Subtle screen-space UV refraction (clamped at shallow shores to prevent edge halo artifacts)
		float refract_fade = clamp(water_depth * 1.6, 0.0, 1.0);
		vec2 refracted_uv = clamp(SCREEN_UV + n_grad * refraction_strength * refract_fade, vec2(0.002), vec2(0.998));
		vec3 bg_rgb = texture(SCREEN_TEXTURE, refracted_uv).rgb;

		// 8. Authentic RF water texture subtle tint + Beer-Lambert optical depth absorption
		vec3 art_tint = shallow_color;
		if (has_albedo_tex) {
			vec2 uv_a = wp_xz * 0.14 + vec2(t * 0.025, t * 0.018);
			vec2 uv_b = wp_xz * 0.19 + vec2(-t * 0.019, t * 0.024);
			vec3 tex_mix = mix(texture(albedo_tex, uv_a).rgb, texture(albedo_tex, uv_b).rgb, 0.45);
			art_tint = mix(shallow_color, tex_mix * 0.92, 0.35);
		}

		float absorb = 1.0 - exp(-water_depth * depth_absorption);
		vec3 volume_col = mix(art_tint, deep_color, clamp(absorb, 0.0, 1.0));
		vec3 refracted_col = mix(bg_rgb, volume_col, clamp(0.18 + absorb * 0.74, 0.18, 0.92));

		// 9. Soft depth-based shoreline contact foam
		float shore_foam = (1.0 - smoothstep(0.0, shore_foam_depth, water_depth)) * smoothstep(0.0, 0.04, water_depth);
		shore_foam *= (0.45 + 0.55 * sin(wp_xz.x * 3.1 + wp_xz.y * 2.7 + t * 2.2) * 0.5 + 0.5);
		float total_foam = clamp(shore_foam * 0.48 + crest_foam, 0.0, 0.65);

		// 10. Schlick Fresnel sky reflection + crisp sun specular sparkle
		vec3 view_dir = normalize(CAMERA_POSITION_WORLD - v_world_pos);
		float ndotv = clamp(dot(world_n, view_dir), 0.0, 1.0);
		float fresnel = clamp(0.02 + 0.98 * pow(1.0 - ndotv, fresnel_power), 0.0, 0.92);

		vec3 l_dir = normalize(sun_direction);
		vec3 half_v = normalize(l_dir + view_dir);
		float sun_glint = pow(max(dot(world_n, half_v), 0.0), 160.0) * 1.15;

		vec3 final_rgb = mix(refracted_col, sky_reflect_color, fresnel * 0.62);
		final_rgb += sun_color * sun_glint;
		final_rgb = mix(final_rgb, foam_color, total_foam);

		ALBEDO = final_rgb;
		ROUGHNESS = mix(0.08, 0.03, fresnel);
		SPECULAR = 0.78;
		ALPHA = clamp(smoothstep(0.0, 0.06, water_depth) * mix(0.72, 0.97, fresnel * 0.55 + absorb * 0.35 + total_foam * 0.30), 0.0, 0.98);
	}
}
