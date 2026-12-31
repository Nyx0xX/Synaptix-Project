class_name ChefVfxPlayer
extends Node3D

## Authentic RF Online AoP 4.15 multi-layer `.EFF` timeline VFX player for Godot 4.8.
## Loads `res://assets/generated/vfx/chef_index.json` (schema v2) lazily, spawns all
## resolved `.glb` sub-layers at their metric offsets/delays/scales, upgrades `__ADD` /
## `__BRIGHT` materials to true `BLEND_MODE_ADD` + `SHADING_MODE_UNSHADED` + `CULL_DISABLED`,
## animates UV scroll tracks, and auto-frees when the timeline completes.

const CHEF_INDEX_RES: String = "res://assets/generated/vfx/chef_index.json"
const GENERATED_ROOT_RES: String = "res://assets/generated/"

static var _chef_loaded: bool = false
static var _chef_scripts: Array = []
static var _chef_by_stem: Dictionary = {}
static var _chef_by_rel: Dictionary = {}

var _pending_layers: Array[Dictionary] = []
var _active_layers: Array[Dictionary] = []
var _uv_scroll_mats: Array[Dictionary] = []
var _elapsed_s: float = 0.0
var _max_lifetime_s: float = 4.5
var _scale_mult: float = 1.0


static func _ensure_chef_index_loaded() -> void:
	if _chef_loaded:
		return
	_chef_loaded = true
	var abs_p: String = ProjectSettings.globalize_path(CHEF_INDEX_RES)
	if not FileAccess.file_exists(abs_p):
		return
	var txt: String = FileAccess.get_file_as_string(abs_p)
	if txt.is_empty():
		return
	var parsed: Variant = JSON.parse_string(txt)
	if not (parsed is Dictionary):
		return
	var doc: Dictionary = parsed as Dictionary
	var scripts_v: Variant = doc.get("scripts", [])
	if not (scripts_v is Array):
		return
	_chef_scripts = scripts_v as Array
	for item_v: Variant in _chef_scripts:
		if not (item_v is Dictionary):
			continue
		var rec: Dictionary = item_v as Dictionary
		var rel: String = str(rec.get("rel", "")).to_lower()
		var stem: String = str(rec.get("stem", "")).to_lower()
		if not rel.is_empty():
			_chef_by_rel[rel] = rec
		if not stem.is_empty() and not _chef_by_stem.has(stem):
			_chef_by_stem[stem] = rec


static func find_eff_script(query: String) -> Dictionary:
	_ensure_chef_index_loaded()
	var q: String = query.strip_edges().to_lower().replace("\\", "/")
	if q.is_empty():
		return {}
	if _chef_by_rel.has(q):
		return _chef_by_rel[q] as Dictionary
	if _chef_by_stem.has(q):
		return _chef_by_stem[q] as Dictionary
	var best_with_glbs: Dictionary = {}
	for item_v: Variant in _chef_scripts:
		if not (item_v is Dictionary):
			continue
		var rec: Dictionary = item_v as Dictionary
		var rel: String = str(rec.get("rel", "")).to_lower()
		var stem: String = str(rec.get("stem", "")).to_lower()
		if rel.find(q) != -1 or stem.find(q) != -1:
			var resolved_n: int = int(rec.get("resolved_glb_count", 0))
			if resolved_n > 0:
				return rec
			if best_with_glbs.is_empty():
				best_with_glbs = rec
	return best_with_glbs


static func upgrade_vfx_materials(root: Node, out_scroll_mats: Array[Dictionary]) -> void:
	if root is MeshInstance3D:
		var mi: MeshInstance3D = root as MeshInstance3D
		mi.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		if mi.mesh != null:
			var surf_count: int = mi.mesh.get_surface_count()
			for s_idx: int in range(surf_count):
				var orig: Material = mi.get_active_material(s_idx)
				if orig is BaseMaterial3D:
					var dup: BaseMaterial3D = orig.duplicate() as BaseMaterial3D
					var mname: String = orig.resource_name.to_upper()
					dup.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
					dup.cull_mode = BaseMaterial3D.CULL_DISABLED
					dup.depth_draw_mode = BaseMaterial3D.DEPTH_DRAW_DISABLED
					if mname.find("__OPAQUE") == -1:
						if mname.find("__ADD") != -1 or mname.find("__BRIGHT") != -1 or dup.transparency == BaseMaterial3D.TRANSPARENCY_ALPHA:
							dup.blend_mode = BaseMaterial3D.BLEND_MODE_ADD
							dup.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
					mi.set_surface_override_material(s_idx, dup)
					var vel: Vector2 = _parse_uv_scroll_tag(mname)
					if vel.length_squared() > 0.000001:
						out_scroll_mats.append({"mat": dup, "vel": vel})
	for child: Node in root.get_children():
		upgrade_vfx_materials(child, out_scroll_mats)


static func _parse_uv_scroll_tag(mat_name_upper: String) -> Vector2:
	var tag_idx: int = mat_name_upper.find("__UV_")
	if tag_idx == -1:
		return Vector2.ZERO
	var tail: String = mat_name_upper.substr(tag_idx + 5)
	var parts: PackedStringArray = tail.split("_")
	if parts.size() < 2:
		return Vector2.ZERO
	return Vector2(parts[0].to_float(), parts[1].to_float())


static func _play_first_animation(node: Node) -> void:
	if node is AnimationPlayer:
		var ap: AnimationPlayer = node as AnimationPlayer
		var anims: PackedStringArray = ap.get_animation_list()
		if not anims.is_empty():
			ap.play(StringName(anims[0]))
		return
	for child: Node in node.get_children():
		_play_first_animation(child)


static func spawn_preview(parent: Node, code: String, world_pos: Vector3, scale_mult: float = 1.0) -> Dictionary:
	var clean_c: String = code.strip_edges().to_lower()
	if clean_c.is_empty() or parent == null:
		return {"ok": false, "mode": "none", "layers": 0, "label": clean_c}

	var eff_rec: Dictionary = find_eff_script(clean_c)
	var eff_layers_v: Variant = eff_rec.get("layers", [])
	var playable_layers: Array[Dictionary] = []
	if eff_layers_v is Array:
		for lv: Variant in (eff_layers_v as Array):
			if not (lv is Dictionary):
				continue
			var ldict: Dictionary = lv as Dictionary
			var glb_rel: String = str(ldict.get("glb_rel", ""))
			if not glb_rel.is_empty():
				playable_layers.append(ldict)

	if not playable_layers.is_empty():
		var player: ChefVfxPlayer = ChefVfxPlayer.new()
		player.name = "ChefVfx_%s" % str(eff_rec.get("stem", clean_c))
		player._scale_mult = maxf(0.1, scale_mult)
		var longest: float = 2.0
		for ldict: Dictionary in playable_layers:
			var delay_s: float = maxf(0.0, float(ldict.get("delay_s", 0.0)))
			var dur_s: float = clampf(float(ldict.get("duration_s", 2.2)), 0.35, 12.0)
			longest = maxf(longest, delay_s + dur_s + 0.35)
			player._pending_layers.append(ldict)
		player._max_lifetime_s = clampf(longest, 1.5, 14.0)
		parent.add_child(player)
		player.global_position = world_pos
		player._spawn_due_layers()
		return {
			"ok": true,
			"mode": "chef_eff",
			"layers": playable_layers.size(),
			"label": str(eff_rec.get("rel", clean_c)),
			"node": player,
		}

	# Fallback: single `.r3e` `.glb` from CorpusCatalog with authentic additive material upgrade
	var vfx_res: String = CorpusCatalog.resolve_asset_with_fallback("vfx", clean_c, "")
	if vfx_res.is_empty():
		return {"ok": false, "mode": "missing", "layers": 0, "label": clean_c}
	var vfx_scene: Node3D = MapLoader.load_glb_scene_static(vfx_res, ProjectSettings.globalize_path(vfx_res))
	if vfx_scene == null:
		return {"ok": false, "mode": "load_failed", "layers": 0, "label": clean_c}

	var single_player: ChefVfxPlayer = ChefVfxPlayer.new()
	single_player.name = "CorpusVfx_%s" % clean_c
	single_player._max_lifetime_s = 4.5
	single_player._scale_mult = maxf(0.1, scale_mult)
	parent.add_child(single_player)
	single_player.global_position = world_pos
	single_player.add_child(vfx_scene)
	vfx_scene.scale = Vector3.ONE * single_player._scale_mult
	upgrade_vfx_materials(vfx_scene, single_player._uv_scroll_mats)
	_play_first_animation(vfx_scene)
	return {
		"ok": true,
		"mode": "single_r3e",
		"layers": 1,
		"label": clean_c,
		"node": single_player,
	}


func _spawn_due_layers() -> void:
	var remaining: Array[Dictionary] = []
	for ldict: Dictionary in _pending_layers:
		var delay_s: float = maxf(0.0, float(ldict.get("delay_s", 0.0)))
		if _elapsed_s + 0.0001 < delay_s:
			remaining.append(ldict)
			continue
		var glb_rel: String = str(ldict.get("glb_rel", ""))
		if glb_rel.is_empty():
			continue
		var res_p: String = GENERATED_ROOT_RES + glb_rel
		var abs_p: String = ProjectSettings.globalize_path(res_p)
		if not FileAccess.file_exists(abs_p):
			continue
		var layer_scene: Node3D = MapLoader.load_glb_scene_static(res_p, abs_p)
		if layer_scene == null:
			continue
		var off_v: Variant = ldict.get("offset_m", [0.0, 0.0, 0.0])
		var pos: Vector3 = Vector3.ZERO
		if off_v is Array and (off_v as Array).size() >= 3:
			var arr: Array = off_v as Array
			pos = Vector3(float(arr[0]), float(arr[1]), float(arr[2]))
		var sc: float = clampf(float(ldict.get("scale", 1.0)), 0.1, 10.0) * _scale_mult
		var dur_s: float = clampf(float(ldict.get("duration_s", 2.2)), 0.35, 12.0)
		layer_scene.position = pos
		layer_scene.scale = Vector3.ONE * sc
		add_child(layer_scene)
		upgrade_vfx_materials(layer_scene, _uv_scroll_mats)
		_play_first_animation(layer_scene)
		_active_layers.append({"node": layer_scene, "expire_s": _elapsed_s + dur_s})
	_pending_layers = remaining


func _process(delta: float) -> void:
	_elapsed_s += delta
	if not _pending_layers.is_empty():
		_spawn_due_layers()
	for entry: Dictionary in _uv_scroll_mats:
		var mat_v: Variant = entry.get("mat")
		var vel_v: Variant = entry.get("vel")
		if mat_v is BaseMaterial3D and vel_v is Vector2:
			var bmat: BaseMaterial3D = mat_v as BaseMaterial3D
			var vel: Vector2 = vel_v as Vector2
			bmat.uv1_offset += Vector3(vel.x * delta, vel.y * delta, 0.0)
	var alive: Array[Dictionary] = []
	for act: Dictionary in _active_layers:
		var exp_s: float = float(act.get("expire_s", _max_lifetime_s))
		var nd_v: Variant = act.get("node")
		if _elapsed_s >= exp_s:
			if nd_v is Node and is_instance_valid(nd_v as Node):
				(nd_v as Node).queue_free()
		else:
			alive.append(act)
	_active_layers = alive
	if _elapsed_s >= _max_lifetime_s or (_pending_layers.is_empty() and _active_layers.is_empty() and _elapsed_s >= 0.5):
		queue_free()
