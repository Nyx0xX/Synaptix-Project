extends RefCounted
## Cora Animus window (`MSG_TYPE = 22` + `[3, 15/18/26]`). Strictly server-authoritative; zero sample data.

const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")
const Text: GDScript = preload("res://scripts/ui/text.gd")
const WIDTH: float = 460.0

var panel: PanelContainer = null
var _session: Node = null
var _header_lbl: Label = null
var _charms_box: VBoxContainer = null
var _status_lbl: Label = null

func build(parent: Node, _summon_cb: Callable = Callable(), _recall_cb: Callable = Callable(), _stance_cb: Callable = Callable()) -> void:
	var win: Dictionary = Kit.window(parent, "AnimusPanel", "specialty", Text.t("animus.title"), WIDTH, Vector2.ZERO, false)
	panel = win["panel"]
	var body: VBoxContainer = win["body"]

	_header_lbl = Kit.label(body, Text.t("animus.inactive"), &"RfNum", true)
	var cmd_row: HBoxContainer = Kit.row(body, 6)
	Kit.button(cmd_row, Text.t("animus.cmd.attack"), func() -> void:
		if _session != null:
			_session.animus_command(0)
	, &"RfSmall")
	Kit.button(cmd_row, Text.t("animus.cmd.follow"), func() -> void:
		if _session != null:
			_session.animus_command(1)
	, &"RfSmall")
	Kit.button(cmd_row, Text.t("animus.return"), func() -> void:
		if _session != null:
			_session.animus_return()
	, &"RfSmall")

	Kit.label(body, Text.t("animus.charms"), &"RfHead")
	_charms_box = Kit.scroll(body, 170.0)
	_status_lbl = Kit.label(body, "", &"RfMuted", true)
	Text.watch(panel, refresh_ui)
	bind(ClientSession)

func set_key(_k: String) -> void:
	pass

func sync_runtime_state(_state: Dictionary) -> void:
	pass

func get_entry(_slug: String) -> Dictionary:
	return {}

func bind(session: Node) -> void:
	if session == null or _session == session:
		return
	_session = session
	_session.animus_updated.connect(refresh_ui)
	_session.animus_result.connect(_on_animus_result)
	refresh_ui()

func refresh_ui() -> void:
	if panel == null or _session == null:
		return
	var an: Dictionary = _session.animus
	var active_ser: int = int(an.get("active_serial", 0))
	if active_ser > 0:
		_header_lbl.text = Text.t("animus.active_header", {
			"serial": str(active_ser),
			"hp": str(int(an.get("hp", 0))),
			"fp": str(int(an.get("fp", 0))),
			"exp": str(int(an.get("exp", 0))),
		})
	else:
		_header_lbl.text = Text.t("animus.inactive")

	for c: Node in _charms_box.get_children():
		c.queue_free()
	var charms: Array = an.get("charms", [])
	if charms.is_empty():
		Kit.label(_charms_box, Text.t("animus.empty"), &"RfMuted", true)
		return
	for ch: Variant in charms:
		if not (ch is Dictionary):
			continue
		var d: Dictionary = ch as Dictionary
		var slot: int = int(d.get("slot", 0))
		var hp: int = int(d.get("hp", 0))
		var fp: int = int(d.get("fp", 0))
		var exp_v: int = int(d.get("exp", 0))
		var row: HBoxContainer = Kit.row(_charms_box, 6)
		var lbl: Label = Kit.label(row, "Slot %d  HP:%d  FP:%d  EXP:%d" % [slot, hp, fp, exp_v], &"RfNum")
		lbl.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		Kit.button(row, Text.t("animus.recall"), func() -> void:
			_session.animus_recall(slot, hp, fp)
		, &"RfPrimary")

func _on_animus_result(op: String, code: int) -> void:
	if code == 0:
		_status_lbl.text = Text.t("animus.ok." + op)
		return
	_status_lbl.text = Text.t("animus.err.generic", {"op": op, "code": str(code)})
