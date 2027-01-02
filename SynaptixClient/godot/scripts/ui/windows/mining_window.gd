extends RefCounted
## Mining & Ore Processing window (`MSG_TYPE = 14`). Server-authoritative; zero sample data.

const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")
const Text: GDScript = preload("res://scripts/ui/text.gd")
const WIDTH: float = 460.0

var panel: PanelContainer = null
var _session: Node = null
var _header_lbl: Label = null
var _ore_input: LineEdit = null
var _batt_input: LineEdit = null
var _cut_box: VBoxContainer = null
var _status_lbl: Label = null

func build(parent: Node) -> void:
	var win: Dictionary = Kit.window(parent, "MiningPanel", "specialty", Text.t("mining.title"), WIDTH, Vector2.ZERO, false)
	panel = win["panel"]
	var body: VBoxContainer = win["body"]

	_header_lbl = Kit.label(body, "", &"RfNum", true)
	var row: HBoxContainer = Kit.row(body, 6)
	_ore_input = LineEdit.new()
	_ore_input.text = "0"
	_ore_input.placeholder_text = Text.t("mining.ore_index")
	_ore_input.custom_minimum_size = Vector2(90.0, 0.0)
	row.add_child(_ore_input)
	_batt_input = LineEdit.new()
	_batt_input.text = "0"
	_batt_input.placeholder_text = Text.t("mining.battery_serial")
	_batt_input.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	row.add_child(_batt_input)
	Kit.button(row, Text.t("mining.start"), func() -> void:
		if _session != null:
			var oi: int = int(_ore_input.text.strip_edges()) if _ore_input.text.strip_edges().is_valid_int() else 0
			var bs: int = int(_batt_input.text.strip_edges()) if _batt_input.text.strip_edges().is_valid_int() else 0
			_session.mining_start(0, oi, bs)
	, &"RfPrimary")
	Kit.button(row, Text.t("mining.cancel"), func() -> void:
		if _session != null:
			_session.mining_cancel()
	, &"RfSmall")

	Kit.label(body, Text.t("mining.cut_results"), &"RfHead")
	_cut_box = Kit.scroll(body, 140.0)
	_status_lbl = Kit.label(body, "", &"RfMuted", true)
	Text.watch(panel, refresh_ui)

func bind(session: Node) -> void:
	_session = session
	if _session == null:
		return
	_session.mining_updated.connect(refresh_ui)
	_session.mining_result.connect(_on_mining_result)
	refresh_ui()

func refresh_ui() -> void:
	if panel == null or _session == null:
		return
	var m: Dictionary = _session.mining
	_header_lbl.text = Text.t("mining.header", {
		"state": Text.t("mining.state_active") if bool(m.get("active", false)) else Text.t("mining.state_idle"),
		"rate": str(int(m.get("remain_rate", 100))),
	})
	for c: Node in _cut_box.get_children():
		c.queue_free()
	var res: Array = m.get("cut_results", [])
	if res.is_empty():
		Kit.label(_cut_box, Text.t("mining.cut_empty"), &"RfMuted", true)
		return
	for r: Variant in res:
		if r is Dictionary:
			var d: Dictionary = r as Dictionary
			Kit.label(_cut_box, "Resource #%d x%d" % [int(d.get("res_index", 0)), int(d.get("amount", 0))], &"RfNum")

func _on_mining_result(op: String, code: int) -> void:
	if code == 0:
		_status_lbl.text = Text.t("mining.ok." + op)
		return
	_status_lbl.text = Text.t("mining.err.generic", {"op": op, "code": str(code)})
