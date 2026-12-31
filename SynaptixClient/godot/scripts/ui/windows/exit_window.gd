extends CanvasLayer
## "Exit": back to character selection, or quit the game. Each asks once before it happens.
## The work is done by the core: `ClientSession.return_to_character_select()` and `ClientSession.quit_game()` [T7-4].

const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")
const WIDTH: float = 380.0
## A request can stay without an answer.
const ANSWER_WAIT: float = 3.0

var _panel: PanelContainer = null
var _box: VBoxContainer = null
var _title: Label = null
var _ask: String = ""
var _waiting: bool = false
var _note: String = ""

func _ready() -> void:
	layer = 11
	add_to_group(&"exit_window")
	var root_box: Control = Kit.root(self, "ExitRoot")
	var win: Dictionary = Kit.window(root_box, "ExitPanel", "gate", "Exit", WIDTH, Vector2.ZERO, false)
	_panel = win["panel"]
	_title = win["title"]
	_box = win["body"]
	Kit.draggable(_panel)
	_panel.visibility_changed.connect(func() -> void:
		if not _panel.visible:
			_ask = ""
	)
	if ClientSession.has_signal(&"returned_to_lobby"):
		ClientSession.returned_to_lobby.connect(_on_returned)

func is_open() -> bool:
	return _panel.visible

func toggle() -> void:
	set_open(not _panel.visible)

func set_open(on: bool) -> void:
	_ask = ""
	_note = ""
	_waiting = false
	_panel.visible = on
	if on:
		Input.mouse_mode = Input.MOUSE_MODE_VISIBLE
		_fill()

func _input(event: InputEvent) -> void:
	var key: InputEventKey = event as InputEventKey
	if key != null and key.pressed and not key.echo and key.keycode == KEY_ESCAPE and _panel.visible:
		if _ask.is_empty():
			set_open(false)
		else:
			_choose("")
		get_viewport().set_input_as_handled()

func can_return() -> bool:
	return ClientSession.has_method("return_to_character_select") and ClientSession.active_phase == "in_world_active"

func _fill() -> void:
	Kit.clear(_box)
	if _ask.is_empty():
		var back: Button = Kit.button(_box, "Character selection", func() -> void: _choose("back"))
		back.disabled = not can_return()
		if back.disabled:
			Kit.label(_box, "Possible while your character is in the world on a server.", &"RfMuted", true)
		Kit.button(_box, "Quit game", func() -> void: _choose("quit"))
	else:
		Kit.label(_box, "Go back to character selection?" if _ask == "back" else "Close the game now?", &"RfStrong", true)
		if not _note.is_empty():
			Kit.label(_box, _note, &"RfBad", true)
		var line: HBoxContainer = Kit.row(_box, 8)
		var yes: Button = Kit.button(line, "Please wait..." if _waiting else ("Yes, go back" if _ask == "back" else "Yes, quit"), _confirm, &"RfPrimary")
		yes.disabled = _waiting
		Kit.wide(yes)
		Kit.button(line, "Cancel", func() -> void: _choose(""))
	Kit.fit(_panel)
	_center.call_deferred()

func _center() -> void:
	var room: Vector2 = (_panel.get_parent() as Control).size
	_panel.reset_size()
	_panel.position = ((room - _panel.size) * 0.5).round()

func _choose(what: String) -> void:
	_ask = what
	_note = ""
	_waiting = false
	_fill()

func _confirm() -> void:
	if _ask == "quit":
		if ClientSession.has_method("quit_game"):
			ClientSession.call("quit_game")
		else:
			ClientSession.disconnect_session()
			get_tree().quit()
		return
	# The lobby must show the list, not walk straight back into the world.
	ClientSession.auto_select_first_character = false
	_waiting = true
	_note = ""
	if not bool(ClientSession.call("return_to_character_select")):
		_waiting = false
		_note = "The request could not be sent."
	_fill()
	get_tree().create_timer(ANSWER_WAIT).timeout.connect(func() -> void:
		if _waiting:
			_waiting = false
			_note = "The server does not answer. Try again."
			_fill()
	)

func _on_returned(ret_code: int) -> void:
	if not _waiting:
		return
	_waiting = false
	if ret_code == 0:
		set_open(false)
	else:
		_note = "Not possible now (code %d)." % ret_code
		_fill()
