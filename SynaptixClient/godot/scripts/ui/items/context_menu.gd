extends PanelContainer
## Right-click menu, for a player or an item. `open` takes `[{id, text, reason}]`; a row with a `reason`
## is greyed and says why. Closes on Esc or a click elsewhere. Add as a child of a full-screen root.

const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")
const Text: GDScript = preload("res://scripts/ui/text.gd")
const WIDTH: float = 190.0

signal chosen(id: String)

## The player menu of `CGUISelectedCharMenu`. Which rows can be used is the caller's decision.
const PLAYER: Array[String] = ["party", "trade", "whisper", "buddy", "guild", "look"]

## The player rows; `reasons` maps an id to why it cannot be used now.
static func player_rows(reasons: Dictionary = {}) -> Array:
	var out: Array = []
	for id: String in PLAYER:
		out.append({"id": id, "text": Text.t("menu.player." + id), "reason": reasons.get(id, "")})
	return out

var _list: VBoxContainer = null

func _init() -> void:
	name = "ContextMenu"
	theme_type_variation = &"RfWindow"
	visible = false
	custom_minimum_size.x = WIDTH
	_list = Kit.col(Kit.pad(self, 6, 6, 6, 6), 2)

func open(at: Vector2, title: String, rows: Array) -> void:
	for child: Node in _list.get_children():
		_list.remove_child(child)
		child.queue_free()
	Kit.label(_list, title, &"RfTitle")
	Kit.rule(_list)
	for entry: Dictionary in rows:
		var id: String = str(entry["id"])
		var button: Button = Kit.button(_list, str(entry["text"]), func() -> void:
			visible = false
			chosen.emit(id))
		button.alignment = HORIZONTAL_ALIGNMENT_LEFT
		var reason: String = str(entry.get("reason", ""))
		button.disabled = not reason.is_empty()
		button.tooltip_text = reason
	visible = true
	move_to_front()
	reset_size()
	var room: Vector2 = (get_parent() as Control).size
	position = Kit.keep_inside(self, at, room)

func _input(event: InputEvent) -> void:
	if not visible:
		return
	var key: InputEventKey = event as InputEventKey
	if key != null and key.pressed and key.keycode == KEY_ESCAPE:
		visible = false
		get_viewport().set_input_as_handled()
		return
	var click: InputEventMouseButton = event as InputEventMouseButton
	if click != null and click.pressed and not get_global_rect().has_point(get_global_mouse_position()):
		visible = false
