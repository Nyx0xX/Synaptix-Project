// Remastered RF maps. Layer 1: the original colour map on its own UVs, with its own relief.
// Layer 2: a shared library of photo and Blender surfaces at world scale for the close-up detail.
// CUSTOM0: r = texture layer, g = share of sky seen from this face, b = shade where a stair ends in the rock.
uniform sampler2DArray col_tex : source_color, filter_linear_mipmap_anisotropic, repeat_enable; // a = bare metal, or the cut-out
uniform sampler2DArray lib_col : filter_linear_mipmap_anisotropic, repeat_enable;               // colour around mid grey, a = height
#ifndef RM_LEAN                 // LOW and MEDIUM have no relief pictures
uniform sampler2DArray nrm_tex : filter_linear_mipmap_anisotropic, repeat_enable;               // normal xy, roughness, AO
uniform sampler2DArray lib_nrm : filter_linear_mipmap_anisotropic, repeat_enable;               // normal xy, roughness, AO
#endif
#ifdef RM_ROCK
// ULTRA and EXTREME: crag, cave rock, soil and gravel (library layers 0 to 3) in 4K.
uniform sampler2DArray rock_col : filter_linear_mipmap_anisotropic, repeat_enable;
uniform sampler2DArray rock_nrm : filter_linear_mipmap_anisotropic, repeat_enable;
#endif
// Four parts of 2600 px with 2 px of overlap, see build/split_light.py.
uniform sampler2DArray lightmap_tex : filter_linear, repeat_disable;
uniform vec4 look[80];    // library surface on walls (+0.25 = small repeating tiles), on floors, detail colour strength, detail relief strength
uniform vec4 body[80];    // roughness shift, bare metal gain, own relief strength, emission
uniform float lib_scale[8]; // 1 / metres per tile
uniform bool pbr = true;
uniform float far_scale = 0.143;
uniform float far_colour = 0.85;
uniform float far_relief = 1.5;
uniform float hall_gain = 1.0;
uniform float shade_ao = 0.10;    // how much of the photo's AO dims the sky light under the open sky
uniform float shade_spec = 0.56;  // sheen of the sky on open ground and rock
uniform float shade_rough = 0.08; // open ground is this much smoother than the photo says, as today's ground is

#include "res://shaders/atmosphere/rf_atmosphere.gdshaderinc"

varying vec3 v_world;
varying vec3 v_local;
varying vec3 v_local_n;
varying flat float v_layer;
varying float v_soil_in;
#ifdef RM_CLIFF
// Reshaped rock and hills, see build/cliffs.py. CUSTOM1: colour, and how much of this look (0 = as the ground beside it).
// CUSTOM2: baked light, and how green the place is. Both run on without a break where the original changes pictures.
varying vec4 v_paint_in;
varying vec4 v_lit_in;
varying float v_pale_in;               // where the original shows its pale streaks
uniform sampler2D cliff_tex : hint_default_transparent, filter_linear_mipmap_anisotropic, repeat_enable; // normal xy, height, light that gets in
uniform float cliff_scale = 0.0104167;      // 1 / 96 m
uniform float cliff_relief = 1.0;
uniform float cliff_gain = 1.12;           // makes up for the cracks, so a slope is as bright as before
uniform ivec2 cliff_layers = ivec2(1, 8);   // rock and grass in col_tex
uniform vec2 cliff_tiles = vec2(0.0323, 0.069);
uniform vec3 cliff_pale : source_color = vec3(0.56, 0.58, 0.60);
#endif
varying float v_open_in;       // 1 = open sky, 0 = closed hall or tunnel

void vertex() {
	v_world = (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz;
	v_local = VERTEX;
	v_local_n = NORMAL;
	v_layer = floor(CUSTOM0.r * 255.0 + 0.5);
	v_open_in = CUSTOM0.g;
	v_soil_in = CUSTOM0.b;
#ifdef RM_CLIFF
	v_paint_in = CUSTOM1;
	v_lit_in = CUSTOM2;
	v_pale_in = CUSTOM0.a;
#endif
}

// MSAA also colours pixels whose middle lies just outside a triangle. There these values run past their ends:
// a colour can fall a little below zero, pow() of that is not a number, and Glow spreads that one pixel into a white ball.
#define v_open clamp(v_open_in, 0.0, 1.0)
#define v_soil clamp(v_soil_in, 0.0, 1.0)
#ifdef RM_CLIFF
#define v_paint clamp(v_paint_in, 0.0, 1.0)
#define v_lit max(v_lit_in, vec4(0.0))
#define v_pale clamp(v_pale_in, 0.0, 1.0)
#endif

// One plane of the library, weighted. n = bend of the surface normal in local space.
void rm_plane(int ax, float side, float w, float lib, float scale, vec3 dx, vec3 dy, inout vec4 col, inout vec3 bend, inout vec2 ra) {
	vec3 p = v_local * scale;
	vec3 ddx3 = dx * scale;
	vec3 ddy3 = dy * scale;
	vec2 uv = ax == 0 ? vec2(p.z * -side, -p.y) : (ax == 1 ? p.xz : vec2(p.x * side, -p.y));
	vec2 gx = ax == 0 ? vec2(ddx3.z * -side, -ddx3.y) : (ax == 1 ? ddx3.xz : vec2(ddx3.x * side, -ddx3.y));
	vec2 gy = ax == 0 ? vec2(ddy3.z * -side, -ddy3.y) : (ax == 1 ? ddy3.xz : vec2(ddy3.x * side, -ddy3.y));
#ifdef RM_LEAN
	col += w * textureGrad(lib_col, vec3(uv, lib), gx, gy);
#else
#ifdef RM_ROCK
	vec4 n;
	if (lib < 3.5) {
		col += w * textureGrad(rock_col, vec3(uv, lib), gx, gy);
		n = textureGrad(rock_nrm, vec3(uv, lib), gx, gy);
	} else {
		col += w * textureGrad(lib_col, vec3(uv, lib), gx, gy);
		n = textureGrad(lib_nrm, vec3(uv, lib), gx, gy);
	}
#else
	col += w * textureGrad(lib_col, vec3(uv, lib), gx, gy);
	vec4 n = textureGrad(lib_nrm, vec3(uv, lib), gx, gy);
#endif
	vec2 s = n.xy * 2.0 - 1.0;
	bend += w * (ax == 0 ? vec3(0.0, s.y, s.x * -side) : (ax == 1 ? vec3(s.x, 0.0, -s.y) : vec3(s.x * side, s.y, 0.0)));
	ra += w * n.zw;
#endif
}

#ifdef RM_CLIFF
vec2 rm_uv(int ax, vec3 side, vec3 p) {
	return ax == 0 ? vec2(-p.z * side.x, -p.y) : (ax == 1 ? p.xz : vec2(p.x * side.z, -p.y));
}

// Colour and relief of a reshaped slope: the original rock, grass and pale streaks, laid on flat from the two strongest sides,
// so nothing is stretched and no picture ends at an edge. Which one shows follows the height of the relief.
vec3 rm_cliff(vec3 ln, vec3 dx, vec3 dy, float dist, inout vec4 lk, out vec3 bend, out float cavity) {
	vec3 an = abs(ln);
	vec3 side = sign(ln);
	int a = an.x > an.y ? (an.x > an.z ? 0 : 2) : (an.y > an.z ? 1 : 2);
	int c = an.x < an.y ? (an.x < an.z ? 0 : 2) : (an.y < an.z ? 1 : 2);
	int b = 3 - a - c;
#ifdef RM_LEAN
	float wb = max(an[b] - 0.55, 0.0);
	wb = wb / (max(an[a] - 0.55, 0.0001) + wb);
	float far = smoothstep(150.0, 230.0, dist);
	float far_share = 1.0;
#else
	float wb = max(an[b] - 0.50, 0.0);
	wb = wb / (max(an[a] - 0.50, 0.0001) + wb);
	float far = smoothstep(90.0, 320.0, dist);
	float far_share = 0.65;
#endif
	wb = wb < 0.03 ? 0.0 : wb;
	vec3 rock = vec3(0.0);
	vec3 grass = vec3(0.0);
	vec4 rel = vec4(0.0);
	bend = vec3(0.0);
	for (int i = 0; i < 2; i++) {
		int ax = i == 0 ? a : b;
		float w = i == 0 ? 1.0 - wb : wb;
		if (w <= 0.0) {
			break;
		}
		vec2 uv = rm_uv(ax, side, v_local);
		vec2 gx = rm_uv(ax, side, dx);
		vec2 gy = rm_uv(ax, side, dy);
		float fk = far * far_share;
		vec4 r = vec4(0.0);
		if (fk < 1.0) {
			r = (1.0 - fk) * textureGrad(cliff_tex, uv * cliff_scale, gx * cliff_scale, gy * cliff_scale);
		}
		if (fk > 0.0) {
			// Three times larger from afar, so the tile does not show on a whole mountain.
			float s3 = cliff_scale * 0.31;
			r += fk * textureGrad(cliff_tex, uv * s3 + 0.37, gx * s3, gy * s3);
		}
		rel += w * r;
		vec2 s = r.xy * 2.0 - 1.0;
		bend += w * (ax == 0 ? vec3(0.0, s.y, s.x * -side.x) : (ax == 1 ? vec3(s.x, 0.0, -s.y) : vec3(s.x * side.z, s.y, 0.0)));
	}
	float cw = v_paint.a;
	float h = rel.b - 0.5;
	float green = smoothstep(0.40, 0.60, v_lit.a + (ln.y - 0.55) * 0.45 - h * 0.9) * step(0.02, v_lit.a);
	// Most places show only rock or only grass. The other picture is not read there.
	for (int i = 0; i < 2; i++) {
		int ax = i == 0 ? a : b;
		float w = i == 0 ? 1.0 - wb : wb;
		if (w <= 0.0) {
			break;
		}
		vec2 uv = rm_uv(ax, side, v_local);
		vec2 gx = rm_uv(ax, side, dx);
		vec2 gy = rm_uv(ax, side, dy);
		if (green < 1.0) {
			rock += w * textureGrad(col_tex, vec3(uv * cliff_tiles.x, float(cliff_layers.x)), gx * cliff_tiles.x, gy * cliff_tiles.x).rgb;
		}
		if (green > 0.0) {
			grass += w * textureGrad(col_tex, vec3(uv * cliff_tiles.y, float(cliff_layers.y)), gx * cliff_tiles.y, gy * cliff_tiles.y).rgb;
		}
	}
	float pale = smoothstep(0.25, 0.75, v_pale * 1.3 + h * 0.9 - 0.1) * (1.0 - green);
	vec3 paint = pow(v_paint.rgb, vec3(2.2));
	float lum = dot(rock, vec3(0.333));
	vec3 col = mix(rock, cliff_pale * clamp(0.55 + lum * 5.0, 0.6, 1.25), pale * 0.75);
	col = mix(col, grass, green);
	col = mix(col, paint, 0.25);
	// Dust-free ridges are lighter, cracks are darker, also from afar.
	col *= mix(1.0, rel.a, 0.70) * (1.0 + h * 0.6) * cliff_gain;
	cavity = mix(1.0, rel.a, 0.7 * cw);
	// Gentle slopes and grass are worn smooth.
	bend *= cliff_relief * cw * mix(1.0, 0.45, smoothstep(0.45, 0.85, ln.y)) * (1.0 - 0.35 * green);
	if (cw + h > 0.5) {
		lk = green > 0.5 ? vec4(4.0, 4.0, 0.85, 1.0) : vec4(0.0, 0.0, 0.95, 1.2);
	}
	return col;
}
#endif

void fragment() {
	int layer = int(v_layer + 0.5);
#ifdef RM_CLIFF
	// Where the rock has fully taken over, the pictures of the ground are not read.
	bool ground = v_paint.a < 0.996;
	vec2 ux = dFdx(UV);
	vec2 uy = dFdy(UV);
	vec4 base = ground ? textureGrad(col_tex, vec3(UV, float(layer)), ux, uy) : vec4(0.35, 0.35, 0.35, 0.0);
#else
	vec4 base = texture(col_tex, vec3(UV, float(layer)));
#endif
	vec2 lpx = clamp(UV2, 0.0, 1.0) * 5200.0;
	vec2 part = min(floor(lpx / 2600.0), 1.0);
	vec3 baked = textureLod(lightmap_tex, vec3((lpx - part * 2600.0 + 2.0) / 2604.0, part.y * 2.0 + part.x), 0.0).rgb * 2.0;
#ifdef RM_CLIFF
	base.a *= 1.0 - v_paint.a;
	baked = mix(baked, v_lit.rgb * 2.0, v_paint.a);
#endif
	// Outside, the sky system decides how bright the baked light is. In a closed hall only the mine's own lamps count,
	// as in the original: colour times baked light, at any hour.
	vec3 light = atm_relight(baked) * atm_cloud_shadow(v_world);
	// The small constant stands for light bounced off the rock: unlit corners stay dark but never look like a hole.
	// It is a little stronger where no lamp reaches at all.
	float unlit = exp(-8.0 * dot(baked, vec3(0.333)));
	vec3 lamp = (baked + vec3(0.040, 0.046, 0.050) * (1.0 + 1.2 * unlit)) * hall_gain * (1.0 - v_open);
	vec3 gloss = vec3(0.0);
	vec3 albedo = base.rgb;
	float rough = 0.8;
#ifdef RM_MASK
	ALPHA = base.a;
	ALPHA_SCISSOR_THRESHOLD = 0.5;
	float bare = 0.5;
#else
	float bare = base.a;
#endif
#ifdef RM_LEAN
	// LOW and MEDIUM: the same colours and photo detail, without relief and lamp sheen. Costs about as much as the converted map.
	vec4 lk = look[layer];
	vec4 bd = body[layer];
	float dist = -VERTEX.z;
	vec3 ln = normalize(v_local_n);
	vec3 an = abs(ln);
	vec3 dx = dFdx(v_local);
	vec3 dy = dFdy(v_local);
	int a = an.x > an.y ? (an.x > an.z ? 0 : 2) : (an.y > an.z ? 1 : 2);
	vec4 dc = vec4(0.0);
	vec3 bend = vec3(0.0);
	vec2 ra = vec2(0.0);
#ifdef RM_CLIFF
	vec3 rock_bend;
	float cavity;
	albedo = mix(albedo, rm_cliff(ln, dx, dy, dist, lk, rock_bend, cavity), v_paint.a);
	// No relief on these levels, so the light itself follows the rock.
	light *= clamp(1.0 + dot(rock_bend, vec3(0.42, 0.80, 0.43)) * 0.8, 0.5, 1.5);
#endif
	if (dist < 70.0) {
		float lib = floor(ln.y > 0.72 + (base.g - 0.35) * 0.35 ? lk.y : lk.x);
		int c = an.x < an.y ? (an.x < an.z ? 0 : 2) : (an.y < an.z ? 1 : 2);
		int b = 3 - a - c;
		float wb = max(an[b] - 0.5, 0.0);
		wb = wb / (max(an[a] - 0.5, 0.0001) + wb);
		float scale = lib_scale[int(lib)];
		rm_plane(a, sign(ln[a]), 1.0 - wb, lib, scale, dx, dy, dc, bend, ra);
		if (wb > 0.03) {
			rm_plane(b, sign(ln[b]), wb, lib, scale, dx, dy, dc, bend, ra);
		} else {
			dc /= 1.0 - wb;
		}
		// More contrast than the photo has, in place of the missing relief.
		albedo *= max(mix(vec3(1.0), dc.rgb * 2.0, 1.7 * lk.z * (1.0 - smoothstep(45.0, 70.0, dist))), vec3(0.2));
	}
#ifdef RM_CLIFF
	if (v_paint.a < 0.5)
#endif
	if (lk.x < 0.5 && v_open > 0.5 && dist > 45.0) {
		dc = vec4(0.0);
		rm_plane(a, sign(ln[a]), 1.0, 0.0, lib_scale[0] * far_scale, dx, dy, dc, bend, ra);
		albedo *= mix(vec3(1.0), dc.rgb * 2.0, far_colour * smoothstep(45.0, 90.0, dist));
	}
	float metal = clamp(bare * bd.y, 0.0, 1.0);
	rough = max(clamp(rough + bd.x, 0.28, 1.0) - shade_rough * v_open * (1.0 - metal), 0.28);
	METALLIC = metal * v_open;
	albedo *= 1.0 + 0.35 * metal * v_open;
	SPECULAR = shade_spec * v_open;
	EMISSION = base.rgb * bd.w * smoothstep(0.35, 0.9, max(base.r, max(base.g, base.b)));
#else
	if (pbr) {
		vec4 lk = look[layer];
		vec4 bd = body[layer];
#ifdef RM_CLIFF
		vec4 own = ground ? textureGrad(nrm_tex, vec3(UV, float(layer)), ux, uy) : vec4(0.5, 0.5, 0.86, 1.0);
#else
		vec4 own = texture(nrm_tex, vec3(UV, float(layer)));
#endif
		vec2 s = (own.xy * 2.0 - 1.0) * bd.z;
		vec3 n = NORMAL + TANGENT * s.x + BINORMAL * s.y;
		rough = own.z;
		float ao = own.w;
		float dist = -VERTEX.z;
		vec3 ln = normalize(v_local_n);
		vec3 dx = dFdx(v_local);
		vec3 dy = dFdy(v_local);
#ifdef RM_CLIFF
		float cw = v_paint.a;
		n = mix(NORMAL, n, 1.0 - cw);
		rough = mix(rough, 0.86, cw);
		ao = mix(ao, 1.0, cw);
		vec3 rock_bend;
		float cavity;
		albedo = mix(albedo, rm_cliff(ln, dx, dy, dist, lk, rock_bend, cavity), cw);
		n += (VIEW_MATRIX * (MODEL_MATRIX * vec4(rock_bend, 0.0))).xyz;
		ao *= cavity;
		if (cw < 0.5)
#endif
		// Crags seen from afar: the same rock photo, seven times larger, on one plane. It shows cracks and ledges where
		// the close-up detail ends.
		if (lk.x < 0.5 && v_open > 0.5 && dist > 45.0) {
			float far = smoothstep(45.0, 150.0, dist);
			vec3 an = abs(ln);
			int a = an.x > an.y ? (an.x > an.z ? 0 : 2) : (an.y > an.z ? 1 : 2);
			vec4 dc = vec4(0.0);
			vec3 bend = vec3(0.0);
			vec2 ra = vec2(0.0);
			rm_plane(a, sign(ln[a]), 1.0, 0.0, lib_scale[0] * far_scale, dx, dy, dc, bend, ra);
			if (lk.x > 0.1) {
				// This original texture repeats every 20 to 40 m, which reads as a honeycomb on a mountain.
				// In half of the places, set by the height of the photo, take the same texture turned and larger.
				vec3 big = texture(col_tex, vec3(UV.y * 0.21 + 0.37, -UV.x * 0.21, float(layer))).rgb;
				albedo = mix(albedo, big, smoothstep(0.38, 0.62, dc.a) * far);
			}
			albedo *= mix(vec3(1.0), dc.rgb * 2.0, far_colour * far);
			n += (VIEW_MATRIX * (MODEL_MATRIX * vec4(bend * far_relief * far, 0.0))).xyz;
			ao *= mix(1.0, ra.y, 0.7 * far);
		}
		if (dist < 170.0) {
			vec3 an = abs(ln);
			float lib = floor(ln.y > 0.72 + (base.g - 0.35) * 0.35 ? lk.y : lk.x);
			float scale = lib_scale[int(lib)];
			// The two strongest planes. Flat walls and floors need only one.
			int a = an.x > an.y ? (an.x > an.z ? 0 : 2) : (an.y > an.z ? 1 : 2);
			int c = an.x < an.y ? (an.x < an.z ? 0 : 2) : (an.y < an.z ? 1 : 2);
			int b = 3 - a - c;
			vec3 ea = vec3(a == 0 ? 1.0 : 0.0, a == 1 ? 1.0 : 0.0, a == 2 ? 1.0 : 0.0);
			vec3 eb = vec3(b == 0 ? 1.0 : 0.0, b == 1 ? 1.0 : 0.0, b == 2 ? 1.0 : 0.0);
			float wb = max(dot(an, eb) - 0.5, 0.0);
			wb = wb / (max(dot(an, ea) - 0.5, 0.0001) + wb);
			vec4 dc = vec4(0.0);
			vec3 bend = vec3(0.0);
			vec2 ra = vec2(0.0);
			rm_plane(a, sign(dot(ln, ea)), 1.0 - wb, lib, scale, dx, dy, dc, bend, ra);
			if (wb > 0.03) {
				rm_plane(b, sign(dot(ln, eb)), wb, lib, scale, dx, dy, dc, bend, ra);
			} else {
				float k = 1.0 / (1.0 - wb);
				dc *= k;
				bend *= k;
				ra *= k;
			}
			float near = 1.0 - smoothstep(110.0, 170.0, dist);
			albedo *= mix(vec3(1.0), dc.rgb * 2.0, lk.z * near);
			n += (VIEW_MATRIX * (MODEL_MATRIX * vec4(bend * lk.w * near, 0.0))).xyz;
			rough = mix(rough, clamp(rough + ra.x - 0.5, 0.0, 1.0), near);
			ao *= mix(1.0, ra.y, near);
		}
		NORMAL = normalize(n);
		float metal = clamp(bare * bd.y, 0.0, 1.0);
		rough = clamp(rough + bd.x, 0.28, 1.0);
		// Baked light bends with the relief, so it stays visible where no sun shines.
		vec3 wn = (INV_VIEW_MATRIX * vec4(NORMAL, 0.0)).xyz;
		// The light is taken as coming from above and one side. From straight above, relief on a floor would not show.
		float up = dot(wn - normalize((MODEL_MATRIX * vec4(ln, 0.0)).xyz), vec3(0.42, 0.80, 0.43));
		light *= clamp(1.0 + up * 0.55, 0.55, 1.45) * mix(ao, 1.0, 0.6);
		lamp *= clamp(1.0 + up * 1.10, 0.35, 1.8) * mix(ao, 1.0, 0.2);
		// Sheen of the lamps overhead. There is no sky to mirror in a hall, so it comes from the baked light.
		if (v_open < 0.98) {
			vec3 r = reflect(-(INV_VIEW_MATRIX * vec4(VIEW, 0.0)).xyz, wn);
			float s2 = (1.0 - rough) * (1.0 - rough);
			float f = pow(1.0 - clamp(dot(NORMAL, VIEW), 0.0, 1.0), 5.0);
			float hi = pow(clamp(r.y * 0.5 + 0.5, 0.0, 1.0), 2.0 + 26.0 * s2);
			gloss = lamp * hi * (mix(vec3(0.05), albedo * 1.6, metal) + f * 0.25 * (1.0 - rough));
		}
		// In the shade, only the sky lights the ground. Full AO on that light and on its sheen made the shade 10 to 16%
		// darker than the original map, so outside the photo's AO counts only in part.
		ao = mix(ao, mix(1.0, ao, shade_ao), v_open);
		rough = max(rough - shade_rough * v_open * (1.0 - metal), 0.28);
		METALLIC = metal * v_open;
		// The original colour of steel is painted dark. Metal has no diffuse light, so give part of it back.
		albedo *= 1.0 + 0.35 * metal * v_open;
		AO = ao;
		SPECULAR = shade_spec * ao * v_open;
		EMISSION = base.rgb * bd.w * smoothstep(0.35, 0.9, max(base.r, max(base.g, base.b)));
	}
#endif
	// No real surface is fully black: black paint in the old textures would read as a hole.
	float soil = 1.0 - 0.62 * v_soil;
	albedo *= soil;
	EMISSION += (albedo + vec3(0.016, 0.018, 0.020)) * lamp + gloss * soil;
	albedo *= light;
	atm_ground(albedo, rough, light, normalize((INV_VIEW_MATRIX * vec4(NORMAL, 0.0)).xyz), v_world);
	ALBEDO = albedo;
	ROUGHNESS = rough;
}
