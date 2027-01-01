class_name EntitySpawner
extends Node3D
## Authentic RF Online 4.15 `.ebp` Static MultiMesh Prop & Animated `.r3e` Wildlife Spawner
## (`world/map/entity_spawner.gd`).
## - Instantiates foliage/trees/props as GPU-instanced `MultiMeshInstance3D` batches with
##   `rf_foliage_wind.gdshader` vertex sway on alpha-cutout canopy/grass surfaces.
## - Instantiates animated `.r3e` wildlife (`b_bird`, `bat`, `nabi01`) with `DefaultLoop` playback
##   and strict quaternion SLERP (`Animation.INTERPOLATION_LINEAR`) on rotation tracks.

const FoliageWindShader: Shader = preload("res://shaders/rf_foliage_wind.gdshader")
const SPATIAL_CHUNK_METERS: float = 256.0
const WIND_AMPLITUDE: float = 0.085

var entity_multimesh_count: int = 0
var entity_instance_count: int = 0
var animated_model_count: int = 0
var animated_entity_count: int = 0
var foliage_wind_surface_count: int = 0
var rain_emitter_count: int = 0
var entity_collider_count: int = 0
var last_entities_meta: Dictionary = {}

var _entity_multimesh_root: Node3D = null
var _entity_colliders_root: Node3D = null
var _chunk_bodies: Dictionary = {}
var _entity_shape_cache: Dictionary = {}
var _animated_entities_root: Node3D = null
var _animated_entity_meshes: Array[MeshInstance3D] = []
var _entity_tree_mmis: Array[MultiMeshInstance3D] = []
var _entity_base_cull: Dictionary = {}
var _chunk_padding: Dictionary = {}
var _rain_batches: Array[MultiMeshInstance3D] = []

func clear_entities() -> void:
	entity_multimesh_count = 0
	entity_instance_count = 0
	animated_model_count = 0
	animated_entity_count = 0
	foliage_wind_surface_count = 0
	rain_emitter_count = 0
	entity_collider_count = 0
	last_entities_meta = {}
	_entity_shape_cache.clear()
	for body_v: Variant in _chunk_bodies.values():
		var body: Node = body_v as Node
		if is_instance_valid(body) and not body.is_inside_tree():
			body.free()
	_chunk_bodies.clear()
	_entity_tree_mmis.clear()
	_animated_entity_meshes.clear()
	_entity_base_cull.clear()
	_chunk_padding.clear()
	_rain_batches.clear()
	if _entity_multimesh_root != null and is_instance_valid(_entity_multimesh_root):
		_entity_multimesh_root.queue_free()
	_entity_multimesh_root = null
	if _animated_entities_root != null and is_instance_valid(_animated_entities_root):
		_animated_entities_root.queue_free()
	_animated_entities_root = null
	if _entity_colliders_root != null and is_instance_valid(_entity_colliders_root):
		_entity_colliders_root.queue_free()
	_entity_colliders_root = null

func _placement(row: Array) -> Transform3D:
	# Manifest angles are already reflected radians; never reflect Z here.
	var placement_basis: Basis = Basis(Vector3.UP, float(row[4])) * Basis(Vector3.RIGHT, float(row[3]))
	return Transform3D(placement_basis.scaled(Vector3.ONE * float(row[5])), Vector3(float(row[0]), float(row[1]), float(row[2])))

func load_entities(dir_res: String, dir_abs: String, map_name: String) -> void:
	var entities_arr: Array = _begin_entities(dir_res, dir_abs, map_name)
	var anim_rng: RandomNumberGenerator = _animation_rng()
	for ent_var: Variant in entities_arr:
		_spawn_entity(ent_var, dir_res, dir_abs, anim_rng)
	_attach_chunk_bodies_sync()

## The same, a few models per frame, after their files were read in the background.
func load_entities_stepped(dir_res: String, dir_abs: String, map_name: String, loader: MapLoader, transition: CanvasLayer, seq: int) -> void:
	await _free_entities_in_steps(loader)
	if loader.superseded(seq):
		return
	var entities_arr: Array = _begin_entities(dir_res, dir_abs, map_name)
	await loader.next_frame()
	if loader.superseded(seq):
		return
	var files: PackedStringArray = PackedStringArray()
	for ent_var: Variant in entities_arr:
		if typeof(ent_var) != TYPE_DICTIONARY:
			continue
		var rel: String = str((ent_var as Dictionary).get("glb_rel", ""))
		if rel.is_empty() or dir_res.is_empty():
			continue
		var path: String = dir_res.path_join(MapCatalog.resolve_exact_rel_path(dir_abs, rel))
		if ResourceLoader.exists(path) and not files.has(path):
			files.append(path)
	var held: Array[Resource] = await loader.load_in_background(files, 0.55, 0.78, seq, 4)
	if loader.superseded(seq):
		held.clear()
		return
	var anim_rng: RandomNumberGenerator = _animation_rng()
	for i: int in range(entities_arr.size()):
		if loader.superseded(seq):
			_discard_detached_chunk_bodies()
			held.clear()
			return
		await _spawn_entity_stepped(entities_arr[i], dir_res, dir_abs, anim_rng, loader, seq)
		if loader.superseded(seq):
			_discard_detached_chunk_bodies()
			held.clear()
			return
		transition.call("set_progress", lerpf(0.78, 0.90, float(i + 1) / maxi(1, entities_arr.size())))
		await loader.breathe()
	held.clear()
	await _attach_chunk_bodies_stepped(loader, transition, seq)

func _discard_detached_chunk_bodies() -> void:
	for body_v: Variant in _chunk_bodies.values():
		var body: Node = body_v as Node
		if is_instance_valid(body) and not body.is_inside_tree():
			body.free()
	_chunk_bodies.clear()

func _get_or_create_chunk_body(ckey: Vector2i) -> StaticBody3D:
	var body: StaticBody3D = _chunk_bodies.get(ckey, null) as StaticBody3D
	if body == null:
		body = StaticBody3D.new()
		body.name = "EntityChunkCol_%d_%d" % [ckey.x, ckey.y]
		body.position = Vector3(float(ckey.x) * SPATIAL_CHUNK_METERS, 0.0, float(ckey.y) * SPATIAL_CHUNK_METERS)
		body.collision_layer = 3
		body.collision_mask = 1
		_chunk_bodies[ckey] = body
	return body

func _attach_chunk_bodies_sync() -> void:
	if _entity_colliders_root == null:
		_discard_detached_chunk_bodies()
		return
	for body_v: Variant in _chunk_bodies.values():
		var body: StaticBody3D = body_v as StaticBody3D
		if is_instance_valid(body):
			if body.get_child_count() > 0:
				_entity_colliders_root.add_child(body)
			else:
				body.free()
	_chunk_bodies.clear()

func _attach_chunk_bodies_stepped(loader: MapLoader, transition: CanvasLayer, seq: int) -> void:
	if _entity_colliders_root == null:
		_discard_detached_chunk_bodies()
		return
	var bodies: Array = _chunk_bodies.values()
	_chunk_bodies.clear()
	for i: int in range(bodies.size()):
		if loader.superseded(seq):
			for j: int in range(i, bodies.size()):
				var rem: Node = bodies[j] as Node
				if is_instance_valid(rem) and not rem.is_inside_tree():
					rem.free()
			return
		var body: StaticBody3D = bodies[i] as StaticBody3D
		if is_instance_valid(body):
			if body.get_child_count() > 0:
				_entity_colliders_root.add_child(body)
			else:
				body.free()
		transition.call("set_progress", lerpf(0.90, 0.93, float(i + 1) / maxi(1, bodies.size())))
		await loader.breathe()

func _free_entities_in_steps(loader: MapLoader) -> void:
	_entity_tree_mmis.clear()
	_animated_entity_meshes.clear()
	_rain_batches.clear()
	for root: Node3D in [_entity_multimesh_root, _animated_entities_root, _entity_colliders_root]:
		if root != null and is_instance_valid(root):
			await loader.free_in_steps(root.get_children())

## The nodes that draw, for showing them again a few at a time.
func drawn_nodes() -> Array[Node]:
	var out: Array[Node] = []
	for root: Node3D in [_entity_multimesh_root, _animated_entities_root]:
		if root != null and is_instance_valid(root):
			out.append_array(root.get_children())
	return out

func _animation_rng() -> RandomNumberGenerator:
	var anim_rng: RandomNumberGenerator = RandomNumberGenerator.new()
	anim_rng.seed = 0xB14D415
	return anim_rng

func _begin_entities(dir_res: String, dir_abs: String, map_name: String) -> Array:
	clear_entities()
	var ent_json_name: String = MapCatalog.resolve_exact_filename(dir_abs, map_name + "_entities.json")
	var ent_json_abs: String = dir_abs.path_join(ent_json_name)
	if not FileAccess.file_exists(ent_json_abs):
		return []
	var txt: String = FileAccess.get_file_as_string(ent_json_abs)
	var parsed: Variant = JSON.parse_string(txt)
	if typeof(parsed) != TYPE_DICTIONARY:
		return []
	var root_dict: Dictionary = parsed as Dictionary
	last_entities_meta = root_dict
	var entities_var: Variant = root_dict.get("entities", [])
	if typeof(entities_var) != TYPE_ARRAY:
		return []

	_entity_multimesh_root = Node3D.new()
	_entity_multimesh_root.name = "MapEntitiesMultiMeshRoot"
	add_child(_entity_multimesh_root)

	_animated_entities_root = Node3D.new()
	_animated_entities_root.name = "MapAnimatedEntitiesRoot"
	add_child(_animated_entities_root)

	_entity_colliders_root = Node3D.new()
	_entity_colliders_root.name = "MapEntityCollidersRoot"
	add_child(_entity_colliders_root)

	_spawn_map_rain_emitter(root_dict, dir_res, dir_abs)

	var entities_arr: Array = entities_var as Array
	return entities_arr

func _spawn_entity(ent_var: Variant, dir_res: String, dir_abs: String, anim_rng: RandomNumberGenerator) -> void:
	if typeof(ent_var) != TYPE_DICTIONARY:
		return
	var ent: Dictionary = ent_var as Dictionary
	var glb_rel: String = str(ent.get("glb_rel", ""))
	var insts_var: Variant = ent.get("instances", [])
	if glb_rel.is_empty() or typeof(insts_var) != TYPE_ARRAY:
		return
	var insts: Array[Transform3D] = []
	for row_var: Variant in (insts_var as Array):
		if typeof(row_var) == TYPE_ARRAY and (row_var as Array).size() >= 6:
			insts.append(_placement(row_var as Array))
	if insts.is_empty():
		return

	var glb_rel_exact: String = MapCatalog.resolve_exact_rel_path(dir_abs, glb_rel)
	var e_res: String = dir_res.path_join(glb_rel_exact) if not dir_res.is_empty() else ""
	var e_abs: String = dir_abs.path_join(glb_rel_exact)
	var proto: Node3D = MapLoader.load_glb_scene_static(e_res, e_abs)
	if proto == null:
		return

	var ent_name: String = str(ent.get("name", "entity"))
	var fade_end_m: float = float(ent.get("fade_end_m", 180.0))
	var fade_start_m: float = clampf(float(ent.get("fade_start_m", fade_end_m)), 0.0, fade_end_m)
	var proto_ap: AnimationPlayer = _find_animation_player_recursive(proto)
	var is_animated_ent: bool = bool(ent.get("has_animation", false)) or (proto_ap != null)

	if is_animated_ent:
		animated_model_count += 1
		for i: int in range(insts.size()):
			# Duplicate a pristine scene, not an already sought animation.
			# Keep the imported Z-up correction below the EBP placement.
			var inst_node: Node3D = proto if i == insts.size() - 1 else (proto.duplicate() as Node3D)
			var anchor: Node3D = Node3D.new()
			anchor.name = "AnimEnt_%s_%03d" % [ent_name, i]
			anchor.transform = insts[i]
			anchor.add_child(inst_node)
			_configure_animated_entity_meshes_recursive(inst_node, fade_end_m)
			_animated_entities_root.add_child(anchor)

			var ap: AnimationPlayer = _find_animation_player_recursive(inst_node)
			if ap != null:
				var target_clip: StringName = &"DefaultLoop"
				if not ap.has_animation(target_clip):
					var alist: PackedStringArray = ap.get_animation_list()
					if not alist.is_empty():
						target_clip = StringName(alist[0])
				if ap.has_animation(target_clip):
					var anim: Animation = ap.get_animation(target_clip)
					anim.loop_mode = Animation.LOOP_LINEAR
					for t_idx: int in range(anim.get_track_count()):
						if anim.track_get_type(t_idx) == Animation.TYPE_ROTATION_3D:
							anim.track_set_interpolation_type(t_idx, Animation.INTERPOLATION_LINEAR)
					ap.speed_scale = 1.0
					ap.play(target_clip)
					if anim.length > 0.01:
						ap.seek(anim_rng.randf() * anim.length, true)

			animated_entity_count += 1
			entity_instance_count += 1
		return

	var enable_wind: bool = int(ent.get("shader_id", 0)) in [1, 2]
	var surfaces: Array[Dictionary] = []
	_extract_entity_surfaces_recursive(proto, Transform3D.IDENTITY, enable_wind, surfaces, fade_start_m, fade_end_m)
	proto.free()
	if surfaces.is_empty():
		return

	var is_small_foliage: bool = (fade_end_m <= 160.0) or (insts.size() >= 180 and ent_name.to_lower().contains("grass"))
	var col_shape: ConcavePolygonShape3D = null
	if not _is_non_solid_entity(ent_name, glb_rel_exact, surfaces):
		col_shape = _get_or_build_entity_collider_shape(glb_rel_exact, surfaces)
	var chunk_buckets: Dictionary = _partition_into_chunks(insts)
	for ckey: Vector2i in chunk_buckets:
		_emit_entity_chunk(ent_name, ckey, chunk_buckets[ckey] as Array, surfaces, fade_end_m, is_small_foliage, col_shape)

	entity_instance_count += insts.size()

func _spawn_entity_stepped(ent_var: Variant, dir_res: String, dir_abs: String, anim_rng: RandomNumberGenerator, loader: MapLoader, seq: int) -> void:
	if typeof(ent_var) != TYPE_DICTIONARY:
		return
	var ent: Dictionary = ent_var as Dictionary
	var glb_rel: String = str(ent.get("glb_rel", ""))
	var insts_var: Variant = ent.get("instances", [])
	if glb_rel.is_empty() or typeof(insts_var) != TYPE_ARRAY:
		return
	var insts: Array[Transform3D] = []
	for row_var: Variant in (insts_var as Array):
		if typeof(row_var) == TYPE_ARRAY and (row_var as Array).size() >= 6:
			insts.append(_placement(row_var as Array))
	if insts.is_empty():
		return

	var glb_rel_exact: String = MapCatalog.resolve_exact_rel_path(dir_abs, glb_rel)
	var e_res: String = dir_res.path_join(glb_rel_exact) if not dir_res.is_empty() else ""
	var e_abs: String = dir_abs.path_join(glb_rel_exact)
	var proto: Node3D = MapLoader.load_glb_scene_static(e_res, e_abs)
	if proto == null:
		return

	var ent_name: String = str(ent.get("name", "entity"))
	var fade_end_m: float = float(ent.get("fade_end_m", 180.0))
	var fade_start_m: float = clampf(float(ent.get("fade_start_m", fade_end_m)), 0.0, fade_end_m)
	var proto_ap: AnimationPlayer = _find_animation_player_recursive(proto)
	var is_animated_ent: bool = bool(ent.get("has_animation", false)) or (proto_ap != null)

	if is_animated_ent:
		animated_model_count += 1
		for i: int in range(insts.size()):
			if loader.superseded(seq):
				if i < insts.size() - 1 and is_instance_valid(proto) and not proto.is_inside_tree():
					proto.free()
				return
			var inst_node: Node3D = proto if i == insts.size() - 1 else (proto.duplicate() as Node3D)
			var anchor: Node3D = Node3D.new()
			anchor.name = "AnimEnt_%s_%03d" % [ent_name, i]
			anchor.transform = insts[i]
			anchor.add_child(inst_node)
			_configure_animated_entity_meshes_recursive(inst_node, fade_end_m)
			_animated_entities_root.add_child(anchor)

			var ap: AnimationPlayer = _find_animation_player_recursive(inst_node)
			if ap != null:
				var target_clip: StringName = &"DefaultLoop"
				if not ap.has_animation(target_clip):
					var alist: PackedStringArray = ap.get_animation_list()
					if not alist.is_empty():
						target_clip = StringName(alist[0])
				if ap.has_animation(target_clip):
					var anim: Animation = ap.get_animation(target_clip)
					anim.loop_mode = Animation.LOOP_LINEAR
					for t_idx: int in range(anim.get_track_count()):
						if anim.track_get_type(t_idx) == Animation.TYPE_ROTATION_3D:
							anim.track_set_interpolation_type(t_idx, Animation.INTERPOLATION_LINEAR)
					ap.speed_scale = 1.0
					ap.play(target_clip)
					if anim.length > 0.01:
						ap.seek(anim_rng.randf() * anim.length, true)

			animated_entity_count += 1
			entity_instance_count += 1
			if (i + 1) % 6 == 0:
				await loader.breathe()
		return

	var enable_wind: bool = int(ent.get("shader_id", 0)) in [1, 2]
	var surfaces: Array[Dictionary] = []
	_extract_entity_surfaces_recursive(proto, Transform3D.IDENTITY, enable_wind, surfaces, fade_start_m, fade_end_m)
	proto.free()
	if surfaces.is_empty():
		return

	var is_small_foliage: bool = (fade_end_m <= 160.0) or (insts.size() >= 180 and ent_name.to_lower().contains("grass"))
	var col_shape: ConcavePolygonShape3D = null
	if not _is_non_solid_entity(ent_name, glb_rel_exact, surfaces):
		col_shape = _get_or_build_entity_collider_shape(glb_rel_exact, surfaces)
		await loader.breathe()
		if loader.superseded(seq):
			return
	var chunk_buckets: Dictionary = _partition_into_chunks(insts)
	var chunk_done: int = 0
	for ckey: Vector2i in chunk_buckets:
		if loader.superseded(seq):
			return
		_emit_entity_chunk(ent_name, ckey, chunk_buckets[ckey] as Array, surfaces, fade_end_m, is_small_foliage, col_shape)
		chunk_done += 1
		if chunk_done % 4 == 0:
			await loader.breathe()

	entity_instance_count += insts.size()

func _partition_into_chunks(insts: Array[Transform3D]) -> Dictionary:
	# Partition by signed XZ cells. Bound each batch independently so
	# center-distance culling cannot hide a placement at its near edge.
	var chunk_buckets: Dictionary = {}
	for xf: Transform3D in insts:
		var cx: int = floori(xf.origin.x / SPATIAL_CHUNK_METERS)
		var cz: int = floori(xf.origin.z / SPATIAL_CHUNK_METERS)
		var ckey: Vector2i = Vector2i(cx, cz)
		if not chunk_buckets.has(ckey):
			chunk_buckets[ckey] = []
		var bucket: Array = chunk_buckets[ckey] as Array
		bucket.append(xf)
	return chunk_buckets

func _emit_entity_chunk(
	ent_name: String,
	ckey: Vector2i,
	c_rows: Array,
	surfaces: Array[Dictionary],
	fade_end_m: float,
	is_small_foliage: bool,
	col_shape: ConcavePolygonShape3D
) -> void:
	var bounds: AABB = AABB((c_rows[0] as Transform3D).origin, Vector3.ZERO)
	for xf: Transform3D in c_rows:
		bounds = bounds.expand(xf.origin)
	var chunk_origin: Vector3 = bounds.get_center()

	for surf_idx: int in range(surfaces.size()):
		var surf_rec: Dictionary = surfaces[surf_idx]
		var surf_mesh: Mesh = surf_rec["mesh"] as Mesh
		var local_xf: Transform3D = surf_rec["local_xform"] as Transform3D

		var mm: MultiMesh = MultiMesh.new()
		mm.transform_format = MultiMesh.TRANSFORM_3D
		mm.mesh = surf_mesh
		mm.instance_count = c_rows.size()

		var mesh_bounds: AABB = surf_mesh.get_aabb()
		if bool(surf_rec["wind"]):
			mesh_bounds = mesh_bounds.grow(WIND_AMPLITUDE * 1.35)
		var batch_bounds: AABB = AABB(bounds.position - chunk_origin, bounds.size)
		for i: int in range(c_rows.size()):
			var relative: Transform3D = c_rows[i] as Transform3D
			relative.origin -= chunk_origin
			var model: Transform3D = relative * local_xf
			mm.set_instance_transform(i, model)
			batch_bounds = batch_bounds.merge(model * mesh_bounds)
		mm.custom_aabb = batch_bounds
		var padding: float = batch_bounds.size.length() * 0.5
		var mmi: MultiMeshInstance3D = MultiMeshInstance3D.new()
		mmi.name = "EntityMM_%s_%d_%d_s%d" % [ent_name, ckey.x, ckey.y, surf_idx]
		mmi.position = chunk_origin
		mmi.multimesh = mm
		mmi.visibility_range_end = fade_end_m + padding if fade_end_m > 0.0 else 0.0
		mmi.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF if is_small_foliage else GeometryInstance3D.SHADOW_CASTING_SETTING_ON
		_entity_multimesh_root.add_child(mmi)
		entity_multimesh_count += 1
		if not is_small_foliage:
			_entity_tree_mmis.append(mmi)
			_entity_base_cull[mmi.get_instance_id()] = fade_end_m
			_chunk_padding[mmi.get_instance_id()] = padding

	if col_shape != null and _entity_colliders_root != null:
		var sb: StaticBody3D = _get_or_create_chunk_body(ckey)
		var body_origin: Vector3 = sb.position
		for i: int in range(c_rows.size()):
			var rel_xf: Transform3D = c_rows[i] as Transform3D
			if absf(rel_xf.basis.determinant()) < 0.0001:
				continue
			rel_xf.origin -= body_origin
			var cs: CollisionShape3D = CollisionShape3D.new()
			cs.shape = col_shape
			cs.transform = rel_xf
			sb.add_child(cs)
			entity_collider_count += 1

func apply_graphics_cull(prop_cull: float, prop_shadow_mode: GeometryInstance3D.ShadowCastingSetting) -> void:
	for tree_mmi: MultiMeshInstance3D in _entity_tree_mmis:
		if is_instance_valid(tree_mmi):
			tree_mmi.cast_shadow = prop_shadow_mode
			var base_end: float = float(_entity_base_cull.get(tree_mmi.get_instance_id(), 320.0))
			var padding: float = float(_chunk_padding.get(tree_mmi.get_instance_id(), 0.0))
			var distance: float = base_end if prop_cull <= 0.0 else minf(base_end, prop_cull * 1.15)
			tree_mmi.visibility_range_end = distance + padding if distance > 0.0 else 0.0

	for anim_mi: MeshInstance3D in _animated_entity_meshes:
		if is_instance_valid(anim_mi):
			var base_end: float = float(_entity_base_cull.get(anim_mi.get_instance_id(), 180.0))
			if prop_cull <= 0.0:
				anim_mi.visibility_range_end = base_end
			else:
				anim_mi.visibility_range_end = minf(base_end, maxf(95.0, prop_cull))

func _extract_entity_surfaces_recursive(
	node: Node,
	parent_xform: Transform3D,
	enable_foliage_wind: bool,
	out_surfaces: Array[Dictionary],
	fade_start: float,
	fade_end: float
) -> void:
	var cur_xform: Transform3D = parent_xform
	if node is Node3D:
		cur_xform = parent_xform * (node as Node3D).transform
	if node is MeshInstance3D:
		var mi: MeshInstance3D = node as MeshInstance3D
		if mi.mesh != null and mi.mesh.get_surface_count() > 0:
			var sc: int = mi.mesh.get_surface_count()
			var needs_copy: bool = mi.material_override != null
			for s_idx: int in range(sc):
				var check_mat: Material = mi.get_active_material(s_idx)
				if mi.get_surface_override_material(s_idx) != null:
					needs_copy = true
					break
				if enable_foliage_wind and check_mat is BaseMaterial3D:
					var cbm: BaseMaterial3D = check_mat as BaseMaterial3D
					if cbm.transparency == BaseMaterial3D.TRANSPARENCY_ALPHA_SCISSOR and cbm.albedo_texture != null:
						needs_copy = true
						break
			var batch_mesh: Mesh = (mi.mesh.duplicate() as Mesh) if needs_copy else mi.mesh
			var mesh_bounds: AABB = batch_mesh.get_aabb()
			var has_wind: bool = false
			if needs_copy:
				for s_idx: int in range(sc):
					var src_mat: Material = mi.get_active_material(s_idx)
					var final_mat: Material = src_mat
					if src_mat is BaseMaterial3D:
						var bm: BaseMaterial3D = src_mat as BaseMaterial3D
						if enable_foliage_wind and bm.transparency == BaseMaterial3D.TRANSPARENCY_ALPHA_SCISSOR and bm.albedo_texture != null:
							var wsmat: ShaderMaterial = ShaderMaterial.new()
							wsmat.shader = FoliageWindShader
							wsmat.set_shader_parameter("albedo_tex", bm.albedo_texture)
							wsmat.set_shader_parameter("albedo_tint", bm.albedo_color)
							wsmat.set_shader_parameter("alpha_scissor", bm.alpha_scissor_threshold)
							wsmat.set_shader_parameter("sway_amplitude", WIND_AMPLITUDE)
							wsmat.set_shader_parameter("sway_base_y", mesh_bounds.position.y)
							wsmat.set_shader_parameter("sway_height_ref", mesh_bounds.size.y)
							wsmat.set_shader_parameter("roughness_val", bm.roughness)
							wsmat.set_shader_parameter("fade_range", Vector2(fade_start, fade_end))
							final_mat = wsmat
							has_wind = true
							foliage_wind_surface_count += 1
					if final_mat != null:
						batch_mesh.surface_set_material(s_idx, final_mat)
			out_surfaces.append({"mesh": batch_mesh, "local_xform": cur_xform, "wind": has_wind})
	for child: Node in node.get_children():
		_extract_entity_surfaces_recursive(child, cur_xform, enable_foliage_wind, out_surfaces, fade_start, fade_end)

func _configure_animated_entity_meshes_recursive(node: Node, cull_end: float) -> void:
	if node is MeshInstance3D:
		var mi: MeshInstance3D = node as MeshInstance3D
		mi.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		mi.visibility_range_end = cull_end
		mi.visibility_range_end_margin = 12.0
		_animated_entity_meshes.append(mi)
		_entity_base_cull[mi.get_instance_id()] = cull_end
	for child: Node in node.get_children():
		_configure_animated_entity_meshes_recursive(child, cull_end)

func _find_animation_player_recursive(node: Node) -> AnimationPlayer:
	if node is AnimationPlayer:
		return node as AnimationPlayer
	for child: Node in node.get_children():
		var found: AnimationPlayer = _find_animation_player_recursive(child)
		if found != null:
			return found
	return null

# One static slot per SPT particle. The camera affects billboard orientation
# and visibility only. Never move emitter origins or tick 670 nodes in script.
const RAIN_SLOT_LIMIT: int = 23304 # Mountain_Beast: 182 * 120 + 488 * 3
const RAIN_SHADER: String = """
shader_type spatial;
render_mode unshaded, blend_mix, depth_draw_never, cull_disabled;
#include "res://shaders/atmosphere/rf_atmosphere.gdshaderinc"
uniform sampler2D sprite : filter_linear_mipmap, repeat_disable;
uniform vec2 half_xz;
uniform vec2 fade_m;
uniform float life;
uniform float speed;
uniform float gravity_y;
uniform vec3 ramp[5];
uniform float gain = 1.0;
varying float opacity;

void vertex() {
	// INSTANCE_CUSTOM: stagger in seconds, independent per-slot random seed.
	float elapsed = (TIME + INSTANCE_CUSTOM.x) * max(speed, 1.0) * 1.35;
	float age = mod(elapsed, life);
	float cycle = floor(elapsed / life);
	vec2 seed = INSTANCE_CUSTOM.yz + vec2(cycle, cycle);
	vec2 rnd = fract(sin(seed * vec2(12.9898, 78.233)) * 43758.5453);
	vec2 xz = (2.0 * rnd - 1.0) * half_xz;
	vec3 local_pos = vec3(xz.x, 0.5 * gravity_y * age * age, xz.y);
	vec2 track = ramp[0].yz;
	for (int i = 1; i < 5; i++) {
		float weight = clamp((age - ramp[i-1].x) / (ramp[i].x - ramp[i-1].x), 0.0, 1.0);
		track = mix(track, ramp[i].yz, weight);
	}
	float distance_m = distance(CAMERA_POSITION_WORLD, MODEL_MATRIX[3].xyz);
	opacity = track.x * (1.0 - clamp((distance_m - fade_m.x) / max(fade_m.y - fade_m.x, 1.0), 0.0, 1.0));
	vec4 center = MODELVIEW_MATRIX * vec4(local_pos, 1.0);
	vec2 streak_xy = vec2(VERTEX.x * 0.72, VERTEX.y * 1.35);
	center.xy += streak_xy * track.y * length(MODEL_MATRIX[0].xyz);
	POSITION = PROJECTION_MATRIX * center;
}

void fragment() {
	vec4 texel = texture(sprite, UV);
	float luma = max(texel.r, max(texel.g, texel.b));
	float streak = smoothstep(0.03, 0.24, luma);
	float out_a = streak * clamp(opacity * 0.85, 0.0, 0.88) * gain;
	if (out_a < 0.01) {
		discard;
	}
	ALBEDO = vec3(0.86, 0.93, 1.0) * atm_particle_light();
	ALPHA = out_a;
}
"""

func _spawn_map_rain_emitter(manifest: Dictionary, dir_res: String, dir_abs: String) -> void:
	var profiles: Array = manifest.get("rain_profiles", []) as Array
	var sprite: Dictionary = manifest.get("rain_sprite", {}) as Dictionary
	if profiles.is_empty() or sprite.is_empty():
		return # Count-only legacy manifests cannot place rain.
	var rel: String = MapCatalog.resolve_exact_rel_path(dir_abs, str(sprite["texture_rel"]))
	var path: String = dir_abs.path_join(rel)
	# The imported picture: an exported package does not hold the PNG itself.
	var source_tex: Texture2D = MapLoader.load_texture_with_fallback(dir_res.path_join(rel) if not dir_res.is_empty() else "", path)
	var image: Image = source_tex.get_image() if source_tex != null else null
	if image == null or image.is_empty():
		push_warning("Missing MapEntity rain sprite: " + path)
		return
	# It is imported without mipmaps, and thin streaks shimmer without them.
	if image.is_compressed():
		image.decompress()
	image.generate_mipmaps()
	var texture: ImageTexture = ImageTexture.create_from_image(image)
	var size_m: Array = sprite["size_m"] as Array
	var center_m: Array = sprite["center_m"] as Array
	var quad: QuadMesh = QuadMesh.new()
	quad.size = Vector2(float(size_m[0]), float(size_m[1]))
	quad.center_offset = Vector3(float(center_m[0]), float(center_m[1]), 0.0)
	var shader: Shader = Shader.new()
	shader.code = RAIN_SHADER
	var by_id: Dictionary = {}
	for ref: Dictionary in (manifest.get("references", []) as Array):
		if bool(ref.get("is_particle", false)):
			by_id[int(ref["entity_id"])] = ref
	var remaining: int = RAIN_SLOT_LIMIT
	for profile: Dictionary in profiles:
		var eid: int = int(profile["entity_id"])
		var source: Dictionary = by_id.get(eid, {}) as Dictionary
		if source.is_empty() or source["source_key"] != profile["source_key"]:
			continue
		var rows: Array = source["instances"] as Array
		var count: int = int(profile["num"])
		if count < 1 or count > 120 or rows.size() != int(profile["placements"]) or rows.size() * count > remaining:
			push_warning("Invalid MapEntity rain slot count")
			return
		remaining -= rows.size() * count
		_batch_rain(profile, rows, quad, texture, shader)

## Weather control for the stock rain emitters. 1 = as authored, 0 = dry.
func set_stock_rain(gain: float) -> void:
	for batch: MultiMeshInstance3D in _rain_batches:
		if is_instance_valid(batch):
			batch.visible = gain > 0.02
			(batch.material_override as ShaderMaterial).set_shader_parameter("gain", gain)

func _batch_rain(profile: Dictionary, rows: Array, quad: QuadMesh, texture: ImageTexture, shader: Shader) -> void:
	var box: Array = profile["box_half_xz_m"] as Array
	var half_xz: Vector2 = Vector2(float(box[0]), float(box[1]))
	var fade: Array = profile["fade_m"] as Array
	var fade_m: Vector2 = Vector2(float(fade[0]), float(fade[1]))
	var count: int = int(profile["num"])
	var life: float = float(profile["live_time"])
	var speed: float = float(profile["time_speed"])
	var gravity: float = float(profile["gravity_y_m"])
	var epsilon: float = float(profile["create_time_epsilon"])
	var ramp: PackedVector3Array = PackedVector3Array()
	var max_scale: float = 0.0
	for key: Array in (profile["time_alpha_scale"] as Array):
		ramp.append(Vector3(float(key[0]), float(key[1]) / 255.0, float(key[2])))
		max_scale = maxf(max_scale, float(key[2]))
	if ramp.size() != 5 or fade_m.y <= fade_m.x or speed <= 0.0 or life <= 0.0 or int(profile["alpha_type"]) != 3:
		return
	var material: ShaderMaterial = ShaderMaterial.new()
	material.shader = shader
	material.set_shader_parameter("sprite", texture)
	material.set_shader_parameter("half_xz", half_xz)
	material.set_shader_parameter("fade_m", fade_m)
	material.set_shader_parameter("life", life)
	material.set_shader_parameter("speed", speed)
	material.set_shader_parameter("gravity_y", gravity)
	material.set_shader_parameter("ramp", ramp)

	var chunks: Dictionary = {}
	for row: Array in rows:
		var xf: Transform3D = _placement(row)
		var cell: Vector2i = Vector2i(floori(xf.origin.x / SPATIAL_CHUNK_METERS), floori(xf.origin.z / SPATIAL_CHUNK_METERS))
		if not chunks.has(cell):
			chunks[cell] = []
		var bucket: Array = chunks[cell] as Array
		bucket.append(xf)

	var drop: float = -0.5 * gravity * life * life
	var radius: float = (quad.size.length() * 0.5 + quad.center_offset.length()) * max_scale
	var volume: AABB = AABB(Vector3(-half_xz.x, -drop, -half_xz.y), Vector3(2.0 * half_xz.x, drop, 2.0 * half_xz.y))
	var rng: RandomNumberGenerator = RandomNumberGenerator.new()
	rng.seed = int(profile["entity_id"])
	for cell: Vector2i in chunks:
		var placements: Array = chunks[cell] as Array
		var mm: MultiMesh = MultiMesh.new()
		mm.transform_format = MultiMesh.TRANSFORM_3D
		mm.use_custom_data = true
		mm.mesh = quad
		mm.instance_count = placements.size() * count
		var origin: Vector3 = (placements[0] as Transform3D).origin
		var bounds: AABB = AABB(Vector3.ZERO, Vector3.ZERO)
		var slot: int = 0
		for xf: Transform3D in placements:
			var relative: Transform3D = xf
			relative.origin -= origin
			bounds = bounds.merge((relative * volume).grow(radius * relative.basis.x.length()))
			for i: int in range(count):
				var phase: float = float(i) * life / speed / float(count) + (rng.randf() - 0.5) * epsilon
				mm.set_instance_transform(slot, relative)
				mm.set_instance_custom_data(slot, Color(phase, rng.randf(), rng.randf(), 1.0))
				slot += 1
		mm.custom_aabb = bounds
		var batch: MultiMeshInstance3D = MultiMeshInstance3D.new()
		batch.name = "MapRain_%d_%d_%d" % [int(profile["entity_id"]), cell.x, cell.y]
		batch.position = origin
		batch.multimesh = mm
		batch.material_override = material
		batch.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		batch.gi_mode = GeometryInstance3D.GI_MODE_DISABLED
		batch.visibility_range_end = fade_m.y + bounds.size.length() * 0.5
		_entity_multimesh_root.add_child(batch)
		_rain_batches.append(batch)
		rain_emitter_count += placements.size()

const _NON_SOLID_KEYWORDS: Array[String] = [
	"grass", "flower", "fern", "bush", "weed", "reed", "moss", "leaf", "leaves",
	"ivy", "vine", "shrub", "plant", "bird", "bat", "nabi", "butterfly", "fish",
	"rain", "snow", "particle", "fog", "mist", "glow", "fire", "flame", "spark",
	"smoke", "light", "flare", "water", "splash", "decal", "shadow", "cloud",
]

func _is_non_solid_entity(ent_name: String, glb_rel: String, surfaces: Array[Dictionary]) -> bool:
	var combined: String = (ent_name + " " + glb_rel).to_lower()
	for kw: String in _NON_SOLID_KEYWORDS:
		if combined.contains(kw):
			return true
	var max_height: float = 0.0
	var has_opaque_surface: bool = false
	for surf_rec: Dictionary in surfaces:
		var m: Mesh = surf_rec.get("mesh", null) as Mesh
		if m == null:
			continue
		var lxf: Transform3D = surf_rec.get("local_xform", Transform3D.IDENTITY) as Transform3D
		var ab: AABB = lxf * m.get_aabb()
		max_height = maxf(max_height, ab.size.y)
		if bool(surf_rec.get("wind", false)):
			continue
		for s_i: int in range(m.get_surface_count()):
			var mat: Material = m.surface_get_material(s_i)
			if mat is BaseMaterial3D:
				var bm: BaseMaterial3D = mat as BaseMaterial3D
				if bm.transparency == BaseMaterial3D.TRANSPARENCY_DISABLED:
					has_opaque_surface = true
			else:
				has_opaque_surface = true
	if max_height < 0.50 or not has_opaque_surface:
		return true
	return false

func _get_or_build_entity_collider_shape(cache_key: String, surfaces: Array[Dictionary]) -> ConcavePolygonShape3D:
	if _entity_shape_cache.has(cache_key):
		return _entity_shape_cache[cache_key] as ConcavePolygonShape3D
	var faces: PackedVector3Array = PackedVector3Array()
	for surf_rec: Dictionary in surfaces:
		if bool(surf_rec.get("wind", false)):
			continue
		var m: Mesh = surf_rec.get("mesh", null) as Mesh
		if m == null:
			continue
		var lxf: Transform3D = surf_rec.get("local_xform", Transform3D.IDENTITY) as Transform3D
		var all_opaque: bool = true
		for s_i: int in range(m.get_surface_count()):
			var mat_c: Material = m.surface_get_material(s_i)
			if mat_c is BaseMaterial3D and (mat_c as BaseMaterial3D).transparency != BaseMaterial3D.TRANSPARENCY_DISABLED:
				all_opaque = false
				break
		if all_opaque and lxf.is_equal_approx(Transform3D.IDENTITY):
			var raw_faces: PackedVector3Array = m.get_faces()
			if not raw_faces.is_empty():
				faces.append_array(raw_faces)
			continue
		for s_i: int in range(m.get_surface_count()):
			var mat: Material = m.surface_get_material(s_i)
			if mat is BaseMaterial3D and (mat as BaseMaterial3D).transparency != BaseMaterial3D.TRANSPARENCY_DISABLED:
				continue
			var arrays: Array = m.surface_get_arrays(s_i)
			if arrays.size() <= Mesh.ARRAY_VERTEX:
				continue
			var verts_var: Variant = arrays[Mesh.ARRAY_VERTEX]
			if typeof(verts_var) != TYPE_PACKED_VECTOR3_ARRAY:
				continue
			var verts: PackedVector3Array = verts_var as PackedVector3Array
			if verts.is_empty():
				continue
			var idx_var: Variant = arrays[Mesh.ARRAY_INDEX] if arrays.size() > Mesh.ARRAY_INDEX else null
			if typeof(idx_var) == TYPE_PACKED_INT32_ARRAY and not (idx_var as PackedInt32Array).is_empty():
				var idxs: PackedInt32Array = idx_var as PackedInt32Array
				var tri_n: int = (idxs.size() / 3) * 3
				var base_n: int = faces.size()
				faces.resize(base_n + tri_n)
				for k: int in range(tri_n):
					faces[base_n + k] = lxf * verts[idxs[k]]
			else:
				var tri_n2: int = (verts.size() / 3) * 3
				var base_n2: int = faces.size()
				faces.resize(base_n2 + tri_n2)
				for k: int in range(tri_n2):
					faces[base_n2 + k] = lxf * verts[k]
	var shape: ConcavePolygonShape3D = null
	if not faces.is_empty():
		shape = ConcavePolygonShape3D.new()
		shape.backface_collision = true
		shape.set_faces(faces)
	_entity_shape_cache[cache_key] = shape
	return shape
