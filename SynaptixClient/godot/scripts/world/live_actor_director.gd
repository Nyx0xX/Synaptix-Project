extends Node
## Monsters and NPCs that the server reports, shown with their own model and name.
## Child of CombatDirector: shown actors live in its actor table, so targeting, hits and radar work on them.
## Only the nearest MAX_SHOWN get a model; the rest are kept as data until they come closer.

const CharacterRoster: GDScript = preload("res://scripts/player/equipment/character_roster.gd")

const INDEX_PATH: String = "res://assets/generated/actor_index.json"
const MODEL_ROOT: String = "res://assets/generated/"
const MAX_SHOWN: int = 48
const BUILDS_PER_FRAME: int = 3
const SORT_INTERVAL_SEC: float = 0.4
const DEFAULT_SPEED: float = 3.0
const SNAP_DISTANCE_M: float = 6.0
const DEATH_SEC: float = 2.2

var _combat: Node = null
var _monsters: Array = []
var _npcs: Array = []
var _known: Dictionary = {} # serial -> entry
var _sort_left: float = 0.0


func setup(combat: Node) -> void:
	_combat = combat
	# Other players and the own worn gear: their own part, fed by ClientSession.
	var roster: Node = CharacterRoster.new()
	roster.name = "CharacterRoster"
	add_child(roster)
	roster.call("setup", combat)
	ClientSession.actor_appeared.connect(_on_appeared)
	ClientSession.actor_gone.connect(_on_gone)
	ClientSession.entered_field.connect(func(_w: int, _m: int, _p: Vector3) -> void: clear())
	ClientSession.map_portal_moved.connect(func(result: Dictionary) -> void:
		if int(result.get("err_code", 1)) == 0:
			clear()
	)
	ClientSession.left_field.connect(clear)
	ClientSession.phase_changed.connect(func(phase: String, _detail: String) -> void:
		if phase == "disconnected" or phase == "error":
			clear()
	)


## True once the server has reported at least one monster or NPC on this map.
func is_live() -> bool:
	return not _known.is_empty()


func known_count() -> int:
	return _known.size()


func shown_count() -> int:
	var total: int = 0
	for e: Dictionary in _known.values():
		if bool(e["shown"]):
			total += 1
	return total


func is_npc(serial: int) -> bool:
	return _known.has(serial) and bool((_known[serial] as Dictionary)["npc"])


## The monster's row in the server table, or -1 (NPC or unknown).
func table_row(serial: int) -> int:
	if not _known.has(serial) or bool((_known[serial] as Dictionary)["npc"]):
		return -1
	return int((_known[serial] as Dictionary)["rec_index"])

func clear() -> void:
	for serial: int in _known.keys():
		_hide(serial)
	_known.clear()


func _load_index() -> void:
	if not _monsters.is_empty():
		return
	var parsed: Variant = JSON.parse_string(FileAccess.get_file_as_string(INDEX_PATH))
	if parsed is Dictionary:
		_monsters = (parsed as Dictionary).get("monsters", []) as Array
		_npcs = (parsed as Dictionary).get("npcs", []) as Array
	if _monsters.is_empty():
		push_warning("Actor index missing or unreadable: %s" % INDEX_PATH)


func _on_appeared(info: Dictionary) -> void:
	_load_index()
	var serial: int = int(info["serial"])
	var npc: bool = bool(info["npc"])
	var rec: int = int(info["rec_index"])
	var pos: Vector3 = info["pos"] as Vector3
	if _known.has(serial):
		var old: Dictionary = _known[serial]
		if int(old["rec_index"]) == rec and bool(old["npc"]) == npc:
			old["pos"] = pos
			old["goal"] = pos
			return
		_hide(serial)

	var title: String = "NPC" if npc else "Monster"
	var entry: Dictionary = {
		"npc": npc, "rec_index": rec, "net_index": int(info["net_index"]),
		"name": "%s #%d" % [title, rec], "level": 1, "hp": 1, "scale": 1.0, "glb": "",
		"pos": pos, "goal": pos, "speed": DEFAULT_SPEED, "yaw": info.get("yaw", null),
		"last_ms": Time.get_ticks_msec(), "shown": false,
	}
	if npc and rec >= 0 and rec < _npcs.size():
		var row: Array = _npcs[rec]
		# Two fields of the original table (NDStore.edf): what the NPC does and what it is called.
		entry["own_name"] = str(row[0])
		entry["role"] = str(row[1])
		entry["name"] = ("%s %s" % [row[1], row[0]]).strip_edges()
		entry["glb"] = str(row[2])
	elif not npc and rec >= 0 and rec < _monsters.size():
		var row: Array = _monsters[rec]
		entry["name"] = str(row[0])
		entry["level"] = int(row[1])
		entry["hp"] = maxi(1, int(row[2]))
		entry["scale"] = clampf(float(row[3]), 0.05, 12.0)
		entry["glb"] = str(row[4])
	if str(entry["glb"]) != "":
		ResourceLoader.load_threaded_request(MODEL_ROOT + str(entry["glb"]))
	if info.get("target_xz", null) != null:
		var t: Vector2 = info["target_xz"] as Vector2
		entry["goal"] = Vector3(t.x, pos.y, t.y)
	_known[serial] = entry
	_sort_left = 0.0


func _on_gone(info: Dictionary) -> void:
	var serial: int = int(info["serial"])
	if not _known.has(serial):
		return
	var died: bool = not bool(info["npc"]) and int(info.get("reason", 1)) == 0
	_hide(serial, died)
	_known.erase(serial)


## Monster move message: `pos` is where it is now, `target_xz` where it walks to.
func moved(serial: int, pos: Vector3, has_target: bool, target_xz: Vector2) -> void:
	if not _known.has(serial):
		return
	var e: Dictionary = _known[serial]
	var now: int = Time.get_ticks_msec()
	var dt: float = float(now - int(e["last_ms"])) / 1000.0
	var travelled: float = (e["pos"] as Vector3).distance_to(pos)
	if dt > 0.05 and dt < 1.5 and travelled > 0.05:
		e["speed"] = clampf(travelled / dt, 0.5, 9.0)
	e["last_ms"] = now
	e["pos"] = pos
	e["goal"] = Vector3(target_xz.x, pos.y, target_xz.y) if has_target else pos
	e["yaw"] = null


func _process(delta: float) -> void:
	if _known.is_empty():
		return
	_sort_left -= delta
	if _sort_left <= 0.0:
		_sort_left = SORT_INTERVAL_SEC
		_refresh_shown()
	for serial: int in _known.keys():
		var e: Dictionary = _known[serial]
		if bool(e["shown"]):
			_walk(serial, e, delta)


func _refresh_shown() -> void:
	var here: Vector3 = ClientSession.local_godot_pos
	var order: Array = _known.keys()
	order.sort_custom(func(a: int, b: int) -> bool:
		return here.distance_squared_to(_known[a]["pos"]) < here.distance_squared_to(_known[b]["pos"])
	)
	for i: int in range(MAX_SHOWN, order.size()):
		if bool((_known[order[i]] as Dictionary)["shown"]):
			_hide(order[i])
	var built: int = 0
	for i: int in range(mini(MAX_SHOWN, order.size())):
		if built >= BUILDS_PER_FRAME:
			_sort_left = 0.0 # go on next frame
			return
		var e: Dictionary = _known[order[i]]
		if not bool(e["shown"]) and _model_ready(e):
			_show(order[i], e)
			built += 1


func _model_ready(e: Dictionary) -> bool:
	if str(e["glb"]) == "":
		return true
	return ResourceLoader.load_threaded_get_status(MODEL_ROOT + str(e["glb"])) != ResourceLoader.THREAD_LOAD_IN_PROGRESS


func _show(serial: int, e: Dictionary) -> void:
	var glb: String = str(e["glb"])
	var tint: Color = ThemeManager.get_color("accent_secondary" if bool(e["npc"]) else "faction_accretia")
	_combat.add_live_actor(serial, int(e["net_index"]), str(e["name"]), int(e["level"]), not bool(e["npc"]),
		int(e["hp"]), e["pos"] as Vector3, tint, "" if glb == "" else MODEL_ROOT + glb, float(e["scale"]))
	e["shown"] = true
	if bool(e["npc"]) and str(e.get("role", "")) != "":
		_combat.set_npc_names(serial, str(e["role"]), str(e.get("own_name", "")))
	var node: Node3D = _combat.get_actor_node(serial)
	if node == null:
		return
	if e["yaw"] != null:
		# The server's yaw byte is atan2(dz, dx) in RF space, 0 to 255 over -PI to PI. Godot mirrors z.
		var a: float = float(e["yaw"]) / 255.0 * TAU - PI
		node.rotation.y = atan2(-cos(a), sin(a))
	MonsterMotor.snap_to_ground(node, _combat.get_world_3d(), 1.0, 12.0, true)


func _hide(serial: int, died: bool = false) -> void:
	if not _known.has(serial) or not bool((_known[serial] as Dictionary)["shown"]):
		return
	(_known[serial] as Dictionary)["shown"] = false
	_combat.remove_live_actor(serial, DEATH_SEC if died else 0.0)


func _walk(serial: int, e: Dictionary, delta: float) -> void:
	var node: Node3D = _combat.get_actor_node(serial)
	if node == null:
		return
	var goal: Vector3 = e["goal"] as Vector3
	var diff: Vector3 = goal - node.global_position
	diff.y = 0.0
	var dist: float = diff.length()
	var walking: bool = dist > 0.15
	if walking:
		var lag: float = node.global_position.distance_to(e["pos"] as Vector3)
		if lag > SNAP_DISTANCE_M and Time.get_ticks_msec() - int(e["last_ms"]) < 500:
			node.global_position = e["pos"] as Vector3
		else:
			node.global_position += diff / dist * minf(dist, float(e["speed"]) * (1.0 + lag * 0.15) * delta)
		node.rotation.y = lerp_angle(node.rotation.y, atan2(-diff.x, -diff.z), clampf(delta * 8.0, 0.0, 1.0))
		MonsterMotor.snap_to_ground(node, _combat.get_world_3d(), delta, 10.0, false)
	_combat.set_actor_walking(serial, walking)
