extends Node3D
## Steam, low mist and dust at the places of the original RF particle emitters.
## MEDIUM and HIGH show a few small sheets, ULTRA and EXTREME real fog volumes, with a sheet inside each plume
## for the fine detail the fog grid cannot hold. Only the nearest are active.
## During a dust storm extra walls of dust stand on open ground around the player.

const CardShader: Shader = preload("res://shaders/atmosphere/rf_steam_card.gdshader")
const VolumeShader: Shader = preload("res://shaders/atmosphere/rf_vent_fog.gdshader")
const Presets: GDScript = preload("res://scripts/world/atmosphere/atmosphere_presets.gd")

enum Kind { VENT, FALL, MIST, DUST, WALL }

## Per kind: speed, shape (1 = rising plume, -1 = pours out of a pipe, 0 = low bank), strength of a sheet, density of a volume.
const FLOW: Array[Vector4] = [
	Vector4(0.030, 1.0, 0.80, 0.22), Vector4(0.034, -1.0, 0.72, 0.20), Vector4(0.0015, 0.0, 0.30, 0.09),
	Vector4(-0.008, 0.0, 0.40, 0.07), Vector4(0.004, 0.0, 0.60, 0.18)]
const CARD_SIZE: Array[Vector2] = [Vector2(4.2, 7.0), Vector2(3.6, 6.0), Vector2(8.0, 3.6), Vector2(6.0, 5.0), Vector2(8.0, 5.0)]
const VOLUME_SIZE: Array[Vector3] = [
	Vector3(6.0, 10.0, 6.0), Vector3(5.0, 7.0, 5.0), Vector3(22.0, 5.0, 22.0), Vector3(12.0, 9.0, 12.0), Vector3(26.0, 12.0, 26.0)]
const RANGE_CARD: float = 75.0
const RANGE_VOLUME: float = 110.0
const CHECK_SEC: float = 0.5
const FADE_SEC: float = 1.4
const WALL_CELL_M: float = 34.0
const TERRAIN_MASK: int = 2

var _spots: PackedVector3Array = PackedVector3Array()
var _kinds: PackedInt32Array = PackedInt32Array()
var _scales: PackedFloat32Array = PackedFloat32Array()
var _tint: Color = Color(0.80, 0.83, 0.86)
var _dust_tint: Color = Color(0.72, 0.60, 0.46)
var _glow: float = 0.0
var _limit: int = 0
var _volumes: bool = false
var _wait: float = 0.0
var _dust: float = 0.0
## Each slot: node, material, key of its emitter ("" = free), fade 0 to 1, wanted.
var _slots: Array[Dictionary] = []
var _wall_ground: Dictionary[Vector2i, float] = {}

## Kind of an original emitter by its file name, -1 = something else such as fire or light.
static func kind_of(source_key: String) -> int:
	var file: String = source_key.get_file().to_lower()
	if not file.ends_with(".spt") or file.contains("cloud"):
		return -1
	if file.begins_with("smk") or file.contains("steam") or file.begins_with("smoke_up") or file.begins_with("fire_fog"):
		return Kind.VENT
	if file.begins_with("smoke_down") or file.begins_with("smog_down"):
		return Kind.FALL
	if file.contains("smog") or file.contains("fog"):
		return Kind.MIST
	if file.begins_with("down_dust") or file.begins_with("sand"):
		return Kind.DUST
	return -1

func load_map(entities_meta: Dictionary, biome_look: Array) -> void:
	_clear_slots()
	_spots.clear()
	_kinds.clear()
	_scales.clear()
	_wall_ground.clear()
	_wait = 0.0
	_tint = biome_look[0] as Color
	_dust_tint = biome_look[1] as Color
	_glow = float(biome_look[2])
	for ref_var: Variant in entities_meta.get("references", []) as Array:
		if not ref_var is Dictionary:
			continue
		var ref: Dictionary = ref_var as Dictionary
		var kind: int = kind_of(str(ref.get("source_key", "")))
		if kind < 0:
			continue
		for row_var: Variant in ref.get("instances", []) as Array:
			if not row_var is Array or (row_var as Array).size() < 6:
				continue
			var row: Array = row_var as Array
			_spots.append(Vector3(float(row[0]), float(row[1]), float(row[2])))
			_kinds.append(kind)
			_scales.append(clampf(sqrt(absf(float(row[5]))), 0.75, 1.5))

func emitter_count() -> int:
	return _spots.size()

func active_count() -> int:
	var n: int = 0
	for slot: Dictionary in _slots:
		n += 1 if str(slot["key"]) != "" else 0
	return n

## Tier 0 to 4. Everything is off for `active` = false: Classic mode, sealed maps and Chip War Smart Mode.
func set_level(tier: int, active: bool) -> void:
	var limit: int = Presets.FOG_VENTS[clampi(tier, 0, Presets.FOG_VENTS.size() - 1)] if active else 0
	var volumes: bool = int((Presets.TIERS[clampi(tier, 0, Presets.TIERS.size() - 1)] as Dictionary)["volumetric"]) > 0
	if limit == _limit and volumes == _volumes:
		return
	_free_slots()
	_limit = limit
	_volumes = volumes
	_wait = 0.0
	for i: int in range(limit):
		_slots.append(_make_slot())

func update(delta: float, camera: Camera3D, dust: float, wet: float) -> void:
	if _limit == 0 or camera == null:
		return
	_dust = dust
	_wait -= delta
	if _wait <= 0.0:
		_wait = CHECK_SEC
		_choose(camera.global_position, -camera.global_basis.z)
	for slot: Dictionary in _slots:
		if str(slot["key"]) == "":
			continue
		var goal: float = 1.0 if bool(slot["wanted"]) else 0.0
		var kind: int = int(slot["kind"])
		var now: float = move_toward(float(slot["fade"]), goal, delta / FADE_SEC)
		slot["fade"] = now
		var node: Node3D = slot["node"] as Node3D
		if now <= 0.0 and goal <= 0.0:
			slot["key"] = ""
			node.visible = false
			continue
		var share: float = 1.0
		if kind == Kind.DUST:
			share = 1.0 - smoothstep(0.1, 0.5, wet)
		elif kind == Kind.WALL:
			share = smoothstep(0.15, 0.8, dust)
		(slot["material"] as ShaderMaterial).set_shader_parameter("fade", smoothstep(0.0, 1.0, now) * share)
		if slot["detail"] != null:
			(slot["detail"] as ShaderMaterial).set_shader_parameter("fade", smoothstep(0.0, 1.0, now) * share)

## Nearest emitters first, those behind the camera later, never two of a kind on the same spot.
func _choose(eye: Vector3, ahead: Vector3) -> void:
	var reach: float = RANGE_VOLUME if _volumes else RANGE_CARD
	var active: Dictionary[String, Dictionary] = {}
	for slot: Dictionary in _slots:
		if str(slot["key"]) != "":
			active[str(slot["key"])] = slot
	var found: Array[Array] = []
	for i: int in range(_spots.size()):
		var way: Vector3 = _spots[i] - eye
		var dist: float = way.length()
		if dist > reach:
			continue
		var key: String = str(i)
		found.append([_rank(way, dist, ahead, active.has(key)), key, _spots[i], _kinds[i], _scales[i]])
	if _dust > 0.15:
		_add_walls(found, eye, ahead, active, reach)
	found.sort_custom(func(a: Array, b: Array) -> bool: return float(a[0]) < float(b[0]))
	var picked: Array[Array] = []
	for row: Array in found:
		if picked.size() >= _limit:
			break
		var kind: int = int(row[3])
		var room: float = (VOLUME_SIZE[kind].x if _volumes else CARD_SIZE[kind].x) * 0.55
		var free: bool = true
		for other: Array in picked:
			if int(other[3]) == kind and (other[2] as Vector3).distance_to(row[2] as Vector3) < room:
				free = false
				break
		if free:
			picked.append(row)
	for slot: Dictionary in _slots:
		slot["wanted"] = false
	var fresh: Array[Array] = []
	for row: Array in picked:
		if active.has(str(row[1])):
			active[str(row[1])]["wanted"] = true
		else:
			fresh.append(row)
	for slot: Dictionary in _slots:
		if fresh.is_empty():
			break
		if str(slot["key"]) == "":
			_place(slot, fresh.pop_front() as Array)

func _rank(way: Vector3, dist: float, ahead: Vector3, shown: bool) -> float:
	return (dist + 28.0 * maxf(0.0, -way.dot(ahead) / maxf(dist, 0.1))) * (0.8 if shown else 1.0)

## Dust storms: one wall per cell of a fixed grid in the world, standing on the real ground.
func _add_walls(found: Array[Array], eye: Vector3, ahead: Vector3, active: Dictionary[String, Dictionary], reach: float) -> void:
	var here: Vector2i = Vector2i(floori(eye.x / WALL_CELL_M), floori(eye.z / WALL_CELL_M))
	for x: int in range(here.x - 2, here.x + 3):
		for z: int in range(here.y - 2, here.y + 3):
			var cell: Vector2i = Vector2i(x, z)
			var pick: int = hash(cell)
			var at: Vector2 = (Vector2(cell) + Vector2(0.2 + 0.6 * float(pick % 97) / 96.0, 0.2 + 0.6 * float((pick >> 8) % 89) / 88.0)) * WALL_CELL_M
			if not _wall_ground.has(cell):
				_wall_ground[cell] = _ground(at, eye.y)
			var y: float = _wall_ground[cell]
			var way: Vector3 = Vector3(at.x, y, at.y) - eye
			var dist: float = way.length()
			if is_finite(y) and dist < reach:
				var key: String = "w%d_%d" % [x, z]
				found.append([_rank(way, dist, ahead, active.has(key)) * 0.7, key, Vector3(at.x, y, at.y), Kind.WALL, 1.0])

## Open ground below the sky near this height, INF where a roof or nothing is found.
func _ground(at: Vector2, near_y: float) -> float:
	var query: PhysicsRayQueryParameters3D = PhysicsRayQueryParameters3D.create(Vector3(at.x, near_y + 140.0, at.y), Vector3(at.x, near_y - 60.0, at.y), TERRAIN_MASK)
	var hit: Dictionary = get_world_3d().direct_space_state.intersect_ray(query)
	if hit.is_empty() or (hit["position"] as Vector3).y > near_y + 25.0:
		return INF
	return (hit["position"] as Vector3).y

func _make_slot() -> Dictionary:
	var material: ShaderMaterial = ShaderMaterial.new()
	var detail: ShaderMaterial = null
	var node: Node3D = null
	if _volumes:
		material.shader = VolumeShader
		var volume: FogVolume = FogVolume.new()
		volume.shape = RenderingServer.FOG_VOLUME_SHAPE_BOX
		volume.material = material
		node = volume
		detail = ShaderMaterial.new()
		node.add_child(_make_card(detail))
	else:
		node = _make_card(material)
	node.visible = false
	node.physics_interpolation_mode = Node.PHYSICS_INTERPOLATION_MODE_OFF
	add_child(node)
	return {"node": node, "material": material, "detail": detail, "key": "", "kind": 0, "fade": 0.0, "wanted": false}

func _make_card(material: ShaderMaterial) -> MeshInstance3D:
	material.shader = CardShader
	var card: MeshInstance3D = MeshInstance3D.new()
	card.mesh = QuadMesh.new()
	card.material_override = material
	card.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	card.gi_mode = GeometryInstance3D.GI_MODE_DISABLED
	# The sheet turns to the camera in the shader, so its box must hold every direction.
	card.custom_aabb = AABB(Vector3(-0.5, -0.5, -4.0), Vector3(1.0, 1.0, 8.0))
	card.physics_interpolation_mode = Node.PHYSICS_INTERPOLATION_MODE_OFF
	return card

func _place(slot: Dictionary, row: Array) -> void:
	var kind: int = int(row[3])
	var foot: Vector3 = row[2] as Vector3
	var gain: float = float(row[4])
	var node: Node3D = slot["node"] as Node3D
	var height: float = 0.0
	# A pipe outlet pours down from its emitter.
	var lift: float = -1.0 if kind == Kind.FALL else 1.0
	if _volumes:
		var size: Vector3 = VOLUME_SIZE[kind] * gain
		(node as FogVolume).size = size
		height = size.y
		node.global_transform = Transform3D(Basis.IDENTITY, foot + Vector3.UP * ((height * 0.5 - 0.3) * lift))
		var card: Node3D = node.get_child(0) as Node3D
		card.visible = kind <= Kind.FALL
		_stand(card, kind, gain, foot, lift)
	else:
		_stand(node, kind, gain, foot, lift)
	var tint: Color = _dust_tint if kind >= Kind.DUST else _tint
	var material: ShaderMaterial = slot["material"] as ShaderMaterial
	material.set_shader_parameter("look", Vector4(tint.r, tint.g, tint.b, FLOW[kind].w if _volumes else FLOW[kind].z))
	material.set_shader_parameter("flow", Vector4(FLOW[kind].x, FLOW[kind].y, _glow if kind == Kind.VENT else 0.0, fposmod(foot.x * 0.137 + foot.z * 0.071, 1.0)))
	material.set_shader_parameter("fade", 0.0)
	if slot["detail"] != null:
		var detail: ShaderMaterial = slot["detail"] as ShaderMaterial
		detail.set_shader_parameter("look", Vector4(tint.r, tint.g, tint.b, FLOW[kind].z))
		detail.set_shader_parameter("flow", material.get_shader_parameter("flow"))
		detail.set_shader_parameter("fade", 0.0)
	slot["key"] = str(row[1])
	slot["kind"] = kind
	slot["fade"] = 0.0
	slot["wanted"] = true
	node.visible = true

func _stand(card: Node3D, kind: int, gain: float, foot: Vector3, lift: float) -> void:
	var flat: Vector2 = CARD_SIZE[kind] * gain
	flat *= minf(1.0, 8.0 / flat.x)
	card.global_transform = Transform3D(Basis.from_scale(Vector3(flat.x, flat.y, 1.0)), foot + Vector3.UP * ((flat.y * 0.5 - 0.2) * lift))

func _clear_slots() -> void:
	for slot: Dictionary in _slots:
		slot["key"] = ""
		slot["fade"] = 0.0
		(slot["node"] as Node3D).visible = false

func _free_slots() -> void:
	for slot: Dictionary in _slots:
		(slot["node"] as Node3D).queue_free()
	_slots.clear()
