extends Control
## What can be done with another player: right click on the player in the world, on a name in chat or on a party
## member. An entry is shown only when the client can really send it; trade, friend, view and block have no request yet.
## Others open it with `get_tree().call_group(&"player_menu", &"open", {"name", "serial", "net_index"})`.

const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")
const Text: GDScript = preload("res://scripts/ui/text.gd")
const Ignore: GDScript = preload("res://scripts/ui/social/ignore_list.gd")
## A right button that moved further than this turned the camera.
const STILL: float = 6.0

var _panel: PanelContainer = null
var _list: VBoxContainer = null
var _whisper: Callable = Callable()
var _pressed_at: Vector2 = Vector2.ZERO
var _pressed_on: Dictionary = {}

func _init() -> void:
	name = "PlayerMenu"
	set_anchors_preset(Control.PRESET_FULL_RECT)
	mouse_filter = Control.MOUSE_FILTER_IGNORE
	add_to_group(&"player_menu")

## `whisper(name)` puts a whisper to that name into the chat field.
func setup(whisper: Callable) -> void:
	_whisper = whisper
	_panel = Kit.hud_panel(self, "PlayerMenuPanel", 170.0)
	_list = Kit.col(Kit.pad(_panel, 4, 5, 4, 5), 1)
	_panel.visible = false

func is_open() -> bool:
	return _panel != null and _panel.visible

func close() -> void:
	if _panel != null:
		_panel.visible = false
		mouse_filter = Control.MOUSE_FILTER_IGNORE

## The entries for `who` as `[key, Callable]`.
func entries(who: Dictionary) -> Array:
	var player: String = str(who.get("name", ""))
	var serial: int = int(who.get("serial", 0))
	var net: int = _net_index(who)
	var out: Array = []
	if not player.is_empty() and ClientSession.has_method("send_whisper"):
		out.append(["whisper", func() -> void: _whisper.call(player)])
	var members: Array = ClientSession.party_members
	var in_party: bool = members.any(func(m: Dictionary) -> bool: return not bool(m.get("is_self", false)) and (int(m.get("serial", -1)) == serial or str(m.get("name", "")) == player))
	if not in_party:
		if net >= 0:
			out.append(["invite", func() -> void: ClientSession.send_party_invite(net)])
		elif not player.is_empty() and ClientSession.has_method("invite_by_name"):
			out.append(["invite", func() -> void: ClientSession.call("invite_by_name", player)])
		if net >= 0 and members.size() <= 1 and ClientSession.has_method("apply_to_party"):
			out.append(["apply", func() -> void: ClientSession.call("apply_to_party", net)])
	if net >= 0 and ClientSession.has_method("ask_trade"):
		out.append(["trade", func() -> void:
			if ClientSession.call("ask_trade", net) != false:
				ClientSession.push_system_chat(Text.t("trade.sent", {"player": player}))
		])
	if not player.is_empty():
		var friends: Variant = ClientSession.get("friends")
		var known: bool = friends is Array and (friends as Array).any(func(f: Dictionary) -> bool: return str(f.get("name", "")) == player)
		if ClientSession.has_method("add_friend") and not known:
			out.append(["friend", func() -> void: ClientSession.call("add_friend", player)])
		var ignored: bool = Ignore.has(player)
		var flip: Callable = func() -> void:
			if ignored:
				Ignore.remove(player)
			else:
				Ignore.add(player)
		out.append(["unignore" if ignored else "ignore", flip])
		out.append(["copy", func() -> void: DisplayServer.clipboard_set(player)])
	return out

## The place of the player on the server, when the session knows it; -1 otherwise.
func _net_index(who: Dictionary) -> int:
	if who.has("net_index"):
		return int(who["net_index"])
	var serial: int = int(who.get("serial", 0))
	var player: String = str(who.get("name", ""))
	var seen: Variant = ClientSession.get("players")
	if seen is Dictionary:
		for entry: Dictionary in (seen as Dictionary).values():
			if (serial != 0 and int(entry.get("serial", 0)) == serial) or (serial == 0 and str(entry.get("name", "")) == player):
				return int(entry.get("net_index", -1))
	if serial != 0 and int(ClientSession.active_target.get("serial", 0)) == serial:
		return int(ClientSession.active_target.get("net_index", -1))
	return -1

func open(who: Dictionary) -> void:
	var player: String = str(who.get("name", ""))
	if _panel == null or player == ClientSession.local_char_name:
		return
	var rows: Array = entries(who)
	if rows.is_empty():
		return
	Kit.clear(_list)
	if not player.is_empty():
		Kit.label(Kit.pad(_list, 8, 2, 8, 3), player, &"RfStrong")
	for row: Array in rows:
		var act: Callable = row[1]
		var button: Button = Kit.button(_list, Text.t("player." + str(row[0])), func() -> void:
			close()
			act.call()
		, &"RfSmall")
		button.name = str(row[0])
		button.alignment = HORIZONTAL_ALIGNMENT_LEFT
	_panel.visible = true
	# A click anywhere else only closes the menu.
	mouse_filter = Control.MOUSE_FILTER_STOP
	move_to_front()
	_panel.reset_size()
	var at: Vector2 = get_local_mouse_position() + Vector2(4.0, 2.0)
	_panel.position = at.min(size - _panel.get_combined_minimum_size() - Vector2(4.0, 4.0)).max(Vector2.ZERO).round()

func _gui_input(event: InputEvent) -> void:
	var click: InputEventMouseButton = event as InputEventMouseButton
	if click != null and click.pressed:
		close()
		accept_event()

func _input(event: InputEvent) -> void:
	if is_open():
		if event.is_action_pressed(&"ui_cancel"):
			close()
			get_viewport().set_input_as_handled()
		return
	var click: InputEventMouseButton = event as InputEventMouseButton
	if click == null or click.button_index != MOUSE_BUTTON_RIGHT:
		return
	if click.pressed:
		_pressed_at = click.position
		_pressed_on = _in_world()
	elif not _pressed_on.is_empty() and click.position.distance_to(_pressed_at) <= STILL:
		open.call_deferred(_pressed_on)
		_pressed_on = {}

## The other player under the mouse in the world, or `{}`.
func _in_world() -> Dictionary:
	if get_viewport().gui_get_hovered_control() != null:
		return {}
	var names: Node = get_tree().get_first_node_in_group(&"world_text")
	return names.call("player_under_mouse") as Dictionary if names != null else {}
