extends Control
## The two questions every later window asks: yes/no and "how many". One at a time, in the middle of the
## screen, over a veil that takes the clicks. Esc = no. Enter = yes only for a harmless question (a number, a name):
## it never confirms a drop, a disband or an exit. Add as a child of a full-screen root.

const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")

const Text: GDScript = preload("res://scripts/ui/text.gd")

var _panel: PanelContainer = null
var _yes: Callable = Callable()
var _harmless: bool = false
var _count: SpinBox = null
var _line: LineEdit = null
## Run when the "no" button is pressed; closing with Esc or the cross answers nothing.
var _no: Callable = Callable()

func _init() -> void:
	name = "ItemDialogs"
	visible = false
	set_anchors_preset(Control.PRESET_FULL_RECT)
	mouse_filter = Control.MOUSE_FILTER_STOP

func _draw() -> void:
	draw_rect(Rect2(Vector2.ZERO, size), Color(Kit.c("abyss"), 0.45))

func ask(title: String, text: String, yes: Callable, yes_text: String = "", no_text: String = "", no: Callable = Callable(), harmless: bool = false) -> void:
	var body: VBoxContainer = _open(title, yes)
	_harmless = harmless
	_no = no
	var label: Label = Kit.label(body, text, &"", true)
	label.custom_minimum_size.x = 300.0
	_buttons(body, yes_text if not yes_text.is_empty() else Text.t("dialog.yes"), no_text if not no_text.is_empty() else Text.t("dialog.no"))

## `done` gets the entered text, if any.
func text_entry(title: String, text: String, done: Callable) -> void:
	var body: VBoxContainer = _open(title, done)
	_harmless = true
	Kit.label(body, text, &"RfMuted")
	_line = LineEdit.new()
	_line.max_length = 16
	_line.custom_minimum_size.x = 300.0
	body.add_child(_line)
	_buttons(body, Text.t("dialog.ok"), Text.t("dialog.cancel"))
	_line.grab_focus.call_deferred()

## `done` gets the chosen number, 1..most. Starts at all of them.
func amount(title: String, most: int, done: Callable, text: String = "") -> void:
	var body: VBoxContainer = _open(title, done)
	_harmless = true
	Kit.label(body, text if not text.is_empty() else Text.t("dialog.how_many"), &"RfMuted")
	var line: HBoxContainer = Kit.row(body, 8)
	_count = SpinBox.new()
	_count.min_value = 1.0
	_count.max_value = float(maxi(most, 1))
	_count.value = _count.max_value
	_count.rounded = true
	_count.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	line.add_child(_count)
	Kit.button(line, "1", func() -> void: _count.value = 1.0)
	Kit.button(line, Text.t("dialog.half"), func() -> void: _count.value = ceilf(float(most) * 0.5))
	Kit.button(line, Text.t("dialog.all"), func() -> void: _count.value = float(most))
	_buttons(body, Text.t("dialog.ok"), Text.t("dialog.cancel"))
	_count.get_line_edit().grab_focus.call_deferred()
	_count.get_line_edit().select_all.call_deferred()

func close() -> void:
	visible = false
	_yes = Callable()
	_no = Callable()
	_harmless = false
	_count = null
	_line = null
	if _panel != null:
		_panel.queue_free()
		_panel = null

func _open(title: String, yes: Callable) -> VBoxContainer:
	close()
	_yes = yes
	var win: Dictionary = Kit.window(self, "Dialog", "wait", title, 340.0, Vector2.ZERO, false)
	_panel = win["panel"]
	(win["close"] as Button).pressed.connect(close)
	_panel.visible = true
	visible = true
	move_to_front()
	# Wrapped text knows its height only after the width is set: follow every change.
	_panel.resized.connect(_centre)
	_panel.minimum_size_changed.connect(_centre, CONNECT_DEFERRED)
	Kit.fit(_panel)
	return win["body"]

func _centre() -> void:
	if _panel != null:
		if _panel.size.y > _panel.get_combined_minimum_size().y:
			_panel.reset_size()
		_panel.position = ((size - _panel.size) * Vector2(0.5, 0.42)).round()

func _buttons(body: VBoxContainer, yes_text: String, no_text: String) -> void:
	var line: HBoxContainer = Kit.row(body, 8)
	Kit.gap(line)
	Kit.button(line, no_text, func() -> void:
		var no: Callable = _no
		close()
		if no.is_valid():
			no.call()
	)
	Kit.button(line, yes_text, _accept)

func _accept() -> void:
	var yes: Callable = _yes
	var number: int = int(_count.value) if _count != null else 0
	var counted: bool = _count != null
	if _line != null:
		var entered: String = _line.text.strip_edges()
		close()
		if yes.is_valid() and not entered.is_empty():
			yes.call(entered)
		return
	if counted:
		_count.apply()
		number = int(_count.value)
	close()
	if yes.is_valid():
		if counted:
			yes.call(number)
		else:
			yes.call()

func _input(event: InputEvent) -> void:
	var key: InputEventKey = event as InputEventKey
	if not visible or key == null or not key.pressed or key.echo:
		return
	if key.keycode == KEY_ESCAPE:
		close()
	elif key.keycode == KEY_ENTER or key.keycode == KEY_KP_ENTER:
		if _harmless:
			_accept() # Otherwise the key is only swallowed: it must not open the chat behind the question.
	else:
		return
	get_viewport().set_input_as_handled()
