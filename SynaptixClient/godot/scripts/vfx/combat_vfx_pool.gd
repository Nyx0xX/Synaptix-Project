class_name CombatVfxPool
extends Node3D
## Stock mesh playback and floating text. A preset name is not evidence of a
## gameplay binding. Keep procedural embellishments and demo mappings opt-in.
const BladeTrailShader: Shader = preload("res://shaders/rf_blade_trail.gdshader")
const VfxCircleFeatherShader: Shader = preload("res://shaders/rf_vfx_circle_feather.gdshader")

const DMG_TEXT_POOL_SIZE: int = 32
const SLASH_VFX_POOL_SIZE: int = 10
const HIT_VFX_POOL_SIZE: int = 16
const CRIT_VFX_POOL_SIZE: int = 8
const PIERCE_VFX_POOL_SIZE: int = 6
const NOVA_RING_POOL_SIZE: int = 8
const AURA_VFX_POOL_SIZE: int = 10
const BOLT_VFX_POOL_SIZE: int = 12

const VFX_PRESET_STEMS: Array[String] = [
	"slash_arc",
	"slash_cut",
	"basic_trace_cut",
	"hit_burst",
	"hit_wave",
	"crit_burst",
	"crit_wave",
	"pierce_impale",
	"force_mcircle",
	"force_fire_circle",
	"skill_aura",
	"buff_speed",
	"buff_shield",
	"heal_recovery",
	"overdrive_aura",
]

## For the scene recorder: every visible effect, as method and arguments.
signal taped(method: StringName, args: Array)
const DeathFx: GDScript = preload("res://scripts/vfx/death_fx.gd")

var authentic_vfx_glb_count: int = 0
var _rng: RandomNumberGenerator = RandomNumberGenerator.new()
var _hit_keys: Dictionary = {}
var _hit_scales: Dictionary = {}
var _hit_billboard: Dictionary = {}

var _dmg_pool_nodes: Array[Label3D] = []
var _dmg_pool_age: PackedFloat32Array = PackedFloat32Array()
var _dmg_pool_start_y: PackedFloat32Array = PackedFloat32Array()
var _dmg_pool_cursor: int = 0

var _basic_slash_pool: Array[Dictionary] = []
var _basic_slash_cursor: int = 0

var _skill_slash_pool: Array[Dictionary] = []
var _skill_slash_cursor: int = 0

var _hit_pool: Array[Dictionary] = []
var _hit_cursor: int = 0
var _wave_cursor: int = 1

var _crit_pool: Array[Dictionary] = []
var _crit_cursor: int = 0

var _pierce_pool: Array[Dictionary] = []
var _pierce_cursor: int = 0

var _nova_pool: Array[Dictionary] = []
var _nova_cursor: int = 0
var _fire_cursor: int = 1

var _aura_pools: Dictionary = {}
var _aura_cursors: Dictionary = {}

var _bolt_pool: Array[Dictionary] = []
var _bolt_cursor: int = 0

static func legacy_preview_enabled() -> bool:
	return bool(ProjectSettings.get_setting("synaptix/vfx/legacy_preview", false))

static func configure_tapered_blade_trail(trail_node: Node3D, talic_color: Color) -> ShaderMaterial:
	if trail_node == null:
		return null
	if "emitting" in trail_node:
		trail_node.set("emitting", false)
	# PlayerMotor can set emitting again; hide the synthetic strip itself.
	if not legacy_preview_enabled():
		trail_node.visible = false
		return null
	if "lifetime" in trail_node:
		trail_node.set("lifetime", 0.24)
	if trail_node is GeometryInstance3D:
		var gi: GeometryInstance3D = trail_node as GeometryInstance3D
		gi.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		gi.gi_mode = GeometryInstance3D.GI_MODE_DISABLED
		var smat: ShaderMaterial = ShaderMaterial.new()
		smat.shader = BladeTrailShader
		var bright_col: Color = talic_color.lightened(0.18)
		smat.set_shader_parameter("trail_color", Color(bright_col.r, bright_col.g, bright_col.b, 0.84))
		smat.set_shader_parameter("edge_sharpness", 1.70)
		gi.material_override = smat
		return smat
	return null

func _ready() -> void:
	_rng.seed = 0x4152026
	physics_interpolation_mode = Node.PHYSICS_INTERPOLATION_MODE_OFF
	_init_pools()
	ClientSession.local_died.connect(func() -> void: spawn_death(ClientSession.local_godot_pos, true))
	ClientSession.actor_died.connect(_on_player_died)

func _on_player_died(serial: int) -> void:
	var director: Node = get_parent()
	if director == null or not director.has_method("get_actor_world_position"):
		return
	var pos: Variant = director.call("get_actor_world_position", serial)
	if typeof(pos) == TYPE_VECTOR3:
		spawn_death(pos, false)

## The death of a player. Others are dimmer and at most 6 run at once; your own always shows.
func spawn_death(pos: Vector3, own: bool) -> void:
	taped.emit(&"spawn_death", [pos, own])
	if not own and get_tree().get_nodes_in_group(&"rf_death_fx").size() >= 6:
		return
	var fx: Node3D = DeathFx.new() as Node3D
	fx.set("brightness", 1.0 if own else 0.6)
	fx.add_to_group(&"rf_death_fx")
	add_child(fx)
	fx.global_position = pos

func get_pool_stats() -> Dictionary:
	var aura_total: int = 0
	for k_var: Variant in _aura_pools.keys():
		var arr: Array = _aura_pools[str(k_var)] as Array
		aura_total += arr.size()
	return {
		"dmg_label_pool_size": _dmg_pool_nodes.size(),
		"nova_ring_pool_size": _nova_pool.size(),
		"slash_vfx_pool_size": _basic_slash_pool.size() + _skill_slash_pool.size(),
		"hit_vfx_pool_size": _hit_pool.size() + _crit_pool.size() + _pierce_pool.size(),
		"aura_vfx_pool_size": aura_total,
		"authentic_vfx_glb_count": authentic_vfx_glb_count,
		"authentic_only_policy": not legacy_preview_enabled(),
		"legacy_vfx_preview": legacy_preview_enabled(),
		"verified_hit_envelopes": _hit_keys.size(),
	}

func _read_hit_keys(stem: String) -> PackedVector2Array:
	var path: String = "res://assets/generated/vfx/%s.vfx.json" % stem
	var keys: PackedVector2Array = PackedVector2Array()
	if not FileAccess.file_exists(path):
		return keys
	var parsed: Variant = JSON.parse_string(FileAccess.get_file_as_string(path))
	if not parsed is Dictionary:
		return keys
	var doc: Dictionary = parsed as Dictionary
	var rows: Variant = doc.get("alpha_keys_sec")
	if doc.get("name") != stem or not rows is Array:
		return keys
	var items: Array = rows as Array
	for row: Variant in items:
		if not row is Array or (row as Array).size() != 2:
			return PackedVector2Array()
		var pair: Array = row as Array
		if not (pair[0] is float or pair[0] is int) or not (pair[1] is float or pair[1] is int):
			return PackedVector2Array()
		var key: Vector2 = Vector2(float(pair[0]), float(pair[1]))
		if not key.is_finite() or key.y < 0.0 or key.y > 1.0:
			return PackedVector2Array()
		if (keys.is_empty() and key.x != 0.0) or (not keys.is_empty() and key.x <= keys[-1].x):
			return PackedVector2Array()
		keys.append(key)
	var ranges: Variant = doc.get("scale_ranges")
	if keys.size() < 2 or not ranges is Array or not doc.get("billboard") is bool:
		return PackedVector2Array()
	var pairs: Array = ranges as Array
	if pairs.size() != keys.size():
		return PackedVector2Array()
	var scales: PackedVector2Array = PackedVector2Array()
	for value: Variant in pairs:
		if not value is Array or (value as Array).size() != 2:
			return PackedVector2Array()
		var bounds: Array = value as Array
		if not (bounds[0] is float or bounds[0] is int) or not (bounds[1] is float or bounds[1] is int):
			return PackedVector2Array()
		var span: Vector2 = Vector2(float(bounds[0]), float(bounds[1]))
		if not span.is_finite() or span.x <= 0.0 or span.x > span.y:
			return PackedVector2Array()
		scales.append(span)
	_hit_scales[stem] = scales
	_hit_billboard[stem] = doc["billboard"]
	return keys

func _load_vfx_glb_template(stem: String) -> Node3D:
	var res_paths: Array[String] = ["res://assets/generated/vfx/%s.glb" % stem]
	if legacy_preview_enabled():
		res_paths.push_front("res://assets/custom_4k/vfx/%s.glb" % stem)
	for rp: String in res_paths:
		if ResourceLoader.exists(rp):
			var packed: Resource = ResourceLoader.load(rp)
			if packed is PackedScene:
				var inst: Node = (packed as PackedScene).instantiate()
				if inst is Node3D:
					return inst as Node3D
		var abs_p: String = ProjectSettings.globalize_path(rp)
		if FileAccess.file_exists(abs_p):
			var gltf: GLTFDocument = GLTFDocument.new()
			var state: GLTFState = GLTFState.new()
			if gltf.append_from_file(abs_p, state) == OK:
				var gen: Node = gltf.generate_scene(state)
				if gen is Node3D:
					return gen as Node3D
	return null

static func prepare_vfx_materials(node: Node, out_mats: Array[Material], circle: bool, additive: bool = true) -> bool:
	node.physics_interpolation_mode = Node.PHYSICS_INTERPOLATION_MODE_OFF
	if node is MeshInstance3D:
		var mi: MeshInstance3D = node as MeshInstance3D
		mi.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		mi.gi_mode = GeometryInstance3D.GI_MODE_DISABLED
		if mi.mesh != null:
			var sc: int = mi.mesh.get_surface_count()
			for s_idx: int in range(sc):
				var orig: Material = mi.get_active_material(s_idx)
				if not orig is BaseMaterial3D or (orig as BaseMaterial3D).albedo_texture == null:
					return false
				var source: BaseMaterial3D = orig as BaseMaterial3D
				if circle:
					var smat: ShaderMaterial = ShaderMaterial.new()
					smat.shader = VfxCircleFeatherShader
					smat.set_shader_parameter("albedo_tex", source.albedo_texture)
					smat.set_shader_parameter("tint_color", source.albedo_color)
					mi.set_surface_override_material(s_idx, smat)
					out_mats.append(smat)
					continue
				var bm: BaseMaterial3D = source.duplicate() as BaseMaterial3D
				bm.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
				bm.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
				bm.blend_mode = BaseMaterial3D.BLEND_MODE_ADD if additive else BaseMaterial3D.BLEND_MODE_MIX
				bm.cull_mode = BaseMaterial3D.CULL_DISABLED
				bm.depth_draw_mode = BaseMaterial3D.DEPTH_DRAW_DISABLED
				bm.disable_fog = true
				mi.set_surface_override_material(s_idx, bm)
				out_mats.append(bm)
	for child: Node in node.get_children():
		if not prepare_vfx_materials(child, out_mats, circle, additive):
			return false
	return true

func _find_anim_recursive(node: Node) -> AnimationPlayer:
	if node is AnimationPlayer:
		return node as AnimationPlayer
	for child: Node in node.get_children():
		var found: AnimationPlayer = _find_anim_recursive(child)
		if found != null:
			return found
	return null

func _build_pool_slot(proto: Node3D, slot_name: String, circle: bool = false) -> Dictionary:
	var inst: Node3D = null
	var has_mesh: bool = false
	if proto != null:
		var dup: Node = proto.duplicate()
		if dup is Node3D:
			inst = dup as Node3D
			has_mesh = true
	if inst == null:
		# Authentic-Only Policy: never synthesize fake procedural toruses/spheres when a .glb is absent.
		inst = Node3D.new()
	inst.name = slot_name
	var mats: Array[Material] = []
	if has_mesh:
		has_mesh = prepare_vfx_materials(inst, mats, circle) and not mats.is_empty()
	var ap: AnimationPlayer = _find_anim_recursive(inst)
	var clip_sec: float = 0.0
	if ap != null and ap.has_animation(&"DefaultLoop"):
		var anim: Animation = ap.get_animation(&"DefaultLoop")
		if anim != null:
			clip_sec = anim.length
			# Never mutate the shared clip; the same GLB can be a looping ambient.
			ap.callback_mode_process = AnimationMixer.ANIMATION_CALLBACK_MODE_PROCESS_MANUAL
	inst.visible = false
	add_child(inst)
	return {
		"root": inst,
		"has_mesh": has_mesh,
		"mats": mats,
		"anim": ap,
		"clip_sec": clip_sec,
		"age": -1.0,
		"base_scale": 1.0,
		"base_yaw": 0.0,
		"start_y": 0.0,
	}

func _init_pools() -> void:
	_dmg_pool_age.resize(DMG_TEXT_POOL_SIZE)
	_dmg_pool_start_y.resize(DMG_TEXT_POOL_SIZE)
	for i: int in range(DMG_TEXT_POOL_SIZE):
		var lbl: Label3D = Label3D.new()
		lbl.name = "PooledDmgText_%02d" % i
		lbl.font_size = 34
		lbl.outline_size = 8
		lbl.outline_modulate = Color(0.02, 0.03, 0.06, 0.95)
		lbl.billboard = BaseMaterial3D.BILLBOARD_ENABLED
		lbl.no_depth_test = true
		lbl.pixel_size = 0.0048
		lbl.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		lbl.visible = false
		add_child(lbl)
		_dmg_pool_nodes.append(lbl)
		_dmg_pool_age[i] = -1.0
		_dmg_pool_start_y[i] = 0.0

	var protos: Dictionary = {}
	authentic_vfx_glb_count = 0
	for stem: String in VFX_PRESET_STEMS:
		var p: Node3D = _load_vfx_glb_template(stem)
		if p != null:
			protos[stem] = p
			authentic_vfx_glb_count += 1

	var slash_arc_p: Node3D = protos.get("slash_arc", null) as Node3D
	var slash_cut_p: Node3D = protos.get("slash_cut", null) as Node3D
	var hit_b_p: Node3D = protos.get("hit_burst", null) as Node3D
	var hit_w_p: Node3D = protos.get("hit_wave", null) as Node3D
	var crit_b_p: Node3D = protos.get("crit_burst", null) as Node3D
	var crit_w_p: Node3D = protos.get("crit_wave", null) as Node3D
	var pierce_p: Node3D = protos.get("pierce_impale", null) as Node3D
	var force_h_p: Node3D = protos.get("force_mcircle", null) as Node3D
	var force_f_p: Node3D = protos.get("force_fire_circle", null) as Node3D

	# Neither slash mesh is a sampled weapon-dummy strip (ref 07).
	for i: int in range(SLASH_VFX_POOL_SIZE if legacy_preview_enabled() else 0):
		_basic_slash_pool.append(_build_pool_slot(slash_cut_p, "PooledBasicSlash_%02d" % i))
		_skill_slash_pool.append(_build_pool_slot(slash_arc_p, "PooledSkillSlash_%02d" % i))

	for stem: String in ["hit_burst", "hit_wave"]:
		var keys: PackedVector2Array = _read_hit_keys(stem)
		if not keys.is_empty():
			_hit_keys[stem] = keys
	for i: int in range(HIT_VFX_POOL_SIZE):
		var wave: bool = (i % 2) == 1
		var hp: Node3D = hit_w_p if wave else hit_b_p
		var hit: Dictionary = _build_pool_slot(hp, "PooledHitImpact_%02d" % i)
		var stem_name: String = "hit_wave" if wave else "hit_burst"
		hit["alpha_keys"] = _hit_keys.get(stem_name, PackedVector2Array())
		hit["scale_ranges"] = _hit_scales.get(stem_name, PackedVector2Array())
		hit["billboard"] = bool(_hit_billboard.get(stem_name, true))
		hit["scales"] = PackedFloat32Array()
		_hit_pool.append(hit)

	for i: int in range(CRIT_VFX_POOL_SIZE):
		var cp: Node3D = crit_w_p if legacy_preview_enabled() and (i % 2) == 1 else crit_b_p
		_crit_pool.append(_build_pool_slot(cp, "PooledCritImpact_%02d" % i))

	for i: int in range(PIERCE_VFX_POOL_SIZE):
		_pierce_pool.append(_build_pool_slot(pierce_p, "PooledPierceImpact_%02d" % i))

	for i: int in range(NOVA_RING_POOL_SIZE):
		var fp: Node3D = force_f_p if (i % 2) == 1 else force_h_p
		var n_slot: Dictionary = _build_pool_slot(fp, "PooledForceCircle_%02d" % i, true)
		_nova_pool.append(n_slot)

	for i: int in range(BOLT_VFX_POOL_SIZE if legacy_preview_enabled() else 0):
		var b_slot: Dictionary = _build_pool_slot(pierce_p, "PooledTowerBolt_%02d" % i)
		b_slot["from_pos"] = Vector3.ZERO
		b_slot["to_pos"] = Vector3.ZERO
		b_slot["dur"] = 0.24
		b_slot["col"] = Color.WHITE
		_bolt_pool.append(b_slot)

	var aura_defs: Dictionary = {
		"skill": protos.get("skill_aura", null) as Node3D,
		"speed": protos.get("buff_speed", null) as Node3D,
		"shield": protos.get("buff_shield", null) as Node3D,
		"heal": protos.get("heal_recovery", null) as Node3D,
		"overdrive": protos.get("overdrive_aura", null) as Node3D,
	}
	for key_var: Variant in aura_defs.keys():
		var a_key: String = str(key_var)
		var a_proto: Node3D = aura_defs[a_key] as Node3D
		var pool_arr: Array[Dictionary] = []
		var count: int = 4 if a_key == "skill" else 2
		for i: int in range(count):
			pool_arr.append(_build_pool_slot(a_proto, "PooledAura_%s_%02d" % [a_key, i]))
		_aura_pools[a_key] = pool_arr
		_aura_cursors[a_key] = 0

	for p_var: Variant in protos.values():
		if p_var is Node:
			(p_var as Node).free()

func _set_slot_tint(entry: Dictionary, _col: Color, alpha: float) -> void:
	# Preserve authored RGB instead of introducing theme/talic colors.
	_set_slot_alpha(entry, alpha)

func _set_slot_alpha(entry: Dictionary, alpha: float) -> void:
	var mats: Array = entry["mats"] as Array
	var a: float = clampf(alpha, 0.0, 1.0)
	for m_var: Variant in mats:
		if m_var is BaseMaterial3D:
			var bm: BaseMaterial3D = m_var as BaseMaterial3D
			bm.albedo_color.a = a
		elif m_var is ShaderMaterial:
			var sm: ShaderMaterial = m_var as ShaderMaterial
			sm.set_shader_parameter("opacity", a)

func _restart_slot_anim(entry: Dictionary) -> void:
	var ap: AnimationPlayer = entry.get("anim", null) as AnimationPlayer
	if ap == null:
		return
	if ap.has_animation(&"DefaultLoop"):
		ap.play(&"DefaultLoop")
		ap.seek(0.0, true)

func _step_clip(entry: Dictionary, age: float) -> void:
	var ap: AnimationPlayer = entry.get("anim") as AnimationPlayer
	if ap != null and float(entry["clip_sec"]) > 0.0:
		if age < 0.0:
			ap.stop()
		else:
			ap.seek(age, true)

func _hit_sample(keys: PackedVector2Array, scales: PackedFloat32Array, age: float) -> Vector2:
	for i: int in range(1, keys.size()):
		var b: Vector2 = keys[i]
		if age <= b.x:
			var a: Vector2 = keys[i - 1]
			var t: float = inverse_lerp(a.x, b.x, age)
			return Vector2(lerpf(a.y, b.y, t), lerpf(scales[i - 1], scales[i], t))
	return Vector2.ZERO

## EffectEntityList.spt IDs, not skill, magic, equipment or monster IDs.
## Caller must resolve the actual track/event. No fallback for unknown IDs.
func spawn_effect_entity(entity_id: int, world_pos: Vector3) -> void:
	match entity_id:
		90, 175:
			spawn_force_nova(world_pos, entity_id)
		40072, 80031:
			spawn_hit_impact(world_pos, Color.WHITE, 1.0, false, false, entity_id)
		59067:
			spawn_skill_aura(world_pos, Color.WHITE, "shield", entity_id)

func spawn_floating_text(world_pos: Vector3, text: String, col: Color) -> void:
	if _dmg_pool_nodes.is_empty():
		return
	var slot: int = _dmg_pool_cursor
	_dmg_pool_cursor = (_dmg_pool_cursor + 1) % _dmg_pool_nodes.size()

	var lbl: Label3D = _dmg_pool_nodes[slot]
	lbl.text = text
	lbl.modulate = Color(col.r, col.g, col.b, 1.0)
	var pos: Vector3 = world_pos + Vector3(_rng.randf_range(-0.28, 0.28), 0.0, _rng.randf_range(-0.28, 0.28))
	lbl.position = pos
	lbl.visible = true
	_dmg_pool_start_y[slot] = pos.y
	_dmg_pool_age[slot] = 0.0

func spawn_melee_slash(origin_pos: Vector3, yaw_rad: float, scale_mult: float = 1.0, style: String = "basic") -> void:
	taped.emit(&"spawn_melee_slash", [origin_pos, yaw_rad, scale_mult, style])
	var is_skill: bool = (style == "skill")
	var pool: Array[Dictionary] = _skill_slash_pool if is_skill else _basic_slash_pool
	if pool.is_empty():
		return
	var idx: int = _skill_slash_cursor if is_skill else _basic_slash_cursor
	if is_skill:
		_skill_slash_cursor = (_skill_slash_cursor + 1) % pool.size()
	else:
		_basic_slash_cursor = (_basic_slash_cursor + 1) % pool.size()

	var entry: Dictionary = pool[idx]
	if not bool(entry.get("has_mesh", false)):
		return
	var root_n: Node3D = entry["root"] as Node3D
	var fwd: Vector3 = Vector3(-sin(yaw_rad), 0.0, -cos(yaw_rad))
	root_n.position = origin_pos + Vector3(0.0, 1.15, 0.0) + fwd * 0.72
	root_n.rotation = Vector3(0.0, yaw_rad - 0.55, 0.14)
	var sc: float = maxf(0.35, scale_mult * (0.56 if is_skill else 0.48))
	root_n.scale = Vector3(sc, sc, sc)
	root_n.visible = true
	entry["age"] = 0.0
	entry["base_scale"] = sc
	entry["base_yaw"] = yaw_rad
	_set_slot_tint(entry, ClientSession.active_talic_color if is_skill else Color.WHITE, 0.96)
	_restart_slot_anim(entry)

func spawn_hit_impact(
	world_pos: Vector3,
	col: Color,
	scale_mult: float = 1.0,
	is_crit: bool = false,
	is_pierce: bool = false,
	entity_id: int = 0
) -> void:
	taped.emit(&"spawn_hit_impact", [world_pos, col, scale_mult, is_crit, is_pierce, entity_id])
	var pool: Array[Dictionary] = _hit_pool
	var idx: int = 0
	if entity_id == 40072 or entity_id == 80031:
		if pool.is_empty():
			return
		if entity_id == 80031:
			idx = _wave_cursor
			_wave_cursor = (_wave_cursor + 2) % pool.size()
		else:
			idx = _hit_cursor
			_hit_cursor = (_hit_cursor + 2) % pool.size()
	elif entity_id != 0 or not legacy_preview_enabled():
		return
	elif is_pierce and not _pierce_pool.is_empty():
		pool = _pierce_pool
		idx = _pierce_cursor
		_pierce_cursor = (_pierce_cursor + 1) % pool.size()
	elif is_crit and not _crit_pool.is_empty():
		pool = _crit_pool
		idx = _crit_cursor
		_crit_cursor = (_crit_cursor + 1) % pool.size()
	else:
		if _hit_pool.is_empty():
			return
		idx = _hit_cursor
		_hit_cursor = (_hit_cursor + 2) % _hit_pool.size()

	var entry: Dictionary = pool[idx]
	if not bool(entry.get("has_mesh", false)):
		return
	var keys: PackedVector2Array = entry.get("alpha_keys", PackedVector2Array())
	if entity_id != 0 and keys.is_empty():
		return
	var root_n: Node3D = entry["root"] as Node3D
	root_n.position = world_pos
	root_n.rotation = Vector3.ZERO
	var cam: Camera3D = get_viewport().get_camera_3d()
	if bool(entry.get("billboard", true)) and cam != null and cam.global_position.distance_squared_to(world_pos) > 0.02:
		root_n.look_at_from_position(world_pos, cam.global_position, Vector3.UP)
	root_n.rotate_object_local(Vector3.FORWARD, _rng.randf_range(0.0, TAU))
	var sc: float = maxf(0.42, scale_mult) * (1.10 if is_crit else 0.95)
	if not keys.is_empty():
		var ranges: PackedVector2Array = entry["scale_ranges"]
		var sampled: PackedFloat32Array = entry["scales"]
		sampled.resize(ranges.size())
		for i: int in range(ranges.size()):
			sampled[i] = _rng.randf_range(ranges[i].x, ranges[i].y)
		entry["scales"] = sampled
		sc = sampled[0]
	root_n.scale = Vector3(sc, sc, sc)
	root_n.visible = true
	entry["age"] = 0.0
	entry["base_scale"] = sc
	_set_slot_tint(entry, col, keys[0].y if not keys.is_empty() else 0.98)
	_restart_slot_anim(entry)

func spawn_force_nova(center_pos: Vector3, entity_id: int = 0) -> void:
	taped.emit(&"spawn_force_nova", [center_pos, entity_id])
	if _nova_pool.is_empty():
		return
	var idx: int = _nova_cursor
	if entity_id == 90:
		idx = _fire_cursor
		_fire_cursor = (_fire_cursor + 2) % _nova_pool.size()
	elif entity_id == 175 or (entity_id == 0 and legacy_preview_enabled()):
		_nova_cursor = (_nova_cursor + 2) % _nova_pool.size()
	else:
		return
	var entry: Dictionary = _nova_pool[idx]
	if not bool(entry.get("has_mesh", false)) or (entity_id != 0 and float(entry["clip_sec"]) <= 0.0):
		return

	var root_n: Node3D = entry["root"] as Node3D
	root_n.position = center_pos
	root_n.rotation = Vector3.ZERO
	root_n.scale = Vector3.ONE
	root_n.visible = true
	entry["age"] = 0.0
	_set_slot_alpha(entry, 1.0)
	_restart_slot_anim(entry)

func spawn_tower_bolt(from_pos: Vector3, to_pos: Vector3, col: Color, scale_mult: float = 1.0) -> void:
	taped.emit(&"spawn_tower_bolt", [from_pos, to_pos, col, scale_mult])
	if _bolt_pool.is_empty():
		return
	var entry: Dictionary = _bolt_pool[_bolt_cursor]
	_bolt_cursor = (_bolt_cursor + 1) % _bolt_pool.size()
	if not bool(entry.get("has_mesh", false)):
		return
	var root_n: Node3D = entry["root"] as Node3D
	root_n.position = from_pos
	if from_pos.distance_squared_to(to_pos) > 0.04:
		root_n.look_at_from_position(from_pos, to_pos, Vector3.UP)
	var sc: float = maxf(0.45, scale_mult * 0.72)
	root_n.scale = Vector3(sc, sc, sc * 1.85)
	root_n.visible = true
	var dist_m: float = from_pos.distance_to(to_pos)
	entry["age"] = 0.0
	entry["dur"] = clampf(dist_m / 42.0, 0.14, 0.36)
	entry["from_pos"] = from_pos
	entry["to_pos"] = to_pos
	entry["col"] = col
	entry["base_scale"] = sc
	_set_slot_tint(entry, col, 1.0)
	_restart_slot_anim(entry)

func spawn_skill_aura(origin_pos: Vector3, col: Color, variant: String = "skill", entity_id: int = 0) -> void:
	taped.emit(&"spawn_skill_aura", [origin_pos, col, variant, entity_id])
	if not (entity_id == 59067 and variant == "shield") and not (entity_id == 0 and legacy_preview_enabled()):
		return
	var key: String = variant
	if not _aura_pools.has(key):
		return
	var pool: Array = _aura_pools[key] as Array
	if pool.is_empty():
		return
	var cur: int = int(_aura_cursors.get(key, 0))
	_aura_cursors[key] = (cur + 1) % pool.size()
	var entry: Dictionary = pool[cur] as Dictionary
	if not bool(entry.get("has_mesh", false)) or (entity_id != 0 and float(entry["clip_sec"]) <= 0.0):
		return

	var root_n: Node3D = entry["root"] as Node3D
	root_n.position = origin_pos
	root_n.rotation = Vector3.ZERO
	root_n.scale = Vector3.ONE
	root_n.visible = true
	entry["age"] = 0.0
	_set_slot_tint(entry, col, 1.0)
	_restart_slot_anim(entry)

func _tick_slash_pool(pool: Array[Dictionary], delta: float) -> void:
	for entry: Dictionary in pool:
		var age: float = float(entry["age"])
		if age < 0.0:
			continue
		age += delta
		var root_n: Node3D = entry["root"] as Node3D
		if age >= 0.34:
			entry["age"] = -1.0
			root_n.visible = false
		else:
			entry["age"] = age
			var t: float = age / 0.34
			var bsc: float = float(entry["base_scale"])
			var sc: float = bsc * (0.82 + 0.42 * (1.0 - (1.0 - t) * (1.0 - t)))
			root_n.scale = Vector3(sc, sc, sc)
			root_n.rotation.y -= delta * 4.5
			_set_slot_alpha(entry, 0.96 * (1.0 - t * t))

func _tick_hit_pool(pool: Array[Dictionary], delta: float) -> void:
	for entry: Dictionary in pool:
		var age: float = float(entry["age"])
		if age < 0.0:
			continue
		age += delta
		var root_n: Node3D = entry["root"] as Node3D
		var keys: PackedVector2Array = entry.get("alpha_keys", PackedVector2Array())
		var dur: float = keys[-1].x if not keys.is_empty() else 0.38
		if age >= dur:
			entry["age"] = -1.0
			root_n.visible = false
		else:
			entry["age"] = age
			if not keys.is_empty():
				var sampled: PackedFloat32Array = entry["scales"]
				var values: Vector2 = _hit_sample(keys, sampled, age)
				root_n.scale = Vector3.ONE * values.y
				_set_slot_alpha(entry, values.x)
			else:
				var t: float = age / dur
				var bsc: float = float(entry["base_scale"])
				root_n.scale = Vector3.ONE * bsc * (0.68 + 0.78 * (1.0 - pow(1.0 - t, 3.0)))
				_set_slot_alpha(entry, 0.98 * (1.0 - t))

func _process(delta: float) -> void:
	for i: int in range(_dmg_pool_nodes.size()):
		var age: float = _dmg_pool_age[i]
		if age < 0.0:
			continue
		age += delta
		if age >= 0.85:
			_dmg_pool_age[i] = -1.0
			_dmg_pool_nodes[i].visible = false
		else:
			_dmg_pool_age[i] = age
			var t: float = age / 0.85
			var ease_y: float = 1.0 - pow(1.0 - t, 3.0)
			var lbl: Label3D = _dmg_pool_nodes[i]
			lbl.position.y = _dmg_pool_start_y[i] + ease_y * 1.35
			lbl.modulate.a = 1.0 if age <= 0.20 else clampf(1.0 - ((age - 0.20) / 0.65), 0.0, 1.0)

	_tick_slash_pool(_basic_slash_pool, delta)
	_tick_slash_pool(_skill_slash_pool, delta)
	_tick_hit_pool(_hit_pool, delta)
	_tick_hit_pool(_crit_pool, delta)
	_tick_hit_pool(_pierce_pool, delta)

	for entry: Dictionary in _nova_pool:
		var age: float = float(entry["age"])
		if age < 0.0:
			continue
		age += delta
		var root_n: Node3D = entry["root"] as Node3D
		var clip: float = float(entry["clip_sec"])
		var dur: float = clip if clip > 0.0 else 0.92
		if age >= dur:
			entry["age"] = -1.0
			root_n.visible = false
			_step_clip(entry, -1.0)
		else:
			entry["age"] = age
			_step_clip(entry, age)

	for k_var: Variant in _aura_pools.keys():
		var pool: Array = _aura_pools[str(k_var)] as Array
		for e_var: Variant in pool:
			var entry: Dictionary = e_var as Dictionary
			var age: float = float(entry["age"])
			if age < 0.0:
				continue
			age += delta
			var root_n: Node3D = entry["root"] as Node3D
			var clip: float = float(entry["clip_sec"])
			var dur: float = clip if clip > 0.0 else 0.78
			if age >= dur:
				entry["age"] = -1.0
				root_n.visible = false
				_step_clip(entry, -1.0)
			else:
				entry["age"] = age
				_step_clip(entry, age)
				if clip <= 0.0:
					_set_slot_alpha(entry, 1.0 - age / dur)

	for entry: Dictionary in _bolt_pool:
		var age: float = float(entry["age"])
		if age < 0.0:
			continue
		age += delta
		var dur: float = maxf(0.08, float(entry.get("dur", 0.24)))
		var root_n: Node3D = entry["root"] as Node3D
		var to_p: Vector3 = entry.get("to_pos", Vector3.ZERO) as Vector3
		if age >= dur:
			entry["age"] = -1.0
			root_n.visible = false
			var b_col: Color = entry.get("col", Color.WHITE) as Color
			spawn_hit_impact(to_p, b_col, float(entry.get("base_scale", 0.8)) * 1.35, false, false)
		else:
			entry["age"] = age
			var t: float = clampf(age / dur, 0.0, 1.0)
			var from_p: Vector3 = entry.get("from_pos", Vector3.ZERO) as Vector3
			root_n.position = from_p.lerp(to_p, t)
			root_n.rotate_object_local(Vector3.FORWARD, delta * 14.0)
