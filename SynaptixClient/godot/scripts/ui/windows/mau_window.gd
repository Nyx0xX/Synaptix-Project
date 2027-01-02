extends RefCounted
## Bellato MAU / Unit window (`MSG_TYPE = 23` + `[3, 14/21/29/35]`). Server-authoritative; zero sample data.

const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")
const Text: GDScript = preload("res://scripts/ui/text.gd")
const WIDTH: float = 500.0

var panel: PanelContainer = null
var _session: Node = null
var _header_lbl: Label = null
var _units_box: VBoxContainer = null
var _status_lbl: Label = null

func build(parent: Node) -> void:
	var win: Dictionary = Kit.window(parent, "MauPanel", "specialty", Text.t("mau.title"), WIDTH, Vector2.ZERO, false)
	panel = win["panel"]
	var body: VBoxContainer = win["body"]

	_header_lbl = Kit.label(body, "", &"RfNum", true)
	var bar: HBoxContainer = Kit.row(body, 6)
	Kit.button(bar, Text.t("mau.buy_goliath"), func() -> void:
		if _session != null:
			_session.mau_buy(0, false)
	, &"RfSmall")
	Kit.button(bar, Text.t("mau.buy_catapult"), func() -> void:
		if _session != null:
			_session.mau_buy(1, false)
	, &"RfSmall")
	Kit.gap(bar)
	Kit.button(bar, Text.t("mau.take"), func() -> void:
		if _session != null:
			_session.mau_take()
	, &"RfPrimary")
	Kit.button(bar, Text.t("mau.leave"), func() -> void:
		if _session != null:
			_session.mau_leave([0, 0, 0])
	, &"RfSmall")
	Kit.button(bar, Text.t("mau.return"), func() -> void:
		if _session != null:
			_session.mau_return()
	, &"RfSmall")

	Kit.label(body, Text.t("mau.units"), &"RfHead")
	_units_box = Kit.scroll(body, 190.0)
	_status_lbl = Kit.label(body, "", &"RfMuted", true)
	Text.watch(panel, refresh_ui)

func bind(session: Node) -> void:
	_session = session
	if _session == null:
		return
	_session.mau_updated.connect(refresh_ui)
	_session.mau_result.connect(_on_mau_result)
	refresh_ui()

func refresh_ui() -> void:
	if panel == null or _session == null:
		return
	var m: Dictionary = _session.mau
	_header_lbl.text = Text.t("mau.header", {
		"mounted": Text.t("mau.mounted_yes") if bool(m.get("mounted", false)) else Text.t("mau.mounted_no"),
		"parking": str(int(m.get("parking_serial", 0))),
	})
	for c: Node in _units_box.get_children():
		c.queue_free()
	var units: Array = m.get("units", [])
	if units.is_empty():
		Kit.label(_units_box, Text.t("mau.empty"), &"RfMuted", true)
		return
	for u: Variant in units:
		if not (u is Dictionary):
			continue
		var d: Dictionary = u as Dictionary
		var slot: int = int(d.get("slot", 0))
		var frame: int = int(d.get("frame", 0))
		var gauge: int = int(d.get("gauge", 0))
		var row: HBoxContainer = Kit.row(_units_box, 6)
		var lbl: Label = Kit.label(row, "Slot %d  Frame %d  HP:%d" % [slot, frame, gauge], &"RfNum")
		lbl.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		Kit.button(row, Text.t("mau.repair"), func() -> void:
			_session.mau_repair(slot, false, false)
		, &"RfSmall")
		Kit.button(row, Text.t("mau.deliver"), func() -> void:
			_session.mau_deliver(slot, 0, [0, 0, 0], false)
		, &"RfPrimary")
		Kit.button(row, Text.t("mau.sell"), func() -> void:
			_session.mau_sell(slot, false)
		, &"RfSmall")

func _on_mau_result(op: String, code: int) -> void:
	if code == 0:
		_status_lbl.text = Text.t("mau.ok." + op)
		return
	_status_lbl.text = Text.t("mau.err.generic", {"op": op, "code": str(code)})
