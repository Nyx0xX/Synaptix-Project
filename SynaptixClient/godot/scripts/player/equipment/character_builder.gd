extends Node
## Builds and changes the look of one character: race body, face, hair, armour, weapon, shield, cloak, mount.
## One part for every place that shows a person: own character, other players, character screen, preview.
## Everything comes from `data/body_models.json`; a new item or mount needs new data only.
##
## Use: `bind(body_root)` once (a node holding a race body with its Skeleton3D), then `wear(description)` as
## often as the gear changes. Only places that changed are rebuilt.
## description = {race_sex: 0..4, looks: {place: 0..4}, gear: {table: row}, mount: item number or -1,
##   levels: {table: upgrade level}, upgrades: {table: the server's upgrade word}}
## Every builder is in the group `rf_character_builder`; `worn()` and `weapon_dressed` tell what it holds.

signal dressed()
## Weapon or shield changed or went (item, level or model). Arguments are the weapon's; `worn()` has the rest.
signal weapon_dressed(nodes: Array, level: int)

const HELD: Dictionary = {"shield": 5, "weapon": 6}

## Overridden by tests; in the game always the converted assets.
static var asset_root: String = "res://assets/generated/"
static var data_path: String = "res://data/body_models.json"

static var _data: Dictionary = {}
static var _meshes: Dictionary = {} # path -> Array of [Mesh, Skin, Transform3D]
static var _logged: Dictionary = {}

var _body: Node3D = null
var _skeleton: Skeleton3D = null
var _base_meshes: Array[MeshInstance3D] = []
var _shown: Dictionary = {} # place -> path
var _nodes: Dictionary = {} # place -> Array of nodes
var _wanted: Dictionary = {} # place -> path, waiting for the loader
var _shadows: bool = true
var _items: Dictionary = {} # place -> what is held
var _next_items: Dictionary = {} # the same, until the models are there
var _told: Array = [{}, [], []] # what `weapon_dressed` said last


func _init() -> void:
	add_to_group(&"rf_character_builder")


## What is held in "weapon" or "shield": {table, row (-1 without item), level, upgrade (-1 when unknown),
## nodes (one holder per hand)}.
func worn(place: String) -> Dictionary:
	var item: Dictionary = _items.get(place, {})
	return {"table": int(HELD.get(place, -1)), "row": int(item.get("row", -1)), "level": int(item.get("level", 0)),
		"upgrade": int(item.get("upgrade", -1)), "nodes": _held_nodes(place)}


func _held_nodes(place: String) -> Array:
	return (_nodes.get(place, []) as Array).filter(func(node: Variant) -> bool: return is_instance_valid(node))


func _ids(place: String) -> Array:
	return _held_nodes(place).map(func(node: Node) -> int: return node.get_instance_id())


func _tell() -> void:
	var now: Array = [_items, _ids("weapon"), _ids("shield")]
	if now == _told:
		return
	_told = now.duplicate(true)
	weapon_dressed.emit(_held_nodes("weapon"), int((_items.get("weapon", {}) as Dictionary).get("level", 0)))


static func data() -> Dictionary:
	if _data.is_empty():
		var parsed: Variant = JSON.parse_string(FileAccess.get_file_as_string(data_path))
		if parsed is Dictionary:
			_data = parsed as Dictionary
		else:
			push_warning("Body data missing or unreadable: %s" % data_path)
	return _data


static func body_name(race_sex: int) -> String:
	var bodies: Array = data().get("bodies", [])
	if bodies.is_empty():
		return ""
	return str(bodies[clampi(race_sex, 0, bodies.size() - 1)])


## The race body every character is built on (skeleton and animations).
static func body_path(race_sex: int) -> String:
	return asset_root + "characters/%s_default.glb" % body_name(race_sex)


## The own character's looks, from the `base_shape` of the character list.
static func looks_from_shape(base_shape: int) -> Dictionary:
	var out: Dictionary = {}
	var places: Dictionary = data().get("shape_places", {})
	for place: String in places:
		out[place] = (base_shape >> (4 * int(places[place]))) & 0xF
	return out


## A stranger's looks, from the two bytes the server sends in `[3,31]`.
static func looks_from_wire(face: int, hair: int) -> Dictionary:
	var out: Dictionary = {}
	var places: Dictionary = data().get("wire_looks", {})
	for place: String in places:
		out[place] = face if str(places[place]) == "face" else hair
	return out


static func _log_once(key: String, text: String) -> void:
	if not _logged.has(key):
		_logged[key] = true
		push_warning(text)


func bind(body_root: Node3D) -> bool:
	_clear_all()
	_body = body_root
	_base_meshes.clear()
	var found: Array[Node] = body_root.find_children("*", "Skeleton3D", true, false)
	_skeleton = null if found.is_empty() else found[0] as Skeleton3D
	if _skeleton == null:
		return false
	# Only the meshes of the body itself: what hangs on bones belongs to somebody else.
	for node: Node in body_root.find_children("*", "MeshInstance3D", true, false):
		if _hanging_on_bone(node):
			continue
		_base_meshes.append(node as MeshInstance3D)
	return true


func bound_to() -> Node3D:
	return _body


func set_shadows(on: bool) -> void:
	if on == _shadows:
		return
	_shadows = on
	for list: Array in _nodes.values():
		for node: Node in list:
			_shadow(node)


func wear(description: Dictionary) -> void:
	if _skeleton == null or data().is_empty():
		return
	var race_sex: int = int(description.get("race_sex", 0))
	var body: String = body_name(race_sex)
	var looks: Dictionary = description.get("looks", {})
	var gear: Dictionary = description.get("gear", {})
	var wanted: Dictionary = {}
	for place: String in data().get("fixed", []):
		wanted[place] = _default_part(body, place, int(looks.get(place, 0)))
	for slot: Dictionary in data().get("slots", []):
		var place: String = str(slot["name"])
		var table: int = int(slot["table"])
		var path: String = ""
		if gear.has(table):
			path = _item_path(str(table), int(gear[table]), race_sex)
			if path == "" and bool(slot.get("rigid", false)) and _unknown_row(str(table), int(gear[table])):
				path = "stand-in:%s" % place
		if path == "" and slot.has("default"):
			path = _default_part(body, str(slot["default"]), int(looks.get(slot["default"], 0)))
		wanted[place] = path
	_head_rules(wanted, body, looks)
	_next_items = {}
	var levels: Dictionary = description.get("levels", {})
	var upgrades: Dictionary = description.get("upgrades", {})
	for place: String in HELD:
		var table: int = int(HELD[place])
		if gear.has(table):
			_next_items[place] = {"row": int(gear[table]), "level": int(levels.get(table, 0)), "upgrade": int(upgrades.get(table, -1))}
	var mount: int = int(description.get("mount", -1))
	wanted["mount"] = _mount_path(mount, race_sex)
	_wanted.clear()
	for place: String in wanted:
		var path: String = str(wanted[place])
		if str(_shown.get(place, "")) == path:
			continue
		_wanted[place] = path
		if path.begins_with("res://") and ResourceLoader.exists(path):
			ResourceLoader.load_threaded_request(path)
	set_process(not _wanted.is_empty())
	_apply_ready()


func _process(_delta: float) -> void:
	_apply_ready()


## True while a part is still loading.
func busy() -> bool:
	return not _wanted.is_empty()


func _apply_ready() -> void:
	if _wanted.is_empty():
		set_process(false)
		_items = _next_items
		_tell()
		return
	for place: String in _wanted:
		var path: String = str(_wanted[place])
		if path.begins_with("res://") and ResourceLoader.load_threaded_get_status(path) == ResourceLoader.THREAD_LOAD_IN_PROGRESS:
			return # All places change in the same frame, never half a suit.
	for place: String in _wanted:
		_replace(place, str(_wanted[place]))
	_wanted.clear()
	set_process(false)
	# The plain body stays until the parts cover it: nobody is ever invisible.
	var covered: bool = _nodes.has("upper") and _nodes.has("lower")
	for mesh: MeshInstance3D in _base_meshes:
		if is_instance_valid(mesh):
			mesh.visible = not covered
	_items = _next_items
	_tell()
	dressed.emit()


func _item_row(table: String, row: int) -> int:
	var rows: Array = (data().get("tables", {}) as Dictionary).get(table, [])
	return int(rows[row]) if row >= 0 and row < rows.size() else -1


func _unknown_row(table: String, row: int) -> bool:
	var look: int = _item_row(table, row)
	if look > 0:
		return false
	_log_once("row:%s:%d" % [table, row], "No model known for item table %s row %d" % [table, row])
	return true


func _item_path(table: String, row: int, race_sex: int) -> String:
	var look: int = _item_row(table, row)
	if look < 0 and table == "7":
		return "" # A mount worn in the cloak place of an older server.
	if look <= 0:
		_unknown_row(table, row)
		return ""
	var rel: String = str((data()["looks"][look] as Array)[race_sex])
	return "" if rel == "" else asset_root + rel


func _default_part(body: String, place: String, look: int) -> String:
	var list: Array = ((data().get("defaults", {}) as Dictionary).get(body, {}) as Dictionary).get(place, [])
	if list.is_empty():
		return ""
	var rel: String = str(list[clampi(look, 0, list.size() - 1)])
	return "" if rel == "" else asset_root + rel


func _mount_path(item_number: int, race_sex: int) -> String:
	if item_number < 0:
		return ""
	var mounts: Dictionary = data().get("mounts", {})
	var look: int = int(mounts.get(str(item_number), 0))
	var rel: String = "" if look <= 0 else str((data()["looks"][look] as Array)[race_sex])
	if rel == "":
		_log_once("mount:%d" % item_number, "No model known for mount %d" % item_number)
		return ""
	return asset_root + rel


## What the helmet leaves of the head: another face for some headgear, and the hair where the skull is open.
func _head_rules(wanted: Dictionary, body: String, looks: Dictionary) -> void:
	var helmet: String = str(wanted.get("helmet", "")).trim_prefix(asset_root)
	var face: String = str((data().get("helmet_faces", {}) as Dictionary).get(helmet, ""))
	if face != "":
		wanted["face"] = asset_root + face
	var open: bool = (data().get("open_heads", []) as Array).has(helmet)
	wanted["hair"] = _default_part(body, "helmet", int(looks.get("helmet", 0))) if open else ""


func _replace(place: String, path: String) -> void:
	_remove(place)
	_shown[place] = path
	if path == "":
		return
	var slot: Dictionary = {}
	for entry: Dictionary in data().get("slots", []):
		if str(entry["name"]) == place:
			slot = entry
	var made: Array = []
	if path.begins_with("stand-in:"):
		_stand_in(place, made)
	elif place == "mount":
		var mount: Node3D = _scene(path)
		if mount != null:
			_body.add_child(mount)
			made.append(mount)
	elif bool(slot.get("rigid", false)):
		_hang(path, made)
		var other: String = str((data().get("offhand", {}) as Dictionary).get(path.trim_prefix(asset_root), ""))
		if other != "":
			_hang(asset_root + other, made)
	else:
		for part: Array in _skinned(path):
			var worn: MeshInstance3D = MeshInstance3D.new()
			worn.mesh = part[0] as Mesh
			worn.skin = _known_bones(part[1] as Skin)
			_skeleton.add_child(worn)
			worn.transform = part[2] as Transform3D
			worn.skeleton = worn.get_path_to(_skeleton)
			made.append(worn)
	if made.is_empty():
		_log_once("file:" + path, "Model could not be loaded: %s" % path)
		return
	for node: Node in made:
		_shadow(node)
	_nodes[place] = made


## One surface per material instead of one per source object: the same picture with fewer draws. Helper
## objects that the converter merged into a part (`hidden` in the data) are left out. Detail levels are kept.
static func _merged(mesh: Mesh, hidden: Array) -> Mesh:
	var source: ArrayMesh = mesh as ArrayMesh
	if source == null or source.get_blend_shape_count() > 0:
		return mesh
	var left_out: Array = hidden.map(func(value: Variant) -> int: return int(value))
	var groups: Dictionary = {} # [material, format, primitive] -> surfaces
	for i: int in range(source.get_surface_count()):
		if left_out.has(i):
			continue
		var key: Array = [source.surface_get_material(i), source.surface_get_format(i), source.surface_get_primitive_type(i)]
		if not groups.has(key):
			groups[key] = []
		(groups[key] as Array).append(i)
	if left_out.is_empty() and groups.size() == source.get_surface_count():
		return mesh
	var out: ArrayMesh = ArrayMesh.new()
	for key: Array in groups:
		var arrays: Array = []
		var full: Array = [] # per surface: its indices, moved to its place in the joined vertices
		var lods: Array = [] # per surface: [[edge length, indices]]
		var base: int = 0
		for i: int in groups[key]:
			var part: Array = source.surface_get_arrays(i)
			var count: int = (part[Mesh.ARRAY_VERTEX] as PackedVector3Array).size()
			var index: PackedInt32Array = PackedInt32Array() if part[Mesh.ARRAY_INDEX] == null else part[Mesh.ARRAY_INDEX]
			if index.is_empty():
				index = PackedInt32Array(range(count))
			full.append(_moved(index, base))
			var levels: Array = []
			for lod: Dictionary in RenderingServer.mesh_get_surface(source.get_rid(), i).get("lods", []):
				var raw: PackedByteArray = lod["index_data"]
				var small: PackedInt32Array = PackedInt32Array()
				if count <= 65536:
					small.resize(raw.size() / 2)
					for n: int in range(small.size()):
						small[n] = raw.decode_u16(n * 2)
				else:
					small = raw.to_int32_array()
				levels.append([float(lod["edge_length"]), _moved(small, base)])
			lods.append(levels)
			if arrays.is_empty():
				arrays = part
			else:
				for kind: int in range(Mesh.ARRAY_MAX):
					if kind != Mesh.ARRAY_INDEX and arrays[kind] != null:
						var joined: Variant = arrays[kind]
						joined.append_array(part[kind])
						arrays[kind] = joined
			base += count
		var indices: PackedInt32Array = PackedInt32Array()
		for list: PackedInt32Array in full:
			indices.append_array(list)
		arrays[Mesh.ARRAY_INDEX] = indices
		var depth: int = 0
		for levels: Array in lods:
			depth = maxi(depth, levels.size())
		var joined_lods: Dictionary = {}
		for level: int in range(depth):
			var edge: float = 0.0
			var list: PackedInt32Array = PackedInt32Array()
			for s: int in range(lods.size()):
				var levels: Array = lods[s]
				if levels.is_empty():
					list.append_array(full[s])
				else:
					var pick: Array = levels[mini(level, levels.size() - 1)]
					edge = maxf(edge, float(pick[0]))
					list.append_array(pick[1])
			joined_lods[edge] = list
		out.add_surface_from_arrays(key[2], arrays, [], joined_lods, int(key[1]) & Mesh.ARRAY_FLAG_USE_8_BONE_WEIGHTS)
		out.surface_set_material(out.get_surface_count() - 1, key[0])
	return out


static func _moved(index: PackedInt32Array, by: int) -> PackedInt32Array:
	var out: PackedInt32Array = index.duplicate()
	for n: int in range(out.size()):
		out[n] += by
	return out


## A rigid mesh hangs on the bone its file names.
func _hang(path: String, made: Array) -> void:
	var bone: String = str((data().get("bone", {}) as Dictionary).get(path.trim_prefix(asset_root), ""))
	var index: int = _skeleton.find_bone(bone)
	if index < 0:
		_log_once("bone:" + path, "No bone for %s (%s)" % [path, bone])
		return
	var model: Node3D = _scene(path)
	if model == null:
		return
	var holder: BoneAttachment3D = BoneAttachment3D.new()
	_skeleton.add_child(holder)
	holder.bone_name = bone
	holder.add_child(model)
	made.append(holder)


## A plain grey block where an unknown weapon or shield would be.
func _stand_in(place: String, made: Array) -> void:
	var index: int = _skeleton.find_bone("Bip01 L Forearm" if place == "shield" else "Bip01 R Hand")
	if index < 0:
		return
	var holder: BoneAttachment3D = BoneAttachment3D.new()
	_skeleton.add_child(holder)
	holder.bone_idx = index
	var block: BoxMesh = BoxMesh.new()
	block.size = Vector3(0.06, 0.06, 0.5) if place == "weapon" else Vector3(0.05, 0.4, 0.3)
	var grey: StandardMaterial3D = StandardMaterial3D.new()
	grey.albedo_color = Color(0.5, 0.52, 0.56)
	block.material = grey
	var mesh: MeshInstance3D = MeshInstance3D.new()
	mesh.mesh = block
	holder.add_child(mesh)
	made.append(holder)


static func _scene(path: String) -> Node3D:
	if path.begins_with("res://"):
		var packed: PackedScene = load(path) as PackedScene
		return null if packed == null else packed.instantiate() as Node3D
	var document: GLTFDocument = GLTFDocument.new()
	var state: GLTFState = GLTFState.new()
	if document.append_from_file(path, state) != OK:
		return null
	return document.generate_scene(state) as Node3D


## Some models name end bones ("Finger0Nub") that a body does not have; those follow the bone before them.
## Without this the engine writes an error line for each.
func _known_bones(skin: Skin) -> Skin:
	if skin == null:
		return null
	var out: Skin = skin
	for i: int in range(skin.get_bind_count()):
		var bone: String = str(skin.get_bind_name(i))
		if bone.ends_with("Nub") and _skeleton.find_bone(bone) < 0 and _skeleton.find_bone(bone.trim_suffix("Nub")) >= 0:
			if out == skin:
				out = skin.duplicate() as Skin
			out.set_bind_name(i, bone.trim_suffix("Nub"))
	return out


## Meshes of a skinned part, shared by everybody who wears it.
static func _skinned(path: String) -> Array:
	if _meshes.has(path):
		return _meshes[path]
	var out: Array = []
	var donor: Node3D = _scene(path)
	if donor != null:
		var hidden: Array = (data().get("hidden", {}) as Dictionary).get(path.trim_prefix(asset_root), [])
		for node: Node in donor.find_children("*", "MeshInstance3D", true, false):
			var from: MeshInstance3D = node as MeshInstance3D
			out.append([_merged(from.mesh, hidden), from.skin, from.transform])
		donor.free()
		_meshes[path] = out
	return out


func _hanging_on_bone(node: Node) -> bool:
	var up: Node = node.get_parent()
	while up != null and up != _body:
		if up is BoneAttachment3D:
			return true
		up = up.get_parent()
	return false


func _shadow(node: Node) -> void:
	var list: Array[Node] = node.find_children("*", "MeshInstance3D", true, false)
	if node is MeshInstance3D:
		list.append(node)
	for mesh: Node in list:
		(mesh as MeshInstance3D).cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_ON if _shadows else GeometryInstance3D.SHADOW_CASTING_SETTING_OFF


func _remove(place: String) -> void:
	for node: Node in _nodes.get(place, []):
		if is_instance_valid(node):
			node.queue_free()
	_nodes.erase(place)
	_shown.erase(place)


func _clear_all() -> void:
	for place: String in _nodes.keys():
		_remove(place)
	_shown.clear()
	_wanted.clear()
	_items = {}
	_next_items = {}
	_tell()
