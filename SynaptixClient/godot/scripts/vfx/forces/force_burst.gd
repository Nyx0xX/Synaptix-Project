extends Node3D
## One pooled slot per cast. Three independent clocks let attack and hit overlap.
signal finished
signal shake(strength: float, seconds: float)

const FIELD: Texture2D = preload("res://assets/custom_4k/vfx/forces/plasma.res")
const LIMITS: Array[int] = [0, 24, 60, 150, 400]
const CAST: int = 0
const ATTACK: int = 1
const HIT: int = 2
const GROUND: int = 0
const FLARE: int = 1
const SPARK: int = 2
const HELIX: int = 3
const BOLT: int = 4
const FORK: int = 5
const ROOT: int = 6
const CROWN: int = 7
const WAKE: int = 8
const ROCK: int = 9
const CLOUD: int = 10
const JET: int = 11
const LINK: int = 12
const SHARD: int = 13
const IMPACT: int = 14
const CANOPY: int = 15
const MOTES: int = 16
const ASH: int = 17
const CORONA: int = 18
const BLAST: int = 19
const SMOKE: int = 20
const EJECTA: int = 21
const PRESSURE: int = 22
const STREAMER: int = 23
const ANVIL: int = 24
const SPLINTER: int = 25

var _fire: bool = false
var _program: Shader
var _tier: int
var _crowd: bool
var _quiet: bool
var _sparks: int
var _cap: int
var _warm: int = 0
var _active: bool = false
var _units: Array[MultiMeshInstance3D] = []
var _age: Array[float] = [-1.0, -1.0, -1.0]
var _length: Array[float] = [0.92, 1.6, 1.06]
var _state: Array[Vector4] = [Vector4.ZERO, Vector4.ZERO, Vector4.ZERO]
var _slope: Vector3 = Vector3.UP
var _air: bool = false
var _mat: ShaderMaterial = null
## Meshes of every slot, by force, level, sparks and phase.
static var _meshes: Dictionary = {}

# Scratch arrays are only populated during setup.
var _points: PackedVector3Array
var _coords: PackedVector2Array
var _meta: PackedVector2Array
var _indices: PackedInt32Array

func _strip(kind: int, count: int, segments: int = 1, offset: int = 0) -> void:
	for n: int in range(count):
		var base: int = _points.size()
		for j: int in range(segments + 1):
			var t: float = float(j) / float(segments)
			for side: int in range(2):
				_points.append(Vector3(float(side) * 2.0 - 1.0, t, 0.0))
				_coords.append(Vector2(float(side), t))
				_meta.append(Vector2(float(kind), float(n + offset)))
			if j < segments:
				var a: int = base + j * 2
				_indices.append_array(PackedInt32Array([a, a+1, a+2, a+1, a+3, a+2]))

## The ground picture as a fine sheet, so it can follow uneven ground. Cells outside the circle are left out.
func _sheet(cells: int) -> void:
	var first: int = _points.size()
	for j: int in range(cells + 1):
		for i: int in range(cells + 1):
			var at: Vector2 = Vector2(i, j) / float(cells)
			_points.append(Vector3(at.x * 2.0 - 1.0, at.y, 0.0))
			_coords.append(at)
			_meta.append(Vector2(GROUND, 0))
	for j: int in range(cells):
		for i: int in range(cells):
			var near: Vector2 = ((Vector2(i, j) + Vector2(0.5, 0.5)) / float(cells) * 2.0 - Vector2.ONE).abs() - Vector2.ONE / float(cells)
			if near.max(Vector2.ZERO).length() < 1.0:
				var a: int = first + j * (cells + 1) + i
				var b: int = a + cells + 1
				_indices.append_array(PackedInt32Array([a, a + 1, b, a + 1, b + 1, b]))

func _mesh(part: int) -> ArrayMesh:
	_points = PackedVector3Array()
	_coords = PackedVector2Array()
	_meta = PackedVector2Array()
	_indices = PackedInt32Array()
	if part == CAST:
		_sheet(8 if _crowd else 16)
		_strip(HELIX, 1 if _crowd else 2 + _tier, 24)
		if not _crowd:
			_strip(MOTES, 3 + _tier)
		_strip(FLARE, 1)
		_strip(SPARK, _sparks / 3)
	elif part == HIT:
		if not _crowd:
			if _fire:
				_strip(CLOUD, 1 + _tier, 1, 20)
			else:
				_strip(LINK, 1, 42)
				_strip(HELIX, 2 + _tier, 22)
		_strip(FLARE, 1)
		if not _crowd:
			_strip(JET, 3 + _tier)
	else:
		_sheet(8 if _crowd else 24)
		_attack_mesh()
		_strip(FLARE, 1)
		_strip(SPARK, _sparks - _sparks / 3)
	var arr: Array = []
	arr.resize(Mesh.ARRAY_MAX)
	arr[Mesh.ARRAY_VERTEX] = _points
	arr[Mesh.ARRAY_TEX_UV] = _coords
	arr[Mesh.ARRAY_TEX_UV2] = _meta
	arr[Mesh.ARRAY_INDEX] = _indices
	var mesh: ArrayMesh = ArrayMesh.new()
	mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arr)
	_points.clear()
	_coords.clear()
	_meta.clear()
	_indices.clear()
	return mesh

func _attack_mesh() -> void:
	pass

func setup(limits: Dictionary) -> void:
	stop()
	physics_interpolation_mode = Node.PHYSICS_INTERPOLATION_MODE_OFF
	_crowd = bool(limits.get("crowd", false))
	_quiet = bool(limits.get("reduced_flashing", false))
	var war: bool = bool(limits.get("war", false))
	var inferred: int = LIMITS.find(int(limits.get("sparks", 60)) * (4 if war else 1))
	_tier = clampi(int(limits.get("vfx_tier", inferred if inferred >= 0 else 2)), 0, 4)
	var budget: int = LIMITS[_tier] / (4 if war else 1)
	_sparks = 0 if _crowd else clampi(int(limits.get("sparks", budget)), 0, budget)
	if war:
		_tier = mini(_tier, 2)
	if _crowd:
		_tier = 0
	_cap = maxi(1, int(limits.get("max_targets", 32)))
	if _mat == null:
		_mat = ShaderMaterial.new()
	var mat: ShaderMaterial = _mat
	mat.shader = _program
	mat.set_shader_parameter(&"field", FIELD)
	mat.set_shader_parameter(&"quality", float(_tier))
	mat.set_shader_parameter(&"crowd", _crowd)
	mat.set_shader_parameter(&"calm", _quiet)
	mat.set_shader_parameter(&"gain", clampf(float(limits.get("brightness", 1.0)), 0.0, 1.0))
	for i: int in range(3):
		if _units.size() == i:
			var unit: MultiMeshInstance3D = MultiMeshInstance3D.new()
			add_child(unit)
			unit.top_level = true
			unit.physics_interpolation_mode = Node.PHYSICS_INTERPOLATION_MODE_OFF
			unit.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
			unit.gi_mode = GeometryInstance3D.GI_MODE_DISABLED
			_units.append(unit)
		var mm: MultiMesh = MultiMesh.new()
		mm.transform_format = MultiMesh.TRANSFORM_3D
		mm.use_custom_data = true
		var key: String = "%s/%d/%s/%d/%d" % [_fire, _tier, _crowd, _sparks, i]
		if not _meshes.has(key):
			_meshes[key] = _mesh(i)
		mm.mesh = _meshes[key] as ArrayMesh
		mm.instance_count = _cap if i == HIT else 1
		mm.visible_instance_count = 1
		mm.set_instance_transform(0, Transform3D.IDENTITY)
		var u: MultiMeshInstance3D = _units[i]
		u.multimesh = mm
		u.material_override = mat
		u.custom_aabb = AABB(Vector3(-16, -7, -16), Vector3(32, 32, 32))
		u.set_instance_shader_parameter(&"phase", float(i))
		u.set_instance_shader_parameter(&"clock", Vector4(0.3, 2.0, 0.0, 0.0))
		u.visible = false
	_warm = 3 if bool(limits.get("warm", true)) else 0
	set_process(_warm > 0)

## Per cast: brightness of the caster's group and the reduced flashing switch.
func set_look(brightness: float, quiet: bool) -> void:
	_quiet = quiet
	_mat.set_shader_parameter(&"calm", quiet)
	_mat.set_shader_parameter(&"gain", clampf(brightness, 0.0, 1.0))

## Optional caller-supplied terrain plane. Air impacts keep the burst and lose the stain.
func set_surface(normal: Vector3, airborne: bool = false) -> void:
	_slope = normal.normalized() if normal.y > 0.2 else Vector3.UP
	_air = airborne

## Real ground around the point of the cast or the attack: 9 x 9 heights above the plane of set_surface().
func set_bumps(step: StringName, heights: PackedFloat32Array) -> void:
	if step != &"hit":
		_mat.set_shader_parameter(&"bumps_cast" if step == &"cast" else &"bumps_attack", heights)

func play(step: StringName, level: int, from_pos: Vector3, to_pos: Vector3, targets: Array[Vector3], effect_seed: int) -> void:
	var part: int = -1
	match step:
		&"cast": part = CAST
		&"attack": part = ATTACK
		&"hit": part = HIT
		_: return
	if _units.is_empty():
		return
	if _warm > 0:
		_hide_warm()
	var rank: int = 2 if level >= 7 else (1 if level >= 4 else 0)
	if part == ATTACK:
		_length[part] = (2.15 if rank == 2 else 1.35) if _fire else (1.48 if rank == 2 else 1.08)
	if part == ATTACK and rank == 2 and _tier >= 3:
		_length[part] += 0.24 * float(_tier - 2)
	var unit: MultiMeshInstance3D = _units[part]
	var mm: MultiMesh = unit.multimesh
	var origin: Vector3 = from_pos if part == CAST else to_pos
	unit.global_transform = Transform3D(Basis.IDENTITY, origin)
	var count: int = mini(_cap, targets.size()) if part == HIT and not targets.is_empty() else 1
	var bounds: AABB = AABB(Vector3.ZERO, Vector3.ZERO)
	var previous: Vector3 = Vector3.ZERO
	for j: int in range(count):
		var delta: Vector3 = targets[j] - origin if part == HIT and not targets.is_empty() else Vector3.ZERO
		mm.set_instance_transform(j, Transform3D(Basis.IDENTITY, delta))
		var link: Vector3 = previous - delta
		mm.set_instance_custom_data(j, Color(link.x, link.y, link.z, float(j)))
		bounds = bounds.expand(delta)
		previous = delta
	if part == HIT:
		unit.custom_aabb = bounds.grow(4.0)
	mm.visible_instance_count = count
	unit.set_instance_shader_parameter(&"plane", Vector4(_slope.x, _slope.y, _slope.z, 1.0 if _air else 0.0))
	_state[part] = Vector4(0.0, float(rank), float(effect_seed & 65535) / 65536.0, 1.0)
	unit.set_instance_shader_parameter(&"clock", _state[part])
	unit.visible = true
	_active = true
	_age[part] = 0.0
	set_process(true)
	if part == ATTACK and not _quiet and not _crowd and not _fire and rank == 2:
		shake.emit(3.0, 1.8)

func _hide_warm() -> void:
	_warm = 0
	for u: MultiMeshInstance3D in _units:
		u.visible = false

func _process(delta: float) -> void:
	if _warm > 0:
		var cam: Camera3D = get_viewport().get_camera_3d()
		if cam == null:
			return
		for u: MultiMeshInstance3D in _units:
			u.global_position = cam.global_position - cam.global_basis.z * 8.0
			u.visible = true
		_warm -= 1
		if _warm == 0:
			_hide_warm()
			set_process(false)
		return
	advance(delta)

func advance(delta: float) -> void:
	if not _active:
		return
	var running: bool = false
	for i: int in range(3):
		var t: float = _age[i]
		if t < 0.0:
			continue
		var end: float = t + maxf(0.0, delta)
		if i == ATTACK and not _quiet and not _crowd:
			_quakes(int(_state[i].y), t, end)
		if end >= _length[i]:
			_age[i] = -1.0
			_units[i].visible = false
			continue
		_age[i] = end
		_state[i].x = end
		_units[i].set_instance_shader_parameter(&"clock", _state[i])
		running = true
	if not running:
		stop()

func _quakes(_rank: int, _start: float, _end: float) -> void:
	pass

func stop() -> void:
	_hide_warm()
	set_process(false)
	for i: int in range(3):
		_age[i] = -1.0
	if _active:
		_active = false
		finished.emit()
