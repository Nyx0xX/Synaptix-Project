class_name SurfaceDetector
extends RefCounted
## Ground & Water Surface Classifier + Footstep Cadence Dispatcher (`scripts/player/surface/`):
## - Classifies terrain/prop/water surfaces (`DRY_EARTH`, `GRASS`, `STONE`, `METAL`, `WATER`) via
##   downward raycast inspection of collider, `MeshInstance3D`, material names, and albedo texture paths.
## - Supports deterministic QA surface overrides (`set_override_surface("WATER")`).
## - Drives speed-proportional footstep cadence for water wading ripples and sprint earth micro-dust.

const SURFACE_DRY_EARTH: String = "DRY_EARTH"
const SURFACE_GRASS: String = "GRASS"
const SURFACE_STONE: String = "STONE"
const SURFACE_METAL: String = "METAL"
const SURFACE_WATER: String = "WATER"
const SURFACE_LAVA: String = "LAVA"

const WATER_KEYWORDS: Array[String] = ["water", "river", "sea", "lake", "pond", "aqua", "stream", "ocean", "pool"]
const LAVA_KEYWORDS: Array[String] = ["lava", "magma", "v_lava"]
const GRASS_KEYWORDS: Array[String] = ["grass", "lawn", "moss", "leaf", "meadow", "turf", "bella_floor", "forest"]
const METAL_KEYWORDS: Array[String] = ["metal", "steel", "iron", "grate", "bridge", "deck", "mech", "plate", "pipe", "bmd_"]
const STONE_KEYWORDS: Array[String] = ["stone", "rock", "cliff", "tile", "pave", "brick", "wall", "concrete", "marble", "plaza", "stair"]

var current_surface: String = SURFACE_DRY_EARTH
var override_surface: String = ""
var has_water_plane: bool = false
var water_plane_y: float = -99999.0
var fluid_zones: Array[Dictionary] = []
var _cells: Dictionary = {}
var _legacy_zones: Array[Dictionary] = []
var current_fluid_y: float = -99999.0
var submersion_depth: float = 0.0

var _probe_accum: float = 0.10
var _step_accum: float = 0.0

func set_override_surface(surf_name: String) -> void:
	override_surface = surf_name.strip_edges().to_upper()
	if not override_surface.is_empty():
		current_surface = override_surface

func clear_override_surface() -> void:
	override_surface = ""

func is_in_fluid() -> bool:
	return current_fluid_y > -9000.0

func set_map_water_plane(enabled: bool, level_y: float = 0.0) -> void:
	has_water_plane = enabled
	water_plane_y = level_y

func set_fluid_zones(zones: Array[Dictionary]) -> void:
	fluid_zones = zones
	_cells.clear()
	_legacy_zones.clear()
	for zone: Dictionary in zones:
		if not zone.has("cell"):
			_legacy_zones.append(zone)
			continue
		var key: Vector2i = zone["cell"] as Vector2i
		if not _cells.has(key):
			_cells[key] = []
		var bucket: Array = _cells[key] as Array
		bucket.append(zone)
	current_surface = SURFACE_DRY_EARTH
	current_fluid_y = -99999.0
	submersion_depth = 0.0

static func fluid_height(zone: Dictionary, point: Vector3) -> float:
	# Cells are a broad phase only. Interpolate the height of the closest
	# intersected triangle; never fill a dry gap between disconnected ponds.
	var bounds: AABB = zone.get("aabb", AABB()) as AABB
	if point.x < bounds.position.x or point.x > bounds.end.x or point.z < bounds.position.z or point.z > bounds.end.z:
		return -INF
	if not zone.has("triangles"):
		var y: float = float(zone.get("surface_y", bounds.end.y))
		return y if point.y <= y + 0.35 and point.y >= bounds.position.y else -INF
	var triangles: PackedVector3Array = zone["triangles"] as PackedVector3Array
	var depth: float = float(zone["depth"])
	var best: float = -INF
	for k: int in range(0, triangles.size(), 3):
		var a: Vector3 = triangles[k]
		var ab: Vector3 = triangles[k + 1] - a
		var ac: Vector3 = triangles[k + 2] - a
		var ap: Vector3 = point - a
		var det: float = ab.x * ac.z - ac.x * ab.z
		if absf(det) < 0.00000001:
			continue
		var u: float = (ap.x * ac.z - ac.x * ap.z) / det
		var v: float = (ab.x * ap.z - ap.x * ab.z) / det
		if u < -0.000001 or v < -0.000001 or u + v > 1.000001:
			continue
		var height: float = a.y + u * ab.y + v * ac.y
		if point.y <= height + 0.35 and point.y >= height - depth and absf(height - point.y) < absf(best - point.y):
			best = height
	return best

func sample_surface(body: CharacterBody3D, delta: float, force_now: bool = false) -> String:
	if not override_surface.is_empty():
		current_surface = override_surface
		return current_surface

	var was_in_fluid: bool = (current_surface == SURFACE_WATER or current_surface == SURFACE_LAVA)
	submersion_depth = 0.0
	var bp: Vector3 = body.global_position
	var cell: Vector2i = Vector2i(floori(bp.x / 24.0), floori(bp.z / 24.0))
	var zones: Array = _cells.get(cell, []) as Array
	var nearest: float = INF
	for z: Dictionary in (zones if _legacy_zones.is_empty() else zones + _legacy_zones):
		var sy: float = fluid_height(z, bp)
		if absf(sy - bp.y) < nearest:
			nearest = absf(sy - bp.y)
			current_fluid_y = sy
			submersion_depth = maxf(0.0, sy - bp.y)
			current_surface = str(z.get("kind", SURFACE_WATER)).to_upper()
	if is_finite(nearest):
		return current_surface

	if has_water_plane and bp.y <= water_plane_y + 0.28:
		current_fluid_y = water_plane_y
		submersion_depth = maxf(0.0, water_plane_y - bp.y)
		current_surface = SURFACE_WATER
		return current_surface

	# Immediately clear fluid state the exact frame the player exits a water/lava zone
	if was_in_fluid:
		current_fluid_y = -99999.0
		submersion_depth = 0.0
		current_surface = SURFACE_DRY_EARTH
		force_now = true

	_probe_accum += delta
	if not force_now and _probe_accum < 0.10:
		return current_surface
	_probe_accum = 0.0

	var world: World3D = body.get_world_3d()
	if world == null or world.direct_space_state == null:
		return current_surface

	var from_p: Vector3 = body.global_position + Vector3(0.0, 0.45, 0.0)
	var to_p: Vector3 = body.global_position - Vector3(0.0, 1.35, 0.0)
	var q: PhysicsRayQueryParameters3D = PhysicsRayQueryParameters3D.create(from_p, to_p)
	q.collision_mask = 2
	q.collide_with_areas = false
	q.exclude = [body.get_rid()]
	var hit: Dictionary = world.direct_space_state.intersect_ray(q)
	if hit.is_empty():
		return current_surface

	var collider: Object = hit.get("collider", null)
	var probed: String = _classify_collider(collider, int(hit.get("face_index", -1)))
	# Solid terrain raycasts outside fluid volumes must never re-latch WATER/LAVA ripples on dry land
	if probed == SURFACE_WATER or probed == SURFACE_LAVA:
		probed = SURFACE_DRY_EARTH
	current_surface = probed
	return current_surface

func step_footstep_cadence(delta: float, grounded: bool, planar_speed: float, is_running: bool) -> bool:
	if not grounded or planar_speed < 0.65:
		_step_accum = 0.0
		return false
	var interval: float = 0.32 if is_running else 0.52
	_step_accum += delta
	if _step_accum >= interval:
		_step_accum = fmod(_step_accum, interval)
		return true
	return false

func _classify_collider(collider: Object, face: int = -1) -> String:
	if collider == null:
		return SURFACE_DRY_EARTH
	var tokens: String = ""
	if collider is Node:
		var cn: Node = collider as Node
		if cn.has_meta("surface_type"):
			return str(cn.get_meta("surface_type")).to_upper()
		tokens += cn.name.to_lower() + " "
		var p: Node = cn.get_parent()
		if p != null:
			if p.has_meta("surface_type"):
				return str(p.get_meta("surface_type")).to_upper()
			tokens += p.name.to_lower() + " "
			if face >= 0 and p.has_meta("rf_face_ends"):
				var ends: PackedInt32Array = p.get_meta("rf_face_ends") as PackedInt32Array
				var names: PackedStringArray = p.get_meta("rf_ground_tokens") as PackedStringArray
				for i: int in range(ends.size()):
					if face < ends[i]:
						return _ground_kind(names[i])
			elif p is MeshInstance3D:
				tokens += _extract_mesh_material_tokens(p as MeshInstance3D)

	return _ground_kind(tokens)

func _ground_kind(tokens: String) -> String:
	for kw: String in GRASS_KEYWORDS:
		if tokens.contains(kw):
			return SURFACE_GRASS
	for kw: String in METAL_KEYWORDS:
		if tokens.contains(kw):
			return SURFACE_METAL
	for kw: String in STONE_KEYWORDS:
		if tokens.contains(kw):
			return SURFACE_STONE
	return SURFACE_DRY_EARTH

func _extract_mesh_material_tokens(mi: MeshInstance3D) -> String:
	if mi == null or mi.mesh == null or mi.mesh.get_surface_count() == 0:
		return ""
	var out: String = ""
	var sc: int = mini(4, mi.mesh.get_surface_count())
	for s_idx: int in range(sc):
		var mat: Material = mi.get_active_material(s_idx)
		if mat == null:
			continue
		out += mat.resource_name.to_lower() + " "
		if mat is BaseMaterial3D:
			var bm: BaseMaterial3D = mat as BaseMaterial3D
			if bm.albedo_texture != null:
				out += bm.albedo_texture.resource_path.to_lower() + " "
		elif mat is ShaderMaterial:
			var sm: ShaderMaterial = mat as ShaderMaterial
			var tex_var: Variant = sm.get_shader_parameter("albedo_tex")
			if tex_var is Texture2D:
				out += (tex_var as Texture2D).resource_path.to_lower() + " "
	return out
