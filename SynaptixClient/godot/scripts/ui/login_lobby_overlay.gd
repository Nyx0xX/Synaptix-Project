extends CanvasLayer
## Login, world and character choice, and the launcher handoff. `Ctrl+Shift+F2` or the menu opens it, it closes by itself on entering the field.
## - Direct login: auth server, then the world list, then the characters.
## - Launcher: reads the 93-byte `DefaultSet.tmp` that the launcher writes.

const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")

var _root: Control = null
var _backdrop: ColorRect = null
var _card: PanelContainer = null
var _status_lbl: Label = null
var _warning_lbl: Label = null
var _ip_edit: LineEdit = null
var _port_edit: LineEdit = null
var _user_edit: LineEdit = null
var _pass_edit: LineEdit = null
var _default_set_edit: LineEdit = null
var _list_title: Label = null
var _list_box: VBoxContainer = null

func _ready() -> void:
	layer = 12
	add_to_group(&"session_window")
	_build_modal()
	_apply_backdrop()
	_set_overlay_open(false)
	ThemeManager.theme_changed.connect(func(_id: String, _tok: Dictionary) -> void: _apply_backdrop())
	ClientSession.lobby_overlay_requested.connect(func() -> void: _set_overlay_open(not is_open()))
	ClientSession.phase_changed.connect(func(_phase: String, _detail: String) -> void: _refresh_status_banner())
	ClientSession.world_list_received.connect(_on_world_list_received)
	ClientSession.character_list_received.connect(_on_character_list_received)
	ClientSession.protocol_warning_received.connect(_show_warning)
	ClientSession.entered_field.connect(func(_ws: int, _mi: int, _pos: Vector3) -> void: _set_overlay_open(false))

func is_open() -> bool:
	return _backdrop != null and _backdrop.visible

func _set_overlay_open(open_state: bool) -> void:
	if _backdrop == null:
		return
	if open_state:
		Input.mouse_mode = Input.MOUSE_MODE_VISIBLE
		_refresh_status_banner()
	_backdrop.visible = open_state
	_card.visible = open_state

func _unhandled_input(event: InputEvent) -> void:
	var ke: InputEventKey = event as InputEventKey
	if ke == null or not ke.pressed or ke.echo:
		return
	if ke.keycode == KEY_ESCAPE and is_open():
		_set_overlay_open(false)
		get_viewport().set_input_as_handled()

func _apply_backdrop() -> void:
	_backdrop.color = Kit.c("abyss", 0.72)

func _build_modal() -> void:
	_backdrop = ColorRect.new()
	_backdrop.name = "SessionBackdrop"
	_backdrop.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	add_child(_backdrop)
	_root = Kit.root(self, "SessionRoot")
	var win: Dictionary = Kit.window(_root, "SessionPanel", "gate", "Login & Session", 700.0, Vector2.ZERO)
	_card = win["panel"]
	Kit.set_key(win, "Ctrl+Shift+F2")
	Kit.draggable(_card)
	(win["close"] as Button).pressed.connect(func() -> void: _set_overlay_open(false))
	var body: VBoxContainer = win["body"]
	_warning_lbl = Kit.label(body, "", &"RfWarn", true)
	_warning_lbl.visible = false

	var cols: HBoxContainer = Kit.row(body, 24)
	var auth: VBoxContainer = Kit.col(cols, 8)
	Kit.wide(auth)
	Kit.label(auth, "Direct login", &"RfHead")
	var host: HBoxContainer = Kit.row(auth, 6)
	_ip_edit = _make_edit(host, "127.0.0.1", "Server address")
	_port_edit = _make_edit(host, "10001", "Port")
	_port_edit.size_flags_horizontal = Control.SIZE_FILL
	_port_edit.custom_minimum_size.x = 76.0
	_user_edit = _make_edit(auth, "", "Account")
	_pass_edit = _make_edit(auth, "", "Password")
	_pass_edit.secret = true
	_pass_edit.text_submitted.connect(func(_txt: String) -> void: _on_connect_login_pressed())
	var auto_row: HBoxContainer = Kit.row(auth, 8)
	Kit.wide(Kit.label(auto_row, "Enter with the first character"))
	Kit.toggle(auto_row, ClientSession.auto_select_first_character, func(on: bool) -> void: ClientSession.auto_select_first_character = on)
	var auth_btns: HBoxContainer = Kit.row(auth, 6)
	Kit.wide(Kit.button(auth_btns, "Log in", _on_connect_login_pressed, &"RfPrimary"))
	Kit.button(auth_btns, "Disconnect", func() -> void:
		ClientSession.disconnect_session()
		_clear_list("Disconnected")
	)

	var ds: VBoxContainer = Kit.col(cols, 8)
	Kit.wide(ds)
	Kit.label(ds, "From the launcher", &"RfHead")
	var candidates: PackedStringArray = ClientSession.get_default_set_candidates()
	var first: String = candidates[0] if not candidates.is_empty() else "System/DefaultSet.tmp"
	for path: String in candidates:
		if FileAccess.file_exists(path):
			first = path
			break
	_default_set_edit = _make_edit(ds, first, "Path to System/DefaultSet.tmp")
	var ds_btns: HBoxContainer = Kit.row(ds, 6)
	Kit.button(ds_btns, "Check file", _on_inspect_default_set_pressed)
	Kit.wide(Kit.button(ds_btns, "Enter with this file", _on_connect_default_set_pressed))

	Kit.rule(body)
	_list_title = Kit.label(body, "Worlds and characters appear here after the login", &"RfMuted")
	_list_box = Kit.col(body, 0)

	var foot: HBoxContainer = win["foot"]
	_status_lbl = Kit.label(foot, "", &"RfMuted")
	_status_lbl.text_overrun_behavior = TextServer.OVERRUN_TRIM_ELLIPSIS
	Kit.wide(_status_lbl)
	Kit.button(foot, "Look around offline", func() -> void: _set_overlay_open(false))

func _make_edit(parent: Node, initial: String, placeholder: String) -> LineEdit:
	var le: LineEdit = Kit.search(parent, placeholder, func(_txt: String) -> void: pass)
	le.text = initial
	return le

func _on_connect_login_pressed() -> void:
	_show_warning("")
	var user: String = _user_edit.text.strip_edges()
	if user.is_empty():
		_show_warning("Enter your account name.")
		return
	if not ClientSession.connect_login(_ip_edit.text.strip_edges(), int(_port_edit.text.strip_edges()), user, _pass_edit.text):
		_show_warning("The login could not start. Check the server address and synaptix_gdext.dll.")

func _on_inspect_default_set_pressed() -> void:
	var res: Dictionary = ClientSession.inspect_default_set(_default_set_edit.text.strip_edges())
	if not bool(res.get("ok", false)):
		_show_warning("DefaultSet.tmp: " + str(res.get("error", "unknown error")))
		return
	_show_warning("The file is good. Gate %s:%d, account %s (%d), world %d." % [
		str(res.get("gate_ip", "")), int(res.get("gate_port", 0)), str(res.get("account_id", "")), int(res.get("account_serial", 0)), int(res.get("world_id", 0)),
	])

func _on_connect_default_set_pressed() -> void:
	_show_warning("")
	var res: Dictionary = ClientSession.connect_from_default_set(_default_set_edit.text.strip_edges())
	if not bool(res.get("ok", false)):
		_show_warning("The handoff failed: " + str(res.get("error", "unknown error")))

func _show_warning(msg: String) -> void:
	_warning_lbl.text = msg
	_warning_lbl.visible = not msg.is_empty()
	Kit.fit(_card)

func _refresh_status_banner() -> void:
	if _status_lbl != null:
		_status_lbl.text = "%s, %s, %s" % [ClientSession.active_phase.capitalize(), ClientSession.get_license_badge_text(), ClientSession.status_detail]
		_status_lbl.tooltip_text = _status_lbl.text

func _clear_list(title: String) -> void:
	_list_title.text = title
	Kit.clear(_list_box)
	Kit.fit(_card)

func _on_world_list_received(account_serial: int, worlds: Array) -> void:
	_clear_list("Choose a world (account %d)" % account_serial)
	for idx: int in range(worlds.size()):
		if typeof(worlds[idx]) != TYPE_DICTIONARY:
			continue
		var w: Dictionary = worlds[idx]
		var open: bool = bool(w.get("open", w.get("is_open", true)))
		var line: HBoxContainer = Kit.item(_list_box)
		Kit.name_block(line, str(w.get("name", "World %d" % idx)), "Online" if open else "Closed")
		Kit.button(line, "Choose", func() -> void: ClientSession.select_world(idx), &"RfPrimary").disabled = not open

func _on_character_list_received(characters: Array) -> void:
	_clear_list("Choose a character")
	if characters.is_empty():
		Kit.label(_list_box, "This account has no character yet.", &"RfMuted")
	for entry: Variant in characters:
		if typeof(entry) != TYPE_DICTIONARY:
			continue
		var ch: Dictionary = entry
		var slot_idx: int = int(ch.get("slot_index", 0))
		var who: Dictionary = ClientSession.race_sex_to_faction_and_preset(int(ch.get("race_sex_code", 0)))
		var line: HBoxContainer = Kit.item(_list_box)
		Kit.picture(line, Kit.race_picture(str(who["faction"])), 40.0)
		Kit.name_block(line, str(ch.get("name", "Slot %d" % slot_idx)), "Level %d %s" % [int(ch.get("level", 1)), Kit.race_name(str(who["faction"]))])
		Kit.button(line, "Enter", func() -> void: ClientSession.select_character(slot_idx), &"RfPrimary")
