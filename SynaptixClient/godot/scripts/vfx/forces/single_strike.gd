extends "res://scripts/vfx/forces/force_burst.gd"
## One receiver. All three passes share the installed slot clock and finish signal.
const DRIFT: Texture2D = preload("res://assets/custom_4k/vfx/forces/spindrift.res")
const BEAM: int = 40
const THREAD: int = 41
const GEM: int = 42
const COLLAR: int = 43
const SPLASH: int = 44
const WOUND: int = 45
const VEIL: int = 46
const SIGIL: int = 47
const STREAK: int = 48
const PEARL: int = 49
const POUR: int = 50
const DRIP: int = 51
# Raging Wave, Venom and Wind Blast only.
const COIL: int = 52      # bands around the caster, then around the target
const BEAST: int = 53     # bodies of the water dragons and vipers
const HEAD: int = 54
const FANG: int = 55
const LANCE: int = 56
const EYE: int = 57
const CRESCENT: int = 58
const GEYSER: int = 59
const FOUNTAIN: int = 60
const HYDRA: int = 61     # vipers that rise round the target and bite
const HYDRA_HEAD: int = 62
var _element: int
var _start_point: Vector3
var _goal: Vector3
var _duration: float
var _bend: Vector4

func _mesh(part: int) -> ArrayMesh:
	var cuts: int = 12 if _crowd else 32 + 12 * _tier
	if part == CAST:
		_strip(GEM,1)
		_strip(THREAD,1 if _crowd else 3 + _tier,cuts)
		_strip(SPARK,_sparks / 5)
		if _element!=0: _strip(COIL,1 if _crowd else 3,24)
	elif part == ATTACK:
		if _element==3:
			_strip(EYE,1)
			_strip(LANCE,2 if _crowd else 9,12)
		elif _element!=0:
			_strip(BEAST,2 if _crowd else 7,28 if _crowd else 40)
			_strip(HEAD,2 if _crowd else 7)
			if _element==2: _strip(FANG,4 if _crowd else 12,10)
		_strip(BEAM,1,cuts)
		if not _crowd:
			# Water: fewer thin lines and drops, the dragons and the spout carry the picture.
			_strip(THREAD,2 + _tier if _element==1 else 4 + 2 * _tier,cuts)
			_strip(STREAK,2 + _tier if _element==1 else 3 + 2 * _tier,32 if _element==2 else 12)
			if _element!=2:
				_strip(VEIL,1 + _tier / 2 if _element==1 else 2 + _tier)   # the dragons already fill the water strike
		if _element==0:
			_strip(POUR,3 if _crowd else 7,cuts)
			if not _crowd: _strip(DRIP,14 + 7 * _tier)
			_strip(PEARL,3 if _crowd else 7)
		else:
			_strip(GEM,1)
		_strip(COLLAR,1 if _crowd else 2 + _tier,cuts)
		_strip(SPARK,_sparks - _sparks / 5 - _sparks / 2)
	else:
		if _element==1:
			_strip(GEYSER,1,16)
			_strip(FOUNTAIN,4 if _crowd else 10 + 2 * _tier,10)
		if _element==2:
			_strip(GEYSER,1,16)
			_strip(HYDRA,2 if _crowd else 7,22 if _crowd else 32)
			_strip(HYDRA_HEAD,2 if _crowd else 7)
		if _element==3: _strip(CRESCENT,2 if _crowd else 9,16)
		if _element!=0: _strip(COIL,2 if _crowd else (2 if _element==2 else (7 if _element==1 else 11)),24 if _crowd else 48)
		if not _crowd:
			_sheet(8)
			_strip(WOUND,4 + _tier,16)
			_strip(COLLAR,1 + _tier,cuts)
		_strip(SPLASH,3 if _crowd else (5 + _tier if _element==1 else 7 + 3 * _tier),12)
		_strip(SIGIL,1)
		_strip(SPARK,_sparks / 2)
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
	_cap = 1
	if _mat == null:
		_mat = ShaderMaterial.new()
	var mat: ShaderMaterial = _mat
	mat.shader = _program
	mat.set_shader_parameter(&"drift", DRIFT)
	set_target_size(1.8, 0.36)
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
		mm.use_custom_data = false
		var key: String = "%s/%d/%s/%d/%d" % [_program.resource_path, _tier, _crowd, _sparks, i]
		if not _meshes.has(key):
			_meshes[key] = _mesh(i)
		mm.mesh = _meshes[key] as ArrayMesh
		mm.instance_count = 1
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


## Inputs are feet positions in world metres. Call for every slot checkout.
func set_target_size(height: float = 1.8, radius: float = 0.36) -> void:
	if _mat != null:
		_mat.set_shader_parameter(&"body",Vector2(clampf(height,0.2,16.0),clampf(radius,0.06,5.0)))

## Visual estimate only. Never schedules gameplay damage.
func contact_sec(level: int, distance_m: float) -> float:
	match _element:
		0: return 1.08 if level>=7 else 1.0
		1: return maxf(0.0,distance_m)/(15.0 if level>=7 else 20.0)
		2: return maxf(0.0,distance_m)/20.0
		_: return 0.2

func _place(part: int, point: Vector3, source: Vector3) -> void:
	var unit: MultiMeshInstance3D = _units[part]
	unit.global_transform=Transform3D(Basis.IDENTITY,point)
	unit.set_instance_shader_parameter(&"launch",source-point)
	unit.custom_aabb=AABB(Vector3(-6,-6,-6),Vector3(12,26,12)).expand(source-point+Vector3.UP*1.1).grow(3.0)

## Preserve head continuity for moving projectiles without extending the contact clock.
func update_target(point: Vector3) -> void:
	if _age[ATTACK]>=0.0:
		if (_element==1 or _element==2) and _age[ATTACK]<_duration:
			var progress: float = _age[ATTACK]/_duration
			var offset: Vector3 = Vector3(_bend.x,_bend.y,_bend.z)*(1.0-progress)/maxf(0.00001,1.0-_bend.w)
			offset+=(_goal-point)*progress
			_bend=Vector4(offset.x,offset.y,offset.z,progress)
			_units[ATTACK].set_instance_shader_parameter(&"bend",_bend)
		_place(ATTACK,point,_start_point)
	if _age[HIT]>=0.0:
		_place(HIT,point,_start_point)
	_goal=point

func play(step: StringName, level: int, from_pos: Vector3, to_pos: Vector3, targets: Array[Vector3], effect_seed: int) -> void:
	if _units.is_empty(): return
	var part: int
	match step:
		&"cast": part=CAST
		&"attack": part=ATTACK
		&"hit": part=HIT
		_: return
	if _warm>0: _hide_warm()
	var rank: int = 2 if level>=7 else (1 if level>=4 else 0)
	var point: Vector3 = targets[0] if not targets.is_empty() and part!=CAST else to_pos
	var unit: MultiMeshInstance3D = _units[part]
	if part==ATTACK:
		_start_point=from_pos
		_goal=point
		_duration=contact_sec(level,from_pos.distance_to(point))
		_length[part]=maxf(_duration+(0.39 if _element==0 else 0.85),2.24 if _element==0 and rank==2 else (1.53 if _element==0 else 0.0))
		_bend=Vector4.ZERO
		unit.set_instance_shader_parameter(&"bend",_bend)
		unit.set_instance_shader_parameter(&"arrival",_duration)
	elif part==HIT:
		if _age[ATTACK]<0.: _start_point=from_pos
		if point!=_goal: update_target(point)
		_length[part]=0.76 if _element==0 else 1.5
	else:
		_length[part]=0.69
	_place(part,from_pos if part==CAST else point,from_pos)
	unit.set_instance_shader_parameter(&"plane",Vector4(_slope.x,_slope.y,_slope.z,1.0 if _air else 0.0))
	_state[part]=Vector4(0.,float(rank),float(effect_seed & 65535)/65536.,1.)
	unit.set_instance_shader_parameter(&"clock",_state[part])
	_age[part]=0.
	unit.visible=true
	_active=true
	set_process(true)
	if part==HIT and not _quiet and not _crowd: _impact(rank)

func _impact(_rank: int) -> void:
	pass
