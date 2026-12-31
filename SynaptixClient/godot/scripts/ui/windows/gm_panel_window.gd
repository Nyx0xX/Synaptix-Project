extends CanvasLayer
## GM panel: commands in groups with a search, fields for the parameters and a Run button. Risky ones ask first.
## Only a GM account sees it. That only hides it: the server decides what is allowed.
## The commands are the core's list `res://scripts/core/gm_commands.gd` (`LIST` of {group, cmd, text, args, grade})
## and `ClientSession.send_gm_command(cmd, args)` [T7-4]; the server's answer arrives in the chat.
## The race and sex preview is local and needs neither.

const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")
const GmGate: GDScript = preload("res://scripts/ui/gm_gate.gd")
const WIDTH: float = 620.0
const LIST_HEIGHT: float = 380.0
const LIST_PATH: String = "res://scripts/core/gm_commands.gd"
## Commands that hurt somebody or change the world for everybody ask first.
const RISKY: PackedStringArray = ["kick", "ban", "kill", "die", "delete", "del", "remove", "clear", "reset", "shutdown", "close", "drop", "block", "war", "weather", "time", "notice"]
const LOOK_GROUP: String = "Preview on this computer"
const LOOKS: Array[Array] = [["BM", "Bellato man"], ["BF", "Bellato woman"], ["CM", "Cora man"], ["CF", "Cora woman"], ["AA", "Accretia"]]

var _panel: PanelContainer = null
var _list: VBoxContainer = null
var _side: VBoxContainer = null
var _search: LineEdit = null
var _picked: Dictionary = {}
var _edits: Array[LineEdit] = []
var _asking: bool = false
var _status: String = ""
## Where the commands come from. A test puts a sample here.
var source: Object = null

func _ready() -> void:
	layer = 11
	add_to_group(&"gm_panel")
	var win: Dictionary = Kit.window(Kit.root(self, "GmRoot"), "GmPanel", "npc", "GM panel", WIDTH, Vector2.ZERO, false)
	_panel = win["panel"]
	Kit.draggable(_panel)
	var line: HBoxContainer = Kit.row(win["body"], 14)
	var left: VBoxContainer = Kit.col(line, 8)
	left.custom_minimum_size.x = 250.0
	_search = Kit.search(left, "Search a command", func(_text: String) -> void: _fill_list())
	_list = Kit.scroll(left, LIST_HEIGHT)
	_side = Kit.col(line, 8)
	Kit.wide(_side)

func _core() -> Object:
	return source if source != null else ClientSession

func is_open() -> bool:
	return _panel.visible

func toggle() -> void:
	if not _panel.visible and not GmGate.is_gm():
		return
	_panel.visible = not _panel.visible
	if _panel.visible:
		Input.mouse_mode = Input.MOUSE_MODE_VISIBLE
		_asking = false
		_status = ""
		_fill_list()
		_fill_side()
		_panel.reset_size.call_deferred()
		_center.call_deferred()

func _input(event: InputEvent) -> void:
	var key: InputEventKey = event as InputEventKey
	if key != null and key.pressed and not key.echo and key.keycode == KEY_ESCAPE and _panel.visible:
		_panel.visible = false
		get_viewport().set_input_as_handled()

func _center() -> void:
	_panel.position = (((_panel.get_parent() as Control).size - _panel.size) * 0.5).round()

## The core's list, or nothing while it is not installed.
func server_list() -> Array:
	if source != null:
		return source.get("LIST") as Array
	if ResourceLoader.exists(LIST_PATH):
		return (load(LIST_PATH) as GDScript).get_script_constant_map().get("LIST", []) as Array
	return []

func is_risky(cmd: String) -> bool:
	for word: String in RISKY:
		if cmd.trim_prefix("%").to_lower().begins_with(word):
			return true
	return false

func commands() -> Array:
	var out: Array = []
	var grade: int = maxi(int(ClientSession.get("gm_grade")) if "gm_grade" in ClientSession else 0, 1)
	for row: Dictionary in server_list():
		if int(row.get("grade", 1)) > grade:
			continue
		var cmd: String = str(row.get("cmd", ""))
		var args: String = str(row.get("args", ""))
		var params: Array = [] if args.is_empty() else [{"name": args, "hint": args, "needed": args.contains("<")}]
		out.append({"id": cmd, "group": str(row.get("group", "Other")), "label": str(row.get("text", cmd)), "help": ("%" + cmd.trim_prefix("%") + " " + args).strip_edges(), "risky": bool(row.get("risky", false)) or is_risky(cmd), "params": params})
	for look: Array in LOOKS:
		out.append({"id": "look:" + str(look[0]), "group": LOOK_GROUP, "label": str(look[1]), "help": "Shows this body on your screen only. The server and other players see no change.", "risky": false, "params": []})
	return out

func _fill_list() -> void:
	Kit.clear(_list)
	var wanted: String = _search.text.strip_edges().to_lower()
	var groups: Dictionary = {}
	for entry: Dictionary in commands():
		if wanted.is_empty() or (str(entry.get("label", "")) + " " + str(entry.get("group", "")) + " " + str(entry.get("id", ""))).to_lower().contains(wanted):
			var group: String = str(entry.get("group", "Other"))
			if not groups.has(group):
				groups[group] = []
			(groups[group] as Array).append(entry)
	for group: String in groups:
		Kit.label(_list, group, &"RfHead")
		for entry: Dictionary in groups[group]:
			var picked: bool = str(entry["id"]) == str(_picked.get("id", ""))
			var b: Button = Kit.button(_list, str(entry.get("label", entry["id"])), func() -> void: _pick(entry), &"RfPrimary" if picked else &"")
			b.alignment = HORIZONTAL_ALIGNMENT_LEFT
	if groups.is_empty():
		Kit.label(_list, "Nothing matches.", &"RfMuted")

func _pick(entry: Dictionary) -> void:
	_picked = entry
	_asking = false
	_status = ""
	_fill_list()
	_fill_side()

func _fill_side(values: PackedStringArray = PackedStringArray()) -> void:
	Kit.clear(_side)
	_edits = []
	if server_list().is_empty():
		Kit.label(_side, "The server commands are not connected yet.", &"RfWarn", true)
	if _picked.is_empty():
		Kit.label(_side, "Choose a command on the left.", &"RfMuted", true)
		return
	Kit.label(_side, str(_picked.get("label", "")), &"RfName")
	Kit.label(_side, str(_picked.get("help", "")), &"RfMuted", true)
	var params: Array = _picked.get("params", [])
	for i: int in range(params.size()):
		var param: Dictionary = params[i]
		Kit.label(_side, str(param.get("name", "")))
		var edit: LineEdit = Kit.search(_side, str(param.get("hint", "")), func(_t: String) -> void:
			if _asking: # Changed values are asked again.
				_asking = false
				_fill_side(_values())
		)
		edit.text = values[i] if i < values.size() else str(param.get("value", ""))
		_edits.append(edit)
	if _asking:
		Kit.label(_side, "This can not be undone. Run it?", &"RfBad", true)
		var line: HBoxContainer = Kit.row(_side, 8)
		Kit.wide(Kit.button(line, "Yes, run", _run, &"RfPrimary"))
		Kit.button(line, "Cancel", func() -> void:
			_asking = false
			_fill_side(_values())
		)
	else:
		Kit.button(_side, "Run", _ask_or_run, &"RfPrimary")
	if not _status.is_empty():
		Kit.label(_side, _status, &"RfOk", true)

func _values() -> PackedStringArray:
	var out: PackedStringArray = PackedStringArray()
	for edit: LineEdit in _edits:
		out.append(edit.text.strip_edges())
	return out

func _ask_or_run() -> void:
	var params: Array = _picked.get("params", [])
	for i: int in range(params.size()):
		if bool((params[i] as Dictionary).get("needed", false)) and _values()[i].is_empty():
			_status = "Fill in the field first."
			_fill_side(_values())
			return
	if bool(_picked.get("risky", false)):
		_asking = true
		_status = ""
		_fill_side(_values())
		return
	_run()

func _run() -> void:
	var args: PackedStringArray = _values()
	var id: String = str(_picked.get("id", ""))
	_asking = false
	if id.begins_with("look:"):
		ClientSession.set_player_preset(id.trim_prefix("look:"))
		_status = "Shown on your screen."
	elif _core().has_method("send_gm_command") and bool(_core().call("send_gm_command", id, " ".join(args).strip_edges())):
		_status = "Sent. The server answers in the chat."
	else:
		_status = "Not sent: the command is not connected yet."
	_fill_side(args)
