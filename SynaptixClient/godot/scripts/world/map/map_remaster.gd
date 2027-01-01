## Remastered map kits: `custom_4k/maps/<map>/remaster.json` + `<map>.scn` + texture arrays per tier.
## Without a valid kit every function here does nothing and the converted map is used.
class_name MapRemaster
extends RefCounted

const KIT_ROOT: String = "res://assets/custom_4k/maps/"
const BASE_ROOT: String = "res://assets/generated/maps"
const FORMAT_VERSION: int = 1
## Closed halls live on this render layer. The sun does not light it.
const HALL_LAYER: int = 1 << 18
## The rest of the remastered map. The sun and every other light still reach it; only the hall lamps do not.
const OPEN_LAYER: int = 1 << 17
const TIER_OF_PRESET: Dictionary = {"low": "low", "medium": "low", "high": "high", "ultra": "ultra", "extreme": "ultra"}
const TIER_ORDER: Array[String] = ["low", "high", "ultra"]
const SOLID: Shader = preload("res://shaders/rf_map_remaster.gdshader")
const CUTOUT: Shader = preload("res://shaders/rf_map_remaster_mask.gdshader")
const SOLID_4K: Shader = preload("res://shaders/rf_map_remaster_4k.gdshader")
const CUTOUT_4K: Shader = preload("res://shaders/rf_map_remaster_4k_mask.gdshader")
const SOLID_LEAN: Shader = preload("res://shaders/rf_map_remaster_lean.gdshader")
const CUTOUT_LEAN: Shader = preload("res://shaders/rf_map_remaster_lean_mask.gdshader")
const CLIFF: Shader = preload("res://shaders/rf_map_cliff.gdshader")
const CLIFF_4K: Shader = preload("res://shaders/rf_map_cliff_4k.gdshader")
const CLIFF_LEAN: Shader = preload("res://shaders/rf_map_cliff_lean.gdshader")
const PEBBLES: Shader = preload("res://shaders/rf_map_pebbles.gdshader")
const GLOW: Shader = preload("res://shaders/rf_map_glow.gdshader")

static var enabled: bool = true
static var _mounted: Node3D = null

## Paths in the shape of MapLoader.resolve_asset_glb_paths, or {}.
## The directory stays `generated/maps`, so entities, sky and portals keep their one source.
static func find_kit(filename: String) -> Dictionary:
	if not enabled:
		return {}
	var map_name: String = filename.get_file().get_basename()
	var manifest: Dictionary = read_manifest(map_name)
	if manifest.is_empty():
		return {}
	var scene_res: String = KIT_ROOT + map_name + "/" + map_name + ".scn"
	if not ResourceLoader.exists(scene_res):
		return {}
	var tier: String = pick_tier(manifest, _preset())
	if tier.is_empty():
		return {}
	# One missing file would leave black surfaces, so an incomplete kit is no kit.
	var paths: Array = _array_paths(map_name, manifest, tier).values()
	if paths.is_empty():
		return {}
	for path: String in paths + [str(manifest.get("lightmap", ""))]:
		if not ResourceLoader.exists(path):
			push_warning("MapRemaster: %s is missing, using the converted map" % path)
			return {}
	return {"res": scene_res, "abs": ProjectSettings.globalize_path(scene_res), "dir_res": BASE_ROOT, "dir_abs": ProjectSettings.globalize_path(BASE_ROOT)}

static func read_manifest(map_name: String) -> Dictionary:
	var path: String = KIT_ROOT + map_name + "/remaster.json"
	if not FileAccess.file_exists(path):
		return {}
	var parsed: Variant = JSON.parse_string(FileAccess.get_file_as_string(path))
	if not parsed is Dictionary:
		return {}
	var manifest: Dictionary = parsed as Dictionary
	return manifest if int(manifest.get("format", 0)) == FORMAT_VERSION else {}

## The original of a kit scene is `generated/maps/<map>.glb`.
static func generated_twin(custom_res: String) -> String:
	if custom_res.begins_with(KIT_ROOT) and custom_res.trim_prefix(KIT_ROOT).contains("/"):
		return BASE_ROOT.path_join(custom_res.get_file().get_basename() + ".glb")
	return custom_res.replace("res://assets/custom_4k/", "res://assets/generated/")

## The wanted tier, or the next lower one that the kit has.
static func pick_tier(manifest: Dictionary, preset: String) -> String:
	var tiers: Array = manifest.get("tiers", []) as Array
	for i: int in range(TIER_ORDER.find(str(TIER_OF_PRESET.get(preset, "high"))), -1, -1):
		if tiers.has(TIER_ORDER[i]):
			return TIER_ORDER[i]
	return str(tiers[0]) if not tiers.is_empty() else ""

## Call once for every mounted map, with or without a kit. Returns the number of chunks shown.
static func apply(map_node: Node3D, map_name: String) -> int:
	_mounted = map_node
	var chunks: Array[Node] = map_node.find_children("BSPVisual_RM_*", "MeshInstance3D", true, false)
	_set_scene(map_node, not chunks.is_empty())
	if chunks.is_empty():
		return 0
	var manifest: Dictionary = read_manifest(map_name)
	var mats: Dictionary = _build_materials(map_name, manifest)
	for node: Node in map_node.find_children("Sector*", "MeshInstance3D", true, false):
		(node as MeshInstance3D).visible = false
	for node: Node in chunks:
		_dress(node as MeshInstance3D, mats, String(node.name).ends_with("_closed"))
	# Moving objects: the collider is built, now show the new mesh on the same node, so animation and culling go on.
	for node: Node in map_node.find_children("BSPObject_*", "MeshInstance3D", true, false):
		if node.has_meta("rm_mesh"):
			var mi: MeshInstance3D = node as MeshInstance3D
			mi.mesh = node.get_meta("rm_mesh") as Mesh
			_dress(mi, mats, bool(node.get_meta("rm_closed", false)))
	_add_lamps(map_node, manifest.get("lamps", []) as Array)
	_dress_pebbles(map_node, mats)
	map_node.tree_exiting.connect(_on_exit.bind(map_node), CONNECT_ONE_SHOT)
	return chunks.size()

## The big rock and wall faces, for MapLoader's own list of occluders. The graphics menu switches them like on other maps.
static func occluders(map_node: Node3D) -> Array[OccluderInstance3D]:
	var out: Array[OccluderInstance3D] = []
	for node: Node in map_node.find_children("RMOccluder*", "OccluderInstance3D", true, false):
		out.append(node as OccluderInstance3D)
	return out

## Loose stones, from MEDIUM up.
static func _dress_pebbles(map_node: Node3D, mats: Dictionary) -> void:
	var show: bool = _preset() != "low" and mats.has("G")
	var m: ShaderMaterial = null
	if show:
		var ground: ShaderMaterial = mats["G"] as ShaderMaterial
		m = ShaderMaterial.new()
		m.shader = PEBBLES
		m.set_shader_parameter("lib_col", ground.get_shader_parameter("lib_col"))
		m.set_shader_parameter("hall_gain", ground.get_shader_parameter("hall_gain"))
	for node: Node in map_node.find_children("RMPebbles_*", "MultiMeshInstance3D", true, false):
		var mi: MultiMeshInstance3D = node as MultiMeshInstance3D
		mi.visible = show
		mi.material_override = m
		mi.layers = HALL_LAYER if String(node.name).ends_with("_closed") else OPEN_LAYER

static func _dress(mi: MeshInstance3D, mats: Dictionary, closed: bool) -> void:
	for i: int in range(mi.mesh.get_surface_count()):
		var key: String = (mi.mesh as ArrayMesh).surface_get_name(i)
		mi.set_surface_override_material(i, mats.get(key, null) as Material)
	mi.layers = HALL_LAYER if closed else OPEN_LAYER

## Props and characters stand outside the lightmap. These lamps give them the light of the hall; the map itself ignores them.
static func _add_lamps(map_node: Node3D, lamps: Array) -> void:
	for l_v: Variant in lamps:
		var l: Dictionary = l_v as Dictionary
		var p: Array = l["pos"] as Array
		var c: Array = l["color"] as Array
		var lamp: OmniLight3D = OmniLight3D.new()
		lamp.name = "RMHallLamp"
		lamp.position = Vector3(float(p[0]), float(p[1]), float(p[2]))
		lamp.omni_range = float(l["range"])
		lamp.omni_attenuation = 0.0
		lamp.light_color = Color(float(c[0]), float(c[1]), float(c[2]))
		lamp.light_energy = float(l["energy"])
		lamp.light_specular = 0.3
		lamp.light_cull_mask = 0xFFFFF & ~HALL_LAYER & ~OPEN_LAYER
		lamp.shadow_enabled = false
		lamp.distance_fade_enabled = true
		lamp.distance_fade_begin = 260.0
		lamp.distance_fade_length = 60.0
		map_node.add_child(lamp, true)

static func _preset() -> String:
	var gs: Node = (Engine.get_main_loop() as SceneTree).root.get_node_or_null("GraphicsSettings")
	return str(gs.call("get_active_preset_id")) if gs != null else "high"

static func _array_paths(map_name: String, manifest: Dictionary, tier: String) -> Dictionary:
	var out: Dictionary = {}
	# Levels share files: "files" names the ones of each level, relative to the kit folder.
	var files: Dictionary = (manifest.get("files", {}) as Dictionary).get(tier, {}) as Dictionary
	for key: String in files:
		out[key] = KIT_ROOT + map_name + "/" + str(files[key])
	return out

static var _prepared: Dictionary = {}
static var _prepared_singles: Dictionary = {}
static var _prepared_blends: Array[Resource] = []

## Loads and builds the picture arrays of a map one at a time in the background, before `apply` needs them.
static func prepare(map_name: String, loader: MapLoader, seq: int) -> void:
	forget_prepared()
	var manifest: Dictionary = read_manifest(map_name)
	if manifest.is_empty():
		return
	var paths: Array = _array_paths(map_name, manifest, pick_tier(manifest, _preset())).values()
	paths.append(str(manifest.get("lightmap", "")))
	for path_v: Variant in paths:
		if loader.superseded(seq):
			forget_prepared()
			return
		var path: String = str(path_v)
		if path.is_empty() or not ResourceLoader.exists(path):
			continue
		var res: Resource = await _load_threaded_one(path, loader, seq)
		if loader.superseded(seq):
			forget_prepared()
			return
		await loader.next_frame()
		if res != null and res.has_meta("layers"):
			var layers: Array[Image] = []
			for im_v: Variant in res.get_meta("layers") as Array:
				layers.append(im_v as Image)
			var arr: Texture2DArray = Texture2DArray.new()
			if arr.create_from_images(layers) == OK:
				_prepared[path] = arr
		await loader.next_frame()
	var cliff_path: String = KIT_ROOT + map_name + "/cliff_relief.res"
	if ResourceLoader.exists(cliff_path) and not loader.superseded(seq):
		var cres: Resource = await _load_threaded_one(cliff_path, loader, seq)
		if not loader.superseded(seq) and cres != null and cres.has_meta("layers"):
			await loader.next_frame()
			_prepared_singles[cliff_path] = ImageTexture.create_from_image((cres.get_meta("layers") as Array)[0] as Image)
			await loader.next_frame()
	var blend_paths: PackedStringArray = PackedStringArray()
	for b_v: Variant in manifest.get("blend", []) as Array:
		var b: Dictionary = b_v as Dictionary
		var bp: String = BASE_ROOT.path_join(str(b["tex"]))
		if ResourceLoader.exists(bp) and not blend_paths.has(bp):
			blend_paths.append(bp)
	if not blend_paths.is_empty() and not loader.superseded(seq):
		_prepared_blends = await loader.load_in_background(blend_paths, 0.45, 0.47, seq)

static func _load_threaded_one(path: String, loader: MapLoader, seq: int) -> Resource:
	if ResourceLoader.load_threaded_request(path) != OK:
		return ResourceLoader.load(path)
	while true:
		await loader.next_frame()
		if loader.superseded(seq):
			return null
		var status: ResourceLoader.ThreadLoadStatus = ResourceLoader.load_threaded_get_status(path)
		if status == ResourceLoader.THREAD_LOAD_IN_PROGRESS:
			continue
		if status == ResourceLoader.THREAD_LOAD_LOADED:
			return ResourceLoader.load_threaded_get(path)
		return null
	return null

static func forget_prepared() -> void:
	_prepared.clear()
	_prepared_singles.clear()
	_prepared_blends.clear()

## A file holds the compressed layers as images. The array is made here, because it needs a graphics device.
static func _load_array(path: String) -> Texture2DArray:
	if _prepared.has(path):
		return _prepared[path] as Texture2DArray
	if not ResourceLoader.exists(path):
		return null
	var status: ResourceLoader.ThreadLoadStatus = ResourceLoader.load_threaded_get_status(path)
	var res: Resource = null
	if status == ResourceLoader.THREAD_LOAD_LOADED or status == ResourceLoader.THREAD_LOAD_IN_PROGRESS:
		res = ResourceLoader.load_threaded_get(path)
	else:
		res = ResourceLoader.load(path)
	if res == null or not res.has_meta("layers"):
		return null
	var layers: Array[Image] = []
	for im_v: Variant in res.get_meta("layers") as Array:
		layers.append(im_v as Image)
	var arr: Texture2DArray = Texture2DArray.new()
	return arr if arr.create_from_images(layers) == OK else null

## One picture, kept the same way as the arrays.
static func _load_single(path: String) -> ImageTexture:
	if _prepared_singles.has(path):
		return _prepared_singles[path] as ImageTexture
	var res: Resource = ResourceLoader.load(path) if ResourceLoader.exists(path) else null
	if res == null or not res.has_meta("layers"):
		return null
	return ImageTexture.create_from_image((res.get_meta("layers") as Array)[0] as Image)

static func _vec4s(rows: Array) -> PackedVector4Array:
	var out: PackedVector4Array = PackedVector4Array()
	for row_v: Variant in rows:
		var r: Array = row_v as Array
		out.append(Vector4(float(r[0]), float(r[1]), float(r[2]), float(r[3])))
	return out

static func _build_materials(map_name: String, manifest: Dictionary) -> Dictionary:
	var mats: Dictionary = {}
	var tex: Dictionary = {}
	var paths: Dictionary = _array_paths(map_name, manifest, pick_tier(manifest, _preset()))
	for key: String in paths:
		tex[key] = _load_array(str(paths[key]))
	var light: Texture2DArray = _load_array(str(manifest["lightmap"]))
	var pbr: bool = bool(manifest.get("pbr", false))
	var scales: PackedFloat32Array = PackedFloat32Array()
	for m_v: Variant in manifest.get("library_tile_m", []) as Array:
		scales.append(1.0 / float(m_v))
	var classes: Dictionary = manifest["classes"] as Dictionary
	for cls: String in classes:
		var c: Dictionary = classes[cls] as Dictionary
		for cut: bool in [false, true]:
			var m: ShaderMaterial = ShaderMaterial.new()
			if tex.has("rock_col"):
				m.shader = CUTOUT_4K if cut else SOLID_4K
				m.set_shader_parameter("rock_col", tex.get("rock_col"))
				m.set_shader_parameter("rock_nrm", tex.get("rock_nrm"))
			elif tex.has(cls + "_nrm"):
				m.shader = CUTOUT if cut else SOLID
			else:
				m.shader = CUTOUT_LEAN if cut else SOLID_LEAN
			m.set_shader_parameter("col_tex", tex.get(cls + "_col"))
			m.set_shader_parameter("nrm_tex", tex.get(cls + "_nrm"))
			m.set_shader_parameter("lib_col", tex.get("lib_col"))
			m.set_shader_parameter("lib_nrm", tex.get("lib_nrm"))
			m.set_shader_parameter("lightmap_tex", light)
			m.set_shader_parameter("pbr", pbr)
			m.set_shader_parameter("hall_gain", float(manifest.get("hall_gain", 1.0)))
			if pbr:
				m.set_shader_parameter("lib_scale", scales)
				m.set_shader_parameter("look", _vec4s(c["look"] as Array))
				m.set_shader_parameter("body", _vec4s(c["body"] as Array))
			mats[cls + ("_mask" if cut else "")] = m
	# Reshaped rock and hills ("K") use the pictures of the ground, so both meet without a line.
	if mats.has("G"):
		var ground: ShaderMaterial = mats["G"] as ShaderMaterial
		var cliff: ShaderMaterial = ground.duplicate() as ShaderMaterial
		cliff.shader = CLIFF_4K if ground.shader == SOLID_4K else (CLIFF if ground.shader == SOLID else CLIFF_LEAN)
		cliff.set_shader_parameter("cliff_tex", _load_single(KIT_ROOT + map_name + "/cliff_relief.res"))
		mats["K"] = cliff
	for b_v: Variant in manifest.get("blend", []) as Array:
		var b: Dictionary = b_v as Dictionary
		var t: Texture2D = load(BASE_ROOT.path_join(str(b["tex"]))) as Texture2D
		if bool(b["additive"]):
			var g: ShaderMaterial = ShaderMaterial.new()
			g.shader = GLOW
			g.set_shader_parameter("glow_tex", t)
			g.set_shader_parameter("gain", float(b["alpha"]))
			mats["blend:%d" % int(b["id"])] = g
		else:
			var s: StandardMaterial3D = StandardMaterial3D.new()
			s.albedo_texture = t
			s.albedo_color = Color(1.0, 1.0, 1.0, float(b["alpha"]))
			s.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
			# Tinted glass and emblems. More shine than this mirrors the sky and hides their colour.
			s.roughness = 0.7
			s.metallic_specular = 0.15
			mats["blend:%d" % int(b["id"])] = s
	return mats

static func _on_exit(map_node: Node3D) -> void:
	# A new map mounts before the old one leaves the tree. Only the last one may undo the settings.
	if _mounted == map_node:
		_set_scene(map_node, false)
		_mounted = null

## Sun off in closed halls, and the settings that depend on a remastered map.
static func _set_scene(map_node: Node3D, on: bool) -> void:
	if not map_node.is_inside_tree():
		return
	var root: Window = map_node.get_tree().root
	for node: Node in root.find_children("*", "DirectionalLight3D", true, false):
		var sun: DirectionalLight3D = node as DirectionalLight3D
		sun.light_cull_mask = (sun.light_cull_mask & ~HALL_LAYER) if on else (sun.light_cull_mask | HALL_LAYER)
	var gs: Node = root.get_node_or_null("GraphicsSettings")
	if gs != null and gs.has_method("set_remastered_map"):
		gs.call("set_remastered_map", on)
