class_name WeatherController
extends Node3D
## Camera-Following Layered Rain Weather Controller (`world/map/weather_controller.gd`).
## - Automatically activates on rainy maps (`rain_emitter_count > 0` in `*_entities.json`
##   or explicit weather metadata in `*_environment.json`) and cleanly hides on dry maps.
## - Uses two pre-allocated zero-allocation GPU `MultiMeshInstance3D` volumes (near dense
##   streaks + far atmospheric curtain) driven by `rf_rain_streak.gdshader` (AMD iGPU safe).
## - Loads authentic converted RF `t_rain02.png` when present in the map's entity textures.
## - Exposes `is_raining` and `rain_intensity` so `MapLoader` water surfaces animate
##   synchronized raindrop impact ripples.

const RainStreakShader: Shader = preload("res://shaders/rf_rain_streak.gdshader")
const FlakeShader: Shader = preload("res://shaders/rf_flake.gdshader")
const SplashShader: Shader = preload("res://shaders/rf_rain_splash.gdshader")

enum Kind { NONE, RAIN, SNOW, DUST, ASH }

## Look of each flake kind: colour, fall speed, wind share, size near and far, stretch, wobble, ember share.
const FLAKES: Dictionary[int, Array] = {
	Kind.SNOW: [Color(0.95, 0.97, 1.0, 0.95), 1.5, 0.35, 0.060, 0.14, 1.0, 0.55, 0.0],
	Kind.DUST: [Color(0.80, 0.67, 0.50, 0.50), 0.4, 0.95, 0.034, 9.0, 3.5, 0.3, 0.0],
	Kind.ASH: [Color(0.30, 0.27, 0.25, 0.85), 0.8, 0.30, 0.045, 0.11, 1.0, 0.8, 0.10],
}

const NEAR_MAX_DROPS: int = 1600
const FAR_MAX_DROPS: int = 1200
## AtmosphereDirector may use more drops than the stock rain. The first part is the stock layout.
const DRIVEN_FACTOR: int = 6
const MAX_SPLASHES: int = 1400
## Blown sand uses few, but very large and faint sheets in the far volume.
const MAX_SAND_SHEETS: int = 90
const STOCK_NEAR_COLOR: Color = Color(0.86, 0.93, 1.0, 0.76)
const STOCK_FAR_COLOR: Color = Color(0.78, 0.87, 0.96, 0.50)
const DRIVEN_NEAR_COLOR: Color = Color(0.94, 0.97, 1.0, 0.80)
const DRIVEN_FAR_COLOR: Color = Color(0.90, 0.94, 0.98, 0.72)

var is_raining: bool = false
var rain_intensity: float = 0.0
var active_rain_count: int = 0
var active_map_name: String = ""

var _quality_scale: float = 1.0
var _near_mm: MultiMeshInstance3D = null
var _far_mm: MultiMeshInstance3D = null
var _near_mat: ShaderMaterial = null
var _far_mat: ShaderMaterial = null
## True while AtmosphereDirector decides the weather. The stock state below waits meanwhile.
var _driven: bool = false
var _kind: int = Kind.NONE
var _amount: float = 0.0
var _wind: Vector2 = Vector2.ZERO
var _density: float = 1.0
var _splash_mm: MultiMeshInstance3D = null
var _splash_mat: ShaderMaterial = null
var _splashes: float = 1.0
var _taa: bool = true
var _stock_raining: bool = false
var _stock_tex: bool = false
var _stock_intensity: float = 0.0
var _near_flake: ShaderMaterial = null
var _far_flake: ShaderMaterial = null
var _rng: RandomNumberGenerator = RandomNumberGenerator.new()

func _ready() -> void:
	_rng.seed = 0x5241494E
	physics_interpolation_mode = Node.PHYSICS_INTERPOLATION_MODE_OFF
	_init_volumes()
	set_raining(false, 0.0)

func _init_volumes() -> void:
	_near_mat = ShaderMaterial.new()
	_near_mat.shader = RainStreakShader
	_near_mat.set_shader_parameter("rain_color", STOCK_NEAR_COLOR)
	_near_mat.set_shader_parameter("fall_speed", 26.0)
	_near_mat.set_shader_parameter("volume_height", 26.0)
	_near_mat.set_shader_parameter("wind_lean_x", 0.09)
	_near_mat.set_shader_parameter("wind_lean_z", 0.03)
	_near_mat.set_shader_parameter("fade_near", 1.4)
	_near_mat.set_shader_parameter("fade_far", 30.0)
	_near_mat.set_shader_parameter("opacity_scale", 1.0)

	_near_mm = _build_rain_layer("NearRainVolume", NEAR_MAX_DROPS, Vector2(0.045, 1.35), 22.0, 26.0, _near_mat)
	add_child(_near_mm)

	_far_mat = ShaderMaterial.new()
	_far_mat.shader = RainStreakShader
	_far_mat.set_shader_parameter("rain_color", STOCK_FAR_COLOR)
	_far_mat.set_shader_parameter("fall_speed", 21.0)
	_far_mat.set_shader_parameter("volume_height", 38.0)
	_far_mat.set_shader_parameter("wind_lean_x", 0.09)
	_far_mat.set_shader_parameter("wind_lean_z", 0.03)
	_far_mat.set_shader_parameter("fade_near", 12.0)
	_far_mat.set_shader_parameter("fade_far", 68.0)
	_far_mat.set_shader_parameter("opacity_scale", 0.85)

	_far_mm = _build_rain_layer("FarRainVolume", FAR_MAX_DROPS, Vector2(0.085, 2.05), 54.0, 38.0, _far_mat)
	add_child(_far_mm)

	_near_flake = _build_flake_material(Vector3(28.0, 20.0, 28.0))
	_far_flake = _build_flake_material(Vector3(76.0, 40.0, 76.0))

	_splash_mat = ShaderMaterial.new()
	_splash_mat.shader = SplashShader
	_splash_mm = _build_rain_layer("RainSplashes", MAX_SPLASHES, Vector2(0.1, 0.1), 13.0, 30.0, _splash_mat, 1)
	add_child(_splash_mm)

func _build_flake_material(box: Vector3) -> ShaderMaterial:
	var mat: ShaderMaterial = ShaderMaterial.new()
	mat.shader = FlakeShader
	mat.set_shader_parameter("box", box)
	return mat

func _build_rain_layer(
	layer_name: String,
	max_drops: int,
	quad_size: Vector2,
	radius_xz: float,
	height_y: float,
	mat: ShaderMaterial,
	factor: int = DRIVEN_FACTOR
) -> MultiMeshInstance3D:
	var quad: QuadMesh = QuadMesh.new()
	quad.size = quad_size

	var mm: MultiMesh = MultiMesh.new()
	mm.transform_format = MultiMesh.TRANSFORM_3D
	mm.use_custom_data = true
	mm.mesh = quad
	mm.instance_count = max_drops * factor

	var extra: RandomNumberGenerator = RandomNumberGenerator.new()
	extra.seed = max_drops
	for i: int in range(mm.instance_count):
		var rng: RandomNumberGenerator = _rng if i < max_drops else extra
		var angle: float = rng.randf_range(0.0, TAU)
		var r: float = sqrt(rng.randf()) * radius_xz
		var px: float = cos(angle) * r
		var pz: float = sin(angle) * r
		var py: float = rng.randf_range(-height_y * 0.5, height_y * 0.5)
		mm.set_instance_transform(i, Transform3D(Basis.IDENTITY, Vector3(px, py, pz)))
		mm.set_instance_custom_data(
			i,
			Color(
				rng.randf(),
				rng.randf_range(0.82, 1.24),
				rng.randf_range(0.75, 1.35),
				rng.randf_range(0.65, 1.10)
			)
		)

	var mmi: MultiMeshInstance3D = MultiMeshInstance3D.new()
	mmi.name = layer_name
	mmi.multimesh = mm
	mmi.material_override = mat
	mmi.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	mmi.gi_mode = GeometryInstance3D.GI_MODE_DISABLED
	mmi.custom_aabb = AABB(
		Vector3(-radius_xz - 4.0, -height_y, -radius_xz - 4.0),
		Vector3((radius_xz + 4.0) * 2.0, height_y * 2.0, (radius_xz + 4.0) * 2.0)
	)
	mmi.visible = false
	return mmi

func apply_map_weather(
	map_name: String,
	env_data: Dictionary,
	entities_meta: Dictionary,
	dir_res: String,
	dir_abs: String
) -> void:
	active_map_name = map_name
	var emitter_cnt: int = int(entities_meta.get("rain_emitter_count", 0))
	var particle_cnt: int = int(entities_meta.get("rain_particle_count", 0))
	var env_rain: bool = bool(env_data.get("weather_rain", false))

	var should_rain: bool = (emitter_cnt > 0) or (particle_cnt > 0) or env_rain
	if not should_rain:
		set_raining(false, 0.0)
		return

	# Bind authentic RF t_rain02.png if exported with this map's entities
	var rain_tex: Texture2D = null
	var sprite_var: Variant = entities_meta.get("rain_sprite", {})
	if sprite_var is Dictionary:
		var rel: String = str((sprite_var as Dictionary).get("texture_rel", ""))
		if not rel.is_empty():
			var res_p: String = dir_res.path_join(rel) if not dir_res.is_empty() else ""
			var abs_p: String = dir_abs.path_join(rel) if not dir_abs.is_empty() else ""
			rain_tex = MapLoader.load_texture_with_fallback(res_p, abs_p)

	_stock_tex = rain_tex != null
	if _near_mat != null:
		_near_mat.set_shader_parameter("use_rain_tex", _stock_tex and not _driven)
		if rain_tex != null:
			_near_mat.set_shader_parameter("rain_tex", rain_tex)
	if _far_mat != null:
		_far_mat.set_shader_parameter("use_rain_tex", _stock_tex and not _driven)
		if rain_tex != null:
			_far_mat.set_shader_parameter("rain_tex", rain_tex)

	var intensity: float = clampf(float(env_data.get("rain_intensity", 0.85)), 0.25, 1.0)
	set_raining(true, intensity)

func set_raining(enabled: bool, intensity: float = 0.85) -> void:
	_stock_raining = enabled
	_stock_intensity = intensity
	if _driven:
		return
	is_raining = enabled
	rain_intensity = clampf(intensity, 0.0, 1.0) if enabled else 0.0
	_refresh_visible_counts()

## Weather from AtmosphereDirector. Wind is in metres per second along world x and z.
func set_precipitation(kind: int, intensity: float, wind: Vector2) -> void:
	var amount: float = snappedf(clampf(intensity, 0.0, 1.0), 0.01)
	if amount <= 0.0:
		kind = Kind.NONE
	if _driven and kind == _kind and is_equal_approx(amount, _amount) and wind.distance_to(_wind) < 0.25:
		return
	_driven = true
	_kind = kind
	_amount = amount
	_wind = wind
	is_raining = kind == Kind.RAIN
	rain_intensity = amount if is_raining else 0.0
	_refresh_visible_counts()

## Hands control back to the stock map rain (Classic sky and sealed maps).
func release_precipitation() -> void:
	if not _driven:
		return
	_driven = false
	_kind = Kind.NONE
	_amount = 0.0
	_splash_mm.visible = false
	for mat: ShaderMaterial in [_near_mat, _far_mat]:
		mat.set_shader_parameter("wind_lean_x", 0.09)
		mat.set_shader_parameter("wind_lean_z", 0.03)
		mat.set_shader_parameter("drift", 0.0)
		mat.set_shader_parameter("use_rain_tex", _stock_tex)
		mat.set_shader_parameter("streak", Vector2.ONE)
		mat.set_shader_parameter("taa_gain", 1.0)
		mat.set_shader_parameter("quad_width", 0.0)
	_near_mat.set_shader_parameter("rain_color", STOCK_NEAR_COLOR)
	_far_mat.set_shader_parameter("rain_color", STOCK_FAR_COLOR)
	_near_mat.set_shader_parameter("fade_near", 1.4)
	set_raining(_stock_raining, _stock_intensity)

## Share of drops and of splashes drawn while AtmosphereDirector is in control, and whether TAA is on.
func set_density(share: float, splashes: float, use_taa: bool) -> void:
	_taa = use_taa
	_density = clampf(share, 0.1, 1.0)
	_splashes = clampf(splashes, 0.0, 1.0)
	if _driven:
		_refresh_visible_counts()

func apply_graphics_scale(quality_factor: float) -> void:
	_quality_scale = clampf(quality_factor, 0.30, 1.0)
	_refresh_visible_counts()

func _refresh_visible_counts() -> void:
	if _near_mm == null or _far_mm == null:
		return
	if _driven:
		_refresh_driven()
		return
	_near_mm.material_override = _near_mat
	_far_mm.material_override = _far_mat
	if not is_raining or rain_intensity <= 0.01:
		_near_mm.visible = false
		_far_mm.visible = false
		active_rain_count = 0
		return

	var scale_mult: float = clampf(_quality_scale * rain_intensity, 0.25, 1.0)
	var near_n: int = clampi(int(roundf(float(NEAR_MAX_DROPS) * scale_mult)), 200, NEAR_MAX_DROPS)
	var far_n: int = clampi(int(roundf(float(FAR_MAX_DROPS) * scale_mult)), 150, FAR_MAX_DROPS)
	_near_mm.multimesh.visible_instance_count = near_n
	_far_mm.multimesh.visible_instance_count = far_n
	_near_mm.visible = true
	_far_mm.visible = true
	active_rain_count = near_n + far_n

	if _near_mat != null:
		_near_mat.set_shader_parameter("opacity_scale", clampf(0.75 + rain_intensity * 0.35, 0.5, 1.15))
	if _far_mat != null:
		_far_mat.set_shader_parameter("opacity_scale", clampf(0.55 + rain_intensity * 0.35, 0.4, 0.95))

func _refresh_driven() -> void:
	_splash_mm.visible = false
	if _kind == Kind.NONE:
		_near_mm.visible = false
		_far_mm.visible = false
		active_rain_count = 0
		return
	var share: float = _density * lerpf(0.25, 1.0, _amount)
	var near_n: int = maxi(60, int(roundf(float(NEAR_MAX_DROPS * DRIVEN_FACTOR) * share)))
	var far_n: int = maxi(60, int(roundf(float(FAR_MAX_DROPS * DRIVEN_FACTOR) * share)))
	if _kind == Kind.DUST:
		far_n = maxi(12, int(roundf(float(MAX_SAND_SHEETS) * share)))
	_near_mm.multimesh.visible_instance_count = near_n
	_far_mm.multimesh.visible_instance_count = far_n
	_near_mm.visible = true
	_far_mm.visible = true
	active_rain_count = near_n + far_n
	# Light rain also gets fainter, so it fades in and out instead of popping.
	var fade: float = smoothstep(0.0, 0.25, _amount)
	if _kind == Kind.RAIN:
		_near_mm.material_override = _near_mat
		_far_mm.material_override = _far_mat
		_near_mat.set_shader_parameter("opacity_scale", (0.95 + _amount * 0.45) * fade)
		_far_mat.set_shader_parameter("opacity_scale", (0.80 + _amount * 0.45) * fade)
		for mat: ShaderMaterial in [_near_mat, _far_mat]:
			mat.set_shader_parameter("wind_lean_x", -_wind.x / 26.0)
			mat.set_shader_parameter("wind_lean_z", -_wind.y / 26.0)
			mat.set_shader_parameter("drift", 1.0)
			mat.set_shader_parameter("taa_gain", 2.0 if _taa else 1.0)
			mat.set_shader_parameter("use_rain_tex", false)
		# Thin, short and many: the eye reads this as rain instead of single bars.
		_near_mat.set_shader_parameter("rain_color", DRIVEN_NEAR_COLOR)
		_far_mat.set_shader_parameter("rain_color", DRIVEN_FAR_COLOR)
		_near_mat.set_shader_parameter("quad_width", 0.045)
		_far_mat.set_shader_parameter("quad_width", 0.085)
		_near_mat.set_shader_parameter("streak", Vector2(0.36, 0.55))
		_far_mat.set_shader_parameter("streak", Vector2(0.50, 0.75))
		# Drops right in front of the lens would become thick bars.
		_near_mat.set_shader_parameter("fade_near", 5.0)
		var splash_n: int = int(roundf(float(MAX_SPLASHES) * _splashes * _amount))
		_splash_mm.visible = splash_n > 0
		_splash_mm.multimesh.visible_instance_count = maxi(1, splash_n)
		_splash_mat.set_shader_parameter("opacity_scale", fade)
		return
	var look: Array = FLAKES[_kind]
	_near_mm.material_override = _near_flake
	_far_mm.material_override = _far_flake
	var velocity: Vector3 = Vector3(_wind.x * float(look[2]), -float(look[1]), _wind.y * float(look[2]))
	for mat: ShaderMaterial in [_near_flake, _far_flake]:
		mat.set_shader_parameter("flake_color", look[0] as Color)
		mat.set_shader_parameter("velocity", velocity)
		mat.set_shader_parameter("stretch", float(look[5]))
		mat.set_shader_parameter("wobble", float(look[6]))
		mat.set_shader_parameter("taa_gain", 1.6 if _taa and _kind == Kind.SNOW else 1.0)
		mat.set_shader_parameter("ember_share", float(look[7]))
		mat.set_shader_parameter("opacity_scale", fade)
	var sheets: bool = _kind == Kind.DUST
	_far_flake.set_shader_parameter("veil", 1.0 if sheets else 0.0)
	if sheets:
		_far_flake.set_shader_parameter("flake_color", Color(0.80, 0.67, 0.50, 0.30))
		_far_flake.set_shader_parameter("stretch", 1.6)
	_near_flake.set_shader_parameter("size_m", float(look[3]))
	_far_flake.set_shader_parameter("size_m", float(look[4]))

func update_weather(_delta: float, camera: Camera3D) -> void:
	if (not is_raining and _kind == Kind.NONE) or camera == null:
		return
	var cam_pos: Vector3 = camera.global_position
	global_position = Vector3(cam_pos.x, cam_pos.y + 4.0, cam_pos.z)
