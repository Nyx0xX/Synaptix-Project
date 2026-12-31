extends "res://scripts/vfx/forces/force_burst.gd"
## New geometry uses a distinct mesh namespace. Keep the installed pair untouched.
const PUFF: Texture2D = preload("res://assets/custom_4k/vfx/forces/spindrift.res")
const CRYSTAL: int = 31
const BILLOW: int = 32
const ROLL: int = 33
const RIBBON: int = 34
const COURIER: int = 35
var _ice: bool = false

func _mesh(part: int) -> ArrayMesh:
	if part != HIT:
		_sheet(8 if _crowd else (24 if part == ATTACK else 16))
	if part == ATTACK:
		_attack_mesh()
	else:
		if _ice:
			_prisms(3 if _crowd else (5 + _tier * 2))
		_strip(BILLOW, 1 if _crowd else 2 + _tier - (1 if part == HIT else 0))
		if not _crowd:
			_strip(RIBBON, 2 + _tier, 24)
	if part != HIT and _sparks > 0:
		_strip(SPARK, _sparks / 4 if part == CAST else _sparks - _sparks / 4)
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


# Independent triangle vertices carry barycentrics for sub-pixel crystal edges.
func _facet(a: Vector3, b: Vector3, c: Vector3, id: int) -> void:
	var first: int = _points.size()
	_points.append_array(PackedVector3Array([a,b,c]))
	_coords.append_array(PackedVector2Array([Vector2.ZERO,Vector2.RIGHT,Vector2.DOWN]))
	for i: int in range(3):
		_meta.append(Vector2(CRYSTAL,id))
		_indices.append(first+i)

func _prisms(count: int) -> void:
	for i: int in range(count):
		for face: int in range(5):
			var a: float = TAU * float(face) / 5.0
			var b: float = TAU * float(face+1) / 5.0
			var u: Vector3 = Vector3(cos(a), 0.54 + 0.17 * sin(a), sin(a))
			var v: Vector3 = Vector3(cos(b), 0.54 + 0.17 * sin(b), sin(b))
			var foot: Vector3 = Vector3(u.x * 0.65, -0.1, u.z * 0.65)
			var end: Vector3 = Vector3(v.x * 0.65, -0.1, v.z * 0.65)
			_facet(foot,u,v,i)
			_facet(foot,v,end,i)
			_facet(u,Vector3(0.18,1.0,-0.12),v,i)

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
	mat.set_shader_parameter(&"drift", PUFF)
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
		var key: String = "%s/%d/%s/%d/%d" % [_program.resource_path, _tier, _crowd, _sparks, i]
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
		_length[part] = 1.95 if rank == 2 else 1.62
	var unit: MultiMeshInstance3D = _units[part]
	var mm: MultiMesh = unit.multimesh
	var origin: Vector3 = from_pos if part == CAST or (part == ATTACK and _ice) else to_pos
	unit.global_transform = Transform3D(Basis.IDENTITY, origin)
	var count: int = mini(_cap, targets.size()) if part == HIT and not targets.is_empty() else 1
	var bounds: AABB = AABB(Vector3.ZERO, Vector3.ZERO)
	if part == ATTACK and not _ice:
		unit.set_instance_shader_parameter(&"approach", from_pos - to_pos)
		unit.custom_aabb = bounds.expand(from_pos - to_pos).grow(12.0)
	for j: int in range(count):
		var delta: Vector3 = targets[j] - origin if part == HIT and not targets.is_empty() else Vector3.ZERO
		mm.set_instance_transform(j, Transform3D(Basis.IDENTITY, delta))
		mm.set_instance_custom_data(j, Color(0.0, 0.0, 0.0, float(j)))
		bounds = bounds.expand(delta)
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
	if part == ATTACK and not _quiet and not _crowd and _ice:
		shake.emit(2.0 if rank == 2 else 0.5, 0.2 if rank == 2 else 0.5)
