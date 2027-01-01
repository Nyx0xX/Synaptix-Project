extends CanvasLayer
## "Exit": back to character selection, or quit the game. Each asks once before it happens.
## The work is done by the core: `ClientSession.return_to_character_select()` and `ClientSession.quit_game()` [T7-4].

const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")
const Text: GDScript = preload("res://scripts/ui/text.gd")
const Dialogs: GDScript = preload("res://scripts/ui/items/item_dialogs.gd")
const WIDTH: float = 380.0
## A request can stay without an answer.
const ANSWER_WAIT: float = 3.0

var _panel: PanelContainer = null
var _box: VBoxContainer = null
var _title: Label = null
## The question before leaving: the same dialog as everywhere else.
var _dialogs: Control = null
var _ask: String = ""
var _waiting: bool = false
var _note: String = ""

func _ready() -> void:
	layer = 11
	add_to_group(&"exit_window")
	var root_box: Control = Kit.root(self, "ExitRoot")
	var win: Dictionary = Kit.window(root_box, "ExitPanel", "gate", Text.t("exit.title"), WIDTH, Vector2.ZERO, false)
	_panel = win["panel"]
	_title = win["title"]
	_box = win["body"]
	Kit.draggable(_panel)
	_dialogs = Dialogs.new()
	root_box.add_child(_dialogs)
	_panel.visibility_changed.connect(func() -> void:
		if not _panel.visible:
			_ask = ""
			_dialogs.call("close")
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
	_dialogs.call("close")
	_panel.visible = on
	if on:
		Input.mouse_mode = Input.MOUSE_MODE_VISIBLE
		_fill()

## Esc with a question open is answered by the dialog itself, which comes first.
func _input(event: InputEvent) -> void:
	var key: InputEventKey = event as InputEventKey
	if key != null and key.pressed and not key.echo and key.keycode == KEY_ESCAPE and _panel.visible and not _dialogs.visible:
		set_open(false)
		get_viewport().set_input_as_handled()

func can_return() -> bool:
	return ClientSession.has_method("return_to_character_select") and ClientSession.active_phase == "in_world_active"

func _fill() -> void:
	Kit.clear(_box)
	var back: Button = Kit.button(_box, Text.t("exit.back"), func() -> void: _choose("back"))
	back.disabled = _waiting or not can_return()
	if not can_return():
		Kit.label(_box, Text.t("exit.back_unable"), &"RfMuted", true)
	Kit.button(_box, Text.t("exit.quit"), func() -> void: _choose("quit")).disabled = _waiting
	if _waiting:
		Kit.label(_box, Text.t("exit.wait"), &"RfMuted", true)
	if not _note.is_empty():
		Kit.label(_box, _note, &"RfBad", true)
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
	_dialogs.call("ask", Text.t("exit.title"), Text.t("exit.ask_" + what), _confirm, Text.t("exit.yes_" + what), Text.t("dialog.cancel"))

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
		_note = Text.t("exit.unsent")
	_fill()
	get_tree().create_timer(ANSWER_WAIT).timeout.connect(func() -> void:
		if _waiting:
			_waiting = false
			_note = Text.t("exit.silent")
			_fill()
	)

func _on_returned(ret_code: int) -> void:
	if not _waiting:
		return
	_waiting = false
	if ret_code == 0:
		set_open(false)
	else:
		_note = Text.t("exit.refused", {"code": ret_code})
		_fill()
