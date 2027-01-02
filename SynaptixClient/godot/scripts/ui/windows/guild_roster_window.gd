extends RefCounted
## Guild Roster & Management window (`MSG_TYPE = 27`). Strictly server-authoritative; zero sample data.

const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")
const Text: GDScript = preload("res://scripts/ui/text.gd")
const WIDTH: float = 520.0

var panel: PanelContainer = null
var _session: Node = null
var _whisper_cb: Callable = Callable()
var _tab: String = "roster"
var _tabs: Dictionary = {}
var _header_lbl: Label = null
var _roster_box: VBoxContainer = null
var _browse_box: VBoxContainer = null
var _bank_box: VBoxContainer = null
var _members_box: VBoxContainer = null
var _appliers_box: VBoxContainer = null
var _guild_list_box: VBoxContainer = null
var _create_input: LineEdit = null
var _dalant_input: LineEdit = null
var _gold_input: LineEdit = null
var _status_lbl: Label = null

func build(parent: Node, whisper_cb: Callable = Callable()) -> void:
	_whisper_cb = whisper_cb
	var win: Dictionary = Kit.window(parent, "GuildPanel", "social", Text.t("guild.title"), WIDTH, Vector2.ZERO, false)
	panel = win["panel"]
	var body: VBoxContainer = win["body"]

	_header_lbl = Kit.label(body, Text.t("guild.none"), &"RfNum", true)
	_tabs = Kit.tabs(
		body,
		[
			["roster", Text.t("guild.tab.roster")],
			["browse", Text.t("guild.tab.browse")],
			["bank", Text.t("guild.tab.bank")],
		],
		func(id: String) -> void:
			_tab = id
			refresh_ui()
	)

	# --- Roster tab ---
	_roster_box = Kit.col(body, 6)
	Kit.label(_roster_box, Text.t("guild.members"), &"RfHead")
	_members_box = Kit.scroll(_roster_box, 140.0)
	Kit.label(_roster_box, Text.t("guild.appliers"), &"RfHead")
	_appliers_box = Kit.scroll(_roster_box, 80.0)
	var rbar: HBoxContainer = Kit.row(_roster_box, 6)
	Kit.button(rbar, Text.t("guild.leave"), func() -> void:
		if _session != null:
			_session.guild_leave()
	, &"RfSmall")

	# --- Browse / Establish tab ---
	_browse_box = Kit.col(body, 6)
	var brow: HBoxContainer = Kit.row(_browse_box, 6)
	_create_input = LineEdit.new()
	_create_input.placeholder_text = Text.t("guild.create.placeholder")
	_create_input.max_length = 16
	_create_input.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	brow.add_child(_create_input)
	Kit.button(brow, Text.t("guild.create.btn"), func() -> void:
		if _session != null:
			_session.guild_establish(_create_input.text)
	, &"RfPrimary")
	Kit.button(brow, Text.t("guild.list.refresh"), func() -> void:
		if _session != null:
			_session.guild_list(0)
	, &"RfSmall")
	_guild_list_box = Kit.scroll(_browse_box, 180.0)

	# --- Bank tab ---
	_bank_box = Kit.col(body, 6)
	var mrow: HBoxContainer = Kit.row(_bank_box, 6)
	_dalant_input = LineEdit.new()
	_dalant_input.placeholder_text = Text.t("trunk.money.dalant_placeholder")
	_dalant_input.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	mrow.add_child(_dalant_input)
	_gold_input = LineEdit.new()
	_gold_input.placeholder_text = Text.t("trunk.money.gold_placeholder")
	_gold_input.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	mrow.add_child(_gold_input)
	Kit.button(mrow, Text.t("guild.bank.deposit"), func() -> void:
		if _session != null:
			var d: int = int(_dalant_input.text.strip_edges()) if _dalant_input.text.strip_edges().is_valid_int() else 0
			var g: int = int(_gold_input.text.strip_edges()) if _gold_input.text.strip_edges().is_valid_int() else 0
			_session.guild_push_money(d, g)
	, &"RfPrimary")

	_status_lbl = Kit.label(body, "", &"RfMuted", true)
	Text.watch(panel, refresh_ui)
	bind(ClientSession)

func bind(session: Node) -> void:
	if session == null or _session == session:
		return
	_session = session
	_session.guild_updated.connect(refresh_ui)
	_session.guild_result.connect(_on_guild_result)
	refresh_ui()

func refresh_ui() -> void:
	if panel == null:
		return
	_roster_box.visible = (_tab == "roster")
	_browse_box.visible = (_tab == "browse")
	_bank_box.visible = (_tab == "bank")
	if _session == null:
		return
	var g: Dictionary = _session.guild
	if bool(g.get("in_guild", false)):
		_header_lbl.text = Text.t("guild.header", {
			"name": str(g.get("name", "")),
			"grade": str(int(g.get("grade", 0))),
			"dalant": str(int(round(float(g.get("dalant", 0.0))))),
			"gold": str(int(round(float(g.get("gold", 0.0))))),
		})
	else:
		_header_lbl.text = Text.t("guild.none")
	if _tab == "roster":
		_rebuild_roster()
	elif _tab == "browse":
		_rebuild_list()

func _rebuild_roster() -> void:
	for c: Node in _members_box.get_children():
		c.queue_free()
	for c: Node in _appliers_box.get_children():
		c.queue_free()
	var members: Array = _session.guild.get("members", [])
	if members.is_empty():
		Kit.label(_members_box, Text.t("guild.members.empty"), &"RfMuted", true)
	else:
		for m: Variant in members:
			if not (m is Dictionary):
				continue
			var d: Dictionary = m as Dictionary
			var mname: String = str(d.get("name", ""))
			var row: HBoxContainer = Kit.row(_members_box, 6)
			var lbl: Label = Kit.label(row, "%s  Lv.%d" % [mname, int(d.get("level", 1))], &"RfNum")
			lbl.size_flags_horizontal = Control.SIZE_EXPAND_FILL
			if _whisper_cb.is_valid():
				Kit.button(row, Text.t("guild.whisper"), func() -> void: _whisper_cb.call(mname), &"RfSmall")
	var appliers: Array = _session.guild.get("appliers", [])
	if appliers.is_empty():
		Kit.label(_appliers_box, Text.t("guild.appliers.empty"), &"RfMuted", true)
	else:
		for a: Variant in appliers:
			if not (a is Dictionary):
				continue
			var d: Dictionary = a as Dictionary
			var ser: int = int(d.get("serial", 0))
			var row: HBoxContainer = Kit.row(_appliers_box, 6)
			var lbl: Label = Kit.label(row, "%s  Lv.%d" % [str(d.get("name", "")), int(d.get("level", 1))], &"RfNum")
			lbl.size_flags_horizontal = Control.SIZE_EXPAND_FILL
			Kit.button(row, Text.t("guild.accept"), func() -> void: _session.guild_accept_applier(true, ser), &"RfSmall")
			Kit.button(row, Text.t("guild.reject"), func() -> void: _session.guild_accept_applier(false, ser), &"RfSmall")

func _rebuild_list() -> void:
	for c: Node in _guild_list_box.get_children():
		c.queue_free()
	var list: Array = _session.guild.get("guild_list", [])
	if list.is_empty():
		Kit.label(_guild_list_box, Text.t("guild.list.empty"), &"RfMuted", true)
		return
	for entry: Variant in list:
		if not (entry is Dictionary):
			continue
		var d: Dictionary = entry as Dictionary
		var gname: String = str(d.get("name", ""))
		var row: HBoxContainer = Kit.row(_guild_list_box, 6)
		var lbl: Label = Kit.label(row, "[G%d] %s (%s)" % [int(d.get("grade", 0)), gname, str(d.get("master_name", ""))], &"RfNum")
		lbl.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		Kit.button(row, Text.t("guild.apply"), func() -> void: _session.guild_apply(gname), &"RfSmall")

func _on_guild_result(op: String, code: int) -> void:
	if code == 0:
		_status_lbl.text = Text.t("guild.ok." + op)
		return
	_status_lbl.text = Text.t("guild.err.generic", {"op": op, "code": str(code)})
