extends Control
## An invitation or a request to join, as a small card at the right side: nothing is dimmed and the game goes on.
## Accept, Refuse, the cross, Esc and the end of the time bar all answer. One card at a time, and one per kind: the
## session answers only the newest invitation and request, so a newer one replaces the older without an answer.

const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")
const Text: GDScript = preload("res://scripts/ui/text.gd")
## The server names no time limit; after this the card answers "refuse".
const SECONDS: float = 30.0
const WIDTH: float = 280.0

var _panel: PanelContainer = null
var _title: Label = null
var _text: Label = null
var _time: Control = null
var _left: float = 0.0
var _yes: Callable = Callable()
var _no: Callable = Callable()
## kind -> [title, text, yes, no] not yet shown.
var _waiting: Dictionary = {}
var _kind: String = ""

func _init() -> void:
	name = "PartyCard"
	add_to_group(&"side_card")
	set_anchors_preset(Control.PRESET_FULL_RECT)
	mouse_filter = Control.MOUSE_FILTER_IGNORE

func _ready() -> void:
	_panel = Kit.hud_panel(self, "PartyCardPanel", WIDTH)
	var box: VBoxContainer = Kit.col(Kit.pad(_panel, 10, 6, 8, 10), 6)
	var head: HBoxContainer = Kit.row(box, 6)
	_title = Kit.label(head, "", &"RfStrong")
	Kit.gap(head)
	Kit.icon_button(head, "x", Text.t("party.refuse"), func() -> void: answer(false), Vector2(22.0, 22.0), 13)
	_text = Kit.label(box, "", &"", true)
	_text.custom_minimum_size.x = WIDTH - 20.0
	_time = Kit.bar(box, "gauge_sp", 4.0)
	var line: HBoxContainer = Kit.row(box, 8)
	Kit.gap(line)
	Kit.button(line, Text.t("party.refuse"), func() -> void: answer(false))
	Kit.button(line, Text.t("party.accept"), func() -> void: answer(true))
	_panel.visible = false
	set_process(false)

func offer(kind: String, title: String, text: String, yes: Callable, no: Callable) -> void:
	_waiting[kind] = [title, text, yes, no]
	if not _panel.visible or _kind == kind:
		_next(kind)

## Closes the card of this kind, or forgets it while it waits, without an answer.
func drop(kind: String) -> void:
	_waiting.erase(kind)
	if _panel.visible and _kind == kind:
		_panel.visible = false
		set_process(false)
		_next()

func is_open() -> bool:
	return _panel.visible

func answer(accept: bool) -> void:
	if not _panel.visible:
		return
	var reply: Callable = _yes if accept else _no
	_panel.visible = false
	set_process(false)
	if reply.is_valid():
		reply.call()
	_next()

func _next(kind: String = "") -> void:
	if _waiting.is_empty():
		return
	_kind = kind if _waiting.has(kind) else str(_waiting.keys()[0])
	var card: Array = _waiting[_kind]
	_waiting.erase(_kind)
	_title.text = card[0]
	_text.text = card[1]
	_yes = card[2]
	_no = card[3]
	_left = SECONDS
	_panel.visible = true
	_panel.reset_size()
	move_to_front()
	set_process(true)

func _process(delta: float) -> void:
	_left -= delta
	_time.call("put", clampf(_left / SECONDS, 0.0, 1.0), 1.0)
	_panel.position = Vector2(size.x - _panel.size.x - Kit.GUTTER, round(size.y * 0.36))
	if _left <= 0.0:
		answer(false)

func _input(event: InputEvent) -> void:
	# Esc while typing only leaves the text field.
	if _panel.visible and event.is_action_pressed(&"ui_cancel") and not (get_viewport().gui_get_focus_owner() is LineEdit):
		answer(false)
		get_viewport().set_input_as_handled()
