extends RefCounted
## Guard Towers & Stealth Traps window (`MSG_TYPE = 17` + `[3, 19/27/208/213]`). Server-authoritative.

const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")
const Text: GDScript = preload("res://scripts/ui/text.gd")
const WIDTH: float = 460.0

var panel: PanelContainer = null
var _session: Node = null
var _header_lbl: Label = null
var _towers_box: VBoxContainer = null
var _traps_box: VBoxContainer = null
var _status_lbl: Label = null

func build(parent: Node) -> void:
	var win: Dictionary = Kit.window(parent, "TowerTrapPanel", "specialty", Text.t("tower_trap.title"), WIDTH, Vector2.ZERO, false)
	panel = win["panel"]
	var body: VBoxContainer = win["body"]

	_header_lbl = Kit.label(body, "", &"RfNum", true)
	Kit.label(body, Text.t("tower_trap.towers"), &"RfHead")
	_towers_box = Kit.scroll(body, 110.0)
	Kit.label(body, Text.t("tower_trap.traps"), &"RfHead")
	_traps_box = Kit.scroll(body, 110.0)
	_status_lbl = Kit.label(body, "", &"RfMuted", true)
	Text.watch(panel, refresh_ui)

func bind(session: Node) -> void:
	_session = session
	if _session == null:
		return
	_session.tower_trap_updated.connect(refresh_ui)
	_session.tower_trap_result.connect(_on_tt_result)
	refresh_ui()

func refresh_ui() -> void:
	if panel == null or _session == null:
		return
	var tt: Dictionary = _session.tower_trap
	_header_lbl.text = Text.t("tower_trap.header", {
		"towers": str((tt.get("towers", []) as Array).size()),
		"traps": str(int(tt.get("trap_count", 0))),
	})
	for c: Node in _towers_box.get_children():
		c.queue_free()
	for c: Node in _traps_box.get_children():
		c.queue_free()
	var towers: Array = tt.get("towers", [])
	if towers.is_empty():
		Kit.label(_towers_box, Text.t("tower_trap.empty_towers"), &"RfMuted", true)
	else:
		for t: Variant in towers:
			if t is Dictionary:
				var d: Dictionary = t as Dictionary
				var ser: int = int(d.get("serial", 0))
				var row: HBoxContainer = Kit.row(_towers_box, 6)
				var lbl: Label = Kit.label(row, "Tower #%d  HP:%d" % [ser, int(d.get("hp", 0))], &"RfNum")
				lbl.size_flags_horizontal = Control.SIZE_EXPAND_FILL
				Kit.button(row, Text.t("tower_trap.recall"), func() -> void: _session.tower_back(ser), &"RfSmall")
	var traps: Array = tt.get("traps", [])
	if traps.is_empty():
		Kit.label(_traps_box, Text.t("tower_trap.empty_traps"), &"RfMuted", true)
	else:
		for tr: Variant in traps:
			if tr is Dictionary:
				var d: Dictionary = tr as Dictionary
				var ser: int = int(d.get("serial", 0))
				var row: HBoxContainer = Kit.row(_traps_box, 6)
				var lbl: Label = Kit.label(row, "Trap #%d" % ser, &"RfNum")
				lbl.size_flags_horizontal = Control.SIZE_EXPAND_FILL
				Kit.button(row, Text.t("tower_trap.recall"), func() -> void: _session.trap_back(ser), &"RfSmall")

func _on_tt_result(op: String, code: int) -> void:
	if code == 0:
		_status_lbl.text = Text.t("tower_trap.ok." + op)
		return
	_status_lbl.text = Text.t("tower_trap.err.generic", {"op": op, "code": str(code)})
