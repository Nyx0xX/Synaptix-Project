extends RefCounted
## Bank / Account Trunk window (`MSG_TYPE = 34`).
## Strictly server-authoritative: never fakes items, money, or success; zero sample data.
## Passwords and hint answers are masked and never logged.

const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")
const Text: GDScript = preload("res://scripts/ui/text.gd")
const Items: GDScript = preload("res://scripts/ui/items/item_library.gd")
const WIDTH: float = 500.0
const LIST_HEIGHT: float = 180.0
const STORAGE_BAG: int = 0
const STORAGE_TRUNK: int = 5
const STORAGE_EXT_TRUNK: int = 7

var panel: PanelContainer = null
var _session: Node = null
var _tabs: Dictionary = {}
var _tab: String = "main"

var _closed_box: VBoxContainer = null
var _open_box: VBoxContainer = null
var _state_lbl: Label = null
var _pw_open_input: LineEdit = null
var _pw_create_input: LineEdit = null
var _hint_idx_input: LineEdit = null
var _hint_ans_input: LineEdit = null
var _hint_recover_lbl: Label = null
var _hint_recover_input: LineEdit = null
var _recovered_lbl: Label = null

var _header_lbl: Label = null
var _bank_items_box: VBoxContainer = null
var _bag_items_box: VBoxContainer = null
var _storage_box: VBoxContainer = null
var _manage_box: VBoxContainer = null
var _dalant_input: LineEdit = null
var _gold_input: LineEdit = null
var _prev_pw_input: LineEdit = null
var _next_pw_input: LineEdit = null
var _chg_hint_idx_input: LineEdit = null
var _chg_hint_ans_input: LineEdit = null
var _status_lbl: Label = null

func build(parent: Node) -> void:
	var win: Dictionary = Kit.window(parent, "TrunkPanel", "economy", Text.t("trunk.title"), WIDTH, Vector2.ZERO, false)
	panel = win["panel"]
	var body: VBoxContainer = win["body"]

	# --- Closed / Auth view ---
	_closed_box = Kit.col(body, 6)
	var state_row: HBoxContainer = Kit.row(_closed_box, 6)
	_state_lbl = Kit.label(state_row, Text.t("trunk.state.unknown"), &"RfMuted", true)
	_state_lbl.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	Kit.button(state_row, Text.t("trunk.check_state"), func() -> void:
		if _session != null:
			_session.ask_bank_state()
	, &"RfSmall")

	Kit.label(_closed_box, Text.t("trunk.open.heading"), &"RfHead")
	var open_row: HBoxContainer = Kit.row(_closed_box, 6)
	_pw_open_input = _make_secret_edit(Text.t("trunk.pw.placeholder"), 12)
	open_row.add_child(_pw_open_input)
	Kit.button(open_row, Text.t("trunk.open.btn"), _on_open_pressed, &"RfPrimary")

	Kit.label(_closed_box, Text.t("trunk.create.heading"), &"RfHead")
	_pw_create_input = _make_secret_edit(Text.t("trunk.pw.create_placeholder"), 12)
	_closed_box.add_child(_pw_create_input)
	var hint_row: HBoxContainer = Kit.row(_closed_box, 6)
	_hint_idx_input = LineEdit.new()
	_hint_idx_input.placeholder_text = Text.t("trunk.hint.index_placeholder")
	_hint_idx_input.max_length = 2
	_hint_idx_input.custom_minimum_size = Vector2(90.0, 0.0)
	hint_row.add_child(_hint_idx_input)
	_hint_ans_input = _make_secret_edit(Text.t("trunk.hint.answer_placeholder"), 16)
	hint_row.add_child(_hint_ans_input)
	Kit.button(hint_row, Text.t("trunk.create.btn"), _on_create_pressed)

	Kit.label(_closed_box, Text.t("trunk.recover.heading"), &"RfHead")
	var rec_row: HBoxContainer = Kit.row(_closed_box, 6)
	Kit.button(rec_row, Text.t("trunk.recover.ask_hint"), func() -> void:
		if _session != null:
			_session.ask_bank_hint()
	, &"RfSmall")
	_hint_recover_lbl = Kit.label(rec_row, "", &"RfMuted")
	_hint_recover_lbl.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	var ans_row: HBoxContainer = Kit.row(_closed_box, 6)
	_hint_recover_input = _make_secret_edit(Text.t("trunk.hint.answer_placeholder"), 16)
	ans_row.add_child(_hint_recover_input)
	Kit.button(ans_row, Text.t("trunk.recover.submit"), _on_recover_pressed, &"RfSmall")
	_recovered_lbl = Kit.label(_closed_box, "", &"RfNum", true)

	# --- Open Bank view ---
	_open_box = Kit.col(body, 6)
	var top_bar: HBoxContainer = Kit.row(_open_box, 6)
	_header_lbl = Kit.label(top_bar, "", &"RfNum", true)
	_header_lbl.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	Kit.button(top_bar, Text.t("trunk.close"), func() -> void:
		if _session != null:
			_session.close_bank()
	, &"RfSmall")

	_tabs = Kit.tabs(
		_open_box,
		[
			["main", Text.t("trunk.tab.main")],
			["ext", Text.t("trunk.tab.ext")],
			["manage", Text.t("trunk.tab.manage")],
		],
		func(id: String) -> void:
			_tab = id
			refresh_ui()
	)

	_storage_box = Kit.col(_open_box, 6)
	Kit.label(_storage_box, Text.t("trunk.stored_items"), &"RfHead")
	_bank_items_box = Kit.scroll(_storage_box, LIST_HEIGHT)
	Kit.label(_storage_box, Text.t("trunk.bag_deposit"), &"RfHead")
	_bag_items_box = Kit.scroll(_storage_box, 140.0)

	_manage_box = Kit.col(_open_box, 6)
	Kit.label(_manage_box, Text.t("trunk.money.heading"), &"RfHead")
	var m_inputs: HBoxContainer = Kit.row(_manage_box, 6)
	_dalant_input = LineEdit.new()
	_dalant_input.placeholder_text = Text.t("trunk.money.dalant_placeholder")
	_dalant_input.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	m_inputs.add_child(_dalant_input)
	_gold_input = LineEdit.new()
	_gold_input.placeholder_text = Text.t("trunk.money.gold_placeholder")
	_gold_input.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	m_inputs.add_child(_gold_input)
	var m_btns: HBoxContainer = Kit.row(_manage_box, 6)
	Kit.button(m_btns, Text.t("trunk.money.deposit"), func() -> void: _on_money_pressed(true), &"RfPrimary")
	Kit.button(m_btns, Text.t("trunk.money.withdraw"), func() -> void: _on_money_pressed(false))
	Kit.gap(m_btns)
	Kit.button(m_btns, Text.t("trunk.extend.btn"), func() -> void:
		if _session != null:
			_session.extend_bank()
	, &"RfSmall")

	Kit.label(_manage_box, Text.t("trunk.chg_pw.heading"), &"RfHead")
	var pw_row: HBoxContainer = Kit.row(_manage_box, 6)
	_prev_pw_input = _make_secret_edit(Text.t("trunk.chg_pw.prev"), 12)
	pw_row.add_child(_prev_pw_input)
	_next_pw_input = _make_secret_edit(Text.t("trunk.chg_pw.next"), 12)
	pw_row.add_child(_next_pw_input)
	var chg_hint_row: HBoxContainer = Kit.row(_manage_box, 6)
	_chg_hint_idx_input = LineEdit.new()
	_chg_hint_idx_input.placeholder_text = Text.t("trunk.hint.index_placeholder")
	_chg_hint_idx_input.max_length = 2
	_chg_hint_idx_input.custom_minimum_size = Vector2(90.0, 0.0)
	chg_hint_row.add_child(_chg_hint_idx_input)
	_chg_hint_ans_input = _make_secret_edit(Text.t("trunk.hint.answer_placeholder"), 16)
	chg_hint_row.add_child(_chg_hint_ans_input)
	Kit.button(chg_hint_row, Text.t("trunk.chg_pw.btn"), _on_change_pw_pressed, &"RfSmall")

	_status_lbl = Kit.label(body, "", &"RfMuted", true)
	Text.watch(panel, refresh_ui)

func _make_secret_edit(placeholder: String, max_len: int) -> LineEdit:
	var le: LineEdit = LineEdit.new()
	le.placeholder_text = placeholder
	le.max_length = max_len
	le.secret = true
	le.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	return le

func bind(session: Node) -> void:
	_session = session
	if _session == null:
		return
	_session.bank_updated.connect(refresh_ui)
	_session.bank_result.connect(_on_bank_result)
	_session.bank_hint_index.connect(_on_hint_index)
	_session.bank_password_recovered.connect(_on_password_recovered)
	_session.currency_changed.connect(func(_d: int, _g: int) -> void: refresh_ui())
	_session.bag_changed.connect(func(_c: int, _items: Array) -> void: refresh_ui())
	refresh_ui()

func refresh_ui() -> void:
	if panel == null:
		return
	if _session == null:
		_closed_box.visible = true
		_open_box.visible = false
		return
	var bank: Dictionary = _session.bank
	var is_open: bool = bool(bank.get("open", false))
	_closed_box.visible = not is_open
	_open_box.visible = is_open

	var st: int = int(_session.bank_state())
	if st == 0:
		_state_lbl.text = Text.t("trunk.state.free")
	elif st == 1:
		_state_lbl.text = Text.t("trunk.state.paid")
	elif st == 2:
		_state_lbl.text = Text.t("trunk.state.exists")
	else:
		_state_lbl.text = Text.t("trunk.state.unknown")

	if not is_open:
		return

	var main_slots: int = int(bank.get("main_packs", 0)) * 20
	var ext_slots: int = int(bank.get("ext_packs", 0)) * 20
	var b_dalant: int = int(round(float(bank.get("dalant", 0.0))))
	var b_gold: int = int(round(float(bank.get("gold", 0.0))))
	_header_lbl.text = Text.t("trunk.header", {
		"dalant": str(b_dalant),
		"gold": str(b_gold),
		"main": str(main_slots),
		"ext": str(ext_slots),
	})

	_storage_box.visible = (_tab != "manage")
	_manage_box.visible = (_tab == "manage")
	if _tab != "manage":
		var active_storage: int = STORAGE_EXT_TRUNK if _tab == "ext" else STORAGE_TRUNK
		var cap: int = ext_slots if _tab == "ext" else main_slots
		_rebuild_bank_items(active_storage, cap)
		_rebuild_bag_items(active_storage, cap)

func _rebuild_bank_items(storage: int, cap: int) -> void:
	for c: Node in _bank_items_box.get_children():
		c.queue_free()
	var items: Array = _session.bank.get("items", [])
	var shown: int = 0
	for entry: Variant in items:
		if not (entry is Dictionary):
			continue
		var d: Dictionary = entry as Dictionary
		if int(d.get("storage", STORAGE_TRUNK)) != storage:
			continue
		shown += 1
		var serial: int = int(d.get("serial", 0))
		var tcode: int = int(d.get("table_code", 0))
		var iidx: int = int(d.get("item_index", 0))
		var amt: int = int(d.get("amount", 1))
		var place: int = int(d.get("place", 0))
		var row: HBoxContainer = Kit.row(_bank_items_box, 6)
		var label: Label = Kit.label(row, "[%d] %s x%d" % [place, Items.name_of(tcode, iidx), amt], &"RfNum")
		label.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		Kit.button(row, Text.t("trunk.withdraw"), func() -> void:
			if _session != null:
				_session.bank_move(storage, STORAGE_BAG, serial, _next_free_bag_slot())
		, &"RfSmall")
	if shown == 0:
		var msg_key: String = "trunk.ext_locked" if (storage == STORAGE_EXT_TRUNK and cap == 0) else "trunk.empty"
		Kit.label(_bank_items_box, Text.t(msg_key), &"RfMuted", true)

func _rebuild_bag_items(dst_storage: int, cap: int) -> void:
	for c: Node in _bag_items_box.get_children():
		c.queue_free()
	var bag: Array = _session.bag_items
	if bag.is_empty():
		Kit.label(_bag_items_box, Text.t("store.bag_empty"), &"RfMuted", true)
		return
	for entry: Variant in bag:
		if not (entry is Dictionary):
			continue
		var d: Dictionary = entry as Dictionary
		var serial: int = int(d.get("serial", 0))
		var tcode: int = int(d.get("table_code", 0))
		var iidx: int = int(d.get("item_index", 0))
		var amt: int = int(d.get("amount", 1))
		var row: HBoxContainer = Kit.row(_bag_items_box, 6)
		var label: Label = Kit.label(row, "%s x%d" % [Items.name_of(tcode, iidx), amt], &"RfNum")
		label.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		var btn: Button = Kit.button(row, Text.t("trunk.deposit"), func() -> void:
			if _session != null:
				var slot: int = _next_free_bank_slot(dst_storage, cap)
				if slot >= 0:
					_session.bank_move(STORAGE_BAG, dst_storage, serial, slot)
		, &"RfSmall")
		btn.disabled = (cap <= 0)

func _next_free_bank_slot(storage: int, cap: int) -> int:
	var used: Dictionary = {}
	for entry: Variant in _session.bank.get("items", []):
		if entry is Dictionary and int((entry as Dictionary).get("storage", -1)) == storage:
			used[int((entry as Dictionary).get("place", -1))] = true
	for s: int in range(cap):
		if not used.has(s):
			return s
	return -1

func _next_free_bag_slot() -> int:
	var used: Dictionary = {}
	for entry: Variant in _session.bag_items:
		if entry is Dictionary:
			used[int((entry as Dictionary).get("slot", -1))] = true
	for s: int in range(100):
		if not used.has(s):
			return s
	return 0

func _on_open_pressed() -> void:
	if _session == null:
		return
	var pw: String = _pw_open_input.text
	_pw_open_input.text = ""
	_session.open_bank(pw)

func _on_create_pressed() -> void:
	if _session == null:
		return
	var pw: String = _pw_create_input.text
	var hidx: int = int(_hint_idx_input.text.strip_edges()) if _hint_idx_input.text.strip_edges().is_valid_int() else 0
	var hans: String = _hint_ans_input.text
	_pw_create_input.text = ""
	_hint_ans_input.text = ""
	_session.create_bank(pw, hidx, hans)

func _on_recover_pressed() -> void:
	if _session == null:
		return
	var ans: String = _hint_recover_input.text
	_hint_recover_input.text = ""
	_session.answer_bank_hint(ans)

func _on_money_pressed(deposit: bool) -> void:
	if _session == null:
		return
	var ds: String = _dalant_input.text.strip_edges()
	var gs: String = _gold_input.text.strip_edges()
	var d_val: int = int(ds) if ds.is_valid_int() else 0
	var g_val: int = int(gs) if gs.is_valid_int() else 0
	_session.bank_money(deposit, maxi(0, d_val), maxi(0, g_val))

func _on_change_pw_pressed() -> void:
	if _session == null:
		return
	var prev: String = _prev_pw_input.text
	var next: String = _next_pw_input.text
	var hidx: int = int(_chg_hint_idx_input.text.strip_edges()) if _chg_hint_idx_input.text.strip_edges().is_valid_int() else 0
	var hans: String = _chg_hint_ans_input.text
	_prev_pw_input.text = ""
	_next_pw_input.text = ""
	_chg_hint_ans_input.text = ""
	_session.change_bank_password(prev, next, hidx, hans)

func _on_hint_index(code: int, index: int) -> void:
	if code == 0:
		_hint_recover_lbl.text = Text.t("trunk.recover.hint_index", {"index": str(index)})
	else:
		_status_lbl.text = _err_text(code)

func _on_password_recovered(code: int, password: String) -> void:
	if code == 0:
		_recovered_lbl.text = Text.t("trunk.recover.ok", {"password": password})
	else:
		_recovered_lbl.text = ""
		_status_lbl.text = _err_text(code)

func _on_bank_result(op: String, code: int) -> void:
	if code == 0:
		_status_lbl.text = Text.t("trunk.ok." + op)
		return
	_status_lbl.text = _err_text(code)

func _err_text(code: int) -> String:
	var norm: int = abs(code)
	var key: String = "trunk.err." + str(norm)
	var msg: String = Text.t(key)
	if msg == key:
		return Text.t("trunk.err.generic", {"code": str(code)})
	return msg
