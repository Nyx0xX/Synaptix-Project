extends CanvasLayer
## Login, world choice and the launcher handoff. `Ctrl+Shift+F2` or the menu opens it, it closes by itself on entering the field.
## - Direct login: auth server, then the world list. The characters then have their own screen (`lobby/character_screen.gd`).
## - Launcher: reads the 93-byte `DefaultSet.tmp` that the launcher writes.

const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")
const CharacterScreen: GDScript = preload("res://scripts/ui/lobby/character_screen.gd")
const ServerAddress: GDScript = preload("res://scripts/ui/server_address.gd")
## A server that says nothing for this long counts as not answering. The connection itself gives up after 4 seconds.
const ANSWER_WAIT: float = 8.0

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
var _login_btn: Button = null
var _characters: CanvasLayer = null
var _attempt: int = 0
var _asked: String = ""

func _ready() -> void:
	layer = 12
	add_to_group(&"session_window")
	_build_modal()
	_characters = CharacterScreen.new()
	_characters.name = "CharacterScreen"
	add_child(_characters)
	_characters.connect("logged_out", func() -> void:
		_set_overlay_open(true)
		_clear_list("Logged out")
	)
	_apply_backdrop()
	_set_overlay_open(false)
	ThemeManager.theme_changed.connect(func(_id: String, _tok: Dictionary) -> void: _apply_backdrop())
	ClientSession.lobby_overlay_requested.connect(func() -> void: _set_overlay_open(not is_open()))
	ClientSession.phase_changed.connect(_on_phase_changed)
	ClientSession.world_list_received.connect(_on_world_list_received)
	ClientSession.character_list_received.connect(_on_character_list_received)
	ClientSession.protocol_warning_received.connect(_show_warning)
	ClientSession.entered_field.connect(func(_ws: int, _mi: int, _pos: Vector3) -> void: _set_overlay_open(false))

func is_open() -> bool:
	return (_backdrop != null and _backdrop.visible) or (_characters != null and _characters.visible)

func _set_overlay_open(open_state: bool) -> void:
	if _backdrop == null or (open_state and _characters.visible):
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
	if ke.keycode == KEY_ESCAPE and _backdrop.visible:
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
	_ip_edit = _make_edit(host, str(ServerAddress.host()), "Server address")
	_port_edit = _make_edit(host, str(ServerAddress.PORT), "Port")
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
	_login_btn = Kit.button(auth_btns, "Log in", _on_connect_login_pressed, &"RfPrimary")
	Kit.wide(_login_btn)
	Kit.button(auth_btns, "Disconnect", func() -> void:
		_end_attempt()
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
	_list_title = Kit.label(body, "Worlds appear here after the login", &"RfMuted")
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
	if _login_btn.disabled:
		return
	_show_warning("")
	var user: String = _user_edit.text.strip_edges()
	if user.is_empty():
		_show_warning("Enter your account name.")
		return
	var host: String = _ip_edit.text.strip_edges()
	var port: int = int(_port_edit.text.strip_edges())
	if host.is_empty() or port < 1 or port > 65535:
		_show_warning("Enter the server address and a port from 1 to 65535.")
		return
	_asked = "%s:%d" % [host, port]
	(preload("res://scripts/ui/gm_gate.gd") as GDScript).set("login_name", user)
	_start_attempt()
	if not ClientSession.connect_login(host, port, user, _pass_edit.text):
		_end_attempt()
		_show_warning("The login could not start. Check the server address and synaptix_gdext.dll.")

## The button waits for the server, but never for good.
func _start_attempt() -> void:
	_attempt += 1
	var mine: int = _attempt
	_login_btn.disabled = true
	_login_btn.text = "Connecting..."
	get_tree().create_timer(ANSWER_WAIT).timeout.connect(func() -> void:
		if _attempt == mine and _login_btn.disabled:
			_end_attempt()
			_show_warning(_no_answer(_asked))
	)

func _end_attempt() -> void:
	_attempt += 1
	_login_btn.disabled = false
	_login_btn.text = "Log in"

func _no_answer(address: String) -> String:
	return "The server %s does not answer. Check the address, or try again when the server is running." % address

func _on_phase_changed(phase: String, detail: String) -> void:
	_refresh_status_banner()
	if phase == "error" or phase == "disconnected":
		var trying: bool = _login_btn.disabled
		_end_attempt()
		var why: String = _explain(phase, detail)
		if _characters.visible:
			if detail.contains("rejected") or detail.contains("RegedChar"):
				_characters.call("show_refusal", why) # The connection still stands.
				return
			_characters.call("close")
			_set_overlay_open(true)
			_clear_list("Disconnected")
			_show_warning(why)
		elif trying or phase == "error":
			_show_warning(why)

## The bridge's own words are kept in the line at the bottom.
func _explain(phase: String, detail: String) -> String:
	if detail.begins_with("TCP connect"):
		return _no_answer(detail.trim_prefix("TCP connect to ").get_slice(" failed", 0))
	var code: String = ""
	var at: int = detail.find("ret")
	if at >= 0:
		code = " (code %d)" % int(detail.substr(at).get_slice("=", 1))
	if detail.begins_with("Login rejected"):
		var reason: String = detail.get_slice("reason='", 1).trim_suffix("')") if detail.contains("reason='") else ""
		return "The server refused the login%s. Check the account name and the password. %s" % [code, reason]
	if detail.begins_with("World selection"):
		return "This world cannot be entered now%s." % code
	if detail.contains("rejected") or detail.contains("RegedChar"):
		return "The server refused this%s. Try again." % code
	return "The connection to the server is closed." if phase == "disconnected" else "The connection to the server broke. Log in again."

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
	_end_attempt()
	_clear_list("Choose a world (account %d)" % account_serial)
	for idx: int in range(worlds.size()):
		if typeof(worlds[idx]) != TYPE_DICTIONARY:
			continue
		var w: Dictionary = worlds[idx]
		var open: bool = bool(w.get("open", w.get("is_open", true)))
		var line: HBoxContainer = Kit.item(_list_box)
		Kit.name_block(line, str(w.get("name", "World %d" % idx)), "Online" if open else "Closed")
		Kit.button(line, "Choose", func() -> void: ClientSession.select_world(idx), &"RfPrimary").disabled = not open

## The character screen listens to the same list and takes over.
func _on_character_list_received(_list: Array) -> void:
	_end_attempt()
	_show_warning("")
	_clear_list("Worlds appear here after the login")
	_backdrop.visible = false
	_card.visible = false
