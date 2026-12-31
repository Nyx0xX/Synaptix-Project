extends CompositorEffect
## Makes one small blurred copy of the 3D picture per frame for all glass panels. It runs before the interface is drawn,
## so panels never blur each other, and its cost does not grow with the screen size or the number of panels.

const SOURCE: String = """
#version 450
layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;
layout(set = 0, binding = 0) uniform sampler2D src;
layout(rgba8, set = 0, binding = 1) uniform restrict writeonly image2D dst;
layout(push_constant, std430) uniform Params { vec4 a; vec4 b; } p; // a: dst size, pass, sigma  b: exposure, tonemap, taps, white
vec3 agx(vec3 c) {
	const mat3 inset = mat3(0.544908, 0.140440, 0.088827, 0.373779, 0.754110, 0.178877, 0.081385, 0.105434, 0.732250);
	const mat3 outset = mat3(1.964551, -0.299322, -0.164368, -0.855858, 1.326451, -0.238225, -0.108867, -0.027084, 1.402665);
	c = clamp(log2(max(inset * c, vec3(1e-10))), -12.4739311883324, 4.02606881166759);
	c = (c + 12.4739311883324) / 16.5;
	vec3 x2 = c * c; vec3 x4 = x2 * x2;
	c = 0.021 * c + 4.0111 * x2 - 25.682 * x2 * c + 70.359 * x4 - 74.778 * x4 * c + 27.069 * x4 * x2;
	return outset * pow(max(c, vec3(0.0)), vec3(2.4));
}
vec3 to_screen(vec3 c) {
	c = max(c, vec3(0.0)) * p.b.x;
	if (p.b.y > 3.5) { c = agx(c); }
	else if (p.b.y > 0.5) { c = c * (1.0 + c / (p.b.w * p.b.w)) / (1.0 + c); }
	c = clamp(c, vec3(0.0), vec3(1.0));
	return mix(c * 12.92, 1.055 * pow(c, vec3(1.0 / 2.4)) - 0.055, step(vec3(0.0031308), c));
}
void main() {
	ivec2 at = ivec2(gl_GlobalInvocationID.xy);
	vec2 size = p.a.xy;
	if (at.x >= int(size.x) || at.y >= int(size.y)) { return; }
	vec3 sum = vec3(0.0);
	if (p.a.z < 0.5) {
		int n = int(p.b.z);
		for (int y = 0; y < n; y++) for (int x = 0; x < n; x++) {
			vec2 uv = (vec2(at) + (vec2(x, y) + 0.5) / float(n)) / size;
			sum += min(textureLod(src, uv, 0.0).rgb, vec3(16.0));
		}
		sum = to_screen(sum / float(n * n));
	} else {
		vec2 dir = p.a.z < 1.5 ? vec2(1.0 / size.x, 0.0) : vec2(0.0, 1.0 / size.y);
		vec2 uv = (vec2(at) + 0.5) / size;
		float k = -0.5 / (p.a.w * p.a.w);
		sum = textureLod(src, uv, 0.0).rgb;
		float total = 1.0;
		int reach = int(ceil(p.a.w * 2.6));
		for (int i = 1; i <= reach; i += 2) { // two texels per read
			float w1 = exp(k * float(i * i)); float w2 = exp(k * float((i + 1) * (i + 1)));
			float w = w1 + w2; float o = float(i) + w2 / w;
			sum += (textureLod(src, uv + dir * o, 0.0).rgb + textureLod(src, uv - dir * o, 0.0).rgb) * w;
			total += 2.0 * w;
		}
		sum /= total;
	}
	imageStore(dst, at, vec4(sum, 1.0));
}
"""

var rows: int = 270
var sigma_px: float = 14.0
var exposure: float = 1.0
var tonemap: float = 4.0
var white: float = 1.0
## Counts finished frames; the theme manager uses it to see that the effect really runs.
var ticks: int = 0
## Make a new picture every n-th frame. Behind the tint one old frame cannot be seen, and it halves the cost.
var every: int = 2
var _frame: int = 0
## Newest finished picture, set by the render thread. The theme manager shows it and then reports it in `shown`,
## so an old picture is freed only when no panel uses it any more.
var result: RID
var shown: RID
var _retired: Array[RID] = []
var _retired_age: int = 0
var _rd: RenderingDevice = null
var _shader: RID
var _pipeline: RID
var _sampler: RID
var _tex: Array[RID] = []
var _size: Vector2i = Vector2i.ZERO
var _failed: bool = false

func _init() -> void:
	effect_callback_type = CompositorEffect.EFFECT_CALLBACK_TYPE_POST_TRANSPARENT
	access_resolved_color = true
	_rd = RenderingServer.get_rendering_device()

func _notification(what: int) -> void:
	if what == NOTIFICATION_PREDELETE and _rd != null:
		for rid: RID in _tex + _retired + [_sampler, _shader]:
			if rid.is_valid():
				_rd.free_rid(rid)

func _prepare() -> void:
	var src: RDShaderSource = RDShaderSource.new()
	src.source_compute = SOURCE
	var spirv: RDShaderSPIRV = _rd.shader_compile_spirv_from_source(src)
	if not spirv.compile_error_compute.is_empty():
		push_error("UI blur: " + spirv.compile_error_compute)
		_failed = true
		return
	_shader = _rd.shader_create_from_spirv(spirv)
	_pipeline = _rd.compute_pipeline_create(_shader)
	var state: RDSamplerState = RDSamplerState.new()
	state.min_filter = RenderingDevice.SAMPLER_FILTER_LINEAR
	state.mag_filter = RenderingDevice.SAMPLER_FILTER_LINEAR
	_sampler = _rd.sampler_create(state)

func _resize(size: Vector2i) -> void:
	_size = size
	_retired.append_array(_tex)
	_retired_age = 0
	_tex.clear()
	var fmt: RDTextureFormat = RDTextureFormat.new()
	fmt.format = RenderingDevice.DATA_FORMAT_R8G8B8A8_UNORM
	fmt.width = size.x
	fmt.height = size.y
	fmt.usage_bits = RenderingDevice.TEXTURE_USAGE_SAMPLING_BIT | RenderingDevice.TEXTURE_USAGE_STORAGE_BIT | RenderingDevice.TEXTURE_USAGE_CAN_COPY_FROM_BIT
	for i: int in range(2):
		_tex.append(_rd.texture_create(fmt, RDTextureView.new()))

func _render_callback(_type: int, data: RenderData) -> void:
	if _rd == null or _failed:
		return
	var buffers: RenderSceneBuffersRD = data.get_render_scene_buffers() as RenderSceneBuffersRD
	if buffers == null:
		return
	var full: Vector2i = buffers.get_internal_size()
	if full.x < 320 or full.y < 180:
		return # a small helper view, not the game picture
	_frame += 1
	if _frame % every != 0 and result.is_valid():
		return
	if not _pipeline.is_valid():
		_prepare()
		if _failed:
			return
	var size: Vector2i = Vector2i(maxi(8, roundi(float(rows) * full.x / full.y)), rows)
	if size != _size:
		_resize(size)
	var sigma: float = maxf(0.5, sigma_px * rows / 1080.0)
	var taps: float = clampf(ceilf(float(full.y) / rows * 0.5), 1.0, 4.0)
	_rd.draw_command_begin_label("UI blur", Color.WHITE)
	_step(buffers.get_color_layer(0), _tex[0], 0.0, sigma, taps)
	_step(_tex[0], _tex[1], 1.0, sigma, taps)
	_step(_tex[1], _tex[0], 2.0, sigma, taps)
	_rd.draw_command_end_label()
	result = _tex[0]
	ticks += 1
	if not _retired.is_empty() and shown == result:
		_retired_age += 1
		if _retired_age > 4:
			for rid: RID in _retired:
				_rd.free_rid(rid)
			_retired.clear()

func _step(from: RID, to: RID, pass_id: float, sigma: float, taps: float) -> void:
	var src: RDUniform = RDUniform.new()
	src.uniform_type = RenderingDevice.UNIFORM_TYPE_SAMPLER_WITH_TEXTURE
	src.binding = 0
	src.add_id(_sampler)
	src.add_id(from)
	var dst: RDUniform = RDUniform.new()
	dst.uniform_type = RenderingDevice.UNIFORM_TYPE_IMAGE
	dst.binding = 1
	dst.add_id(to)
	var push: PackedByteArray = PackedFloat32Array([_size.x, _size.y, pass_id, sigma, exposure, tonemap, taps, white]).to_byte_array()
	var list: int = _rd.compute_list_begin()
	_rd.compute_list_bind_compute_pipeline(list, _pipeline)
	_rd.compute_list_bind_uniform_set(list, UniformSetCacheRD.get_cache(_shader, 0, [src, dst]), 0)
	_rd.compute_list_set_push_constant(list, push, push.size())
	_rd.compute_list_dispatch(list, ceili(_size.x / 8.0), ceili(_size.y / 8.0), 1)
	_rd.compute_list_end()
