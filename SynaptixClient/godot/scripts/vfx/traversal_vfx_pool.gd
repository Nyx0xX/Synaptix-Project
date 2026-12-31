class_name TraversalVfxPool
extends Node3D
## Legacy procedural preview only. Not converted RF assets or validated bindings.
## - Completely decoupled from `CombatVfxPool` (`skill_aura.glb` is NEVER used for jump/land/parkour).
## - Pre-allocates three dedicated GPU-driven pools at startup (`0` runtime `new()` / `queue_free()`):
##   1. Pure White / Cool-Silver Wind-Pressure Air-Burst Rings (`rf_air_burst_ring.gdshader`, `14` slots)
##   2. Surface-Tinted Billowing Dust/Smoke Puffs & Water Foam Splash Columns (`rf_dust_puff.gdshader`, `72` slots)
##   3. Concentric Multi-Crest Water Wading & Splash Ripples (`rf_water_ripple.gdshader`, `20` slots)

const AirBurstShader: Shader = preload("res://shaders/rf_air_burst_ring.gdshader")
const DustPuffShader: Shader = preload("res://shaders/rf_dust_puff.gdshader")
const WaterRippleShader: Shader = preload("res://shaders/rf_water_ripple.gdshader")

const AIR_RING_POOL_SIZE: int = 14
const PUFF_POOL_SIZE: int = 72
const WATER_RIPPLE_POOL_SIZE: int = 20

const SURFACE_DUST_COLORS: Dictionary = {
	"DRY_EARTH": Color(0.769, 0.714, 0.616, 0.62), # `#c4b69d` warm earth tan
	"GRASS": Color(0.655, 0.675, 0.545, 0.56),     # earthy olive-tan
	"STONE": Color(0.784, 0.800, 0.824, 0.54),     # `#c8ccd2` ash-gray stone dust
	"METAL": Color(0.725, 0.765, 0.805, 0.44),     # subtle cool metallic dust
	"WATER": Color(0.930, 0.980, 1.000, 0.80),     # white-aqua foam splash droplets
	"LAVA": Color(1.000, 0.420, 0.120, 0.86),      # glowing volcanic magma ember sparks
}

# Quantitative diagnostic counters for headless SceneTree QA verification
## For the scene recorder: every visible effect, as method and arguments.
signal taped(method: StringName, args: Array)

var air_burst_emit_count: int = 0
var dust_emit_count: int = 0
var water_ripple_emit_count: int = 0
var water_splash_emit_count: int = 0
var ledge_slip_dust_emit_count: int = 0
var last_event_kind: String = ""
var last_surface_type: String = "DRY_EARTH"

var _rng: RandomNumberGenerator = RandomNumberGenerator.new()

# 1. White Air-Burst Ring Pool
var _air_nodes: Array[MeshInstance3D] = []
var _air_mats: Array[ShaderMaterial] = []
var _air_age: PackedFloat32Array = PackedFloat32Array()
var _air_dur: PackedFloat32Array = PackedFloat32Array()
var _air_base_scale: PackedFloat32Array = PackedFloat32Array()
var _air_cursor: int = 0

# 2. Billowing Dust / Smoke / Splash Puff Pool
var _puff_nodes: Array[MeshInstance3D] = []
var _puff_mats: Array[ShaderMaterial] = []
var _puff_age: PackedFloat32Array = PackedFloat32Array()
var _puff_dur: PackedFloat32Array = PackedFloat32Array()
var _puff_vel: Array[Vector3] = []
var _puff_grav: PackedFloat32Array = PackedFloat32Array()
var _puff_start_scale: PackedFloat32Array = PackedFloat32Array()
var _puff_end_scale: PackedFloat32Array = PackedFloat32Array()
var _puff_cursor: int = 0

# 3. Concentric Water Ripple Pool
var _ripple_nodes: Array[MeshInstance3D] = []
var _ripple_mats: Array[ShaderMaterial] = []
var _ripple_age: PackedFloat32Array = PackedFloat32Array()
var _ripple_dur: PackedFloat32Array = PackedFloat32Array()
var _ripple_base_scale: PackedFloat32Array = PackedFloat32Array()
var _ripple_cursor: int = 0
var _map_loader_ref: Node = null

func _ready() -> void:
	_rng.seed = 0x7A41506
	physics_interpolation_mode = Node.PHYSICS_INTERPOLATION_MODE_OFF
	_init_ripple_pool()
	if CombatVfxPool.legacy_preview_enabled():
		_init_legacy_pools()

func get_pool_stats() -> Dictionary:
	return {
		"procedural_traversal_preview": not _air_nodes.is_empty(),
		"air_ring_pool_size": _air_nodes.size(),
		"dust_puff_pool_size": _puff_nodes.size(),
		"water_ripple_pool_size": _ripple_nodes.size(),
		"air_burst_emit_count": air_burst_emit_count,
		"dust_emit_count": dust_emit_count,
		"water_ripple_emit_count": water_ripple_emit_count,
		"water_splash_emit_count": water_splash_emit_count,
		"ledge_slip_dust_emit_count": ledge_slip_dust_emit_count,
		"last_event_kind": last_event_kind,
		"last_surface_type": last_surface_type,
	}

func get_active_visible_counts() -> Dictionary:
	var air_v: int = 0
	for n: MeshInstance3D in _air_nodes:
		if n.visible:
			air_v += 1
	var puff_v: int = 0
	for n: MeshInstance3D in _puff_nodes:
		if n.visible:
			puff_v += 1
	var rip_v: int = 0
	for n: MeshInstance3D in _ripple_nodes:
		if n.visible:
			rip_v += 1
	return {
		"active_air_rings": air_v,
		"active_puffs": puff_v,
		"active_water_ripples": rip_v,
	}

func _init_legacy_pools() -> void:
	var shared_plane: PlaneMesh = PlaneMesh.new()
	shared_plane.size = Vector2(2.0, 2.0)

	_air_age.resize(AIR_RING_POOL_SIZE)
	_air_dur.resize(AIR_RING_POOL_SIZE)
	_air_base_scale.resize(AIR_RING_POOL_SIZE)
	for i: int in range(AIR_RING_POOL_SIZE):
		var mi: MeshInstance3D = MeshInstance3D.new()
		mi.name = "PooledAirBurst_%02d" % i
		mi.mesh = shared_plane
		mi.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		mi.gi_mode = GeometryInstance3D.GI_MODE_DISABLED
		mi.physics_interpolation_mode = Node.PHYSICS_INTERPOLATION_MODE_OFF
		var smat: ShaderMaterial = ShaderMaterial.new()
		smat.shader = AirBurstShader
		smat.set_shader_parameter("ring_color", Color(0.95, 0.98, 1.0, 0.74))
		smat.set_shader_parameter("progress", 0.0)
		mi.material_override = smat
		mi.visible = false
		add_child(mi)
		_air_nodes.append(mi)
		_air_mats.append(smat)
		_air_age[i] = -1.0
		_air_dur[i] = 0.40
		_air_base_scale[i] = 1.0

	var shared_quad: QuadMesh = QuadMesh.new()
	shared_quad.size = Vector2(1.0, 1.0)

	_puff_age.resize(PUFF_POOL_SIZE)
	_puff_dur.resize(PUFF_POOL_SIZE)
	_puff_grav.resize(PUFF_POOL_SIZE)
	_puff_start_scale.resize(PUFF_POOL_SIZE)
	_puff_end_scale.resize(PUFF_POOL_SIZE)
	_puff_vel.resize(PUFF_POOL_SIZE)
	for i: int in range(PUFF_POOL_SIZE):
		var mi: MeshInstance3D = MeshInstance3D.new()
		mi.name = "PooledDustPuff_%02d" % i
		mi.mesh = shared_quad
		mi.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		mi.gi_mode = GeometryInstance3D.GI_MODE_DISABLED
		mi.physics_interpolation_mode = Node.PHYSICS_INTERPOLATION_MODE_OFF
		var smat: ShaderMaterial = ShaderMaterial.new()
		smat.shader = DustPuffShader
		smat.set_shader_parameter("puff_color", SURFACE_DUST_COLORS["DRY_EARTH"])
		smat.set_shader_parameter("progress", 0.0)
		smat.set_shader_parameter("seed_phase", float(i) * 0.73)
		mi.material_override = smat
		mi.visible = false
		add_child(mi)
		_puff_nodes.append(mi)
		_puff_mats.append(smat)
		_puff_age[i] = -1.0
		_puff_dur[i] = 0.65
		_puff_grav[i] = 0.0
		_puff_start_scale[i] = 0.35
		_puff_end_scale[i] = 1.15
		_puff_vel[i] = Vector3.ZERO

func _init_ripple_pool() -> void:
	var ripple_plane: PlaneMesh = PlaneMesh.new()
	ripple_plane.size = Vector2(2.0, 2.0)
	_ripple_age.resize(WATER_RIPPLE_POOL_SIZE)
	_ripple_dur.resize(WATER_RIPPLE_POOL_SIZE)
	_ripple_base_scale.resize(WATER_RIPPLE_POOL_SIZE)
	for i: int in range(WATER_RIPPLE_POOL_SIZE):
		var mi: MeshInstance3D = MeshInstance3D.new()
		mi.name = "PooledWaterRipple_%02d" % i
		mi.mesh = ripple_plane
		mi.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		mi.gi_mode = GeometryInstance3D.GI_MODE_DISABLED
		mi.physics_interpolation_mode = Node.PHYSICS_INTERPOLATION_MODE_OFF
		var smat: ShaderMaterial = ShaderMaterial.new()
		smat.shader = WaterRippleShader
		smat.set_shader_parameter("ripple_color", Color(0.84, 0.96, 1.0, 0.78))
		smat.set_shader_parameter("progress", 0.0)
		mi.material_override = smat
		mi.visible = false
		add_child(mi)
		_ripple_nodes.append(mi)
		_ripple_mats.append(smat)
		_ripple_age[i] = -1.0
		_ripple_dur[i] = 0.85
		_ripple_base_scale[i] = 1.0

func resolve_surface_color(surface_type: String) -> Color:
	var key: String = surface_type.to_upper()
	if SURFACE_DUST_COLORS.has(key):
		return SURFACE_DUST_COLORS[key] as Color
	return SURFACE_DUST_COLORS["DRY_EARTH"] as Color

## Unified event entry point called by `PlayerMotor` & `SurfaceDetector`.
func emit_event(
	event_kind: String,
	world_pos: Vector3,
	surface_type: String = "DRY_EARTH",
	scale_mult: float = 1.0,
	extra_dir: Vector3 = Vector3.FORWARD
) -> void:
	taped.emit(&"emit_event", [event_kind, world_pos, surface_type, scale_mult, extra_dir])
	var surf: String = surface_type.to_upper()
	var is_water: bool = (surf == "WATER")
	var is_lava: bool = (surf == "LAVA")
	last_event_kind = event_kind
	last_surface_type = surf
	if _air_nodes.is_empty() and not (is_water or is_lava):
		return

	match event_kind:
		"jump_takeoff", "dust":
			if is_water:
				spawn_water_splash_column(world_pos, 0.78 * scale_mult)
				spawn_air_burst(world_pos + Vector3(0.0, 0.08, 0.0), 0.78 * scale_mult, false)
			elif is_lava:
				spawn_water_ripple(world_pos, 0.90 * scale_mult, Color(1.0, 0.42, 0.10, 0.86))
				spawn_dust_cluster(world_pos, "LAVA", 6, 0.42, 0.95, 0.34 * scale_mult, 0.58)
			else:
				spawn_air_burst(world_pos + Vector3(0.0, 0.08, 0.0), 0.85 * scale_mult, false)
				spawn_dust_cluster(world_pos, surf, 5, 0.36, 0.75, 0.38 * scale_mult, 0.52)
		"double_jump":
			# Crisp pure-white mid-air wind pressure burst (double concentric ring, zero green, zero blade trail)
			spawn_air_burst(world_pos + Vector3(0.0, 0.05, 0.0), 1.15 * scale_mult, true)
		"soft_land":
			if is_water:
				spawn_water_ripple(world_pos, 1.05 * scale_mult)
				spawn_water_droplets(world_pos, 4, 0.65)
			elif is_lava:
				spawn_water_ripple(world_pos, 1.05 * scale_mult, Color(1.0, 0.40, 0.08, 0.88))
				spawn_dust_cluster(world_pos, "LAVA", 6, 0.45, 0.85, 0.38 * scale_mult, 0.62)
			else:
				spawn_dust_cluster(world_pos, surf, 6, 0.42, 0.65, 0.42 * scale_mult, 0.58)
		"heavy_land", "land_roll":
			if is_water:
				spawn_water_splash_column(world_pos, 1.15 * scale_mult)
			elif is_lava:
				spawn_water_ripple(world_pos, 1.25 * scale_mult, Color(1.0, 0.38, 0.08, 0.90))
				spawn_dust_cluster(world_pos, "LAVA", 10, 0.68, 1.20, 0.52 * scale_mult, 0.75)
			else:
				spawn_air_burst(world_pos + Vector3(0.0, 0.07, 0.0), 1.12 * scale_mult, false)
				spawn_dust_cluster(world_pos, surf, 10, 0.68, 1.15, 0.64 * scale_mult, 0.82)
		"hero_land":
			if is_water:
				spawn_water_splash_column(world_pos, 1.60 * scale_mult)
				spawn_air_burst(world_pos + Vector3(0.0, 0.10, 0.0), 1.85 * scale_mult, true)
			elif is_lava:
				spawn_water_ripple(world_pos, 1.65 * scale_mult, Color(1.0, 0.36, 0.06, 0.92))
				spawn_dust_cluster(world_pos, "LAVA", 14, 1.05, 1.65, 0.75 * scale_mult, 0.95)
			else:
				spawn_air_burst(world_pos + Vector3(0.0, 0.10, 0.0), 2.10 * scale_mult, true)
				spawn_dust_cluster(world_pos, surf, 14, 1.05, 1.65, 0.88 * scale_mult, 1.05)
		"footstep":
			if is_water:
				spawn_water_ripple(world_pos, 0.72 * scale_mult)
				spawn_water_droplets(world_pos, 2, 0.45)
			elif is_lava:
				spawn_water_ripple(world_pos, 0.78 * scale_mult, Color(1.0, 0.42, 0.10, 0.84))
				spawn_dust_cluster(world_pos, "LAVA", 3, 0.24, 0.55, 0.26 * scale_mult, 0.48)
			elif surf == "DRY_EARTH" and scale_mult >= 0.95:
				spawn_dust_cluster(world_pos, surf, 2, 0.18, 0.40, 0.24, 0.38)
		"skid", "dodge_roll", "vault":
			if is_water:
				spawn_water_ripple(world_pos, 0.96 * scale_mult)
				spawn_water_droplets(world_pos, 5, 0.75)
			elif is_lava:
				spawn_water_ripple(world_pos, 0.96 * scale_mult, Color(1.0, 0.40, 0.08, 0.86))
				spawn_dust_cluster(world_pos, "LAVA", 5, 0.44, 0.85, 0.38 * scale_mult, 0.56)
			else:
				spawn_dust_cluster(world_pos, surf, 6, 0.44, 0.82, 0.46 * scale_mult, 0.62, -extra_dir * 0.8)
		"ledge_slip":
			spawn_ledge_slip_dust(world_pos, extra_dir, surf)

func spawn_air_burst(world_pos: Vector3, scale_mult: float = 1.0, double_ring: bool = false) -> void:
	if _air_nodes.is_empty():
		return
	_spawn_single_air_ring(world_pos, scale_mult, 0.38, 0.0)
	if double_ring:
		_spawn_single_air_ring(world_pos + Vector3(0.0, -0.14, 0.0), scale_mult * 0.72, 0.46, 0.16)
	air_burst_emit_count += 1

func _spawn_single_air_ring(world_pos: Vector3, scale_mult: float, duration_s: float, tilt_jitter: float) -> void:
	if _air_nodes.is_empty():
		return
	var slot: int = _air_cursor
	_air_cursor = (_air_cursor + 1) % _air_nodes.size()

	var mi: MeshInstance3D = _air_nodes[slot]
	var smat: ShaderMaterial = _air_mats[slot]
	mi.position = world_pos
	mi.rotation = Vector3(
		_rng.randf_range(-tilt_jitter, tilt_jitter),
		_rng.randf_range(0.0, TAU),
		_rng.randf_range(-tilt_jitter, tilt_jitter)
	)
	var sc: float = maxf(0.35, scale_mult)
	_air_base_scale[slot] = sc
	_air_dur[slot] = maxf(0.20, duration_s)
	_air_age[slot] = 0.0
	mi.scale = Vector3(sc * 0.55, 1.0, sc * 0.55)
	smat.set_shader_parameter("ring_color", Color(0.95, 0.98, 1.0, 0.74))
	smat.set_shader_parameter("progress", 0.0)
	mi.visible = true

func spawn_dust_cluster(
	world_pos: Vector3,
	surface_type: String,
	count: int,
	radius_m: float,
	outward_speed: float,
	base_size: float,
	duration_s: float,
	bias_vel: Vector3 = Vector3.ZERO
) -> void:
	if _puff_nodes.is_empty():
		return
	var col: Color = resolve_surface_color(surface_type)
	var clamped_n: int = clampi(count, 1, 16)
	for k: int in range(clamped_n):
		var ang: float = (TAU * float(k) / float(clamped_n)) + _rng.randf_range(-0.26, 0.26)
		var dir_xz: Vector3 = Vector3(cos(ang), 0.0, sin(ang))
		var r_off: float = radius_m * _rng.randf_range(0.35, 1.0)
		var spawn_p: Vector3 = world_pos + dir_xz * r_off + Vector3(0.0, _rng.randf_range(0.08, 0.24), 0.0)
		var vel: Vector3 = dir_xz * (outward_speed * _rng.randf_range(0.75, 1.30)) + Vector3(0.0, _rng.randf_range(0.45, 1.15), 0.0) + bias_vel
		var s0: float = base_size * _rng.randf_range(0.75, 1.10)
		var s1: float = s0 * _rng.randf_range(2.1, 2.9)
		_activate_puff(spawn_p, vel, -0.35, s0, s1, duration_s * _rng.randf_range(0.85, 1.15), col)
	dust_emit_count += 1

func spawn_ledge_slip_dust(hand_pos: Vector3, wall_out: Vector3, surface_type: String) -> void:
	if _puff_nodes.is_empty():
		return
	var col: Color = resolve_surface_color("STONE" if surface_type == "WATER" else surface_type)
	col.a *= 0.78
	for _k: int in range(2):
		var jitter: Vector3 = Vector3(_rng.randf_range(-0.22, 0.22), _rng.randf_range(-0.10, 0.10), _rng.randf_range(-0.22, 0.22))
		var vel: Vector3 = wall_out * _rng.randf_range(0.25, 0.55) + Vector3(0.0, _rng.randf_range(-0.65, -0.20), 0.0)
		_activate_puff(hand_pos + jitter, vel, 1.4, 0.20, 0.56, 0.48, col)
	ledge_slip_dust_emit_count += 1

func _resolve_map_loader() -> Node:
	if _map_loader_ref == null or not is_instance_valid(_map_loader_ref):
		if get_tree() != null and get_tree().root != null:
			_map_loader_ref = get_tree().root.find_child("MapLoader", true, false)
	return _map_loader_ref

func _has_realistic_water_shader() -> bool:
	var ml: Node = _resolve_map_loader()
	if ml != null and ml.has_method("has_realistic_water"):
		return bool(ml.call("has_realistic_water"))
	return false

func spawn_water_ripple(world_pos: Vector3, scale_mult: float = 1.0, tint_col: Color = Color(0.92, 0.98, 1.0, 0.86)) -> void:
	var is_lava_mode: bool = (tint_col.r > 0.92 and tint_col.b < 0.30)
	if not is_lava_mode and _has_realistic_water_shader():
		_notify_map_loader_ripple(world_pos)
		water_ripple_emit_count += 1
		return
	if _ripple_nodes.is_empty():
		return
	var slot: int = _ripple_cursor
	_ripple_cursor = (_ripple_cursor + 1) % _ripple_nodes.size()

	var mi: MeshInstance3D = _ripple_nodes[slot]
	var smat: ShaderMaterial = _ripple_mats[slot]
	mi.position = world_pos + Vector3(0.0, 0.04, 0.0)
	mi.rotation = Vector3(0.0, _rng.randf_range(0.0, TAU), 0.0)
	var sc: float = maxf(0.45, scale_mult)
	_ripple_base_scale[slot] = sc
	_ripple_dur[slot] = 0.92
	_ripple_age[slot] = 0.0
	mi.scale = Vector3(sc * 0.50, 1.0, sc * 0.50)
	smat.set_shader_parameter("ripple_color", tint_col)
	smat.set_shader_parameter("is_lava", 1.0 if is_lava_mode else 0.0)
	smat.set_shader_parameter("stretch_factor", _rng.randf_range(1.0, 1.18))
	smat.set_shader_parameter("progress", 0.0)
	mi.visible = true
	water_ripple_emit_count += 1
	if not is_lava_mode:
		_notify_map_loader_ripple(world_pos)

func _notify_map_loader_ripple(world_pos: Vector3) -> void:
	var ml: Node = _resolve_map_loader()
	if ml != null and ml.has_method("push_water_ripple_event"):
		ml.call("push_water_ripple_event", world_pos)

func spawn_water_droplets(world_pos: Vector3, count: int, power: float) -> void:
	var foam_col: Color = SURFACE_DUST_COLORS["WATER"] as Color
	var n_drops: int = clampi(count, 1, 14)
	for k: int in range(n_drops):
		var ang: float = (TAU * float(k) / float(n_drops)) + _rng.randf_range(-0.35, 0.35)
		var dir_xz: Vector3 = Vector3(cos(ang), 0.0, sin(ang))
		var vel: Vector3 = dir_xz * (_rng.randf_range(0.65, 1.65) * power) + Vector3(0.0, _rng.randf_range(1.8, 3.6) * power, 0.0)
		_activate_puff(
			world_pos + dir_xz * 0.16 + Vector3(0.0, 0.12, 0.0),
			vel,
			8.8,
			0.18 * power,
			0.44 * power,
			0.52,
			foam_col
		)

func spawn_water_splash_column(world_pos: Vector3, intensity: float = 1.0) -> void:
	if _ripple_nodes.is_empty():
		return
	spawn_water_ripple(world_pos, 1.15 * intensity)
	spawn_water_ripple(world_pos + Vector3(0.02, 0.005, -0.02), 0.72 * intensity)
	spawn_water_droplets(world_pos, int(roundf(10.0 * clampf(intensity, 0.6, 1.6))), clampf(intensity, 0.65, 1.55))
	water_splash_emit_count += 1

func _activate_puff(
	pos: Vector3,
	vel: Vector3,
	gravity_down: float,
	s_start: float,
	s_end: float,
	dur: float,
	col: Color
) -> void:
	if _puff_nodes.is_empty():
		return
	var slot: int = _puff_cursor
	_puff_cursor = (_puff_cursor + 1) % _puff_nodes.size()

	var mi: MeshInstance3D = _puff_nodes[slot]
	var smat: ShaderMaterial = _puff_mats[slot]
	mi.position = pos
	mi.scale = Vector3.ONE * maxf(0.08, s_start)
	_puff_vel[slot] = vel
	_puff_grav[slot] = gravity_down
	_puff_start_scale[slot] = maxf(0.08, s_start)
	_puff_end_scale[slot] = maxf(s_start, s_end)
	_puff_dur[slot] = maxf(0.20, dur)
	_puff_age[slot] = 0.0
	smat.set_shader_parameter("puff_color", col)
	smat.set_shader_parameter("progress", 0.0)
	mi.visible = true

func _process(delta: float) -> void:
	for i: int in range(_air_nodes.size()):
		var age: float = _air_age[i]
		if age < 0.0:
			continue
		age += delta
		var dur: float = _air_dur[i]
		if age >= dur:
			_air_age[i] = -1.0
			_air_nodes[i].visible = false
		else:
			_air_age[i] = age
			var t: float = clampf(age / dur, 0.0, 1.0)
			var sc: float = _air_base_scale[i] * (0.55 + 1.35 * (1.0 - pow(1.0 - t, 2.2)))
			_air_nodes[i].scale = Vector3(sc, 1.0, sc)
			_air_mats[i].set_shader_parameter("progress", t)

	for i: int in range(_puff_nodes.size()):
		var age: float = _puff_age[i]
		if age < 0.0:
			continue
		age += delta
		var dur: float = _puff_dur[i]
		if age >= dur:
			_puff_age[i] = -1.0
			_puff_nodes[i].visible = false
		else:
			_puff_age[i] = age
			var t: float = clampf(age / dur, 0.0, 1.0)
			var v: Vector3 = _puff_vel[i]
			v.y -= _puff_grav[i] * delta
			v.x *= maxf(0.0, 1.0 - 2.2 * delta)
			v.z *= maxf(0.0, 1.0 - 2.2 * delta)
			_puff_vel[i] = v
			var mi: MeshInstance3D = _puff_nodes[i]
			mi.position += v * delta
			var cur_s: float = lerpf(_puff_start_scale[i], _puff_end_scale[i], 1.0 - (1.0 - t) * (1.0 - t))
			mi.scale = Vector3.ONE * cur_s
			_puff_mats[i].set_shader_parameter("progress", t)

	for i: int in range(_ripple_nodes.size()):
		var age: float = _ripple_age[i]
		if age < 0.0:
			continue
		age += delta
		var dur: float = _ripple_dur[i]
		if age >= dur:
			_ripple_age[i] = -1.0
			_ripple_nodes[i].visible = false
		else:
			_ripple_age[i] = age
			var t: float = clampf(age / dur, 0.0, 1.0)
			var sc: float = _ripple_base_scale[i] * (0.45 + 1.45 * (1.0 - pow(1.0 - t, 1.8)))
			_ripple_nodes[i].scale = Vector3(sc, 1.0, sc)
			_ripple_mats[i].set_shader_parameter("progress", t)
