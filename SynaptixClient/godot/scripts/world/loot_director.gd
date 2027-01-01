extends Node3D
## Loot on the ground: a marker with the item's name. A click or the pick-up key (ITEM_LOOTING, X)
## asks the server for it; the server decides and says when the box is gone. The bag is updated by the core.
## Names come from the server table file (`item_names_server.json`, keyed by table and row). Without it, or for
## a row it does not hold, the name stays neutral: table and row, never a guess.

const NAMES_PATH: String = "res://assets/generated/item_names_server.json"
## Tables whose items lie in stacks, so the amount means a count.
const STACK_TABLES: PackedInt32Array = [13, 17, 18, 20, 22, 23, 26, 30, 31, 32, 34, 35]
## Server's limit of 100 units, the original server's too: how far a box is looked for.
const PICK_RANGE_M: float = 100.0 * 0.1
## The character walks to the box and asks for it from here, seen from above.
const PICK_STOP_M: float = 0.6
## The server refuses a second take within 8 ticks of 50 ms; a little more while the key is held.
const REPEAT_MS: int = 500
const CLICK_RADIUS_PX: float = 34.0
## The original drop model (COM_ETC_BALL_255.BBX) is 2.4 x 2.4 x 2.0 units, 0.24 m here. A tilted cube of this
## edge covers about that much. The click area stays CLICK_RADIUS_PX, which is larger.
const CUBE_M: float = 0.12
const CUBE_HEIGHT_M: float = 0.1
const NAME_HEIGHT_M: float = 0.45
const REFUSALS: Dictionary = {4: "it is already gone", 5: "it belongs to another player", 6: "too far away", 8: "it cannot be picked up", 9: "too fast, try again", 11: "your bag is full", 16: "you have played too long"}
## A request without an answer is forgotten after this.
const ASK_TIMEOUT_MS: int = 4000

## box_index -> {"node": Node3D, "name": String, "info": Dictionary}
var _boxes: Dictionary = {}
## Requests waiting for an answer, oldest first: {"box": int, "name": String, "at": int}
var _asked: Array[Dictionary] = []
var _names: Dictionary = {}
var _mesh: BoxMesh = null
## The box the character is going to, -1 for none.
var _want: int = -1
var _hold_key: Key = KEY_NONE
var _last_ask_ms: int = -REPEAT_MS
## Boxes the server refused while the key is held: not asked again until it is let go.
var _refused: Dictionary = {}

func _ready() -> void:
	_load_names()
	_mesh = BoxMesh.new()
	_mesh.size = Vector3(CUBE_M, CUBE_M, CUBE_M)
	var mat: StandardMaterial3D = StandardMaterial3D.new()
	mat.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	mat.albedo_color = Color(1.0, 0.82, 0.3)
	_mesh.material = mat
	ClientSession.loot_appeared.connect(_on_appeared)
	ClientSession.loot_gone.connect(_on_gone)
	ClientSession.loot_result.connect(_on_result)
	ClientSession.left_field.connect(clear)
	ClientSession.map_portal_moved.connect(func(res: Dictionary) -> void:
		if int(res.get("err_code", 0)) == 0:
			clear()
	)
	ClientSession.revived_on_map.connect(func(_map: int, _pos: Vector3, map_changed: bool) -> void:
		if map_changed:
			clear()
	)
	ClientSession.phase_changed.connect(func(phase: String, _detail: String) -> void:
		if phase == "disconnected" or phase == "error":
			clear()
	)

func _load_names() -> void:
	if not FileAccess.file_exists(NAMES_PATH):
		return
	var data: Variant = JSON.parse_string(FileAccess.get_file_as_string(NAMES_PATH))
	if data is Dictionary and (data as Dictionary).get("tables") is Dictionary:
		_names = (data as Dictionary)["tables"]

func item_name(table: int, row: int) -> String:
	var rows: Variant = _names.get(str(table))
	if rows is Array and row >= 0 and row < (rows as Array).size() and not str(rows[row]).is_empty():
		return str(rows[row])
	return "Item %d-%d" % [table, row]

func _label_of(table: int, row: int, amount: int) -> String:
	var text: String = item_name(table, row)
	return "%s x%d" % [text, amount] if amount > 1 and STACK_TABLES.has(table) else text

func box_count() -> int:
	return _boxes.size()

func clear() -> void:
	for index: int in _boxes.keys():
		_on_gone(index)
	_asked.clear()

func _on_appeared(info: Dictionary) -> void:
	var index: int = int(info["box_index"])
	_on_gone(index)
	# The last child reads input first, so a click on loot does not also move the character.
	get_parent().move_child(self, -1)
	var node: Node3D = Node3D.new()
	node.name = "Loot%d" % index
	add_child(node)
	node.global_position = _on_floor(info["pos"])
	var cube: MeshInstance3D = MeshInstance3D.new()
	cube.mesh = _mesh
	cube.position.y = CUBE_HEIGHT_M
	cube.rotation = Vector3(0.6, 0.8, 0.0)
	cube.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	node.add_child(cube)
	var text: String = _label_of(int(info["table_code"]), int(info["item_index"]), int(info["amount"]))
	var label: Label3D = Label3D.new()
	label.name = "Name"
	label.text = text
	label.font_size = 24
	label.outline_size = 8
	label.pixel_size = 0.004
	label.modulate = Color(1.0, 0.9, 0.55)
	label.billboard = BaseMaterial3D.BILLBOARD_ENABLED
	label.position.y = NAME_HEIGHT_M
	label.visibility_range_end = 40.0
	node.add_child(label)
	_boxes[index] = {"node": node, "name": text, "info": info}

## The server's height can sit a little above or below the floor that is drawn.
func _on_floor(pos: Vector3) -> Vector3:
	var query: PhysicsRayQueryParameters3D = PhysicsRayQueryParameters3D.create(pos + Vector3(0.0, 1.5, 0.0), pos - Vector3(0.0, 4.0, 0.0))
	query.collision_mask = 2
	var hit: Dictionary = get_world_3d().direct_space_state.intersect_ray(query)
	return pos if hit.is_empty() else hit["position"]

func _on_gone(box_index: int) -> void:
	if not _boxes.has(box_index):
		return
	var node: Node3D = _boxes[box_index]["node"]
	_boxes.erase(box_index)
	node.queue_free()

func pickup(box_index: int) -> bool:
	if not _boxes.has(box_index) or ClientSession.is_dead:
		return false
	_drop_old_requests()
	for ask: Dictionary in _asked:
		if int(ask["box"]) == box_index:
			return false
	if not ClientSession.pickup_loot(box_index):
		ClientSession.push_system_chat("The pick-up could not be sent.", "SYSTEM")
		return false
	_asked.append({"box": box_index, "name": _boxes[box_index]["name"], "at": Time.get_ticks_msec()})
	return true

func _drop_old_requests() -> void:
	while not _asked.is_empty() and Time.get_ticks_msec() - int(_asked[0]["at"]) > ASK_TIMEOUT_MS:
		_asked.pop_front()

## The nearest box within the server's reach; -1 when there is none.
func nearest_box() -> int:
	var player: Node3D = get_parent().get_node_or_null("LocalPlayer") as Node3D
	var best: int = -1
	var best_dist: float = PICK_RANGE_M
	if player == null:
		return best
	for index: int in _boxes:
		if _hold_key != KEY_NONE and _refused.has(index):
			continue
		var dist: float = player.global_position.distance_to((_boxes[index]["node"] as Node3D).global_position)
		if dist <= best_dist:
			best = index
			best_dist = dist
	return best

## The box drawn under this screen point; -1 when there is none.
func box_at(point: Vector2) -> int:
	var camera: Camera3D = get_viewport().get_camera_3d()
	var best: int = -1
	var best_dist: float = CLICK_RADIUS_PX
	if camera == null:
		return best
	for index: int in _boxes:
		var base: Vector3 = (_boxes[index]["node"] as Node3D).global_position
		# The cube and its name both take the click.
		for height: float in [CUBE_HEIGHT_M, NAME_HEIGHT_M]:
			var at: Vector3 = base + Vector3(0.0, height, 0.0)
			if camera.is_position_behind(at):
				continue
			var dist: float = camera.unproject_position(at).distance_to(point)
			if dist <= best_dist:
				best = index
				best_dist = dist
	return best

func _unhandled_input(event: InputEvent) -> void:
	if _boxes.is_empty() or ClientSession.is_dead:
		return
	var mb: InputEventMouseButton = event as InputEventMouseButton
	if mb != null:
		if mb.pressed and mb.button_index == MOUSE_BUTTON_LEFT and Input.mouse_mode != Input.MOUSE_MODE_CAPTURED:
			var box: int = box_at(mb.position)
			if box >= 0:
				go_pick(box)
				get_viewport().set_input_as_handled()
		return
	var key: InputEventKey = event as InputEventKey
	if key == null:
		return
	var focus_owner: Control = get_viewport().gui_get_focus_owner()
	if KeybindManager.matches_action(key, "ITEM_LOOTING", focus_owner is LineEdit or focus_owner is TextEdit):
		_hold_key = key.keycode if key.keycode != KEY_NONE else key.physical_keycode
		_refused.clear()
		var near: int = nearest_box()
		if near >= 0:
			go_pick(near)
		else:
			ClientSession.push_system_chat("Nothing to pick up nearby.", "SYSTEM")
		get_viewport().set_input_as_handled()

## Walk up to a box and take it there.
func go_pick(box_index: int) -> void:
	if not _boxes.has(box_index) or ClientSession.is_dead:
		return
	_want = box_index
	var player: Node = get_parent().get_node_or_null("LocalPlayer")
	if player == null or not player.has_method("start_point_approach") or _gap(player, box_index) <= PICK_STOP_M:
		_reach(box_index)
	elif not bool(player.call("start_point_approach", (_boxes[box_index]["node"] as Node3D).global_position, PICK_STOP_M)):
		_want = -1

func _reach(box_index: int) -> void:
	_want = -1
	_last_ask_ms = Time.get_ticks_msec()
	pickup(box_index)

func _gap(player: Node, box_index: int) -> float:
	var away: Vector3 = (_boxes[box_index]["node"] as Node3D).global_position - (player as Node3D).global_position
	return Vector2(away.x, away.z).length()

func _hold_is_on() -> bool:
	var focus_owner: Control = get_viewport().gui_get_focus_owner()
	if focus_owner is LineEdit or focus_owner is TextEdit or not Input.is_key_pressed(_hold_key):
		return false
	return not KeybindManager.chatting_mode or Input.is_key_pressed(KEY_CTRL)

func _physics_process(_delta: float) -> void:
	if _hold_key != KEY_NONE and not _hold_is_on():
		_hold_key = KEY_NONE
		_refused.clear()
	var player: Node = get_parent().get_node_or_null("LocalPlayer")
	if _want >= 0:
		if ClientSession.is_dead or not _boxes.has(_want) or player == null:
			_want = -1
		elif _gap(player, _want) <= PICK_STOP_M:
			if player.has_method("cancel_approach") and bool(player.call("is_approaching_point")):
				return # the walk stops itself and tells the server where
			_reach(_want)
		elif not bool(player.call("is_approaching_point")):
			_want = -1 # walked elsewhere, or the way is blocked
		return
	# Held key: the next box, one at a time, once the server has answered.
	if _hold_key == KEY_NONE or ClientSession.is_dead or Time.get_ticks_msec() - _last_ask_ms < REPEAT_MS:
		return
	_drop_old_requests()
	if not _asked.is_empty():
		return
	var near: int = nearest_box()
	if near >= 0:
		go_pick(near)

func _on_result(code: int, item: Dictionary) -> void:
	_drop_old_requests()
	var asked: Dictionary = {} if _asked.is_empty() else _asked.pop_front()
	if code != 0:
		if asked.has("box") and code != 9:
			_refused[int(asked["box"])] = true
		if code == 11:
			_hold_key = KEY_NONE # the bag is full: the next box would be refused too
		ClientSession.push_system_chat("Cannot pick up: %s." % str(REFUSALS.get(code, "refused (code %d)" % code)), "SYSTEM")
		return
	# An answer for a stack names no item; then it is the box that was asked for.
	var text: String = str(asked.get("name", "an item"))
	if int(item.get("table_code", 0)) != 0 or int(item.get("item_index", 0)) != 0:
		text = _label_of(int(item["table_code"]), int(item["item_index"]), int(item.get("amount", 0)))
	ClientSession.push_system_chat("Picked up %s." % text, "SYSTEM")
