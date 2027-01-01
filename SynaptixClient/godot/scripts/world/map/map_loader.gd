class_name MapLoader
extends Node3D
## Streaming Map Loader, BSP Collision/Occluder Builder & Clamped Mosaic Terrain Shader Binder
## (`world/map/map_loader.gd`).
## - Asset Resolution Priority: `res://assets/custom_4k/<sub_folder>/` > `res://assets/generated/<sub_folder>/`
##   > `res://../converted_assets/<sub_folder>/` (protecting future Blender 4K remasters).
## - Automatically binds `rf_map_lightmap_detail_clamp.gdshader` (`repeat_disable` + half-texel safe UV)
##   to mosaic terrain patches (`UV0 in [-0.02, 1.02]` or `bmd_f*` / `bella_floor*`) to eliminate
##   texture wrap seam lines across terrain macro-tiles, while preserving `repeat_enable` on tiled meshes.
## - Supports both synchronous initial mount (`load_map_sync`) and a map change built in small steps behind
##   the transition picture (`request_map_load_async`).

signal map_loaded(map_name: String, info: Dictionary)

const MapLightmapDetailShader: Shader = preload("res://shaders/rf_map_lightmap_detail.gdshader")
const MapLightmapDetailDoubleShader: Shader = preload("res://shaders/rf_map_lightmap_detail_double.gdshader")
const MapLightmapDetailClampShader: Shader = preload("res://shaders/rf_map_lightmap_detail_clamp.gdshader")
const TerrainSplatShader: Shader = preload("res://shaders/rf_terrain_splat.gdshader")
const LavaSurfaceShader: Shader = preload("res://shaders/rf_lava_surface.gdshader")
const RealisticWaterShader: Shader = preload("res://shaders/rf_realistic_water.gdshader")

const WallEdits: GDScript = preload("res://scripts/world/map/wall_edits.gd")

const WATER_WAVES_PATH: String = "res://assets/atmosphere/water_waves.res"
const LAVA_CRUST_PATH: String = "res://assets/atmosphere/lava_crust.res"

const LAVA_MAP_SIZE: int = 256
const WAKE_POINTS: int = 8
const WAKE_SPACING: float = 0.85
const WAKE_LIFE_SEC: float = 2.4

const SMALL_PROP_DIAG_METERS: float = 22.0
const MAX_OCCLUDER_FACES_PER_SECTOR: int = 12000

const DEFAULT_MAP_SPAWNS: Dictionary = {
	"NeutralBS1": Vector3(4.64, 118.0, -97.94),
	"NeutralCS1": Vector3(0.0, 120.0, 0.0),
	"NeutralAS1": Vector3(0.0, 120.0, 0.0),
	"Sette": Vector3(0.0, 120.0, 0.0),
}

var active_map_name: String = ""
var active_dir_res: String = ""
var active_dir_abs: String = ""
var active_env_data: Dictionary = {}

var small_prop_count: int = 0
var occluder_count: int = 0
var collision_sector_count: int = 0
var lightmap_bound_surfaces: int = 0
var clamped_terrain_surfaces: int = 0
var splat_terrain_surfaces: int = 0
var water_volume_count: int = 0
var lava_volume_count: int = 0
var fluid_zones: Array[Dictionary] = []

var _mounted_map_node: Node3D = null
var _prop_meshes: Array[MeshInstance3D] = []
var _occluder_nodes: Array[OccluderInstance3D] = []
var _map_shader_cache: Dictionary = {}
var _water_shader_mats: Array[ShaderMaterial] = []
var _water_ripple_events: Array[Vector4] = []
var _water_ripple_cursor: int = 0
var _water_cells: Dictionary[Vector2i, Array] = {}
var _bank_steps: int = 1
var _water_clock: float = 0.0
var _water_rain: float = -1.0
var _wake_level: float = 0.0
## 1 in wide country, 0 in a cave with walls close by. Covered water there mirrors no sky.
var _daylight: float = 1.0
var _daylight_shown: float = -1.0
var _free_view: PackedFloat32Array = PackedFloat32Array()
var _sky_ray: int = 0
var _wake_y: float = -9999.0
var _wake_path: Array[Vector4] = []   # x, z, moment, speed. Newest first
var _wake_shown: bool = false
var _lava_map: ImageTexture = null
var _lava_rect: Vector4 = Vector4.ZERO
static var _surface_textures: Dictionary[String, ImageTexture] = {}
var _active_map_aabb: AABB = AABB()
var _pending_from_map: String = ""
var _pending_arrival_dm: String = "" 

var _async_active: bool = false

static func resolve_asset_glb_paths(sub_folder: String, filename: String) -> Dictionary:
	if sub_folder == "maps":
		var kit: Dictionary = MapRemaster.find_kit(filename)
		if not kit.is_empty():
			return kit
	var custom_dir_res: String = "res://assets/custom_4k/" + sub_folder
	var custom_dir_abs: String = ProjectSettings.globalize_path(custom_dir_res)
	var custom_exact: String = MapCatalog.resolve_exact_filename(custom_dir_abs, filename)
	var custom_res: String = custom_dir_res.path_join(custom_exact)
	var custom_abs: String = custom_dir_abs.path_join(custom_exact)
	if FileAccess.file_exists(custom_abs) or ResourceLoader.exists(custom_res):
		return {"res": custom_res, "abs": custom_abs, "dir_res": custom_dir_res, "dir_abs": custom_dir_abs}

	var gen_dir_res: String = "res://assets/generated/" + sub_folder
	var gen_dir_abs: String = ProjectSettings.globalize_path(gen_dir_res)
	var gen_exact: String = MapCatalog.resolve_exact_filename(gen_dir_abs, filename)
	var gen_res: String = gen_dir_res.path_join(gen_exact)
	var gen_abs: String = gen_dir_abs.path_join(gen_exact)
	if FileAccess.file_exists(gen_abs) or ResourceLoader.exists(gen_res):
		return {"res": gen_res, "abs": gen_abs, "dir_res": gen_dir_res, "dir_abs": gen_dir_abs}

	var fb_dir_abs: String = ProjectSettings.globalize_path("res://../converted_assets/" + sub_folder)
	var fb_exact: String = MapCatalog.resolve_exact_filename(fb_dir_abs, filename)
	var fallback_abs: String = fb_dir_abs.path_join(fb_exact)
	return {"res": "", "abs": fallback_abs, "dir_res": "", "dir_abs": fb_dir_abs}

static func actor_bounds(paths: Dictionary) -> AABB:
	var source: String = str(paths["res"])
	if source.is_empty():
		source = str(paths["abs"])
	var path: String = source.get_basename() + ".bbx.json"
	if not FileAccess.file_exists(path):
		return AABB()
	var record: Variant = JSON.parse_string(FileAccess.get_file_as_string(path))
	if not record is Dictionary:
		return AABB()
	var lo: Array = (record as Dictionary).get("minimum_m", []) as Array
	var hi: Array = (record as Dictionary).get("maximum_m", []) as Array
	if lo.size() != 3 or hi.size() != 3:
		return AABB()
	var corner: Vector3 = Vector3(float(lo[0]), float(lo[1]), float(lo[2]))
	var size: Vector3 = Vector3(float(hi[0]), float(hi[1]), float(hi[2])) - corner
	if not corner.is_finite() or not size.is_finite() or size[size.min_axis_index()] <= 0.0:
		return AABB()
	return AABB(corner, size)

static func load_glb_scene_static(res_path: String, abs_fallback_path: String, allow_fallback: bool = true) -> Node3D:
	if not res_path.is_empty() and ResourceLoader.exists(res_path):
		var packed: Resource = ResourceLoader.load(res_path)
		if packed is PackedScene:
			var inst: Node = (packed as PackedScene).instantiate()
			if inst is Node3D:
				return inst as Node3D
	var check_abs: String = ProjectSettings.globalize_path(res_path) if not res_path.is_empty() else ""
	var target_file: String = check_abs if (not check_abs.is_empty() and FileAccess.file_exists(check_abs)) else abs_fallback_path
	if not target_file.is_empty() and FileAccess.file_exists(target_file):
		var gltf: GLTFDocument = GLTFDocument.new()
		var state: GLTFState = GLTFState.new()
		if gltf.append_from_file(target_file, state) == OK:
			var node: Node = gltf.generate_scene(state)
			if node is Node3D:
				return node as Node3D
	if allow_fallback and res_path.begins_with("res://assets/custom_4k/"):
		var generated: String = MapRemaster.generated_twin(res_path)
		return load_glb_scene_static(generated, ProjectSettings.globalize_path(generated))
	return null

static func load_texture_with_fallback(res_path: String, abs_path: String) -> Texture2D:
	if not res_path.is_empty() and ResourceLoader.exists(res_path):
		var loaded: Resource = ResourceLoader.load(res_path)
		if loaded is Texture2D:
			return loaded as Texture2D
	var check_abs: String = ProjectSettings.globalize_path(res_path) if not res_path.is_empty() else ""
	var target_file: String = check_abs if (not check_abs.is_empty() and FileAccess.file_exists(check_abs)) else abs_path
	if not target_file.is_empty() and FileAccess.file_exists(target_file):
		var img: Image = Image.new()
		if img.load(target_file) == OK:
			return ImageTexture.create_from_image(img)
	if res_path.begins_with("res://assets/custom_4k/"):
		var generated: String = res_path.replace("res://assets/custom_4k/", "res://assets/generated/")
		return load_texture_with_fallback(generated, ProjectSettings.globalize_path(generated))
	return null

func _ready() -> void:
	GraphicsSettings.settings_changed.connect(_on_graphics_changed)
	_on_graphics_changed(GraphicsSettings.get_effective_config(), {}, GraphicsSettings.smart_war_override_active)

## Bank reflections follow the graphics tier. Smart Mode counts as one tier lower, as in the sky.
func _on_graphics_changed(effective: Dictionary, _saved: Dictionary, smart_active: bool) -> void:
	var tier: int = int(effective.get("atmo_tier", 2)) - (1 if smart_active else 0)
	_bank_steps = 0 if tier <= 0 else (1 if tier <= 2 else 2)
	for wmat: ShaderMaterial in _water_shader_mats:
		if is_instance_valid(wmat):
			wmat.set_shader_parameter("bank_steps", _bank_steps)

## One ray per tick, twelve directions in turn, low and high over the horizon.
func _physics_process(delta: float) -> void:
	if _water_shader_mats.is_empty():
		return
	var cam: Camera3D = get_viewport().get_camera_3d()
	if cam == null:
		return
	if _free_view.size() != 12:
		_free_view.resize(12)
		_free_view.fill(200.0)
	var turn: float = TAU * float(_sky_ray) / 12.0
	var way: Vector3 = Vector3(cos(turn), 0.22 if _sky_ray % 2 == 0 else 0.55, sin(turn)).normalized()
	var query: PhysicsRayQueryParameters3D = PhysicsRayQueryParameters3D.create(cam.global_position, cam.global_position + way * 200.0, 2)
	query.hit_back_faces = true
	var hit: Dictionary = get_world_3d().direct_space_state.intersect_ray(query)
	_free_view[_sky_ray] = 200.0 if hit.is_empty() else cam.global_position.distance_to(hit["position"] as Vector3)
	_sky_ray = (_sky_ray + 1) % 12
	var room: float = 0.0
	for metres: float in _free_view:
		room += metres / 12.0
	_daylight = move_toward(_daylight, smoothstep(28.0, 75.0, room), delta * 1.2)
	var value: float = snappedf(_daylight, 0.02)
	if value != _daylight_shown:
		_daylight_shown = value
		for wmat: ShaderMaterial in _water_shader_mats:
			wmat.set_shader_parameter("daylight", value)

func is_async_loading() -> bool:
	return _async_active or not loading_map.is_empty()

func mounted_pieces() -> Array[Node]:
	var out: Array[Node] = []
	if _mounted_map_node != null and is_instance_valid(_mounted_map_node):
		out.append_array(_mounted_map_node.find_children("*", "MeshInstance3D", true, false))
		out.append_array(_mounted_map_node.find_children("*", "MultiMeshInstance3D", true, false))
	return out

func get_prop_meshes() -> Array[MeshInstance3D]:
	return _prop_meshes

func get_occluder_nodes() -> Array[OccluderInstance3D]:
	return _occluder_nodes

func has_realistic_water() -> bool:
	return not _water_shader_mats.is_empty()

func get_active_map_aabb() -> AABB:
	return _active_map_aabb

func apply_graphics_policy(prop_cull: float, prop_shadow_mode: GeometryInstance3D.ShadowCastingSetting, occ_on: bool) -> void:
	for prop_mi: MeshInstance3D in _prop_meshes:
		if is_instance_valid(prop_mi):
			prop_mi.cast_shadow = prop_shadow_mode
			prop_mi.visibility_range_end = maxf(0.0, prop_cull)
			prop_mi.visibility_range_end_margin = 14.0 if prop_cull > 0.0 else 0.0
	for occ: OccluderInstance3D in _occluder_nodes:
		if is_instance_valid(occ):
			occ.visible = occ_on

func clear_map() -> void:
	_prop_meshes.clear()
	_occluder_nodes.clear()
	_map_shader_cache.clear()
	_water_shader_mats.clear()
	_water_ripple_events.clear()
	_water_ripple_cursor = 0
	_water_cells.clear()
	_water_rain = -1.0
	_wake_level = 0.0
	_daylight_shown = -1.0
	_free_view.fill(200.0)
	_wake_path.clear()
	_wake_shown = false
	_lava_map = null
	_lava_rect = Vector4.ZERO
	fluid_zones.clear()
	small_prop_count = 0
	occluder_count = 0
	collision_sector_count = 0
	lightmap_bound_surfaces = 0
	clamped_terrain_surfaces = 0
	splat_terrain_surfaces = 0
	water_volume_count = 0
	lava_volume_count = 0
	_active_map_aabb = AABB()
	active_env_data = {}
	if _mounted_map_node != null and is_instance_valid(_mounted_map_node):
		_mounted_map_node.queue_free()
	_mounted_map_node = null

func load_map_sync(map_name: String, from_map: String = "", arrival_dm: String = "") -> Dictionary:
	# Replacing a load that is still being built: give the 3D picture and the screen back
	if not loading_map.is_empty() and transition != null:
		get_viewport().disable_3d = false
		transition.call("finish")
	_load_seq += 1
	_async_active = false
	loading_map = ""
	_pending_from_map = from_map
	_pending_arrival_dm = arrival_dm
	var paths: Dictionary = resolve_asset_glb_paths("maps", map_name + ".glb")
	var res_p: String = str(paths.get("res", ""))
	var abs_p: String = str(paths.get("abs", ""))
	var dir_res: String = str(paths.get("dir_res", ""))
	var dir_abs: String = str(paths.get("dir_abs", ""))

	var map_node: Node3D = load_glb_scene_static(res_p, abs_p)
	if map_node == null:
		return {"ok": false, "map_name": map_name}
	return _finalize_mounted_map(map_name, dir_res, dir_abs, map_node)

## Set by the owner of the screen between two maps. With it, a map change is built in small steps.
var transition: CanvasLayer = null
## The map being built now. Empty when nothing loads.
var loading_map: String = ""
## True while the map that `map_loaded` announces was built in steps: the listener should go on in steps.
var stepping: bool = false
## Time for building per frame. Kept tight so script work + engine sync never crosses 100 ms.
const STEP_BUDGET_USEC: int = 10000
var _load_seq: int = 0
var _step_began_usec: int = 0

func request_map_load_async(map_name: String, from_map: String = "", arrival_dm: String = "") -> bool:
	_pending_from_map = from_map
	_pending_arrival_dm = arrival_dm
	var paths: Dictionary = resolve_asset_glb_paths("maps", map_name + ".glb")
	var res_p: String = str(paths.get("res", ""))

	if transition != null and not res_p.is_empty() and ResourceLoader.exists(res_p):
		_load_seq += 1
		_async_active = true
		loading_map = map_name
		transition.call("begin", map_name, MapCatalog.get_display_name(map_name))
		_load_in_steps(_load_seq, map_name, paths)
		return true

	# Fallback to immediate sync mount when resource isn't pre-imported into `.godot/imported/`
	var res: Dictionary = load_map_sync(map_name, from_map, arrival_dm)
	return bool(res.get("ok", false))

## True when the load `seq` was replaced by a newer one.
func superseded(seq: int) -> bool:
	return seq != _load_seq or not is_inside_tree()

func current_load() -> int:
	return _load_seq

## Call between two pieces of work: waits for the next frame once this frame's time is used.
func breathe() -> void:
	if Time.get_ticks_usec() - _step_began_usec < STEP_BUDGET_USEC:
		return
	await get_tree().process_frame
	_step_began_usec = Time.get_ticks_usec()

func next_frame() -> void:
	await get_tree().process_frame
	_step_began_usec = Time.get_ticks_usec()

## Loads `paths` in the background, a few at a time so that the picture keeps moving, and returns them. Whoever
## holds the result keeps them in memory, so that the later `load()` of each costs nothing.
func load_in_background(paths: PackedStringArray, from: float, to: float, seq: int, max_in_flight: int = 4) -> Array[Resource]:
	var held: Array[Resource] = []
	var waiting: Array[String] = []
	var next: int = 0
	var done: int = 0
	var cap: int = maxi(1, max_in_flight)
	while done < paths.size():
		if superseded(seq):
			return held
		while next < paths.size() and waiting.size() < cap:
			if ResourceLoader.load_threaded_request(paths[next]) == OK:
				waiting.append(paths[next])
			else:
				done += 1
			next += 1
		await next_frame()
		var harvest_start: int = Time.get_ticks_usec()
		var harvested: int = 0
		for path: String in waiting.duplicate():
			var status: ResourceLoader.ThreadLoadStatus = ResourceLoader.load_threaded_get_status(path)
			if status == ResourceLoader.THREAD_LOAD_IN_PROGRESS:
				continue
			if status == ResourceLoader.THREAD_LOAD_LOADED:
				held.append(ResourceLoader.load_threaded_get(path))
				harvested += 1
			waiting.erase(path)
			done += 1
			if harvested >= 2 and Time.get_ticks_usec() - harvest_start >= STEP_BUDGET_USEC:
				break
		if seq == _load_seq:
			transition.call("set_progress", lerpf(from, to, float(done) / paths.size()))
	return held

func _load_in_steps(seq: int, map_name: String, paths: Dictionary) -> void:
	var res_p: String = str(paths.get("res", ""))
	var dir_res: String = str(paths.get("dir_res", ""))
	var dir_abs: String = str(paths.get("dir_abs", ""))
	var from_map: String = _pending_from_map
	var arrival_dm: String = _pending_arrival_dm

	while bool(transition.call("is_running")) and not bool(transition.call("is_covering")):
		await next_frame()
		if superseded(seq):
			return
	get_viewport().disable_3d = true
	await next_frame()
	if superseded(seq):
		return

	await _release_in_steps(seq)
	if superseded(seq):
		return
	var held: Array[Resource] = await load_in_background(PackedStringArray([res_p]), 0.04, 0.25, seq, 1)
	if superseded(seq):
		return
	await next_frame()
	if superseded(seq):
		return
	var map_node: Node3D = null
	if not held.is_empty() and held[0] is PackedScene:
		map_node = (held[0] as PackedScene).instantiate() as Node3D
	if map_node == null:
		_async_active = false
		loading_map = ""
		get_viewport().disable_3d = false
		load_map_sync(map_name, from_map, arrival_dm)
		transition.call("finish")
		return
	_pending_from_map = from_map
	_pending_arrival_dm = arrival_dm
	await next_frame()
	if superseded(seq):
		map_node.free()
		return

	# The pieces of the map are taken off and put back a few per frame, so no single frame has to take in all of them.
	var parts: Array[Node] = []
	var holder: Node = map_node
	while holder.get_child_count() == 1 and holder.get_child(0).get_child_count() > 1:
		holder = holder.get_child(0)
	for child: Node in holder.get_children():
		parts.append(child)
		holder.remove_child(child)

	_begin_mount(map_name, dir_res, dir_abs, map_node)
	dir_res = active_dir_res
	dir_abs = active_dir_abs
	await next_frame()
	var added_this_frame: int = 0
	for i: int in range(parts.size()):
		holder.add_child(parts[i])
		added_this_frame += 1
		if added_this_frame >= 48:
			added_this_frame = 0
			await next_frame()
		else:
			await breathe()
		if superseded(seq):
			for j: int in range(i + 1, parts.size()):
				parts[j].free()
			return
	transition.call("set_progress", 0.32)
	_active_map_aabb = _compute_map_world_aabb(map_node)
	await next_frame()
	if superseded(seq):
		return

	var todo: Array[Node] = [map_node]
	var meshes: Array[MeshInstance3D] = []
	while not todo.is_empty():
		var node: Node = todo.pop_front()
		if node is MeshInstance3D:
			meshes.append(node as MeshInstance3D)
		todo = node.get_children() + todo
	for i: int in range(meshes.size()):
		var mi: MeshInstance3D = meshes[i]
		var heavy_col: bool = not mi.name.begins_with("BSPVisual_") and not mi.name.begins_with("BSPProps_")
		if heavy_col:
			await _collide_mesh_stepped(mi)
			await breathe()
		else:
			_collide_mesh(mi)
			if (i + 1) % 64 == 0:
				await breathe()
		if superseded(seq):
			return
		transition.call("set_progress", lerpf(0.32, 0.42, float(i + 1) / maxi(1, meshes.size())))
	_draw_lava_map()
	await next_frame()
	if superseded(seq):
		return
	_build_wall_lines(map_node)
	await next_frame()
	if superseded(seq):
		return
	_play_object_tracks(map_node)
	var surf_tex: Array[Resource] = await _preload_surface_textures(dir_res, dir_abs, seq)
	if superseded(seq):
		surf_tex.clear()
		return
	_bind_surfaces(map_node, dir_res, dir_abs)
	surf_tex.clear()
	await next_frame()
	if superseded(seq):
		return
	await MapRemaster.prepare(map_name, self, seq)
	if superseded(seq):
		MapRemaster.forget_prepared()
		return
	transition.call("set_progress", 0.47)
	await next_frame()

	stepping = true
	_async_active = false
	_finish_mount(map_name, dir_res, dir_abs, map_node)
	stepping = false
	MapRemaster.forget_prepared()

## Takes the old map away piece by piece, before the new one comes in: one map in memory, and no long frame.
func _release_in_steps(seq: int) -> void:
	if _mounted_map_node == null or not is_instance_valid(_mounted_map_node):
		return
	var old: Node3D = _mounted_map_node
	_release_overrides(old)
	_water_shader_mats.clear()
	_prop_meshes.clear()
	_occluder_nodes.clear()
	await free_in_steps(old.find_children("*", "MeshInstance3D", true, false))
	if not superseded(seq):
		clear_map()
		await next_frame()

func free_in_steps(nodes: Array) -> void:
	nodes.reverse()
	var freed_this_frame: int = 0
	for node_v: Variant in nodes:
		if is_instance_valid(node_v):
			(node_v as Node).free()
			freed_this_frame += 1
			if freed_this_frame >= 24:
				freed_this_frame = 0
				await next_frame()
			else:
				await breathe()

func _preload_surface_textures(dir_res: String, dir_abs: String, seq: int) -> Array[Resource]:
	if dir_res.is_empty():
		return []
	var files: PackedStringArray = PackedStringArray()
	var lgt_rel_raw: String = str(active_env_data.get("lightmap_atlas_rel", "")) if active_env_data.get("lightmap_atlas_rel") != null else ""
	var det_rel_raw: String = str(active_env_data.get("detail_grain_rel", "")) if active_env_data.get("detail_grain_rel") != null else ""
	if not lgt_rel_raw.is_empty():
		var lgt_p: String = dir_res.path_join(MapCatalog.resolve_exact_rel_path(dir_abs, lgt_rel_raw))
		if ResourceLoader.exists(lgt_p):
			files.append(lgt_p)
	if not det_rel_raw.is_empty():
		var det_p: String = dir_res.path_join(MapCatalog.resolve_exact_rel_path(dir_abs, det_rel_raw))
		if ResourceLoader.exists(det_p) and not files.has(det_p):
			files.append(det_p)
	if files.is_empty():
		return []
	return await load_in_background(files, 0.42, 0.44, seq, 2)

func finish_loading(seq: int) -> void:
	if seq == _load_seq:
		loading_map = ""

func _finalize_mounted_map(map_name: String, dir_res: String, dir_abs: String, map_node: Node3D) -> Dictionary:
	_begin_mount(map_name, dir_res, dir_abs, map_node)
	dir_res = active_dir_res
	dir_abs = active_dir_abs
	_active_map_aabb = _compute_map_world_aabb(map_node)
	_optimize_and_collide_map_recursive(map_node)
	_draw_lava_map()
	_build_wall_lines(map_node)
	_play_object_tracks(map_node)
	_bind_surfaces(map_node, dir_res, dir_abs)
	return _finish_mount(map_name, dir_res, dir_abs, map_node)

func _begin_mount(map_name: String, dir_res: String, dir_abs: String, map_node: Node3D) -> void:
	clear_map()
	active_map_name = map_name
	active_dir_res = dir_res
	active_dir_abs = dir_abs

	map_node.name = "ConvertedHQMap_" + map_name
	add_child(map_node)
	_mounted_map_node = map_node
	map_node.tree_exiting.connect(_release_overrides.bind(map_node), CONNECT_ONE_SHOT)

	var env_fname: String = MapCatalog.resolve_exact_filename(dir_abs, map_name + "_environment.json")
	var env_json_abs: String = dir_abs.path_join(env_fname)
	if dir_res.begins_with("res://assets/custom_4k/") and not FileAccess.file_exists(env_json_abs):
		dir_res = "res://assets/generated/maps"
		dir_abs = ProjectSettings.globalize_path(dir_res)
		active_dir_res = dir_res
		active_dir_abs = dir_abs
		env_fname = MapCatalog.resolve_exact_filename(dir_abs, map_name + "_environment.json")
		env_json_abs = dir_abs.path_join(env_fname)
	if FileAccess.file_exists(env_json_abs):
		var txt: String = FileAccess.get_file_as_string(env_json_abs)
		var parsed: Variant = JSON.parse_string(txt)
		if typeof(parsed) == TYPE_DICTIONARY:
			active_env_data = parsed as Dictionary

func _bind_surfaces(map_node: Node3D, dir_res: String, dir_abs: String) -> void:
	# Bind single-atlas baked lightmap and optional detail grain
	# and Episode 2.2+ multi-layer splat terrain shaders (`Exile_Land`, `Mountain_Beast`).
	var lgt_rel_raw: String = str(active_env_data.get("lightmap_atlas_rel", "")) if active_env_data.get("lightmap_atlas_rel") != null else ""
	var det_rel_raw: String = str(active_env_data.get("detail_grain_rel", "")) if active_env_data.get("detail_grain_rel") != null else ""
	var lgt_rel: String = MapCatalog.resolve_exact_rel_path(dir_abs, lgt_rel_raw) if not lgt_rel_raw.is_empty() else ""
	var det_rel: String = MapCatalog.resolve_exact_rel_path(dir_abs, det_rel_raw) if not det_rel_raw.is_empty() else ""
	if not det_rel.is_empty():
		var lgt_tex: Texture2D = null
		if not lgt_rel.is_empty():
			lgt_tex = load_texture_with_fallback(
				dir_res.path_join(lgt_rel) if not dir_res.is_empty() else "",
				dir_abs.path_join(lgt_rel)
			)
		if lgt_tex == null:
			var white_img: Image = Image.create(1, 1, false, Image.FORMAT_RGBA8)
			white_img.fill(Color(0.5, 0.5, 0.5, 1.0))
			lgt_tex = ImageTexture.create_from_image(white_img)
		var det_tex: Texture2D = load_texture_with_fallback(
			dir_res.path_join(det_rel) if not dir_res.is_empty() else "",
			dir_abs.path_join(det_rel)
		)
		if lgt_tex != null and det_tex != null:
			_bind_lightmap_and_detail_shader_recursive(map_node, lgt_tex, det_tex)

func _finish_mount(map_name: String, dir_res: String, dir_abs: String, map_node: Node3D) -> Dictionary:
	MapRemaster.apply(map_node, map_name)
	for occ: OccluderInstance3D in MapRemaster.occluders(map_node):
		_occluder_nodes.append(occ)
		occluder_count += 1

	var map_aabb: AABB = _active_map_aabb
	var spawn_info: Dictionary = _resolve_spawn_info(map_name, dir_abs, map_node, active_env_data, map_aabb, _pending_from_map, _pending_arrival_dm)
	_pending_from_map = ""
	_pending_arrival_dm = ""
	var spawn_hint: Vector3 = spawn_info.get("pos", Vector3.ZERO) as Vector3
	var spawn_yaw_deg: float = float(spawn_info.get("yaw_deg", 0.0))
	var spawn_code: String = str(spawn_info.get("dm_code", ""))
	var info: Dictionary = {
		"ok": true,
		"map_name": map_name,
		"dir_res": dir_res,
		"dir_abs": dir_abs,
		"env_data": active_env_data,
		"spawn_hint": spawn_hint,
		"spawn_yaw_deg": spawn_yaw_deg,
		"spawn_code": spawn_code,
		"map_aabb": map_aabb,
		"fluid_zones": fluid_zones,
		"water_volume_count": water_volume_count,
		"lava_volume_count": lava_volume_count,
		"splat_terrain_surfaces": splat_terrain_surfaces,
	}
	map_loaded.emit(map_name, info)
	return info


func _compute_map_world_aabb(map_node: Node3D) -> AABB:
	var combined: AABB = AABB()
	var has_any: bool = false
	var stack: Array[Node] = [map_node]
	while not stack.is_empty():
		var cur: Node = stack.pop_back()
		if cur is MeshInstance3D:
			var mi: MeshInstance3D = cur as MeshInstance3D
			if mi.mesh != null:
				var local_ab: AABB = mi.mesh.get_aabb()
				var world_ab: AABB = mi.global_transform * local_ab
				if not has_any:
					combined = world_ab
					has_any = true
				else:
					combined = combined.merge(world_ab)
		for ch: Node in cur.get_children():
			stack.append(ch)
	return combined

func _resolve_spawn_info(
	map_name: String,
	dir_abs: String,
	map_node: Node3D,
	env_data: Dictionary,
	map_aabb: AABB,
	from_map: String,
	arrival_dm: String
) -> Dictionary:
	var arrivals_var: Variant = env_data.get("arrivals", [])
	var arrivals: Array = arrivals_var as Array if arrivals_var is Array else []
	var want_dm: String = arrival_dm.strip_edges().to_lower()
	var want_from: String = from_map.strip_edges().to_lower()

	# Step 1: Exact arrival_dm match in arrivals[]
	if not want_dm.is_empty():
		for a_var: Variant in arrivals:
			if a_var is Dictionary:
				var ad: Dictionary = a_var as Dictionary
				if str(ad.get("dm_code", "")).to_lower() == want_dm:
					var pg: Variant = ad.get("pos_godot", [])
					if pg is Array and (pg as Array).size() == 3:
						var pa: Array = pg as Array
						return {"pos": Vector3(float(pa[0]), float(pa[1]) + 1.5, float(pa[2])), "yaw_deg": float(ad.get("yaw_deg", 0.0)), "dm_code": str(ad.get("dm_code", ""))}

	# Step 2: Arrival whose source_maps contains from_map (case-insensitive)
	if not want_from.is_empty():
		for a_var: Variant in arrivals:
			if a_var is Dictionary:
				var ad: Dictionary = a_var as Dictionary
				var sm_var: Variant = ad.get("source_maps", [])
				if sm_var is Array:
					for s_var: Variant in (sm_var as Array):
						if str(s_var).to_lower() == want_from:
							var pg2: Variant = ad.get("pos_godot", [])
							if pg2 is Array and (pg2 as Array).size() == 3:
								var pa2: Array = pg2 as Array
								return {"pos": Vector3(float(pa2[0]), float(pa2[1]) + 1.5, float(pa2[2])), "yaw_deg": float(ad.get("yaw_deg", 0.0)), "dm_code": str(ad.get("dm_code", ""))}

	# Step 3: Native default_spawn_godot from server .spt
	var def_sp: Variant = env_data.get("default_spawn_godot", null)
	if def_sp is Array and (def_sp as Array).size() == 3:
		var da: Array = def_sp as Array
		var def_code: String = str(env_data.get("default_spawn_code", ""))
		return {"pos": Vector3(float(da[0]), float(da[1]) + 1.5, float(da[2])), "yaw_deg": 0.0, "dm_code": def_code}

	# Step 4: First arrival in arrivals[]
	if not arrivals.is_empty() and arrivals[0] is Dictionary:
		var first_a: Dictionary = arrivals[0] as Dictionary
		var pg3: Variant = first_a.get("pos_godot", [])
		if pg3 is Array and (pg3 as Array).size() == 3:
			var pa3: Array = pg3 as Array
			return {"pos": Vector3(float(pa3[0]), float(pa3[1]) + 1.5, float(pa3[2])), "yaw_deg": float(first_a.get("yaw_deg", 0.0)), "dm_code": str(first_a.get("dm_code", ""))}

	# Step 5 & 6: Legacy manifest / DEFAULT_MAP_SPAWNS / AABB center fallback
	var fallback_pos: Vector3 = _resolve_spawn_hint(map_name, dir_abs, map_node)
	return {"pos": fallback_pos, "yaw_deg": 0.0, "dm_code": "legacy_fallback"}

func _resolve_spawn_hint(map_name: String, dir_abs: String, map_node: Node3D) -> Vector3:
	var manifest_path: String = dir_abs.get_base_dir().path_join("manifest.json")
	if FileAccess.file_exists(manifest_path):
		var txt: String = FileAccess.get_file_as_string(manifest_path)
		var parsed: Variant = JSON.parse_string(txt)
		if typeof(parsed) == TYPE_DICTIONARY:
			var assets: Variant = (parsed as Dictionary).get("assets", [])
			if typeof(assets) == TYPE_ARRAY:
				for rec_var: Variant in (assets as Array):
					if typeof(rec_var) != TYPE_DICTIONARY:
						continue
					var rec: Dictionary = rec_var as Dictionary
					if str(rec.get("kind", "")) == "map" and str(rec.get("map_name", "")).to_lower() == map_name.to_lower():
						var ebp: Variant = rec.get("ebp", {})
						if typeof(ebp) == TYPE_DICTIONARY:
							var hint: Variant = (ebp as Dictionary).get("spawn_hint_godot", null)
							if typeof(hint) == TYPE_ARRAY and (hint as Array).size() == 3:
								var arr: Array = hint as Array
								return Vector3(float(arr[0]), float(arr[1]), float(arr[2]))

	# Try first portal coordinate from `_environment.json` if present
	var portals_var: Variant = active_env_data.get("portals", [])
	if typeof(portals_var) == TYPE_ARRAY and not (portals_var as Array).is_empty():
		var first_p_var: Variant = (portals_var as Array)[0]
		if typeof(first_p_var) == TYPE_DICTIONARY:
			var fp: Dictionary = first_p_var as Dictionary
			var gp: Variant = fp.get("pos_godot", null)
			if typeof(gp) == TYPE_ARRAY and (gp as Array).size() == 3:
				var g_arr: Array = gp as Array
				return Vector3(float(g_arr[0]), float(g_arr[1]) + 2.0, float(g_arr[2]))

	if DEFAULT_MAP_SPAWNS.has(map_name) and map_name == "NeutralBS1":
		return DEFAULT_MAP_SPAWNS[map_name] as Vector3

	# Compute center of primary BSP sector AABB so any converted map drops player safely on terrain
	var best_aabb: AABB = AABB()
	var best_vol: float = -1.0
	var stack: Array[Node] = [map_node]
	while not stack.is_empty():
		var cur: Node = stack.pop_back()
		if cur is MeshInstance3D:
			var mi: MeshInstance3D = cur as MeshInstance3D
			if mi.mesh != null:
				var ab: AABB = mi.mesh.get_aabb()
				var vol: float = ab.size.x * ab.size.z
				if vol > best_vol:
					best_vol = vol
					best_aabb = ab
		for ch: Node in cur.get_children():
			stack.append(ch)
	if best_vol > 1.0:
		var center: Vector3 = best_aabb.get_center()
		return Vector3(center.x, best_aabb.end.y + 4.0, center.z)
	return Vector3(4.64, 118.0, -97.94)

func _release_overrides(map_node: Node3D) -> void:
	# Clear the server's per-surface RIDs before Godot releases their resources.
	# Freeing a multi-surface model directly leaves stale RIDs on the dummy renderer.
	for node: Node in map_node.find_children("*", "MeshInstance3D", true, false):
		var mesh: MeshInstance3D = node as MeshInstance3D
		for i: int in range(mesh.get_surface_override_material_count()):
			if mesh.get_surface_override_material(i) != null:
				mesh.set_surface_override_material(i, null)


## Some lines of Crag Mine are 100,000 km high in the original, its way to say "endless". Physics cannot measure against
## that and let the player slip in and stay stuck. This is higher than any map.
const WALL_TOP_M: float = 1500.0

func _build_wall_lines(map_node: Node3D) -> void:
	var collision: Dictionary = active_env_data.get("collision", {}) as Dictionary
	var walls: Array = WallEdits.apply(active_map_name, collision.get("wall_lines", []) as Array)
	var faces: PackedVector3Array = PackedVector3Array()
	for wall: Dictionary in walls:
		if wall.get("leaf_referenced") != true:
			continue
		var start: Array = wall["start_m"] as Array
		var end: Array = wall["end_m"] as Array
		var a: Vector3 = Vector3(float(start[0]), float(start[1]), float(start[2]))
		var b: Vector3 = Vector3(float(end[0]), float(end[1]), float(end[2]))
		var up: Vector3 = Vector3.UP * minf(float(wall["height_m"]), WALL_TOP_M)
		if (b - a).cross(up).length_squared() > 0.0000000001:
			faces.append_array(PackedVector3Array([a, a + up, b + up, a, b + up, b]))
	if faces.is_empty():
		return
	var shape: ConcavePolygonShape3D = ConcavePolygonShape3D.new()
	shape.set_faces(faces)
	shape.backface_collision = true
	var body: StaticBody3D = StaticBody3D.new()
	body.name = "RFLeafWalls"
	body.add_to_group(&"rf_leaf_walls")
	body.collision_layer = 3
	var collider: CollisionShape3D = CollisionShape3D.new()
	collider.shape = shape
	body.add_child(collider)
	map_node.add_child(body)


func _play_object_tracks(map_node: Node3D) -> void:
	# Each object has its own wrap period. One shared AnimationPlayer would
	# replace the previous object's track when starting the next one.
	for source: Node in map_node.find_children("*", "AnimationPlayer", true, false):
		var imported: AnimationPlayer = source as AnimationPlayer
		for clip_name: StringName in imported.get_animation_list():
			if not String(clip_name).begins_with("BSP_"):
				continue
			var animation: Animation = imported.get_animation(clip_name).duplicate() as Animation
			animation.loop_mode = Animation.LOOP_LINEAR
			var library: AnimationLibrary = AnimationLibrary.new()
			library.add_animation(clip_name, animation)
			var player: AnimationPlayer = AnimationPlayer.new()
			player.root_node = imported.root_node
			player.callback_mode_process = AnimationMixer.ANIMATION_CALLBACK_MODE_PROCESS_PHYSICS
			imported.get_parent().add_child(player)
			player.add_animation_library(&"", library)
			player.play(clip_name)


func _optimize_and_collide_map_recursive(node: Node) -> void:
	if node is MeshInstance3D:
		_collide_mesh(node as MeshInstance3D)
	for child: Node in node.get_children():
		_optimize_and_collide_map_recursive(child)

func _collide_mesh_stepped(mi: MeshInstance3D) -> void:
	if mi == null or mi.mesh == null or mi.mesh.get_surface_count() <= 0:
		return
	var aabb: AABB = mi.mesh.get_aabb()
	var diag_m: float = aabb.size.length()
	var moving: bool = mi.name.begins_with("BSPObject_")
	var visual_only: bool = mi.name.begins_with("BSPVisual_")
	var is_prop_group: bool = mi.name.begins_with("BSPProps_") or moving
	var is_sub_prop: bool = is_prop_group or diag_m < SMALL_PROP_DIAG_METERS

	if is_sub_prop:
		_prop_meshes.append(mi)
		small_prop_count += 1
	else:
		mi.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_ON

	if not visual_only and not mi.name.begins_with("BSPProps_"):
		var col_shape: ConcavePolygonShape3D = _build_solid_trimesh_and_fluid_volumes(mi)
		if col_shape != null:
			var sb: StaticBody3D = AnimatableBody3D.new() if moving else StaticBody3D.new()
			sb.name = "SectorStaticCol"
			sb.collision_layer = 3
			sb.collision_mask = 1
			var cs: CollisionShape3D = CollisionShape3D.new()
			cs.shape = col_shape
			sb.add_child(cs)
			mi.add_child(sb)
			collision_sector_count += 1

	if not visual_only and not is_sub_prop and diag_m >= 45.0:
		await breathe()
		if not is_instance_valid(mi):
			return
		var occ: OccluderInstance3D = _try_build_sector_occluder(mi)
		if occ != null:
			mi.add_child(occ)
			_occluder_nodes.append(occ)
			occluder_count += 1

func _collide_mesh(node: MeshInstance3D) -> void:
	if node is MeshInstance3D:
		var mi: MeshInstance3D = node as MeshInstance3D
		if mi.mesh != null and mi.mesh.get_surface_count() > 0:
			var aabb: AABB = mi.mesh.get_aabb()
			var diag_m: float = aabb.size.length()
			var moving: bool = mi.name.begins_with("BSPObject_")
			var visual_only: bool = mi.name.begins_with("BSPVisual_")
			var is_prop_group: bool = mi.name.begins_with("BSPProps_") or moving
			var is_sub_prop: bool = is_prop_group or diag_m < SMALL_PROP_DIAG_METERS

			if is_sub_prop:
				_prop_meshes.append(mi)
				small_prop_count += 1
			else:
				mi.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_ON

			if not visual_only and not mi.name.begins_with("BSPProps_"):
				var col_shape: ConcavePolygonShape3D = _build_solid_trimesh_and_fluid_volumes(mi)
				if col_shape != null:
					var sb: StaticBody3D = AnimatableBody3D.new() if moving else StaticBody3D.new()
					sb.name = "SectorStaticCol"
					sb.collision_layer = 3
					sb.collision_mask = 1
					var cs: CollisionShape3D = CollisionShape3D.new()
					cs.shape = col_shape
					sb.add_child(cs)
					mi.add_child(sb)
					collision_sector_count += 1

			if not visual_only and not is_sub_prop and diag_m >= 45.0:
				var occ: OccluderInstance3D = _try_build_sector_occluder(mi)
				if occ != null:
					mi.add_child(occ)
					_occluder_nodes.append(occ)
					occluder_count += 1

func _try_build_sector_occluder(mi: MeshInstance3D) -> OccluderInstance3D:
	if mi.mesh == null:
		return null
	for index: int in range(mi.mesh.get_surface_count()):
		var mat: Material = mi.get_active_material(index)
		if not mat is BaseMaterial3D or (mat as BaseMaterial3D).transparency != BaseMaterial3D.TRANSPARENCY_DISABLED:
			return null
		if int(_surface_policy(mat.resource_name).get("face_flags", 0)) & 0x60:
			return null
	var faces: PackedVector3Array = mi.mesh.get_faces()
	var tri_count: int = faces.size() / 3
	if tri_count < 24 or tri_count > MAX_OCCLUDER_FACES_PER_SECTOR:
		return null

	var indices: PackedInt32Array = PackedInt32Array()
	indices.resize(faces.size())
	for i: int in range(faces.size()):
		indices[i] = i

	var arr_occ: ArrayOccluder3D = ArrayOccluder3D.new()
	arr_occ.set_arrays(faces, indices)

	var occ_inst: OccluderInstance3D = OccluderInstance3D.new()
	occ_inst.name = "SectorOccluder3D"
	occ_inst.occluder = arr_occ
	return occ_inst

static func classify_fluid_material(mat_name: String, tex_path: String) -> String:
	# Compatibility for pre-metadata maps. Ignore folder names and "seal_rubber".
	var combined: String = (mat_name + "_" + tex_path.get_file().get_basename()).to_lower()
	for solid: String in ["wall", "hall", "gate", "ground", "floor", "bottom", "path", "bridge", "bump", "rock", "cliff", "waterfall", "watertank", "watertower", "waterwheel", "waterpipe", "seal_", "rubber", "swamp"]:
		if combined.contains(solid):
			return ""
	for token: String in combined.replace("-", "_").split("_", false):
		if token in ["lava", "magma"]:
			return "LAVA"
		if token in ["water", "river", "sea", "lake", "pond", "puddle", "stream", "ocean", "pool"]:
			return "WATER"
	return ""

func _surface_policy(mat_name: String) -> Dictionary:
	var policies: Dictionary = active_env_data.get("surface_policies", {}) as Dictionary
	return policies.get(mat_name, {}) as Dictionary

func _build_solid_trimesh_and_fluid_volumes(mi: MeshInstance3D) -> ConcavePolygonShape3D:
	if mi == null or mi.mesh == null:
		return null
	var sc: int = mi.mesh.get_surface_count()
	var surf_kinds: Array[String] = []
	var tokens: PackedStringArray = PackedStringArray()
	var proxies: Array[bool] = []
	for s_idx: int in range(sc):
		var mat: Material = mi.get_active_material(s_idx)
		var m_name: String = mat.resource_name if mat != null else ""
		var t_path: String = ""
		if mat is BaseMaterial3D:
			var bm: BaseMaterial3D = mat as BaseMaterial3D
			if bm.albedo_texture != null:
				t_path = bm.albedo_texture.resource_path
		var policy: Dictionary = _surface_policy(m_name)
		var f_kind: String = str(policy.get("fluid", "")).strip_edges().to_upper()
		if f_kind.is_empty():
			f_kind = classify_fluid_material(m_name, t_path)
		if f_kind.is_empty() and (int(policy.get("face_flags", 0)) & 0x40) != 0:
			f_kind = "SKIP"
		tokens.append((m_name + " " + t_path.get_file()).to_lower())
		proxies.append(bool(policy.get("floor_proxy", f_kind == "LAVA")))
		surf_kinds.append(f_kind)

	var solid_faces: PackedVector3Array = PackedVector3Array()
	var face_ends: PackedInt32Array = PackedInt32Array()
	var ground_tokens: PackedStringArray = PackedStringArray()
	for s_idx: int in range(sc):
		if surf_kinds[s_idx] == "SKIP":
			continue
		var arrays: Array = mi.mesh.surface_get_arrays(s_idx)
		if arrays.size() <= Mesh.ARRAY_VERTEX:
			continue
		var verts_var: Variant = arrays[Mesh.ARRAY_VERTEX]
		if typeof(verts_var) != TYPE_PACKED_VECTOR3_ARRAY:
			continue
		var verts: PackedVector3Array = verts_var as PackedVector3Array
		if verts.is_empty():
			continue
		var f_kind: String = surf_kinds[s_idx]
		var idx_var: Variant = arrays[Mesh.ARRAY_INDEX] if arrays.size() > Mesh.ARRAY_INDEX else null
		if not f_kind.is_empty():
			_register_fluid_surface_volume(mi, s_idx, f_kind, verts, idx_var)
			if proxies[s_idx]:
				# Track 7 safety floor, not a claim about authored basin depth.
				var basin_off: Vector3 = mi.global_basis.inverse() * (Vector3.DOWN * 0.50)
				var ids: PackedInt32Array = idx_var as PackedInt32Array if idx_var is PackedInt32Array else PackedInt32Array()
				var count: int = ids.size() if not ids.is_empty() else verts.size()
				for k: int in range(0, count - 2, 3):
					var a: Vector3 = verts[k if ids.is_empty() else ids[k]]
					var b: Vector3 = verts[k + 1 if ids.is_empty() else ids[k + 1]]
					var c: Vector3 = verts[k + 2 if ids.is_empty() else ids[k + 2]]
					var normal: Vector3 = (mi.global_basis * (c - a)).cross(mi.global_basis * (b - a)).normalized()
					var min_ny: float = 0.35 if f_kind == "LAVA" else 0.8
					if absf(normal.y) >= min_ny:
						solid_faces.append(a + basin_off)
						solid_faces.append((b if normal.y > 0.0 else c) + basin_off)
						solid_faces.append((c if normal.y > 0.0 else b) + basin_off)
				face_ends.append(solid_faces.size() / 3)
				ground_tokens.append("stone")
			continue
		if typeof(idx_var) == TYPE_PACKED_INT32_ARRAY and not (idx_var as PackedInt32Array).is_empty():
			var idxs: PackedInt32Array = idx_var as PackedInt32Array
			var tri_n: int = (idxs.size() / 3) * 3
			var base_n: int = solid_faces.size()
			solid_faces.resize(base_n + tri_n)
			for k: int in range(tri_n):
				solid_faces[base_n + k] = verts[idxs[k]]
		else:
			var tri_n2: int = (verts.size() / 3) * 3
			var base_n2: int = solid_faces.size()
			solid_faces.resize(base_n2 + tri_n2)
			for k: int in range(tri_n2):
				solid_faces[base_n2 + k] = verts[k]
		face_ends.append(solid_faces.size() / 3)
		ground_tokens.append(tokens[s_idx])

	if solid_faces.is_empty():
		return null
	var shape: ConcavePolygonShape3D = ConcavePolygonShape3D.new()
	shape.backface_collision = true
	shape.set_faces(solid_faces)
	mi.set_meta("rf_face_ends", face_ends)
	mi.set_meta("rf_ground_tokens", ground_tokens)
	return shape

func _register_fluid_surface_volume(mi: MeshInstance3D, s_idx: int, fluid_kind: String, verts: PackedVector3Array, idx_var: Variant = null) -> void:
	# Partition fluid triangles into tight 24m x 24m XZ spatial cells so dry land between
	# disconnected ponds or along diagonal rivers is never covered by a single map-wide AABB.
	var cell_size: float = 24.0
	var cell_bounds: Dictionary = {}
	var tri_count: int = 0
	var use_idx: bool = typeof(idx_var) == TYPE_PACKED_INT32_ARRAY and not (idx_var as PackedInt32Array).is_empty()
	var idxs: PackedInt32Array = PackedInt32Array()
	if use_idx:
		idxs = idx_var as PackedInt32Array
		tri_count = idxs.size() / 3
	else:
		tri_count = verts.size() / 3

	for t_i: int in range(tri_count):
		var p0: Vector3 = mi.global_transform * (verts[idxs[t_i * 3]] if use_idx else verts[t_i * 3])
		var p1: Vector3 = mi.global_transform * (verts[idxs[t_i * 3 + 1]] if use_idx else verts[t_i * 3 + 1])
		var p2: Vector3 = mi.global_transform * (verts[idxs[t_i * 3 + 2]] if use_idx else verts[t_i * 3 + 2])
		if absf((p1 - p0).cross(p2 - p0).normalized().y) < 0.45:
			continue
		var t_min: Vector3 = p0.min(p1).min(p2)
		var t_max: Vector3 = p0.max(p1).max(p2)
		var cx0: int = int(floorf(t_min.x / cell_size))
		var cx1: int = int(floorf(t_max.x / cell_size))
		var cz0: int = int(floorf(t_min.z / cell_size))
		var cz1: int = int(floorf(t_max.z / cell_size))
		for cx: int in range(cx0, cx1 + 1):
			for cz: int in range(cz0, cz1 + 1):
				var ckey: Vector2i = Vector2i(cx, cz)
				var c_min_x: float = maxf(t_min.x, float(cx) * cell_size)
				var c_max_x: float = minf(t_max.x, float(cx + 1) * cell_size)
				var c_min_z: float = maxf(t_min.z, float(cz) * cell_size)
				var c_max_z: float = minf(t_max.z, float(cz + 1) * cell_size)
				if not cell_bounds.has(ckey):
					cell_bounds[ckey] = {
						"min": Vector3(c_min_x, t_min.y, c_min_z),
						"max": Vector3(c_max_x, t_max.y, c_max_z),
						"triangles": [],
					}
				else:
					var rec: Dictionary = cell_bounds[ckey] as Dictionary
					var mn: Vector3 = rec["min"] as Vector3
					var mx: Vector3 = rec["max"] as Vector3
					rec["min"] = Vector3(minf(mn.x, c_min_x), minf(mn.y, t_min.y), minf(mn.z, c_min_z))
					rec["max"] = Vector3(maxf(mx.x, c_max_x), maxf(mx.y, t_max.y), maxf(mx.z, c_max_z))
				var cell: Dictionary = cell_bounds[ckey] as Dictionary
				var triangles: Array = cell["triangles"] as Array
				triangles.append(p0)
				triangles.append(p1)
				triangles.append(p2)

	var depth_pad: float = 12.0 if fluid_kind == "WATER" else 2.5
	for ckey_var: Variant in cell_bounds.keys():
		var rec: Dictionary = cell_bounds[ckey_var] as Dictionary
		var mn: Vector3 = rec["min"] as Vector3
		var mx: Vector3 = rec["max"] as Vector3
		var surface_y: float = mx.y
		var vol_min: Vector3 = Vector3(mn.x, mn.y - depth_pad, mn.z)
		var vol_size: Vector3 = Vector3(mx.x - mn.x, mx.y - mn.y + depth_pad + 0.35, mx.z - mn.z)
		var vol_aabb: AABB = AABB(vol_min, vol_size)
		fluid_zones.append({
			"kind": fluid_kind,
			"aabb": vol_aabb,
			"surface_y": surface_y,
			"cell": ckey_var,
			"triangles": PackedVector3Array(rec["triangles"] as Array),
			"depth": depth_pad,
		})
		if fluid_kind == "WATER":
			var water_cell: Vector2i = ckey_var as Vector2i
			if not _water_cells.has(water_cell):
				_water_cells[water_cell] = []
			_water_cells[water_cell].append(fluid_zones[-1])

	var area: Area3D = Area3D.new()
	area.name = ("WaterVolume_%d" % water_volume_count) if fluid_kind == "WATER" else ("LavaVolume_%d" % lava_volume_count)
	area.collision_layer = 0
	area.collision_mask = 0
	area.monitoring = false
	area.monitorable = false
	area.set_meta("surface_type", fluid_kind)
	mi.add_child(area)
	if fluid_kind == "WATER":
		water_volume_count += 1
	else:
		lava_volume_count += 1

	# Preserve authentic `.webp` fluid textures: translucent water or animated molten volcanic lava shader
	var orig: Material = mi.get_active_material(s_idx)
	if orig is StandardMaterial3D:
		var src_bm: StandardMaterial3D = orig as StandardMaterial3D
		if fluid_kind == "WATER":
			var wmat: ShaderMaterial = _build_realistic_water_material(src_bm.albedo_texture)
			mi.set_surface_override_material(s_idx, wmat)
			_water_shader_mats.append(wmat)
		elif src_bm.albedo_texture != null:
			var lava_smat: ShaderMaterial = ShaderMaterial.new()
			lava_smat.shader = LavaSurfaceShader
			lava_smat.set_shader_parameter("albedo_tex", src_bm.albedo_texture)
			lava_smat.set_shader_parameter("crust_tex", _surface_texture(LAVA_CRUST_PATH))
			mi.set_surface_override_material(s_idx, lava_smat)
		else:
			var dup_l: StandardMaterial3D = src_bm.duplicate() as StandardMaterial3D
			dup_l.cull_mode = BaseMaterial3D.CULL_DISABLED
			dup_l.emission_enabled = true
			dup_l.emission = Color(1.0, 0.42, 0.08)
			dup_l.emission_energy_multiplier = 1.45
			mi.set_surface_override_material(s_idx, dup_l)

## Small top view of all lava on the map, so rock near it can glow. Drawn once while loading.
func _draw_lava_map() -> void:
	var area: Rect2 = Rect2()
	for zone: Dictionary in fluid_zones:
		if str(zone["kind"]) != "LAVA":
			continue
		var box: AABB = zone["aabb"] as AABB
		var flat: Rect2 = Rect2(box.position.x, box.position.z, box.size.x, box.size.z)
		area = flat if area.size == Vector2.ZERO else area.merge(flat)
	if area.size == Vector2.ZERO:
		return
	area = area.grow(24.0)
	var step: Vector2 = area.size / float(LAVA_MAP_SIZE)
	# R, G = lowest lava and 1. B, A = the lava above it and 1, where a river crosses a deeper lake.
	var data: PackedFloat32Array = PackedFloat32Array()
	data.resize(LAVA_MAP_SIZE * LAVA_MAP_SIZE * 4)
	for zone: Dictionary in fluid_zones:
		if str(zone["kind"]) != "LAVA":
			continue
		var box: AABB = zone["aabb"] as AABB
		var tris: PackedVector3Array = zone["triangles"] as PackedVector3Array
		for k: int in range(0, tris.size(), 3):
			var a: Vector2 = Vector2(tris[k].x, tris[k].z)
			var ab: Vector2 = Vector2(tris[k + 1].x, tris[k + 1].z) - a
			var ac: Vector2 = Vector2(tris[k + 2].x, tris[k + 2].z) - a
			var det: float = ab.cross(ac)
			if absf(det) < 0.0001:
				continue
			# Zones hold whole triangles that reach beyond their own cell, so stay inside the cell.
			var lo: Vector2 = (a.min(a + ab).min(a + ac).max(Vector2(box.position.x, box.position.z)) - area.position) / step
			var hi: Vector2 = (a.max(a + ab).max(a + ac).min(Vector2(box.end.x, box.end.z)) - area.position) / step
			for y: int in range(ceili(lo.y - 0.5), floori(hi.y - 0.5) + 1):
				for x: int in range(ceili(lo.x - 0.5), floori(hi.x - 0.5) + 1):
					var ap: Vector2 = area.position + (Vector2(x, y) + Vector2(0.5, 0.5)) * step - a
					var u: float = ap.cross(ac) / det
					var v: float = ab.cross(ap) / det
					if u < -0.001 or v < -0.001 or u + v > 1.001:
						continue
					var at: int = (y * LAVA_MAP_SIZE + x) * 4
					var h: float = tris[k].y + u * (tris[k + 1].y - tris[k].y) + v * (tris[k + 2].y - tris[k].y)
					if data[at + 1] <= 0.0:
						data[at] = h
						data[at + 1] = 1.0
					elif absf(h - data[at]) > 5.0:
						data[at + 2] = maxf(maxf(h, data[at]), data[at + 2] if data[at + 3] > 0.0 else -INF)
						data[at + 3] = 1.0
						data[at] = minf(h, data[at])
	var img: Image = Image.create_from_data(LAVA_MAP_SIZE, LAVA_MAP_SIZE, false, Image.FORMAT_RGBAF, data.to_byte_array())
	img.generate_mipmaps()
	_lava_map = ImageTexture.create_from_image(img)
	_lava_rect = Vector4(area.position.x, area.position.y, 1.0 / area.size.x, 1.0 / area.size.y)

func _is_double_sided_bank_material(mat_name: String, tex_path: String) -> bool:
	var combined: String = (mat_name + " " + tex_path).to_lower()
	for pat: String in ["v_lavawall", "v_lavahall", "gate_lava", "lavawall", "lavahall", "lava_wall", "lava_bank"]:
		if combined.contains(pat):
			return true
	return false

func _is_terrain_material_name(mat_name: String, tex_path: String) -> bool:
	var combined: String = (mat_name + " " + tex_path).to_lower()
	for pat: String in ["bmd_f", "bella_floor", "cror_", "floor", "ground", "grass", "soil", "sand", "rock", "cliff", "road", "s1", "s2", "s3", "s4", "s5", "field"]:
		if combined.contains(pat):
			return true
	return false

func _should_use_clamped_mosaic_shader(mi: MeshInstance3D, s_idx: int, mat_name: String, tex_path: String) -> bool:
	var clamps: Dictionary = active_env_data.get("terrain_clamp_materials", {}) as Dictionary
	if clamps.has(mat_name):
		return bool(clamps[mat_name])
	var combined: String = (mat_name + " " + tex_path).to_lower()
	if combined.contains("bmd_f") or combined.contains("bella_floor"):
		return true
	if mi.mesh == null:
		return false
	var arrays: Array = mi.mesh.surface_get_arrays(s_idx)
	if arrays.size() <= Mesh.ARRAY_TEX_UV:
		return false
	var uvs_var: Variant = arrays[Mesh.ARRAY_TEX_UV]
	if typeof(uvs_var) != TYPE_PACKED_VECTOR2_ARRAY:
		return false
	var uvs: PackedVector2Array = uvs_var as PackedVector2Array
	if uvs.is_empty():
		return false
	var min_u: float = 1e9
	var max_u: float = -1e9
	var min_v: float = 1e9
	var max_v: float = -1e9
	for uv: Vector2 in uvs:
		min_u = minf(min_u, uv.x)
		max_u = maxf(max_u, uv.x)
		min_v = minf(min_v, uv.y)
		max_v = maxf(max_v, uv.y)
	return min_u >= -0.02 and max_u <= 1.02 and min_v >= -0.02 and max_v <= 1.02

func _lighting_mode(mat_name: String) -> int:
	var modes: Dictionary = active_env_data.get("terrain_lighting_modes", {}) as Dictionary
	return int(modes.get(mat_name, 1))

func _try_build_splat_terrain_material(mat_name: String, base_alb: Texture2D, lgt_tex: Texture2D, det_tex: Texture2D, tint: Color) -> ShaderMaterial:
	var splat_map_var: Variant = active_env_data.get("terrain_splat_materials", {})
	if typeof(splat_map_var) != TYPE_DICTIONARY:
		return null
	var splat_map: Dictionary = splat_map_var as Dictionary
	if not splat_map.has(mat_name):
		return null
	var rec_var: Variant = splat_map[mat_name]
	if typeof(rec_var) != TYPE_DICTIONARY:
		return null
	var rec: Dictionary = rec_var as Dictionary
	var cache_key: String = "splat:" + mat_name
	if _map_shader_cache.has(cache_key):
		return _map_shader_cache[cache_key] as ShaderMaterial
	var smat: ShaderMaterial = ShaderMaterial.new()
	smat.shader = TerrainSplatShader
	smat.set_shader_parameter("base_tex", base_alb)
	smat.set_shader_parameter("lightmap_atlas_tex", lgt_tex)
	smat.set_shader_parameter("detail_tex", det_tex)
	smat.set_shader_parameter("albedo_tint", tint)
	smat.set_shader_parameter("lighting_mode", _lighting_mode(mat_name))
	var scales: Array = rec.get("uv_scales", []) as Array
	if scales.size() != 4:
		push_warning("Missing RF UV scales. Re-export map: " + active_map_name)
		return null
	smat.set_shader_parameter("uv_scales", Vector4(float(scales[0]), float(scales[1]), float(scales[2]), float(scales[3])))
	for slot_i: int in range(1, 4):
		var t_rel: String = str(rec.get("l%d_tex" % slot_i, ""))
		var m_rel: String = str(rec.get("l%d_mask" % slot_i, ""))
		if t_rel.is_empty() or m_rel.is_empty():
			continue
		var t_tex: Texture2D = load_texture_with_fallback(active_dir_res.path_join(t_rel) if not active_dir_res.is_empty() else "", active_dir_abs.path_join(t_rel))
		var m_tex: Texture2D = load_texture_with_fallback(active_dir_res.path_join(m_rel) if not active_dir_res.is_empty() else "", active_dir_abs.path_join(m_rel))
		if t_tex != null and m_tex != null:
			smat.set_shader_parameter("layer%d_tex" % slot_i, t_tex)
			smat.set_shader_parameter("mask%d_tex" % slot_i, m_tex)
			smat.set_shader_parameter("has_layer%d" % slot_i, 1.0)
	_map_shader_cache[cache_key] = smat
	return smat

func _bind_lightmap_and_detail_shader_recursive(node: Node, lgt_tex: Texture2D, det_tex: Texture2D) -> void:
	if node is MeshInstance3D:
		var mi: MeshInstance3D = node as MeshInstance3D
		if mi.mesh != null:
			var sc: int = mi.mesh.get_surface_count()
			for s_idx: int in range(sc):
				var orig: Material = mi.get_active_material(s_idx)
				if orig is BaseMaterial3D:
					var bm: BaseMaterial3D = orig as BaseMaterial3D
					if bm.transparency != BaseMaterial3D.TRANSPARENCY_DISABLED:
						continue
					var alb: Texture2D = bm.albedo_texture
					if alb == null:
						continue
					var policy: Dictionary = _surface_policy(bm.resource_name)
					if not str(policy.get("fluid", classify_fluid_material(bm.resource_name, alb.resource_path))).is_empty():
						continue
					var splat_mat: ShaderMaterial = _try_build_splat_terrain_material(bm.resource_name, alb, lgt_tex, det_tex, bm.albedo_color)
					if splat_mat != null:
						mi.set_surface_override_material(s_idx, splat_mat)
						lightmap_bound_surfaces += 1
						splat_terrain_surfaces += 1
						continue
					var is_terrain: bool = _is_terrain_material_name(bm.resource_name, alb.resource_path)
					var is_double_sided: bool = (bm.cull_mode == BaseMaterial3D.CULL_DISABLED) or _is_double_sided_bank_material(bm.resource_name, alb.resource_path)
					var use_clamp: bool = (not is_double_sided) and _should_use_clamped_mosaic_shader(mi, s_idx, bm.resource_name, alb.resource_path)
					var mode: int = _lighting_mode(bm.resource_name)
					var cache_key: String = "%d:%d:%d:%d:%d:%s" % [alb.get_instance_id(), int(is_terrain), int(use_clamp), int(is_double_sided), mode, bm.albedo_color.to_html()]
					var smat: ShaderMaterial = _map_shader_cache.get(cache_key, null) as ShaderMaterial
					if smat == null:
						smat = ShaderMaterial.new()
						if is_double_sided:
							smat.shader = MapLightmapDetailDoubleShader
							if _lava_map != null:
								smat.set_shader_parameter("lava_map", _lava_map)
								smat.set_shader_parameter("lava_rect", _lava_rect)
						else:
							smat.shader = MapLightmapDetailClampShader if use_clamp else MapLightmapDetailShader
						smat.set_shader_parameter("albedo_tex", alb)
						smat.set_shader_parameter("lightmap_atlas_tex", lgt_tex)
						smat.set_shader_parameter("detail_tex", det_tex)
						smat.set_shader_parameter("albedo_tint", bm.albedo_color)
						smat.set_shader_parameter("lighting_mode", mode)
						smat.set_shader_parameter("lightmap_strength", 1.0)
						smat.set_shader_parameter("detail_strength", 0.0)
						smat.set_shader_parameter("detail_world_scale", 0.48 if is_terrain else 0.34)
						smat.set_shader_parameter("roughness_val", 0.86 if is_terrain else 0.72)
						smat.set_shader_parameter("metallic_val", 0.04 if is_terrain else 0.16)
						_map_shader_cache[cache_key] = smat
					mi.set_surface_override_material(s_idx, smat)
					lightmap_bound_surfaces += 1
					if use_clamp:
						clamped_terrain_surfaces += 1
	for child: Node in node.get_children():
		_bind_lightmap_and_detail_shader_recursive(child, lgt_tex, det_tex)

func _build_realistic_water_material(albedo_tex: Texture2D) -> ShaderMaterial:
	var wmat: ShaderMaterial = ShaderMaterial.new()
	wmat.shader = RealisticWaterShader
	wmat.set_shader_parameter("has_albedo_tex", albedo_tex != null)
	wmat.set_shader_parameter("bank_steps", _bank_steps)
	if albedo_tex != null:
		wmat.set_shader_parameter("albedo_tex", albedo_tex)
	var sun_arr: Variant = active_env_data.get("sun_pos_godot", [140.0, 80.0, 180.0])
	if sun_arr is Array and (sun_arr as Array).size() == 3:
		var sa: Array = sun_arr as Array
		var sun_v: Vector3 = Vector3(float(sa[0]), float(sa[1]), float(sa[2]))
		if sun_v.length_squared() > 1.0:
			wmat.set_shader_parameter("sun_direction", sun_v.normalized())
	var fog_hex: String = str(active_env_data.get("fog_color_hex", "#9cb2c7"))
	var sky_col: Color = Color(fog_hex).lightened(0.18)
	wmat.set_shader_parameter("sky_reflect_color", Vector3(sky_col.r, sky_col.g, sky_col.b))
	if _water_ripple_events.is_empty():
		_water_ripple_events.resize(16)
		for idx: int in range(16):
			_water_ripple_events[idx] = Vector4(0.0, -9999.0, 0.0, -10.0)
	wmat.set_shader_parameter("ripple_events", _water_ripple_events)
	wmat.set_shader_parameter("wave_tex", _surface_texture(WATER_WAVES_PATH))
	return wmat

func update_water_uniforms(rain_intensity: float, player_pos: Vector3, player_speed: float) -> void:
	if _water_shader_mats.is_empty():
		return
	var now_s: float = _ripple_clock()
	var delta: float = clampf(now_s - _water_clock, 0.0, 0.25)
	_water_clock = now_s
	var surface: float = _water_height(player_pos)
	if is_finite(surface):
		_wake_y = surface
	# The wake ends within 0.3 s once the player stands on dry ground.
	_wake_level = move_toward(_wake_level, 1.0 if is_finite(surface) else 0.0, delta / 0.3)
	var trail: PackedVector4Array = _trace_wake(player_pos, player_speed, now_s)
	var reach: float = 0.0
	for p: Vector4 in trail:
		if p.w > 0.0:
			reach = maxf(reach, Vector2(p.x - trail[0].x, p.y - trail[0].y).length() + p.z * 2.0 + 0.8)
	var send_wake: bool = reach > 0.0 or _wake_shown
	_wake_shown = reach > 0.0
	var wake: Vector4 = Vector4(player_pos.x, _wake_y, player_pos.z, player_speed * _wake_level)
	var r_int: float = snappedf(clampf(rain_intensity, 0.0, 1.0), 0.005)
	for wmat: ShaderMaterial in _water_shader_mats:
		if is_instance_valid(wmat):
			wmat.set_shader_parameter("ripple_now", now_s)
			if r_int != _water_rain:
				wmat.set_shader_parameter("rain_intensity", r_int)
			if send_wake:
				wmat.set_shader_parameter("player_wake_pos_speed", wake)
				wmat.set_shader_parameter("wake_trail", trail)
				wmat.set_shader_parameter("wake_reach", reach)
	_water_rain = r_int

## Clock for everything that moves on water, in seconds. Same clock for writing and reading.
func _ripple_clock() -> float:
	return float(Time.get_ticks_msec()) * 0.001

## Height of the water the player stands in, -INF on dry ground.
func _water_height(at: Vector3) -> float:
	var best: float = -INF
	var cell: Vector2i = Vector2i(floori(at.x / 24.0), floori(at.z / 24.0))
	for zone: Dictionary in _water_cells.get(cell, []) as Array:
		best = maxf(best, SurfaceDetector.fluid_height(zone, at))
	return best

## Last few places of the player in the water, with how far the waves have moved away since.
func _trace_wake(at: Vector3, speed: float, now_s: float) -> PackedVector4Array:
	if not _wake_path.is_empty() and Vector2(at.x - _wake_path[0].x, at.z - _wake_path[0].y).length() > 6.0:
		_wake_path.clear()
	var head: Vector4 = Vector4(at.x, at.z, now_s, speed * _wake_level)
	if _wake_level > 0.0 and (_wake_path.is_empty() or Vector2(at.x - _wake_path[0].x, at.z - _wake_path[0].y).length() > WAKE_SPACING):
		_wake_path.push_front(head)
	while not _wake_path.is_empty() and (_wake_path.size() >= WAKE_POINTS or now_s - _wake_path[-1].z > WAKE_LIFE_SEC):
		_wake_path.pop_back()
	var out: PackedVector4Array = PackedVector4Array()
	out.resize(WAKE_POINTS)
	var last: Vector4 = head
	for i: int in range(WAKE_POINTS):
		if i > 0 and i <= _wake_path.size():
			last = _wake_path[i - 1]
		var age: float = now_s - last.z
		var power: float = _wake_level * smoothstep(0.4, 4.0, last.w) * pow(clampf(1.0 - age / WAKE_LIFE_SEC, 0.0, 1.0), 1.5)
		power *= 1.0 - smoothstep(0.35, 1.0, float(i) / float(maxi(_wake_path.size(), 1)))
		out[i] = Vector4(last.x, last.y, 0.16 + age * clampf(last.w * 0.35, 0.3, 1.6), power)
	return out

static func _surface_texture(path: String) -> ImageTexture:
	if not _surface_textures.has(path):
		var img: Image = load(path) as Image if ResourceLoader.exists(path) else null
		_surface_textures[path] = ImageTexture.create_from_image(img) if img != null else null
	return _surface_textures[path]

func push_water_ripple_event(world_pos: Vector3) -> void:
	if _water_shader_mats.is_empty():
		return
	if _water_ripple_events.size() != 16:
		_water_ripple_events.resize(16)
		for idx: int in range(16):
			_water_ripple_events[idx] = Vector4(0.0, -9999.0, 0.0, -10.0)
	var now_s: float = _ripple_clock()
	_water_ripple_events[_water_ripple_cursor] = Vector4(world_pos.x, world_pos.y, world_pos.z, now_s)
	_water_ripple_cursor = (_water_ripple_cursor + 1) % 16
	for wmat: ShaderMaterial in _water_shader_mats:
		if is_instance_valid(wmat):
			wmat.set_shader_parameter("ripple_events", _water_ripple_events)
			wmat.set_shader_parameter("ripple_last", now_s)
