extends Node3D
## Plays original RF effect ids with a remastered look. Phase 1: archon and council auras, and the two race
## skills of the Support council members. Then forces, one by one: see force_stage.gd.
##
##   play(effect_id, anchor, options) -> handle     stop(handle)
##   options: relation (VfxBudget.Relation), council_type (1..8), position (Vector3, when there is no anchor)
##   Forces: source and position (caster and target point, at foot height), targets (PackedVector3Array), seed, delay in
##   seconds, and cast: the same number for the cast, attack and hit id of one cast. See cast_force() and hit_force().
##   step: "hit" with the attack id, for a force without an original hit effect. size: height and radius of the target.
##
## The effect follows its anchor. Nothing is created while a fight runs: units come from a pool.
## An unknown id plays nothing and is reported once. No other effect is ever shown in its place.

const Budget: GDScript = preload("res://scripts/vfx/vfx_budget.gd")
const Parts: GDScript = preload("res://scripts/vfx/rf_vfx_parts.gd")
const BoardShader: Shader = preload("res://shaders/vfx/rf_vfx_board.gdshader")
const GroundShader: Shader = preload("res://shaders/vfx/rf_vfx_ground.gdshader")
const BeamShader: Shader = preload("res://shaders/vfx/rf_vfx_beam.gdshader")
const SparkShader: Shader = preload("res://shaders/vfx/rf_vfx_spark.gdshader")
const CrowdShader: Shader = preload("res://shaders/vfx/rf_vfx_crowd.gdshader")
const ForceStage: GDScript = preload("res://scripts/vfx/forces/force_stage.gd")
const TELEPORT_M: float = 6.0      # a target that jumps further than this in one frame is not followed
const CrowdRingShader: Shader = preload("res://shaders/vfx/rf_vfx_crowd_ring.gdshader")

## For the scene recorder: every call that changes what is shown.
signal taped(method: StringName, handle: int, args: Array)
## A gentle push for the camera rig.
signal shake(trauma: float)

const APPEAR_SEC: float = 1.2
const VANISH_SEC: float = 0.8
const SWAP_SEC: float = 0.25          # full effect <-> crowd picture
const ASSIGN_EVERY_SEC: float = 0.25
const CROWD_CAP: int = 128            # 9 council members x 3 races, with room to spare
const GROUND_MASK: int = 2
const MAX_AIR_M: float = 25.0          # how far down the floor is looked for

var ok: bool = false
var reduced_flashes: Callable = Callable()   # -> bool, the switch the sky panel already has
var _calm: float = -1.0
var unknown_ids: Dictionary = {}
var _parts: RefCounted = null
var _lim: Dictionary = {}
var _entries: Array[Dictionary] = []
var _handles: Dictionary = {}          # handle -> {entry, part}
var _next_handle: int = 1
var _units: Array[Dictionary] = []
var _lights: Array[OmniLight3D] = []
var _mats: Dictionary = {}
var _crowd: MultiMeshInstance3D = null
var _crowd_ring: MultiMeshInstance3D = null
var _assign_left: float = 0.0
var _ground_mesh: Mesh = null
var _warm: int = 0
var nodes_made: int = 0
var _forces: Node3D = null
var _next_cast: int = 1

func _ready() -> void:
	physics_interpolation_mode = Node.PHYSICS_INTERPOLATION_MODE_OFF
	_parts = Parts.new()
	var shapes: Texture2DArray = load(Parts.DIR + "rf_vfx_shapes.res") as Texture2DArray
	var noise: Texture2D = load(Parts.DIR + "rf_vfx_noise.res") as Texture2D
	var pictures: Texture2DArray = load(Parts.DIR + "rf_vfx_pictures.res") as Texture2DArray
	ok = bool(_parts.call("load_shapes")) and shapes != null and noise != null and pictures != null
	if not ok:
		push_warning("RfEffectPlayer: effect files are missing, remastered effects are off")
		set_process(false)
		return
	for d: Array in [["board", BoardShader], ["ground", GroundShader], ["skill", GroundShader], ["beam", BeamShader], ["spark", SparkShader], ["crowd", CrowdShader], ["crowd_ring", CrowdRingShader]]:
		var m: ShaderMaterial = ShaderMaterial.new()
		m.shader = d[1] as Shader
		m.set_shader_parameter("shapes", shapes)
		m.set_shader_parameter("noise_tex", noise)
		m.set_shader_parameter("pictures", pictures)
		_mats[str(d[0])] = m
	(_mats["skill"] as ShaderMaterial).set_shader_parameter("skill", true)
	(_mats["crowd"] as ShaderMaterial).render_priority = 1
	_build_crowd()
	_forces = ForceStage.new() as Node3D
	add_child(_forces)
	_forces.connect(&"shake", func(trauma: float) -> void: shake.emit(trauma))
	apply_graphics({})

## Called at start and whenever the graphics settings change.
func apply_graphics(eff: Dictionary) -> void:
	if not ok:
		return
	_lim = Budget.call("limits", eff) as Dictionary
	for k: String in _mats:
		var m: ShaderMaterial = _mats[k]
		m.set_shader_parameter("detail", float(_lim["detail"]))
		m.set_shader_parameter("war", 1.0 if bool(_lim["war"]) else 0.0)
	while _units.size() < int(_lim["full"]):
		_units.append(_make_unit())
	while _lights.size() < int(_lim["lights"]):
		var l: OmniLight3D = OmniLight3D.new()
		l.omni_range = 4.5
		l.omni_attenuation = 1.4
		l.visible = false
		add_child(l)
		nodes_made += 1
		_lights.append(l)
	for u: Dictionary in _units:
		u["look"] = ""
	_forces.call("apply", _lim)
	_assign_left = 0.0

func play(effect_id: int, anchor: Node3D, options: Dictionary = {}) -> int:
	var force: Dictionary = ForceStage.find(effect_id) if ok else {}
	if not force.is_empty():
		force["step"] = options.get("step", force["step"])
		options = _forces.call("complete", force["step"], options)
	var handle: int = _play_now(effect_id, anchor, options) if force.is_empty() else _play_force(force, options)
	taped.emit(&"play", handle, [effect_id, anchor, options])
	return handle

func _play_now(effect_id: int, anchor: Node3D, options: Dictionary) -> int:
	if not ok:
		return 0
	if not Parts.EFFECTS.has(effect_id):
		if not unknown_ids.has(effect_id):
			unknown_ids[effect_id] = true
			print("RfEffectPlayer: no remastered effect for id 0x%08X" % effect_id)
		return 0
	var fx: Dictionary = Parts.EFFECTS[effect_id]
	var race: String = str(fx["race"])
	if str(fx["kind"]) == "aura":
		var rank: String = str(fx["rank"])
		if rank == "council":
			var ct: int = int(options.get("council_type", 0))
			if ct < 1 or ct >= Parts.COUNCIL_RANKS.size():
				push_warning("RfEffectPlayer: council aura needs council_type 1..8")
				return 0
			rank = Parts.COUNCIL_RANKS[ct]
		var old: Dictionary = _find("aura", anchor) if anchor != null else {}
		if not old.is_empty():
			if str(old["race"]) == race and str(old["rank"]) == rank:
				old["dying"] = false
				return _handle_for(old, "")
			old["dying"] = true
			old["anchor_old"] = true
		var e: Dictionary = _entry("aura", race, anchor, options)
		e["rank"] = rank
		return _handle_for(e, "")
	# Both skills of one person share one circle.
	var ring: Dictionary = _find("skill", anchor) if anchor != null else {}
	var part: String = str(fx["part"])
	if not bool(fx["on"]):
		if not ring.is_empty():
			ring["want_" + part] = false
		return 0
	if not ring.is_empty() and str(ring["race"]) != race:
		ring["dying"] = true
		ring["anchor_old"] = true
		ring = {}
	if ring.is_empty():
		ring = _entry("skill", race, anchor, options)
	ring["dying"] = false
	ring["want_" + part] = true
	return _handle_for(ring, part)

func _play_force(force: Dictionary, options: Dictionary) -> int:
	var key: int = int(options.get("cast", 0))
	var e: Dictionary = {}
	for x: Dictionary in _entries:
		if key != 0 and str(x["kind"]) == "force" and int(x["cast"]) == key and str(x["code"]) == str(force["code"]) and not bool(x["dying"]):
			e = x
	if e.is_empty():
		e = _entry("force", "", null, options)
		e["council"] = false
		e["code"] = force["code"]
		e["cast"] = key
		e["source"] = options["source"]
		var cam: Camera3D = get_viewport().get_camera_3d()
		e["distance"] = _force_distance(e, cam.global_position if cam != null else Vector3.ZERO)
		_assign_units()
		if not bool(_forces.call("begin", e, _calm > 0.5)):
			_entries.erase(e)
			return 0
	if force["step"] == "attack":
		e["flight_m"] = (options["source"] as Vector3).distance_to(options["position"])
		e["xf"] = Transform3D(Basis.IDENTITY, options["position"] as Vector3)
	_forces.call("add_step", e, force["step"], force["level"], options)
	return _handle_for(e, "")

## To the caster or the target, whichever is closer.
func _force_distance(e: Dictionary, eye: Vector3) -> float:
	return minf(eye.distance_to((e["xf"] as Transform3D).origin), eye.distance_to(e["source"] as Vector3))

func _force_entry(key: int) -> Dictionary:
	for e: Dictionary in _entries:
		if str(e["kind"]) == "force" and int(e["cast"]) == key:
			return e
	return {}

## Shows the cast circle and the attack of one force at once. `code` as in Force.dat. Returns the number of this cast.
## `target`: the one it is thrown at. A single target force follows it.
func cast_force(code: String, level: int, source: Vector3, point: Vector3, relation: int, with_circle: bool = true, target: Node3D = null) -> int:
	var key: int = _next_cast
	_next_cast += 1
	if ForceStage.around_caster(code):
		point = source
	var o: Dictionary = {"source": source, "position": point, "relation": relation, "seed": key * 7919 % 65536, "cast": key}
	if with_circle:
		play(int(ForceStage.id_of(code, "cast", level)), null, o)
	var follow: bool = target != null and ForceStage.is_single(code)
	if follow:
		o["size"] = ForceStage.body_of(target)
	play(int(ForceStage.id_of(code, "attack", level)), null, o)
	var e: Dictionary = _force_entry(key)
	if follow and not e.is_empty():
		e["target"] = target
		e["target_at"] = target.global_position
		e["target_up"] = (e["xf"] as Transform3D).origin - target.global_position
	return key

## Not for the recorder: it stores the moves, and a replay has no target.
func _follow_target(e: Dictionary) -> void:
	var n: Variant = e.get("target")
	if not is_instance_valid(n) or not (n as Node3D).is_inside_tree():
		return
	var at: Vector3 = (n as Node3D).global_position
	var gone: float = at.distance_to(e["target_at"])
	if gone > TELEPORT_M:
		e.erase("target")
	elif gone > 0.01:
		e["target_at"] = at
		set_effect_position(_handle_for(e, ""), at + (e["target_up"] as Vector3))

## Marks the targets that were really hit, each time the force lands. `since`: seconds since cast_force().
func hit_force(code: String, level: int, source: Vector3, targets: PackedVector3Array, relation: int, key: int, since: float = 0.0) -> void:
	if targets.is_empty():
		return
	var o: Dictionary = {"source": source, "position": targets[0], "targets": targets, "relation": relation, "seed": key * 7919 % 65536, "cast": key}
	var id: int = int(ForceStage.id_of(code, "hit", level))
	if id == 0:
		id = int(ForceStage.id_of(code, "attack", level))
		o["step"] = "hit"
	var e: Dictionary = _force_entry(key)
	var flight_m: float = float(e.get("flight_m", source.distance_to(targets[0])))
	var late: Array = ForceStage.contacts(code, level, flight_m).filter(func(t: float) -> bool: return t > since)
	for t: float in (late if not late.is_empty() else [since]):
		o["delay"] = t - since
		play(id, null, o)

## The map changes: a force stays behind, an aura goes along with its owner.
func stop_forces() -> void:
	for h: int in _handles.keys():
		if str(((_handles[h] as Dictionary)["entry"] as Dictionary)["kind"]) == "force":
			stop(h)

func stop(handle: int) -> void:
	if not _handles.has(handle):
		return
	taped.emit(&"stop", handle, [])
	var h: Dictionary = _handles[handle]
	_handles.erase(handle)
	var e: Dictionary = h["entry"]
	if str(h["part"]) == "":
		e["dying"] = true
	else:
		e["want_" + str(h["part"])] = false

func stop_all_on(anchor: Node3D) -> void:
	taped.emit(&"stop_all_on", 0, [anchor])
	for e: Dictionary in _entries:
		if e["anchor"] == anchor:
			e["dying"] = true

func set_relation(handle: int, relation: int) -> void:
	taped.emit(&"set_relation", handle, [relation])
	if _handles.has(handle):
		((_handles[handle] as Dictionary)["entry"] as Dictionary)["relation"] = relation

func set_effect_position(handle: int, pos: Vector3, yaw: float = 0.0) -> void:
	taped.emit(&"set_effect_position", handle, [pos, yaw])
	if _handles.has(handle):
		var e: Dictionary = (_handles[handle] as Dictionary)["entry"]
		e["xf"] = Transform3D(Basis(Vector3.UP, yaw), pos)
		if str(e["kind"]) == "force":
			_forces.call("move", e, pos)

func get_stats() -> Dictionary:
	var full: int = 0
	var crowd: int = 0
	for e: Dictionary in _entries:
		full += 1 if int(e["mode"]) == Budget.Mode.FULL else 0
		crowd += 1 if int(e["mode"]) == Budget.Mode.CROWD else 0
	var forces: int = 0
	for e: Dictionary in _entries:
		forces += 1 if str(e["kind"]) == "force" else 0
	return {"rf_forces": forces, "rf_effects": _entries.size(), "rf_effects_full": full, "rf_effects_crowd": crowd, "rf_effect_nodes": nodes_made + (int(_forces.get("nodes_made")) if _forces != null else 0)}

## Draws every shader once, black, in front of the first camera, so the first aura in a fight does not stutter.
func _warm_up() -> void:
	var cam: Camera3D = get_viewport().get_camera_3d()
	if cam == null or _units.is_empty() or not _entries.is_empty():
		return
	_warm += 1
	var on: bool = _warm < 4
	var at: Vector3 = cam.global_position - cam.global_basis.z * 6.0
	for i: int in range(mini(2, _units.size())):
		var u: Dictionary = _units[i]
		var e: Dictionary = {"race": "cor", "kind": "aura" if i == 0 else "skill", "rank": "archon" if i == 0 else "", "xf": Transform3D(Basis.IDENTITY, at)}
		if on:
			_set_look(e, u)
		(u["root"] as Node3D).global_position = at
		(u["root"] as Node3D).visible = on
		for part: String in ["ground", "board", "beam", "ribbon", "spark"]:
			(u[part] as MeshInstance3D).set_instance_shader_parameter("state", Vector4(1.0, 0.0, 1.0, 1.0))
	for mi: MultiMeshInstance3D in [_crowd, _crowd_ring]:
		mi.multimesh.set_instance_transform(0, Transform3D(Basis.IDENTITY, at))
		mi.multimesh.set_instance_custom_data(0, Color(0.0, 0.0, 0.0, 0.0))
		mi.multimesh.visible_instance_count = 1 if on else 0
		mi.visible = on

# ---- entries ----

func _entry(kind: String, race: String, anchor: Node3D, options: Dictionary) -> Dictionary:
	var e: Dictionary = {
		"kind": kind, "race": race, "rank": "", "anchor": anchor, "has_anchor": anchor != null,
		"xf": Transform3D(Basis.IDENTITY, options.get("position", Vector3.ZERO) as Vector3),
		"relation": int(options.get("relation", Budget.Relation.OTHER)), "council": true,
		"t": 0.0, "dying": false, "protect": 0.0, "roar": 0.0, "want_protect": false, "want_roar": false,
		"mode": Budget.Mode.NONE, "distance": 0.0, "score": 0.0, "unit": -1, "swap": 0.0, "refs": 0,
	}
	_entries.append(e)
	_assign_left = 0.0
	return e

func _find(kind: String, anchor: Node3D) -> Dictionary:
	for e: Dictionary in _entries:
		if str(e["kind"]) == kind and e["anchor"] == anchor and not e.has("anchor_old"):
			return e
	return {}

func _handle_for(e: Dictionary, part: String) -> int:
	for h: int in _handles:
		if (_handles[h] as Dictionary)["part"] == part and is_same((_handles[h] as Dictionary)["entry"], e):
			return h
	var id: int = _next_handle
	_next_handle += 1
	_handles[id] = {"entry": e, "part": part}
	return id

func _process(delta: float) -> void:
	if _warm < 4:
		_warm_up()
	if _entries.is_empty():
		if _warm >= 4 and (_crowd.visible or _crowd_ring.visible):
			_draw_crowd(Vector3.ZERO)
		return
	var cam: Camera3D = get_viewport().get_camera_3d()
	var eye: Vector3 = cam.global_position if cam != null else Vector3.ZERO
	for i: int in range(_entries.size() - 1, -1, -1):
		if not _step(_entries[i], delta, eye):
			_drop(i)
	_assign_left -= delta
	if _assign_left <= 0.0:
		_assign_left = ASSIGN_EVERY_SEC
		_assign_units()
	for e: Dictionary in _entries:
		if int(e["unit"]) >= 0:
			_draw_full(e, delta)
	_place_lights()
	_draw_crowd(eye)

## Moves one effect forward. False when it has ended.
func _step(e: Dictionary, delta: float, eye: Vector3) -> bool:
	if str(e["kind"]) == "force":
		_follow_target(e)
		e["distance"] = _force_distance(e, eye)
		return bool(_forces.call("step", e, delta))
	if bool(e["has_anchor"]):
		var n: Variant = e["anchor"]
		if is_instance_valid(n) and (n as Node3D).is_inside_tree():
			var a: Node3D = n as Node3D
			e["xf"] = a.get_global_transform_interpolated() if a.is_physics_interpolated_and_enabled() else a.global_transform
			e["hidden"] = not a.is_visible_in_tree()
		else:
			e["dying"] = true
	e["distance"] = eye.distance_to((e["xf"] as Transform3D).origin)
	if str(e["kind"]) == "skill":
		for p: String in ["protect", "roar"]:
			var on: bool = bool(e["want_" + p]) and not bool(e["dying"])
			e[p] = move_toward(float(e[p]), 1.0 if on else 0.0, delta / (APPEAR_SEC if on else VANISH_SEC))
		var any: bool = (bool(e["want_protect"]) or bool(e["want_roar"])) and not bool(e["dying"])
		e["t"] = move_toward(float(e["t"]), 1.0 if any else 0.0, delta / (APPEAR_SEC if any else VANISH_SEC))
		return any or float(e["t"]) > 0.0
	e["t"] = move_toward(float(e["t"]), 0.0 if bool(e["dying"]) else 1.0, delta / (VANISH_SEC if bool(e["dying"]) else APPEAR_SEC))
	return not bool(e["dying"]) or float(e["t"]) > 0.0

func _drop(i: int) -> void:
	var e: Dictionary = _entries[i]
	_release(e)
	if str(e["kind"]) == "force":
		_forces.call("end", e)
	_entries.remove_at(i)
	for h: int in _handles.keys():
		if is_same((_handles[h] as Dictionary)["entry"], e):
			_handles.erase(h)
			if str(e["kind"]) == "force":
				taped.emit(&"stop", h, [])     # otherwise a recording that starts later shows it again

func _release(e: Dictionary) -> void:
	var u: int = int(e["unit"])
	if u >= 0:
		(_units[u]["root"] as Node3D).visible = false
		_units[u]["used"] = false
	e["unit"] = -1

func _assign_units() -> void:
	var calm: float = 1.0 if reduced_flashes.is_valid() and bool(reduced_flashes.call()) else 0.0
	if calm != _calm:
		_calm = calm
		for k: String in _mats:
			(_mats[k] as ShaderMaterial).set_shader_parameter("calm", calm)
	Budget.call("assign", _entries, _lim)
	for e: Dictionary in _entries:
		if int(e["mode"]) != Budget.Mode.FULL and int(e["unit"]) >= 0:
			_release(e)
	for e: Dictionary in _entries:
		if int(e["mode"]) == Budget.Mode.FULL and int(e["unit"]) < 0 and str(e["kind"]) != "force":
			for u: int in range(_units.size()):
				if not bool(_units[u]["used"]):
					_units[u]["used"] = true
					_units[u]["look"] = ""
					e["unit"] = u
					e["swap"] = 0.0 if float(e["t"]) > 0.3 else 1.0
					break

# ---- full effects ----

func _make_unit() -> Dictionary:
	var root: Node3D = Node3D.new()
	root.visible = false
	add_child(root)
	var u: Dictionary = {"root": root, "used": false, "look": "", "rays_at": 0, "radius": 1.0, "heights": PackedFloat32Array()}
	for part: String in ["ground", "board", "beam", "ribbon", "spark"]:
		var mi: MeshInstance3D = MeshInstance3D.new()
		mi.name = part
		mi.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		mi.gi_mode = GeometryInstance3D.GI_MODE_DISABLED
		root.add_child(mi)
		u[part] = mi
	(u["ground"] as MeshInstance3D).mesh = _ground_volume()
	(u["board"] as MeshInstance3D).material_override = _mats["board"]
	(u["beam"] as MeshInstance3D).material_override = _mats["beam"]
	(u["spark"] as MeshInstance3D).material_override = _mats["spark"]
	# Each ribbon follows its own piece of ground, so it needs its own material.
	var rm: ShaderMaterial = (_mats["beam"] as ShaderMaterial).duplicate() as ShaderMaterial
	rm.set_shader_parameter("ribbon", true)
	_mats["ribbon%d" % _units.size()] = rm
	(u["ribbon"] as MeshInstance3D).material_override = rm
	(u["ribbon"] as MeshInstance3D).mesh = _parts.call("ribbon_mesh") as Mesh
	var heights: PackedFloat32Array = PackedFloat32Array()
	heights.resize(Parts.RIBBON_POINTS)
	u["heights"] = heights
	nodes_made += 6
	return u

func _ground_volume() -> Mesh:
	if _ground_mesh == null:
		var c: CylinderMesh = CylinderMesh.new()
		c.top_radius = 1.04
		c.bottom_radius = 1.04
		c.height = 1.0
		c.radial_segments = 20
		c.rings = 0
		_ground_mesh = c
	return _ground_mesh

func _set_look(e: Dictionary, u: Dictionary) -> void:
	var race: String = str(e["race"])
	var kind: String = str(e["kind"])
	var look: String = "%s/%s/%s" % [kind, race, e["rank"]]
	if str(u["look"]) == look:
		return
	u["look"] = look
	var ground: MeshInstance3D = u["ground"]
	var board: MeshInstance3D = u["board"]
	var beam: MeshInstance3D = u["beam"]
	var spark: MeshInstance3D = u["spark"]
	var sparks: int = int(_lim["sparks"])
	var radius: float = Parts.SKILL_RADIUS_M
	if kind == "aura":
		var rank: String = str(e["rank"])
		radius = Parts.foot_radius(rank)
		board.mesh = _parts.call("board_mesh", race, rank, _lim) as Mesh
		beam.mesh = _parts.call("aura_beams", rank, _lim) as Mesh
		var share: float = 1.0 if rank == "archon" else 0.35
		spark.mesh = _parts.call("spark_mesh", int(sparks * share), 0 if sparks == 0 else (12 if rank == "archon" else 5), 1.75 if rank == "archon" else 1.2, 2.8, 0.10, 0.25) as Mesh
		ground.material_override = _mats["ground"]
		ground.set_instance_shader_parameter("look", Vector4(radius, float(_parts.call("layer_of", Parts.foot_shape(race, rank))), Parts.foot_turn(rank), 1.0))
	else:
		beam.mesh = _parts.call("roar_mesh") as Mesh
		spark.mesh = _parts.call("spark_mesh", int(sparks * 0.8), 0, 2.4, 1.6, 0.10, 2.6) as Mesh
		ground.material_override = _mats["skill"]
		ground.set_instance_shader_parameter("look", Vector4(radius, float(_parts.call("layer_of", race + "_crest")), 0.10, 0.80))
	board.visible = kind == "aura"
	beam.visible = bool(_lim["curtain"])
	spark.visible = sparks > 0
	u["radius"] = radius
	_sample_ground(e, u, Parts.RIBBON_POINTS)
	var box: AABB = AABB(Vector3(-3, -1, -3), Vector3(6, 13, 6)) if kind == "aura" else AABB(Vector3(-7, -4, -7), Vector3(14, 9, 14))
	for mi: MeshInstance3D in [board, beam, spark, u["ribbon"]]:
		mi.custom_aabb = box
	for mi: MeshInstance3D in [ground, board, beam, spark, u["ribbon"]]:
		mi.set_instance_shader_parameter("race", float(int(Parts.RACE_INDEX[race])))

func _draw_full(e: Dictionary, delta: float) -> void:
	var u: Dictionary = _units[int(e["unit"])]
	_set_look(e, u)
	var root: Node3D = u["root"]
	root.visible = not bool(e.get("hidden", false))
	var xf: Transform3D = e["xf"]
	root.global_transform = Transform3D(Basis(Vector3.UP, xf.basis.get_euler().y), xf.origin)
	e["swap"] = move_toward(float(e["swap"]), 1.0, delta / SWAP_SEC)
	var bright: float = float(Budget.call("brightness", int(e["relation"]), bool(_lim["war"]), bool(e["council"]))) * float(e["swap"])
	var t: float = float(e["t"])
	_follow_ground(xf.origin, u)
	_sample_ground(e, u, 2)
	var state: Vector4 = Vector4(t, bright, float(e["protect"]), float(e["roar"]))
	(u["ground"] as MeshInstance3D).set_instance_shader_parameter("state", state)
	var ribbon: MeshInstance3D = u["ribbon"]
	if str(e["kind"]) == "skill":
		ribbon.visible = float(e["protect"]) > 0.0
		if ribbon.visible:
			ribbon.set_instance_shader_parameter("state", state)
		var inner: Vector4 = Vector4(float(e["roar"]), bright, 0.0, 0.0)
		(u["beam"] as MeshInstance3D).visible = bool(_lim["curtain"]) and float(e["roar"]) > 0.0
		(u["beam"] as MeshInstance3D).set_instance_shader_parameter("state", inner)
		(u["spark"] as MeshInstance3D).set_instance_shader_parameter("state", inner)
		return
	ribbon.visible = false
	for part: String in ["board", "beam", "spark"]:
		(u[part] as MeshInstance3D).set_instance_shader_parameter("state", state)

## The floor circle stays on the floor while its owner jumps.
func _follow_ground(o: Vector3, u: Dictionary) -> void:
	var down: float = 0.0
	var space: PhysicsDirectSpaceState3D = get_world_3d().direct_space_state
	if space != null:
		var q: PhysicsRayQueryParameters3D = PhysicsRayQueryParameters3D.create(o + Vector3.UP * 0.6, o + Vector3.DOWN * MAX_AIR_M, GROUND_MASK)
		var hit: Dictionary = space.intersect_ray(q)
		if not hit.is_empty():
			down = (hit["position"] as Vector3).y - o.y
	(u["ground"] as MeshInstance3D).position.y = down
	(u["ribbon"] as MeshInstance3D).position.y = down
	u["down"] = down

## Ground height around the circle, for the ribbon and for the depth of the floor volume. Few rays per frame.
func _sample_ground(e: Dictionary, u: Dictionary, rays: int) -> void:
	var space: PhysicsDirectSpaceState3D = get_world_3d().direct_space_state
	if space == null:
		return
	var h: PackedFloat32Array = u["heights"]
	var o: Vector3 = (e["xf"] as Transform3D).origin + Vector3(0.0, float(u.get("down", 0.0)), 0.0)
	for k: int in range(rays):
		var i: int = (int(u["rays_at"]) + k) % Parts.RIBBON_POINTS
		# The ribbon mesh turns with the unit, so the rays do too.
		var dir: Vector3 = Basis(Vector3.UP, (e["xf"] as Transform3D).basis.get_euler().y) * Vector3(cos(TAU * i / Parts.RIBBON_POINTS), 0, sin(TAU * i / Parts.RIBBON_POINTS))
		var p: Vector3 = o + dir * float(u["radius"]) * 0.95
		var q: PhysicsRayQueryParameters3D = PhysicsRayQueryParameters3D.create(p + Vector3.UP * 2.5, p + Vector3.DOWN * 3.5, GROUND_MASK)
		var hit: Dictionary = space.intersect_ray(q)
		h[i] = clampf((hit["position"] as Vector3).y - o.y, -3.0, 2.5) if not hit.is_empty() else 0.0
	u["rays_at"] = (int(u["rays_at"]) + rays) % Parts.RIBBON_POINTS
	u["heights"] = h
	# Only as deep as the ground needs: empty volume still costs GPU time.
	var deep: float = 0.0
	for v: float in h:
		deep = maxf(deep, absf(v))
	(u["ground"] as MeshInstance3D).scale = Vector3(float(u["radius"]), 0.5 + deep * 2.2, float(u["radius"]))
	((u["ribbon"] as MeshInstance3D).material_override as ShaderMaterial).set_shader_parameter("ground_h", h)

func _place_lights() -> void:
	var i: int = 0
	var want: int = int(_lim["lights"])
	for e: Dictionary in _entries:   # sorted by priority
		if i >= want:
			break
		if int(e["unit"]) < 0:
			continue
		var l: OmniLight3D = _lights[i]
		var skill: bool = str(e["kind"]) == "skill"
		l.visible = true
		l.light_color = [Color(1.0, 0.60, 0.05), Color(0.12, 0.55, 1.0), Color(1.0, 0.10, 0.62)][int(Parts.RACE_INDEX[str(e["race"])])]
		l.light_energy = (1.4 if skill or str(e["rank"]) == "archon" else 0.8) * float(e["t"]) * float(e["swap"])
		l.omni_range = 7.0 if skill else 4.5
		l.global_position = (e["xf"] as Transform3D).origin + Vector3(0.0, 0.8, 0.0)
		i += 1
	for k: int in range(i, _lights.size()):
		_lights[k].visible = false

# ---- everyone else ----

func _build_crowd() -> void:
	_crowd = _multimesh(_parts.call("card_mesh") as Mesh, _mats["crowd"] as ShaderMaterial)
	_crowd_ring = _multimesh(_parts.call("ring_mesh") as Mesh, _mats["crowd_ring"] as ShaderMaterial)

func _multimesh(mesh: Mesh, mat: ShaderMaterial) -> MultiMeshInstance3D:
	var mm: MultiMesh = MultiMesh.new()
	mm.transform_format = MultiMesh.TRANSFORM_3D
	mm.use_custom_data = true
	mm.mesh = mesh
	mm.instance_count = CROWD_CAP
	mm.visible_instance_count = 0
	var mi: MultiMeshInstance3D = MultiMeshInstance3D.new()
	mi.multimesh = mm
	mi.material_override = mat
	mi.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	mi.custom_aabb = AABB(Vector3(-20000, -5000, -20000), Vector3(40000, 10000, 40000))
	mi.visible = false
	add_child(mi)
	nodes_made += 1
	return mi

func _draw_crowd(_eye: Vector3) -> void:
	var a: int = 0
	var r: int = 0
	for e: Dictionary in _entries:
		if int(e["mode"]) != Budget.Mode.CROWD or bool(e.get("hidden", false)) or str(e["kind"]) == "force":
			continue
		var bright: float = float(Budget.call("brightness", int(e["relation"]), bool(_lim["war"]), bool(e["council"]))) * float(e["t"])
		var o: Vector3 = (e["xf"] as Transform3D).origin
		var race: int = int(Parts.RACE_INDEX[str(e["race"])])
		if str(e["kind"]) == "aura":
			if a < CROWD_CAP:
				_crowd.multimesh.set_instance_transform(a, Transform3D(Basis.IDENTITY, o))
				_crowd.multimesh.set_instance_custom_data(a, Color(float(race * Parts.RANKS.size() + Parts.RANKS.find(str(e["rank"]))), bright, 0.0, 0.0))
				a += 1
		elif r < CROWD_CAP:
			_crowd_ring.multimesh.set_instance_transform(r, Transform3D(Basis.IDENTITY, o + Vector3(0.0, 0.12, 0.0)))
			_crowd_ring.multimesh.set_instance_custom_data(r, Color(float(race), float(e["protect"]), float(e["roar"]), bright))
			r += 1
	_crowd.multimesh.visible_instance_count = a
	_crowd.visible = a > 0
	_crowd_ring.multimesh.visible_instance_count = r
	_crowd_ring.visible = r > 0
