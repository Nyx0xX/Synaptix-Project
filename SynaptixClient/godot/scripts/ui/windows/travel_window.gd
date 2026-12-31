extends CanvasLayer
## "Destination": every place a gate leads to. Stepping on the gate opens it; nothing moves before "Travel".
## The gate code [T7-1] is the PortalManager: signals `gate_opened(destinations)` and `gate_closed()`,
## calls `choose_destination(portal_index)` and `dismiss_gate()`.
## One destination: {"portal_index": int, "map": String, "name": String, "warning": String ("" = none)}.

const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")
const WIDTH: float = 420.0

var _panel: PanelContainer = null
var _box: VBoxContainer = null
var _list: Array = []
var _chosen: int = -1
var _gates: Object = null
var _note: String = ""

func _ready() -> void:
	layer = 11
	add_to_group(&"travel_window")
	var win: Dictionary = Kit.window(Kit.root(self, "TravelRoot"), "TravelPanel", "map", "Destination", WIDTH, Vector2.ZERO, false)
	_panel = win["panel"]
	_box = win["body"]
	Kit.draggable(_panel)
	(win["close"] as Button).pressed.connect(_cancel)
	_connect_gates.call_deferred()

## The PortalManager belongs to the client scene, which is built after the HUD.
func _connect_gates() -> void:
	var client: Node = get_parent().get_parent()
	if client != null and client.has_method("get_portal_manager"):
		use_gates(client.call("get_portal_manager") as Object)

func use_gates(gates: Object) -> void:
	_gates = gates
	if gates == null or not gates.has_signal(&"gate_opened"):
		return
	gates.connect(&"gate_opened", open_travel)
	gates.connect(&"gate_closed", close_travel)

func is_open() -> bool:
	return _panel.visible

func open_travel(destinations: Array) -> void:
	if destinations.is_empty():
		return
	_list = destinations
	_chosen = 0
	_note = ""
	_panel.visible = true
	Input.mouse_mode = Input.MOUSE_MODE_VISIBLE
	_fill()

func close_travel() -> void:
	_panel.visible = false

func _cancel() -> void:
	close_travel()
	if _gates != null and _gates.has_method("dismiss_gate"):
		_gates.call("dismiss_gate")

func _input(event: InputEvent) -> void:
	var key: InputEventKey = event as InputEventKey
	if key != null and key.pressed and not key.echo and key.keycode == KEY_ESCAPE and _panel.visible:
		_cancel()
		get_viewport().set_input_as_handled()

func _fill() -> void:
	Kit.clear(_box)
	for i: int in range(_list.size()):
		var entry: Dictionary = _list[i]
		var title: String = str(entry.get("name", ""))
		var row: Button = Kit.button(_box, title if not title.is_empty() else str(entry.get("map", "?")), func() -> void:
			_chosen = i
			_note = ""
			_fill()
		, &"RfPrimary" if i == _chosen else &"")
		row.alignment = HORIZONTAL_ALIGNMENT_LEFT
		row.custom_minimum_size.y = 36.0
		var warning: String = str(entry.get("warning", ""))
		if not warning.is_empty():
			Kit.label(_box, warning, &"RfWarn", true)
	if not _note.is_empty():
		Kit.label(_box, _note, &"RfBad", true)
	Kit.rule(_box)
	var line: HBoxContainer = Kit.row(_box, 8)
	Kit.wide(Kit.button(line, "Travel", _travel, &"RfPrimary"))
	Kit.button(line, "Cancel", _cancel)
	Kit.fit(_panel)
	_center.call_deferred()

func _travel() -> void:
	var index: int = int((_list[_chosen] as Dictionary).get("portal_index", -1))
	if _gates != null and _gates.has_method("choose_destination") and bool(_gates.call("choose_destination", index)):
		close_travel()
		return
	_note = "Travel is not possible right now."
	_fill()

func _center() -> void:
	_panel.reset_size()
	_panel.position = (((_panel.get_parent() as Control).size - _panel.size) * 0.5).round()
