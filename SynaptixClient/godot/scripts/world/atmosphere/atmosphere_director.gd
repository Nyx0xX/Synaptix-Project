extends Node
## Owns time of day and cloud state, and is the only writer of sun, environment and
## atmosphere shader values while the Procedural sky is active.
## The ambient cubemap is refreshed only through `radiance_epoch` (see REPORT.md).

const Clock: GDScript = preload("res://scripts/world/atmosphere/celestial_clock.gd")
const Presets: GDScript = preload("res://scripts/world/atmosphere/atmosphere_presets.gd")
const Biomes: GDScript = preload("res://scripts/world/atmosphere/biome_profiles.gd")
const Scheduler: GDScript = preload("res://scripts/world/atmosphere/weather_scheduler.gd")
const ProbeScript: GDScript = preload("res://scripts/world/atmosphere/sky_exposure_probe.gd")
const AudioScript: GDScript = preload("res://scripts/audio/atmosphere_audio.gd")
const WetScript: GDScript = preload("res://scripts/world/atmosphere/wet_materials.gd")
const VentScript: GDScript = preload("res://scripts/world/atmosphere/fog_vents.gd")
const StateScript: GDScript = preload("res://scripts/world/atmosphere/atmosphere_state.gd")
const SkyShader: Shader = preload("res://shaders/atmosphere/rf_atmosphere_sky.gdshader")
const SkyHalfShader: Shader = preload("res://shaders/atmosphere/rf_atmosphere_sky_half.gdshader")
const Prefs: GDScript = preload("res://scripts/world/atmosphere/atmosphere_prefs.gd")
const DATA_DIR: String = "res://assets/atmosphere/"

const WEATHER_KM: float = 32.0
const SKY_GAIN: float = 0.62
const VOLUMETRIC_DENSITY: float = 0.0035
const VOLUMETRIC_ALBEDO: Color = Color(0.92, 0.95, 1.0)
const LUT_VIEW: int = 64
const LUT_SUN: int = 64
const LUT_AZ: int = 24

## AUTO follows UTC, SERVER follows the last snapshot. MANUAL and PAUSED are the player's own clock.
enum ClockMode { AUTO, MANUAL, PAUSED, SERVER }

enum WeatherMode { AUTO, PINNED }

signal sky_mode_changed(procedural: bool)
signal weather_changed(state_id: StringName)
signal lightning_struck(distance_km: float)
signal war_phase_changed(phase: int)

var procedural_enabled: bool = true
var radiance_refresh_count: int = 0
var reduce_flashes: bool = false
## Player taste on top of the weather: clouds -1 (clear) to 1 (overcast), wind 0 to 2.
var cloud_amount: float = 0.0
var wind_amount: float = 1.0

var _env: Environment = null
var _sun: DirectionalLight3D = null
var _camera: Camera3D = null
var _sky_controller: SkyController = null
var _legacy_sync: Callable = Callable()

var _classic_sky: Sky = null
var _sky: Sky = null
var _mat: ShaderMaterial = null
var _classic_env: Dictionary = {}
var _classic_light: Dictionary = {}
var _lut_r: PackedVector3Array = PackedVector3Array()
var _lut_m: PackedVector3Array = PackedVector3Array()

var _map_loaded: bool = false
var _row: Array = [0]
var _env_data: Dictionary = {}
var _noon: Vector3 = Vector3.UP
var _biome: Array = []
var _zenith_tint: Vector3 = Vector3.ONE
var _horizon_tint: Vector3 = Vector3.ONE
var _fog_tint: Vector3 = Vector3.ONE
var _night_glow: Vector3 = Vector3.ZERO

var _clock_mode: ClockMode = ClockMode.AUTO
var _phase: float = 0.0
var _day_length: float = 6000.0
var _speed: float = 1.0
var _game_days: float = 0.0
var _slew: float = 0.0

var _w_from: PackedFloat32Array = PackedFloat32Array()
var _w_to: PackedFloat32Array = PackedFloat32Array()
var _w_now: PackedFloat32Array = PackedFloat32Array()
var _w_base: PackedFloat32Array = PackedFloat32Array()
var _cloud_now: float = 0.0
var _wind_now: float = 1.0
var _w_time: float = 0.0
var _w_span: float = 0.0
var _state_id: StringName = &"fair"

var _weather_mode: WeatherMode = WeatherMode.AUTO
var _pinned_id: StringName = &"fair"
var _pinned_intensity: float = 1.0
var _weather: WeatherController = null
var _spawner: EntitySpawner = null
var _probe: Node = null
var _audio: Node = null
var _wet_mats: Node = null
var _vents: Node3D = null
var _smart: bool = false
var _flash_light: DirectionalLight3D = null
var _map_seed: int = 0
var _block: int = -1
var _wet: float = 0.0
var _snow_cover: float = 0.0
var _snap_ground: bool = false
var _slot: int = -1
var _pending_strike: Array = []
var _strike: Array = []
var _strike_age: float = 100.0
var _flash: float = 0.0
var _stock_gain: float = -1.0

var _map_name: String = ""
var _features: PackedFloat32Array = PackedFloat32Array([0.0, 0.0, 0.0, 0.0])
var _war_phase: int = 0
var _war_winner: int = -1
var _war_age: float = 0.0
var _war_pull: float = 0.0
var _war_live: bool = false
var _rehearsal: float = -1.0
var _war_preview: bool = false
var _rehearsal_done: bool = false
var _aftermath_seen: bool = false

var _server_offset: float = 0.0
var _server_phase: float = 0.0
var _server_unix: float = 0.0
var _server_day: float = 6000.0
var _server_clock: bool = false
var _server_weather: Array = []
var _server_pinned: bool = false
var _pending_snapshot: Dictionary = {}

var _sun_specular: float = 0.5
var _tier: int = 2
var _shadows_on: bool = true
var _use_taa: bool = true
var _camera_far: float = 1400.0
var _wind_uv: Vector2 = Vector2.ZERO
var _clock: float = 0.0
var _frame: int = 0

var _epoch: float = 0.0
var _epoch_sun: Vector3 = Vector3.ZERO
var _epoch_cov: float = -1.0
var _epoch_mood: Vector4 = Vector4.ZERO
var _epoch_omen: Vector4 = Vector4.ZERO
var _epoch_frame: int = -1000
var _epoch_age: float = 0.0
var _light_written: Vector3 = Vector3.ZERO
var _last: RefCounted = StateScript.new()

func setup(world_env: WorldEnvironment, sun: DirectionalLight3D, camera: Camera3D, sky_controller: SkyController, legacy_sync: Callable) -> void:
	_env = world_env.environment
	_sun = sun
	_camera = camera
	_sky_controller = sky_controller
	_legacy_sync = legacy_sync
	_classic_sky = _env.sky
	_classic_env = {
		"fog_aerial_perspective": _env.fog_aerial_perspective,
		"fog_depth_curve": _env.fog_depth_curve,
		"volumetric_fog_enabled": _env.volumetric_fog_enabled,
	}
	_classic_light = {
		"shadow_opacity": _sun.shadow_opacity,
		"shadow_blur": _sun.shadow_blur,
		"light_angular_distance": _sun.light_angular_distance,
		"light_specular": _sun.light_specular,
		"sky_mode": _sun.sky_mode,
		"physics_interpolation_mode": _sun.physics_interpolation_mode,
	}
	_sun_specular = _sun.light_specular
	_build_sky()
	add_to_group(&"atmosphere")
	_load_prefs()
	_w_now = _state_values(&"fair")
	_w_base = _w_now.duplicate()
	_w_from = _w_now.duplicate()
	_w_to = _w_now.duplicate()
	_sync_auto_clock()
	_write_classic_globals()

## Optional second step of setup: precipitation, roofs, lightning and sound.
func bind_weather(weather: WeatherController, spawner: EntitySpawner) -> void:
	_weather = weather
	_spawner = spawner
	_probe = ProbeScript.new() as Node
	_probe.name = "SkyExposureProbe"
	add_child(_probe)
	_probe.call("setup", _camera)
	_g(&"atm_roof_tex", _probe.get("texture"))
	_audio = AudioScript.new() as Node
	_audio.name = "AtmosphereAudio"
	add_child(_audio)
	_wet_mats = WetScript.new() as Node
	_wet_mats.name = "WetMaterials"
	add_child(_wet_mats)
	_wet_mats.call("setup", get_parent())
	_vents = VentScript.new() as Node3D
	_vents.name = "FogVents"
	add_child(_vents)
	_flash_light = DirectionalLight3D.new()
	_flash_light.name = "LightningFlash"
	_flash_light.shadow_enabled = false
	_flash_light.sky_mode = DirectionalLight3D.SKY_MODE_LIGHT_ONLY
	_flash_light.light_color = Color(0.78, 0.86, 1.0)
	_flash_light.light_specular = 0.05
	_flash_light.physics_interpolation_mode = Node.PHYSICS_INTERPOLATION_MODE_OFF
	_flash_light.visible = false
	add_child(_flash_light)

func set_water_zones(zones: Array) -> void:
	if _probe != null:
		_probe.call("set_water_zones", zones)

func is_procedural_active() -> bool:
	return procedural_enabled and _map_loaded and _sky != null and int(_row[0]) != Biomes.SEALED

func get_state() -> RefCounted:
	return _last

## True when this map lets the player switch between Procedural and Classic.
func can_toggle() -> bool:
	return _map_loaded and int(_row[0]) != Biomes.SEALED

func set_procedural(enabled: bool) -> void:
	if procedural_enabled == enabled:
		return
	procedural_enabled = enabled
	save_prefs()
	_apply_mode()
	sky_mode_changed.emit(enabled)

func on_map_loaded(map_name: String, env_data: Dictionary) -> void:
	_row = Biomes.get_row(map_name)
	_map_name = map_name
	_env_data = env_data
	_map_loaded = true
	_map_seed = Scheduler.map_seed(map_name)
	_server_weather = []
	if _server_pinned:
		_server_pinned = false
		_weather_mode = WeatherMode.AUTO
	_block = -1
	_slot = -1
	_pending_strike = []
	_strike_age = 100.0
	_stock_gain = -1.0
	_snap_ground = true
	if _probe != null:
		_probe.call("restart")
		_wet_mats.call("restore")
	if int(_row[0]) != Biomes.SEALED:
		_noon = Clock.direction(float(_row[1]), float(_row[2]))
		_biome = Biomes.BIOMES[str(_row[4])]
		_zenith_tint = _vec(Color(str(_biome[0])))
		_horizon_tint = _vec(Color(str(_biome[1])))
		var fog: Vector3 = _vec(Color(str(env_data.get("fog_color_hex", "#9cb2c7"))))
		_fog_tint = fog / maxf(0.02, _luma(fog))
		_fog_tint = _fog_tint.clamp(Vector3.ZERO, Vector3.ONE * 2.2)
		_night_glow = _biome[5] as Vector3
		_features = Biomes.get_features(str(_row[4]))
		_war_pull = 1.0 if _war_here() and _war_phase < 4 else 0.0
		var cloud_tint: Vector3 = _vec(Color(str(_biome[4])))
		var giant: Vector3 = Clock.direction(31.0, float(_row[2]) + 152.0)
		if _mat != null:
			_mat.set_shader_parameter("zenith_tint", _zenith_tint)
			_mat.set_shader_parameter("horizon_tint", _horizon_tint)
			_mat.set_shader_parameter("fog_tint", _fog_tint)
			_mat.set_shader_parameter("fog_share", float(_biome[2]))
			_mat.set_shader_parameter("cloud_tint", cloud_tint)
			_mat.set_shader_parameter("giant_dir", giant)
			_mat.set_shader_parameter("night_glow", _night_glow)
			_mat.set_shader_parameter("cloud_sea", _features[1])
			_mat.set_shader_parameter("debris", _features[2])
			_mat.set_shader_parameter("meteors", _features[3])
			_mat.set_shader_parameter("fireballs", str(_row[4]) == "volcano")
			_mat.set_shader_parameter("aurora_violet", 0.75 if str(_row[4]) == "cora" else 0.35)
		if _vents != null:
			# The map's objects are read right after this call, in the same frame.
			_load_vents.call_deferred()
		if int(_row[0]) == Biomes.FIXED:
			_blend_to(_row[5] as StringName, 1.0, 1.5)
		elif _war_here():
			_blend_to(Presets.WAR_STATES[_war_phase], 1.0, 1.5)
		elif _weather_mode == WeatherMode.PINNED:
			_blend_to(_pinned_id, _pinned_intensity, 1.5)
		else:
			_follow_schedule(1.5)
	_apply_mode()
	if not _pending_snapshot.is_empty():
		var waiting: Dictionary = _pending_snapshot
		_pending_snapshot = {}
		_apply_snapshot_map(waiting, true)

## Jump or glide to a time of day. The clock keeps running unless it is paused.
func set_world_time(day_fraction: float, day_length_sec: float = 6000.0, slew: bool = true) -> void:
	_day_length = maxf(60.0, day_length_sec)
	var target: float = Clock.day_fraction_to_phase(day_fraction)
	_leave_shared_clock()
	if slew:
		_slew = wrapf(target - _phase, -0.5, 0.5)
	else:
		_slew = 0.0
		_phase = target
		_epoch_frame = -1000

## Back to the shared time: the server's when it has sent one, otherwise UTC.
func set_clock_auto() -> void:
	_clock_mode = ClockMode.SERVER if _server_clock else ClockMode.AUTO
	_day_length = 6000.0
	_speed = 1.0
	_slew = 0.0

func set_clock_paused(paused: bool) -> void:
	if paused:
		_clock_mode = ClockMode.PAUSED
	elif _clock_mode == ClockMode.PAUSED:
		_clock_mode = ClockMode.MANUAL

func set_clock_speed(multiplier: float) -> void:
	_speed = clampf(multiplier, 0.0, 600.0)
	_leave_shared_clock()

func get_clock_speed() -> float:
	return _speed

func get_clock_mode() -> int:
	return _clock_mode

func _leave_shared_clock() -> void:
	if _clock_mode == ClockMode.AUTO or _clock_mode == ClockMode.SERVER:
		_clock_mode = ClockMode.MANUAL

## Weather states a player may choose.
func get_weather_choices() -> Array[StringName]:
	var out: Array[StringName] = []
	for id: StringName in Presets.STATES:
		if not id in Presets.WAR_STATES and id != &"etherfall":
			out.append(id)
	return out

func is_weather_pinned() -> bool:
	return _weather_mode == WeatherMode.PINNED and not _server_pinned

## Pins one weather state (player choice or server) until set_weather_auto is called.
func set_weather_state(state_id: StringName, intensity: float, transition_sec: float) -> void:
	if not Presets.STATES.has(state_id):
		push_warning("Atmosphere: weather state '%s' is not available" % state_id)
		return
	if state_id in Presets.WAR_STATES or state_id == &"etherfall":
		push_warning("Atmosphere: '%s' belongs to the Chip War or to one map" % state_id)
		return
	_weather_mode = WeatherMode.PINNED
	_server_pinned = false
	_pinned_id = state_id
	_pinned_intensity = intensity
	# During a Chip War the choice is remembered and used afterwards.
	if not _war_here() and (not _map_loaded or int(_row[0]) != Biomes.FIXED):
		_blend_to(state_id, intensity, transition_sec)

## Back to the shared weather: the server's for this map, otherwise the schedule.
func set_weather_auto(transition_sec: float = 20.0) -> void:
	_server_pinned = false
	if not _server_weather.is_empty():
		set_weather_state(_server_weather[0] as StringName, float(_server_weather[1]), transition_sec)
		_server_pinned = true
		return
	_weather_mode = WeatherMode.AUTO
	_block = -1
	_follow_schedule(transition_sec)

## Chip War sky for Crag Mine. 0 calm, 1 omen, 2 war, 3 climax, 4 aftermath. Winner: -1 none,
## 0 Bellato, 1 Cora, 2 Accretia. Progress is how far this phase already is, so somebody who
## joins late sees the finished sky at once. A server call always beats the local rehearsal.
func set_chip_war_phase(phase: int, progress: float, winner_faction: int = -1) -> void:
	if phase != 4:
		_aftermath_seen = false
	elif _aftermath_seen:
		return
	_war_live = phase > 0
	_war_preview = false
	_rehearsal = -1.0
	_rehearsal_done = true
	_set_war(phase, progress, winner_faction)

## A player's own look at one war phase. Returns why not, or an empty text when it started.
func preview_chip_war(phase: int, winner_faction: int = -1) -> String:
	if _war_live:
		return "A real Chip War is running, so the preview is off."
	if phase > 0 and not _map_name in Presets.WAR_MAPS:
		return "The Chip War sky only exists on Crag Mine."
	_war_preview = phase > 0
	_rehearsal = -1.0
	_rehearsal_done = true
	_set_war(phase, 0.0, winner_faction)
	return ""

func get_chip_war_phase() -> int:
	return _war_phase

## Local stand-in for a war signal, driven by the F5 crowd test. Ignored during a real war.
func update_war_rehearsal(active: bool, delta: float) -> void:
	if not active:
		_rehearsal_done = false
	if _war_live or _war_preview or _rehearsal_done:
		return
	if active:
		_rehearsal = maxf(0.0, _rehearsal) + delta
		var phase: int = 1
		for step: Vector2 in Presets.WAR_REHEARSAL:
			if _rehearsal >= step.x:
				phase = int(step.y)
		_set_war(phase, 0.0, -1)
	elif _rehearsal >= 0.0:
		_rehearsal = -1.0
		_set_war(4 if _war_phase >= 2 else 0, 0.0, -1)

func _war_here() -> bool:
	return _war_phase > 0 and _map_name in Presets.WAR_MAPS

func _set_war(phase: int, progress: float, winner: int) -> void:
	var next: int = clampi(phase, 0, 4)
	if next == _war_phase and winner == _war_winner:
		return
	var before: int = _war_phase
	_war_phase = next
	_war_winner = clampi(winner, -1, 2)
	_war_age = 0.0
	if _mat != null:
		_mat.set_shader_parameter("war_light", _vec(Presets.WAR_WINNER[_war_winner + 1]))
	if next == before:
		return
	war_phase_changed.emit(next)
	if not _map_loaded or not _map_name in Presets.WAR_MAPS:
		return
	var blend: float = lerpf(Presets.WAR_BLEND[next], 0.5, clampf(progress * 4.0, 0.0, 1.0))
	if next > 0:
		_blend_to(Presets.WAR_STATES[next], 1.0, blend)
	elif _weather_mode == WeatherMode.PINNED:
		_blend_to(_pinned_id, _pinned_intensity, blend)
	else:
		_block = -1
		_follow_schedule(blend)
	if next == 1 and progress < 0.25 and _audio != null and is_procedural_active():
		_audio.call("play_siren")
		_audio.call("queue_thunder", 2.8)
		_audio.call("queue_thunder", 5.6)

func _update_war(delta: float) -> void:
	_war_age += delta
	if _war_phase == 4 and _war_age >= Presets.WAR_AFTERMATH_SEC:
		_aftermath_seen = _war_live
		_war_live = false
		_war_preview = false
		_rehearsal_done = true
		_set_war(0, 0.0, -1)
	# The sun only moves once the omen clouds have closed, and returns while the weather does.
	var want: float = 1.0 if _war_here() else 0.0
	if want < _war_pull or _w_now[Presets.W.COVERAGE] > 1.02 or _war_phase > 2:
		_war_pull = move_toward(_war_pull, want, delta / (15.0 if want > 0.5 else 60.0))

func get_weather_id() -> StringName:
	return &"none" if _map_loaded and int(_row[0]) == Biomes.SEALED else _state_id

## Why time or weather choices do not show right now. Empty when they do.
func get_note() -> String:
	if not _map_loaded:
		return "no map loaded"
	if int(_row[0]) == Biomes.SEALED:
		return "no sky on this indoor map"
	if not is_procedural_active():
		return "shown only with the PROCEDURAL sky, F8"
	if int(_row[0]) == Biomes.FIXED:
		return "this map has its own fixed time and weather"
	if _war_here():
		return "the Chip War rules the sky now, your choice follows after it"
	return ""

func get_tier() -> int:
	return _tier

## True while the server runs a Chip War.
func is_war_live() -> bool:
	return _war_live

func is_war_map() -> bool:
	return _map_name in Presets.WAR_MAPS

func _load_prefs() -> void:
	var p: Dictionary = Prefs.read()
	procedural_enabled = bool(p["procedural"])
	reduce_flashes = bool(p["reduce_flashes"])
	cloud_amount = clampf(float(p["cloud_amount"]), -1.0, 1.0)
	wind_amount = clampf(float(p["wind_amount"]), 0.0, 2.0)
	_cloud_now = cloud_amount
	_wind_now = wind_amount

func save_prefs() -> void:
	Prefs.write({"procedural": procedural_enabled, "reduce_flashes": reduce_flashes, "cloud_amount": cloud_amount, "wind_amount": wind_amount})

## One message from the server, on login, map change or state change. Every field is optional:
## version, server_unix_ms, day_fraction, day_length_s, map_id, weather_id, intensity,
## transition_s, seed, war_phase, war_progress, war_winner. Broken values are ignored.
## Reach it with get_tree().call_group("atmosphere", "apply_server_snapshot", data).
func apply_server_snapshot(snapshot: Dictionary) -> void:
	if int(_num(snapshot, "version", 1.0)) != 1:
		push_warning("Atmosphere: snapshot version is not supported")
		return
	var unix_ms: float = _num(snapshot, "server_unix_ms", 0.0)
	if unix_ms > 0.0:
		_server_offset = unix_ms * 0.001 - Time.get_unix_time_from_system()
	var fraction: float = _num(snapshot, "day_fraction", -1.0)
	if fraction >= 0.0 and fraction <= 1.0:
		_server_phase = Clock.day_fraction_to_phase(fraction)
		_server_unix = _now()
		_server_day = clampf(_num(snapshot, "day_length_s", 6000.0), 60.0, 864000.0)
		_server_clock = true
		_clock_mode = ClockMode.SERVER
		_slew = 0.0
		if not _map_loaded:
			_phase = _server_phase
	var map_id: String = str(snapshot.get("map_id", "")).to_lower()
	if not _map_loaded or (not map_id.is_empty() and map_id != _map_name.to_lower()):
		_pending_snapshot = snapshot.duplicate()
		return
	_apply_snapshot_map(snapshot, false)

## The part of a snapshot that belongs to one map.
func _apply_snapshot_map(snapshot: Dictionary, fresh: bool) -> void:
	var map_id: String = str(snapshot.get("map_id", "")).to_lower()
	if not map_id.is_empty() and map_id != _map_name.to_lower():
		return
	if snapshot.has("seed"):
		var given: int = int(_num(snapshot, "seed", float(_map_seed))) & 0xFFFFFFFF
		if given != _map_seed:
			_map_seed = given
			_block = -1
	var span: float = 1.5 if fresh else clampf(_num(snapshot, "transition_s", 20.0), 0.0, 600.0)
	if snapshot.has("weather_id"):
		var id: StringName = StringName(str(snapshot["weather_id"]).to_lower())
		_server_weather = [id, clampf(_num(snapshot, "intensity", 1.0), 0.0, 1.0)] if id in get_weather_choices() else []
		if _server_weather.is_empty() and not id in [&"", &"auto"]:
			push_warning("Atmosphere: the server sent unknown weather '%s'" % id)
		set_weather_auto(span)
	if snapshot.has("war_phase"):
		set_chip_war_phase(int(_num(snapshot, "war_phase", 0.0)), clampf(_num(snapshot, "war_progress", 0.0), 0.0, 1.0), int(_num(snapshot, "war_winner", -1.0)))

static func _num(from: Dictionary, key: String, fallback: float) -> float:
	var value: Variant = from.get(key, fallback)
	if typeof(value) != TYPE_FLOAT and typeof(value) != TYPE_INT:
		return fallback
	return float(value) if is_finite(float(value)) else fallback

## Shared time in seconds: the server's when known, so storms strike together everywhere.
func _now() -> float:
	return Time.get_unix_time_from_system() + _server_offset

## Every client works out the same weather from UTC time and the map name.
func _follow_schedule(transition_sec: float) -> void:
	if not _map_loaded or _weather_mode != WeatherMode.AUTO or _war_here() or int(_row[0]) == Biomes.SEALED or int(_row[0]) == Biomes.FIXED:
		return
	var block: int = Scheduler.block_index(_now())
	if block == _block:
		return
	_block = block
	var pick: Array = Scheduler.pick(str(_row[4]), _map_seed, block)
	if not pick.is_empty():
		_blend_to(pick[0] as StringName, float(pick[1]), transition_sec)

func _blend_to(state_id: StringName, intensity: float, transition_sec: float) -> void:
	_state_id = state_id
	if transition_sec <= 2.0:
		_snap_ground = true
	weather_changed.emit(state_id)
	var base: PackedFloat32Array = _state_values(&"clear")
	var target: PackedFloat32Array = _state_values(state_id)
	var amount: float = clampf(intensity, 0.0, 1.0)
	_w_from = _w_base.duplicate()
	for i: int in range(target.size()):
		target[i] = lerpf(base[i], target[i], amount)
	_w_to = target
	_w_time = 0.0
	_w_span = maxf(0.0, transition_sec)
	if _w_span <= 0.0:
		_w_base = _w_to.duplicate()
		_apply_taste(0.0)

func apply_graphics(eff: Dictionary, smart_active: bool) -> void:
	_shadows_on = bool(eff.get("shadows_enabled", true))
	_use_taa = str(eff.get("aa_mode", "TAA")) == "TAA"
	_camera_far = float(eff.get("camera_far", 1400.0))
	var tier: int = clampi(int(eff.get("atmo_tier", 2)), 0, Presets.TIERS.size() - 1)
	if smart_active:
		tier = maxi(0, tier - 1)
	_tier = tier
	_smart = smart_active
	_update_vent_level()
	if _weather != null:
		_weather.set_density(Presets.DROP_SHARE[tier], Presets.SPLASH_SHARE[tier], _use_taa)
		_probe.set("rays_per_tick", Presets.ROOF_RAYS[tier])
	if _mat == null:
		return
	var t: Dictionary = Presets.TIERS[tier]
	var steps: int = int(t["steps"])
	_mat.shader = SkyHalfShader if bool(t["half"]) else SkyShader
	_mat.set_shader_parameter("cloud_steps", mini(steps, 14) if smart_active else steps)
	_mat.set_shader_parameter("light_steps", int(t["light_steps"]))
	_mat.set_shader_parameter("aurora_steps", int(t["aurora"]))
	_mat.set_shader_parameter("star_gain", float(t["stars"]))
	_mat.set_shader_parameter("bolt_on", tier >= 1)
	_mat.set_shader_parameter("lean_deck", tier <= 2)
	_sky.radiance_size = _radiance_enum(int(t["radiance"]))
	_epoch_frame = -1000
	if is_procedural_active():
		_apply_fog_range()
		_apply_volumetric(smart_active)

func update(delta: float) -> void:
	_frame += 1
	_clock += delta
	_advance_clock(delta)
	_update_war(delta)
	_follow_schedule(Scheduler.BLEND_SEC)
	if _w_time < _w_span:
		_w_time += delta
		var k: float = smoothstep(0.0, 1.0, clampf(_w_time / _w_span, 0.0, 1.0))
		for i: int in range(_w_base.size()):
			_w_base[i] = lerpf(_w_from[i], _w_to[i], k)
	_apply_taste(delta)
	if not is_procedural_active():
		return
	var s: RefCounted = compute_state(current_day_fraction(), _game_days)
	_last = s
	_update_weather(s, delta)
	_wind_uv += Vector2(0.8, 0.6) * float(s.get("wind")) * delta * 0.001 / WEATHER_KM * 2.5
	_wind_uv = Vector2(fposmod(_wind_uv.x, 1.0), fposmod(_wind_uv.y, 1.0))
	_write_globals(s)
	_write_light(s)
	if _vents != null:
		_vents.call("update", delta, _camera, float(s.get("dust")), _wet)
	_env.ambient_light_energy = float(s.get("ambient_energy")) + _flash * 0.9
	_env.tonemap_exposure = float(s.get("exposure"))
	_epoch_age += delta
	if _needs_epoch(s):
		_write_epoch(s)

## The cloud and wind sliders. They fade out during a Chip War and on maps with a fixed mood.
func _apply_taste(delta: float) -> void:
	var free: bool = not _war_here() and int(_row[0]) != Biomes.FIXED
	_cloud_now = move_toward(_cloud_now, cloud_amount if free else 0.0, delta * 0.5)
	_wind_now = move_toward(_wind_now, wind_amount if free else 1.0, delta * 0.5)
	_w_now = _w_base.duplicate()
	_w_now[Presets.W.WIND] = minf(_w_now[Presets.W.WIND] * _wind_now, 24.0)
	if is_zero_approx(_cloud_now):
		return
	var goal: PackedFloat32Array = _state_values(&"overcast" if _cloud_now > 0.0 else &"clear")
	if _cloud_now > 0.0 and _w_base[Presets.W.COVERAGE] >= goal[Presets.W.COVERAGE]:
		return
	for i: int in [Presets.W.COVERAGE, Presets.W.DENSITY, Presets.W.LIGHT]:
		_w_now[i] = lerpf(_w_base[i], goal[i], absf(_cloud_now))

func current_day_fraction() -> float:
	# Fixed-mood maps ignore every clock, including the server's.
	if int(_row[0]) == Biomes.FIXED and _row.size() > 6:
		return float(_row[6])
	var now: float = Clock.phase_to_day_fraction(_phase)
	if _war_pull > 0.0:
		now = fposmod(now + wrapf(Presets.WAR_DAY_FRACTION - now, -0.5, 0.5) * smoothstep(0.0, 1.0, _war_pull), 1.0)
	return now

## Pure function of time, weather and map profile.
func compute_state(day_fraction: float, game_days: float) -> RefCounted:
	var s: RefCounted = StateScript.new()
	var sun_dir: Vector3 = Clock.sun_direction(day_fraction, _noon)
	var elev: float = Clock.elevation_deg(sun_dir)
	var light: Dictionary = Presets.sample_light(elev)
	var phase: float = Clock.moon_phase(game_days)
	var moon_dir: Vector3 = Clock.moon_direction(day_fraction, phase, _noon)
	s.set("day_fraction", day_fraction)
	s.set("sun_dir", sun_dir)
	s.set("moon_dir", moon_dir)
	s.set("night", smoothstep(-3.0, -11.0, elev))
	s.set("coverage", _w_now[0])
	s.set("density", _w_now[1])
	s.set("cirrus", _w_now[2])
	s.set("haze", _w_now[3] * float(_biome[3]))
	s.set("light_share", _w_now[4])
	s.set("wind", _w_now[5])
	# Clouds gather first. Rain and snow only fall once the sky is mostly covered.
	var covered: float = smoothstep(0.55, 0.78, _w_now[Presets.W.COVERAGE])
	s.set("rain", _w_now[Presets.W.RAIN] * covered)
	s.set("snow", _w_now[Presets.W.SNOW] * covered)
	s.set("dust", _w_now[Presets.W.DUST])
	s.set("ash", _w_now[Presets.W.ASH])
	s.set("strikes", _w_now[Presets.W.STRIKES] * covered)
	s.set("dark", _w_now[Presets.W.DARK])
	s.set("fog_scale", _w_now[Presets.W.FOG])
	var blood: float = _w_now[Presets.W.BLOOD]
	var eclipse: float = _w_now[Presets.W.ECLIPSE]
	s.set("blood", blood)
	s.set("eclipse", eclipse)
	s.set("gap", _w_now[Presets.W.GAP])
	# Aurora belongs to the night. A strong one is still faintly visible by day.
	var aurora: float = maxf(_w_now[Presets.W.AURORA], _features[0])
	s.set("aurora", aurora * maxf(float(s.get("night")), 0.16 * _w_now[Presets.W.AURORA]) * smoothstep(0.95, 0.6, _w_now[0]))

	# One light: the sun fades out completely before moon or planet light fades in.
	var dir: Vector3 = sun_dir
	var energy: float = float(light["key"])
	var color: Color = light["color"] as Color
	if elev < -4.0:
		var full: float = 0.5 - 0.5 * moon_dir.dot(sun_dir)
		var moon_w: float = smoothstep(4.0, 20.0, Clock.elevation_deg(moon_dir)) * smoothstep(0.15, 0.6, full)
		var gate: float = smoothstep(-6.0, -13.0, elev)
		if moon_w > 0.5:
			dir = moon_dir
			color = Presets.MOON_COLOR.srgb_to_linear()
			energy = Presets.MOON_ENERGY * smoothstep(0.5, 0.9, moon_w) * gate
		else:
			dir = Clock.direction(48.0, float(_row[2]) + 152.0)
			color = Presets.GIANT_COLOR.srgb_to_linear()
			energy = Presets.GIANT_ENERGY * smoothstep(0.5, 0.1, moon_w) * gate
	s.set("light_dir", Clock.clamp_light_direction(dir))
	# Before and after totality the light turns amber, then red. In the aftermath it takes the winner's colour.
	color = color.lerp(Color(1.0, 0.36, 0.20), blood * 0.62)
	color = color.lerp(Color(1.0, 0.20, 0.10), smoothstep(0.55, 1.0, eclipse) * 0.55)
	var after: float = _w_now[Presets.W.GAP] * (1.0 - eclipse)
	color = color.lerp(Presets.WAR_WINNER[_war_winner + 1].srgb_to_linear(), after * 0.75)
	s.set("light_color", color)
	s.set("light_energy", energy * _w_now[4] * (1.0 - 0.45 * smoothstep(0.55, 1.0, eclipse)))
	var soft: float = 1.0 - _w_now[4]
	s.set("ambient_energy", float(light["ambient"]) * (1.0 + soft * 0.45))
	if float(s.get("night")) > 0.0:
		s.set("ambient_energy", float(s.get("ambient_energy")) * (1.0 + 45.0 * _luma(_night_glow) * float(s.get("night"))))
	s.set("ambient_energy", float(s.get("ambient_energy")) * (1.0 + 0.10 * blood + 0.10 * eclipse) + 0.10 * float(s.get("aurora")))
	s.set("exposure", float(light["exposure"]) * (1.0 + 0.10 * eclipse))
	s.set("bake_weight", float(light["bake"]) * (1.0 - soft * 0.55) * (1.0 - 0.45 * eclipse))

	var haze: float = float(s.get("haze"))
	var hz: Vector3 = Vector3.ZERO
	for az: float in [0.25, 0.5, 0.75]:
		hz += _sky_color(0.05, sun_dir.y, az, haze, false) / 3.0
	s.set("horizon", hz)
	s.set("zenith", _sky_color(1.0, sun_dir.y, 0.5, haze, true))
	return s

func _sky_color(view_y: float, sun_y: float, az: float, haze: float, top: bool) -> Vector3:
	var up: float = sqrt(view_y)
	var col: Vector3 = (_lut(_lut_r, up, sun_y, az) + _lut(_lut_m, up, sun_y, az) * 0.06 * haze) * SKY_GAIN
	var share: float = float(_biome[2]) * (1.0 - up * 0.75) * lerpf(0.25, 1.0, smoothstep(-0.02, 0.38, sun_y))
	col = col.lerp(_fog_tint * _luma(col), share)
	if not top:
		var dusk: float = smoothstep(-0.24, -0.03, sun_y) * (1.0 - smoothstep(0.06, 0.34, sun_y))
		col += Vector3(0.17, 0.052, 0.028) * dusk
	var night: Vector3 = Vector3(0.020, 0.030, 0.052).lerp(Vector3(0.0055, 0.0095, 0.024), up)
	# Same veil as `weather_veil` in the sky shader.
	var low: float = exp(-view_y * 2.2)
	col = col.lerp(Presets.DECK_TINT * _luma(col), 0.72 * smoothstep(0.7, 1.0, _w_now[0]))
	col = col.lerp(Presets.DUST_TINT * _luma(col), _w_now[Presets.W.DUST] * (0.66 + 0.3 * low))
	col = col.lerp(Presets.ASH_TINT * _luma(col), _w_now[Presets.W.ASH] * 0.85)
	col *= (1.0 - 0.45 * _w_now[Presets.W.ASH] * low) * maxf(0.12, 1.0 - 0.52 * smoothstep(0.7, 1.0, _w_now[0]) - 0.45 * _w_now[Presets.W.DARK])
	var blood: float = _w_now[Presets.W.BLOOD]
	var eclipse: float = _w_now[Presets.W.ECLIPSE]
	col = col.lerp(Presets.BLOOD_TINT * _luma(col), blood * 0.92) * (1.0 - 0.42 * blood) * (1.0 - 0.66 * eclipse)
	var after: float = 0.55 * _w_now[Presets.W.GAP] * (1.0 - eclipse)
	col *= Vector3.ONE.lerp(_vec(Presets.WAR_WINNER[_war_winner + 1]) * 1.35, after)
	night *= 1.0 - 0.8 * blood
	col += Presets.ECLIPSE_GLOW * eclipse * exp(-view_y * 5.0)
	return (col + night) * (_zenith_tint if top else _horizon_tint) + (Vector3.ZERO if top else _night_glow)

func _lut(lut: PackedVector3Array, up: float, sun_y: float, az: float) -> Vector3:
	if lut.is_empty():
		return Vector3.ONE * 0.3
	var x: float = clampf(up, 0.0, 1.0) * float(LUT_VIEW - 1)
	var y: float = (signf(sun_y) * sqrt(absf(sun_y)) * 0.5 + 0.5) * float(LUT_SUN - 1)
	var z: int = clampi(roundi(az * float(LUT_AZ - 1)), 0, LUT_AZ - 1)
	var x0: int = clampi(int(x), 0, LUT_VIEW - 2)
	var y0: int = clampi(int(y), 0, LUT_SUN - 2)
	var o: int = z * LUT_SUN * LUT_VIEW + y0 * LUT_VIEW + x0
	var a: Vector3 = lut[o].lerp(lut[o + 1], x - float(x0))
	var b: Vector3 = lut[o + LUT_VIEW].lerp(lut[o + LUT_VIEW + 1], x - float(x0))
	return a.lerp(b, y - float(y0))

func _advance_clock(delta: float) -> void:
	if _clock_mode == ClockMode.AUTO or _clock_mode == ClockMode.SERVER:
		# Small differences close gently, large ones glide over about 3 seconds.
		_game_days = Clock.utc_game_days(_now())
		var target: float = fposmod(_game_days, 1.0)
		if _clock_mode == ClockMode.SERVER:
			target = fposmod(_server_phase + (_now() - _server_unix) / _server_day, 1.0)
		var gap: float = wrapf(target - _phase, -0.5, 0.5)
		_phase = target if absf(gap) < 0.0001 else fposmod(_phase + gap * (1.0 - exp(-2.2 * delta)), 1.0)
		return
	if _clock_mode == ClockMode.MANUAL:
		var step: float = delta * _speed / _day_length
		_phase = fposmod(_phase + step, 1.0)
		_game_days += step
	if absf(_slew) > 0.00001:
		var move: float = _slew * (1.0 - exp(-2.2 * delta))
		if absf(_slew) < 0.0002:
			move = _slew
		_phase = fposmod(_phase + move, 1.0)
		_slew -= move

func _sync_auto_clock() -> void:
	_game_days = Clock.utc_game_days(_now())
	_phase = fposmod(_game_days, 1.0)

func _needs_epoch(s: RefCounted) -> bool:
	if _frame - _epoch_frame < 9:
		return false
	var sun_dir: Vector3 = s.get("sun_dir") as Vector3
	if _epoch_frame < 0 or rad_to_deg(sun_dir.angle_to(_epoch_sun)) >= 0.35:
		return true
	if absf(float(s.get("coverage")) - _epoch_cov) >= 0.04 or (_mood(s) - _epoch_mood).length() >= 0.05 or (_omen(s) - _epoch_omen).length() >= 0.06:
		return true
	return _epoch_age > 4.0 and _w_time < _w_span

## The only place that touches values which make the engine re-render the ambient cubemap.
func _write_epoch(s: RefCounted) -> void:
	_epoch_frame = _frame
	_epoch_age = 0.0
	_epoch_sun = s.get("sun_dir") as Vector3
	_epoch_cov = float(s.get("coverage"))
	_epoch_mood = _mood(s)
	_epoch_omen = _omen(s)
	_apply_fog_range()
	_epoch = fposmod(_epoch + 1.0, 1024.0)
	radiance_refresh_count += 1
	_mat.set_shader_parameter("radiance_epoch", _epoch)
	var fog: Vector3 = s.get("horizon") as Vector3
	var soft: float = (1.0 - float(s.get("light_share"))) * (1.0 - float(s.get("blood")))
	if _env.volumetric_fog_enabled:
		# White mist would glow in front of a red sky.
		var red: float = maxf(float(s.get("blood")), float(s.get("eclipse")))
		_env.volumetric_fog_density = VOLUMETRIC_DENSITY * (1.0 - 0.8 * red)
		_env.volumetric_fog_albedo = VOLUMETRIC_ALBEDO.lerp(Color(0.95, 0.42, 0.30), red)
	# Armour colours must stay readable, so a red sky lights the world less than a normal one.
	_env.ambient_light_sky_contribution = lerpf(0.72, 0.30, maxf(float(s.get("blood")), float(s.get("eclipse"))))
	_env.fog_light_color = _color(fog.lerp(Vector3.ONE * _luma(fog), soft * 0.5)).linear_to_srgb()

func _mood(s: RefCounted) -> Vector4:
	return Vector4(float(s.get("dark")), float(s.get("ash")), float(s.get("dust")), float(s.get("fog_scale")))

func _omen(s: RefCounted) -> Vector4:
	return Vector4(float(s.get("blood")), float(s.get("eclipse")), float(s.get("gap")), float(s.get("aurora")))

func _update_weather(s: RefCounted, delta: float) -> void:
	if _weather == null:
		return
	_probe.call("set_active", true)
	var open: float = float(_probe.get("exposure"))
	var rain: float = float(s.get("rain"))
	var snow: float = float(s.get("snow"))
	var wind: float = float(s.get("wind"))

	# One kind at a time. Where two overlap, the amount dips to zero as they swap.
	var amounts: Array[float] = [0.0, rain, snow, float(s.get("dust")), float(s.get("ash"))]
	var kind: int = 0
	var second: float = 0.0
	for i: int in range(1, amounts.size()):
		if amounts[i] > amounts[kind]:
			second = amounts[kind]
			kind = i
		else:
			second = maxf(second, amounts[i])
	_weather.set_precipitation(kind, amounts[kind] - second, Vector2(0.8, 0.6) * wind)

	# The stock rain emitters would double the new rain and ignore roofs.
	if _spawner != null and _stock_gain != 0.0:
		_stock_gain = 0.0
		_spawner.set_stock_rain(0.0)
	if _sky_controller != null:
		_sky_controller.inside_interior = open < 0.25
		_sky_controller.weather_enabled = str(_row[4]) != "crag" or snow > 0.05

	# Ground gets wet or white slowly, and dries slower than that.
	var wet_goal: float = smoothstep(0.02, 0.5, rain)
	var snow_goal: float = snow * 0.85
	if _snap_ground:
		# A map change or an instant switch: the ground already looks the part.
		_wet = wet_goal
		_snow_cover = snow_goal
		_snap_ground = _w_span <= 2.0 and _w_time < _w_span
	_wet = move_toward(_wet, wet_goal, delta / (Presets.WET_SEC if wet_goal > _wet else Presets.DRY_SEC))
	_snow_cover = move_toward(_snow_cover, snow_goal, delta / (Presets.SNOW_SETTLE_SEC if snow_goal > _snow_cover else Presets.SNOW_MELT_SEC))

	_wet_mats.call("update", _wet, delta)
	_update_lightning(float(s.get("strikes")), delta)
	var bed: StringName = AudioScript.choose_bed(rain, snow, float(s.get("dust")), float(s.get("ash")), wind)
	_audio.call("update_ambience", bed, clampf(0.45 + 0.55 * maxf(amounts[kind], wind / 20.0), 0.0, 1.0), open, delta)

func _update_lightning(rate: float, delta: float) -> void:
	var now: float = _now()
	var slot: int = int(floorf(now / Scheduler.STRIKE_SLOT_SEC))
	if slot != _slot:
		_slot = slot
		_pending_strike = Scheduler.strike(_map_seed, slot, rate) if rate > 0.02 else []
	if not _pending_strike.is_empty() and now - float(slot) * Scheduler.STRIKE_SLOT_SEC >= float(_pending_strike[0]):
		trigger_lightning(float(_pending_strike[1]), float(_pending_strike[2]), float(_pending_strike[3]), int(_pending_strike[4]))
		_pending_strike = []
	_strike_age += delta
	_flash = 0.0
	if not _strike.is_empty():
		_flash = Scheduler.flash_level(_strike_age, int(_strike[3]), _reduced_flashes()) * exp(-float(_strike[1]) / 6.0)
		if _strike_age > 1.3:
			_strike = []
	_flash_light.visible = _flash > 0.004
	_flash_light.light_energy = _flash * 1.6

## One strike. Azimuth in radians, distance in kilometres.
func trigger_lightning(azimuth: float, distance_km: float, shape_seed: float, pulses: int = 3) -> void:
	_strike = [azimuth, distance_km, shape_seed, clampi(pulses, 1, 3)]
	_strike_age = 0.0
	var dir: Vector3 = Vector3(sin(azimuth), 0.0, -cos(azimuth))
	_g(&"atm_flash", Vector4(dir.x * distance_km, 0.0, dir.z * distance_km, shape_seed))
	var from: Vector3 = (dir + Vector3.UP * 0.9).normalized()
	_flash_light.look_at_from_position(from * 100.0, Vector3.ZERO, Vector3.UP)
	_audio.call("queue_thunder", distance_km)
	lightning_struck.emit(distance_km)

func _reduced_flashes() -> bool:
	return reduce_flashes or ThemeManager.reduced_motion

## Classic sky and sealed maps keep the stock weather, untouched.
func _release_weather() -> void:
	if _weather == null:
		return
	_weather.release_precipitation()
	_probe.call("set_active", false)
	_wet_mats.call("restore")
	_audio.call("stop_all")
	_strike = []
	_flash = 0.0
	_flash_light.visible = false
	_stock_gain = -1.0
	if _spawner != null:
		_spawner.set_stock_rain(1.0)
	if _sky_controller != null:
		_sky_controller.inside_interior = false
		_sky_controller.weather_enabled = true

func _write_light(s: RefCounted) -> void:
	var energy: float = float(s.get("light_energy"))
	var dir: Vector3 = s.get("light_dir") as Vector3
	_sun.visible = energy > 0.002
	_sun.light_energy = energy
	# Under a closed deck the sun has no sharp mirror image on wet ground.
	_sun.light_specular = _sun_specular * smoothstep(0.25, 0.9, float(s.get("light_share")))
	_sun.light_color = (s.get("light_color") as Color).linear_to_srgb()
	var share: float = float(s.get("light_share"))
	_sun.shadow_opacity = lerpf(0.45, 1.0, share)
	_sun.shadow_blur = lerpf(2.4, 1.0, share)
	# Small steps instead of continuous motion, so shadow edges do not shimmer.
	if dir.angle_to(_light_written) >= deg_to_rad(0.1):
		_light_written = dir
		var up: Vector3 = Vector3.RIGHT if absf(dir.y) > 0.999 else Vector3.UP
		_sun.look_at_from_position(dir * 100.0, Vector3.ZERO, up)

func _write_globals(s: RefCounted) -> void:
	var key: Vector3 = _vec_linear(s.get("light_color") as Color) * float(s.get("light_energy"))
	var share: float = float(s.get("light_share"))
	# Clouds are lit by the unfiltered sun; the ground gets the filtered share.
	var cloud_key: Vector3 = key / maxf(0.2, share)
	var night: float = float(s.get("night"))
	var cam: Vector3 = _camera.global_position if _camera != null else Vector3.ZERO
	var shadow: float = float((Presets.TIERS[_tier] as Dictionary)["shadow"]) * 0.62 * smoothstep(0.98, 0.7, float(s.get("coverage")))
	_g(&"atm_mode", 1.0)
	_g(&"atm_key_dir", s.get("light_dir"))
	_g(&"atm_key_color", cloud_key)
	_g(&"atm_horizon_color", s.get("horizon"))
	_g(&"atm_zenith_color", s.get("zenith"))
	_g(&"atm_cloud", Vector4(float(s.get("coverage")), float(s.get("density")), float(s.get("cirrus")), shadow))
	_g(&"atm_cloud_off", Vector4(_wind_uv.x, _wind_uv.y, cam.x * 0.001 / WEATHER_KM, cam.z * 0.001 / WEATHER_KM))
	_g(&"atm_wind", Vector4(0.8, 0.6, clampf(float(s.get("wind")) / 7.0, 0.3, 2.2), fposmod(_clock, 3600.0)))
	_g(&"atm_bake", Vector4(float(s.get("bake_weight")), 0.42, clampf(float(s.get("rain")), 0.0, 1.0), clampf(float(s.get("light_energy")) / 1.7, 0.0, 1.0)))
	_g(&"atm_wet", Vector4(_wet, Presets.PUDDLES[_tier], _snow_cover, _flash))
	if _probe != null:
		var rect: Vector4 = _probe.get("rect") as Vector4
		_g(&"atm_roof", Vector4(rect.x, rect.y, rect.z * rect.w, snappedf(float(_probe.get("exposure")), 0.01)))
	_g(&"atm_mood", Vector4(float(s.get("dark")), float(s.get("ash")), float(s.get("dust")), clampf((1.0 - float(s.get("fog_scale"))) * 2.0, 0.0, 1.0)))
	_g(&"atm_omen", _omen(s))
	_g(&"atm_sun_dir", s.get("sun_dir"))
	_g(&"atm_moon_dir", s.get("moon_dir"))
	_g(&"atm_star_basis", Clock.star_basis(float(s.get("day_fraction")), _noon))
	_g(&"atm_sky", Vector4(SKY_GAIN, float(s.get("haze")), night, float(_frame % 32) if _use_taa else 0.0))

func _write_classic_globals() -> void:
	_g(&"atm_mode", 0.0)
	_g(&"atm_wet", Vector4.ZERO)
	_g(&"atm_mood", Vector4.ZERO)
	_g(&"atm_omen", Vector4.ZERO)
	_g(&"atm_roof", Vector4(0.0, 0.0, 0.0, 1.0))
	_g(&"atm_cloud", Vector4(0.0, 0.0, 0.0, 0.0))
	_g(&"atm_wind", Vector4(0.8, 0.6, 1.0, 0.0))
	_g(&"atm_bake", Vector4(1.0, 1.0, 0.0, 1.0))

func _g(param: StringName, value: Variant) -> void:
	RenderingServer.global_shader_parameter_set(param, value)

func _apply_mode() -> void:
	if _env == null:
		return
	var on: bool = is_procedural_active()
	_update_vent_level()
	if _sky_controller != null:
		_sky_controller.set_classic_visible(not on)
	if on:
		_env.background_mode = Environment.BG_SKY
		_env.sky = _sky
		_env.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
		_env.ambient_light_color = Color("#b8cce0")
		_env.ambient_light_sky_contribution = 0.72
		_env.fog_enabled = bool(_env_data.get("fog_enabled", true))
		_env.fog_mode = Environment.FOG_MODE_DEPTH
		_env.fog_density = 1.0
		_env.fog_light_energy = 1.0
		_env.fog_sun_scatter = 0.0
		_env.fog_sky_affect = 0.0
		_env.fog_aerial_perspective = 0.5
		_env.fog_depth_curve = 1.4
		_apply_fog_range()
		_sun.physics_interpolation_mode = Node.PHYSICS_INTERPOLATION_MODE_OFF
		_sun.sky_mode = DirectionalLight3D.SKY_MODE_LIGHT_ONLY
		_sun.light_angular_distance = 0.5 if _tier >= 3 else 0.0
		_light_written = Vector3.ZERO
		_epoch_frame = -1000
		_apply_volumetric(_smart)
	else:
		_release_weather()
		_env.sky = _classic_sky
		for k: String in _classic_env:
			_env.set(k, _classic_env[k])
		for k: String in _classic_light:
			_sun.set(k, _classic_light[k])
		_sun.visible = true
		_write_classic_globals()
		if _legacy_sync.is_valid():
			_legacy_sync.call()
		if _sky_controller != null:
			_sky_controller.apply_backdrop_mask(_env, int(_env_data.get("r3x_ex_flags", 0)))

## Fog always closes before the camera far plane, so terrain is never cut off in view.
func _apply_fog_range() -> void:
	var near: float = _w_now[Presets.W.FOG]
	var f_end: float = minf(float(_env_data.get("fog_end_m", 1000.0)), _camera_far * 0.96) * near
	_env.fog_depth_end = f_end
	_env.fog_depth_begin = minf(maxf(0.0, float(_env_data.get("fog_start_m", 0.0))) * near, f_end * 0.45 * near)

func _apply_volumetric(smart_active: bool) -> void:
	var size: int = int((Presets.TIERS[_tier] as Dictionary)["volumetric"])
	var on: bool = size > 0 and not smart_active
	_env.volumetric_fog_enabled = on
	if on:
		RenderingServer.environment_set_volumetric_fog_volume_size(size, 64)
		_env.volumetric_fog_density = VOLUMETRIC_DENSITY
		_env.volumetric_fog_albedo = VOLUMETRIC_ALBEDO
		_env.volumetric_fog_anisotropy = 0.55
		_env.volumetric_fog_length = 160.0
		_env.volumetric_fog_ambient_inject = 0.25
		_env.volumetric_fog_sky_affect = 0.0

func _load_vents() -> void:
	if _spawner != null and int(_row[0]) != Biomes.SEALED:
		_vents.call("load_map", _spawner.last_entities_meta, Biomes.get_vent_look(str(_row[4])))

## No steam or mist in Classic mode, on sealed maps and in Chip War Smart Mode.
func _update_vent_level() -> void:
	if _vents != null:
		_vents.call("set_level", _tier, is_procedural_active() and not _smart)

func _build_sky() -> void:
	var raw_r: PackedByteArray = _payload("scatter_r")
	var raw_m: PackedByteArray = _payload("scatter_m")
	var raw_n: PackedByteArray = _payload("noise")
	var raw_w: PackedByteArray = _payload("weather")
	if raw_r.is_empty() or raw_m.is_empty() or raw_n.is_empty() or raw_w.is_empty():
		push_error("Atmosphere: lookup data missing in %s, staying on the Classic sky" % DATA_DIR)
		return
	_lut_r = _decode_lut(raw_r)
	_lut_m = _decode_lut(raw_m)
	_mat = ShaderMaterial.new()
	_mat.shader = SkyShader
	_mat.set_shader_parameter("scatter_r", _volume(raw_r, Image.FORMAT_RGBAH, LUT_VIEW, LUT_SUN, LUT_AZ, 8, false))
	_mat.set_shader_parameter("scatter_m", _volume(raw_m, Image.FORMAT_RGBAH, LUT_VIEW, LUT_SUN, LUT_AZ, 8, false))
	_mat.set_shader_parameter("noise_tex", _volume(raw_n, Image.FORMAT_RG8, 64, 64, 64, 2, true))
	var weather: Image = Image.create_from_data(512, 512, true, Image.FORMAT_RG8, raw_w.slice(0, 699050))
	_g(&"atm_weather_tex", ImageTexture.create_from_image(weather))
	_sky = Sky.new()
	_sky.process_mode = Sky.PROCESS_MODE_INCREMENTAL
	_sky.radiance_size = Sky.RADIANCE_SIZE_128
	_sky.sky_material = _mat

func _payload(file: String) -> PackedByteArray:
	var path: String = DATA_DIR + file + ".res"
	if not ResourceLoader.exists(path):
		return PackedByteArray()
	var img: Image = ResourceLoader.load(path, "", ResourceLoader.CACHE_MODE_IGNORE) as Image
	return img.get_data() if img != null else PackedByteArray()

func _volume(raw: PackedByteArray, format: Image.Format, w: int, h: int, d: int, bpp: int, with_mips: bool) -> ImageTexture3D:
	var slices: Array[Image] = []
	var at: int = 0
	var mw: int = w
	var mh: int = h
	var md: int = d
	while true:
		var size: int = mw * mh * bpp
		for z: int in range(md):
			slices.append(Image.create_from_data(mw, mh, false, format, raw.slice(at, at + size)))
			at += size
		if not with_mips or (mw == 1 and mh == 1 and md == 1):
			break
		mw = maxi(1, mw >> 1)
		mh = maxi(1, mh >> 1)
		md = maxi(1, md >> 1)
	var tex: ImageTexture3D = ImageTexture3D.new()
	tex.create(format, w, h, d, with_mips, slices)
	return tex

func _decode_lut(raw: PackedByteArray) -> PackedVector3Array:
	var out: PackedVector3Array = PackedVector3Array()
	var n: int = LUT_VIEW * LUT_SUN * LUT_AZ
	out.resize(n)
	for i: int in range(n):
		out[i] = Vector3(raw.decode_half(i * 8), raw.decode_half(i * 8 + 2), raw.decode_half(i * 8 + 4))
	return out

## Always read a state through here: without the `as`, a key held in a
## variable gives an array of zeros in Godot 4.8.
func _state_values(id: StringName) -> PackedFloat32Array:
	return (Presets.STATES[id] as PackedFloat32Array).duplicate()

static func _radiance_enum(size: int) -> Sky.RadianceSize:
	match size:
		64:
			return Sky.RADIANCE_SIZE_64
		256:
			return Sky.RADIANCE_SIZE_256
		_:
			return Sky.RADIANCE_SIZE_128

static func _luma(v: Vector3) -> float:
	return v.dot(Vector3(0.2126, 0.7152, 0.0722))

static func _vec(c: Color) -> Vector3:
	return _vec_linear(c.srgb_to_linear())

static func _vec_linear(c: Color) -> Vector3:
	return Vector3(c.r, c.g, c.b)

static func _color(v: Vector3) -> Color:
	return Color(v.x, v.y, v.z)
