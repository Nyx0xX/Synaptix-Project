extends RefCounted
## NPC Shop & Currency Exchange window (`MSG_TYPE = 12`).
## Strictly server-authoritative: never fakes stock, money, or success; zero sample data.

const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")
const Text: GDScript = preload("res://scripts/ui/text.gd")
const Items: GDScript = preload("res://scripts/ui/items/item_library.gd")
const WIDTH: float = 470.0
const LIST_HEIGHT: float = 220.0

var panel: PanelContainer = null
var _session: Node = null
var _tabs: Dictionary = {}
var _tab: String = "shop"
var _shop_box: VBoxContainer = null
var _ex_box: VBoxContainer = null
var _money_lbl: Label = null
var _rate_lbl: Label = null
var _store_list_box: VBoxContainer = null
var _bag_sell_box: VBoxContainer = null
var _limit_lbl: Label = null
var _repair_btn: Button = null
var _ex_input: LineEdit = null
var _ex_preview: Label = null
var _ex_to_gold_btn: Button = null
var _ex_to_dalant_btn: Button = null
var _status_lbl: Label = null

func build(parent: Node) -> void:
	var win: Dictionary = Kit.window(parent, "StorePanel", "economy", Text.t("store.title"), WIDTH, Vector2.ZERO, false)
	panel = win["panel"]
	var body: VBoxContainer = win["body"]

	var top_bar: HBoxContainer = Kit.row(body, 8)
	_money_lbl = Kit.label(top_bar, "", &"RfNum")
	_money_lbl.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_rate_lbl = Kit.label(top_bar, "", &"RfMuted")

	_tabs = Kit.tabs(
		body,
		[["shop", Text.t("store.tab.shop")], ["exchange", Text.t("store.tab.exchange")]],
		func(id: String) -> void:
			_tab = id
			_status_lbl.text = ""
			refresh_ui()
	)

	# --- Shop tab ---
	_shop_box = Kit.col(body, 6)
	var bar: HBoxContainer = Kit.row(_shop_box, 6)
	Kit.button(bar, Text.t("store.refresh"), func() -> void:
		if _session != null:
			_session.request_store_list()
	, &"RfSmall")
	Kit.gap(bar)
	_repair_btn = Kit.button(bar, Text.t("store.repair"), func() -> void: pass, &"RfSmall")
	_repair_btn.disabled = true
	_repair_btn.tooltip_text = Text.t("store.repair.unavailable")

	Kit.label(_shop_box, Text.t("store.nearby_stores"), &"RfHead")
	_store_list_box = Kit.scroll(_shop_box, 88.0)
	_limit_lbl = Kit.label(_shop_box, "", &"RfMuted", true)
	Kit.label(_shop_box, Text.t("store.sell_bag"), &"RfHead")
	_bag_sell_box = Kit.scroll(_shop_box, LIST_HEIGHT)

	# --- Exchange tab ---
	_ex_box = Kit.col(body, 8)
	Kit.label(_ex_box, Text.t("store.exchange.hint"), &"RfMuted", true)
	_ex_input = LineEdit.new()
	_ex_input.placeholder_text = Text.t("store.exchange.placeholder")
	_ex_input.max_length = 12
	_ex_input.text_changed.connect(func(_t: String) -> void: _refresh_exchange_preview())
	_ex_box.add_child(_ex_input)
	_ex_preview = Kit.label(_ex_box, "", &"RfNum", true)
	var ex_btns: HBoxContainer = Kit.row(_ex_box, 8)
	_ex_to_gold_btn = Kit.button(ex_btns, Text.t("store.exchange.to_gold"), func() -> void: _submit_exchange(true), &"RfPrimary")
	_ex_to_dalant_btn = Kit.button(ex_btns, Text.t("store.exchange.to_dalant"), func() -> void: _submit_exchange(false))

	_status_lbl = Kit.label(body, "", &"RfMuted", true)
	Text.watch(panel, refresh_ui)

func bind(session: Node) -> void:
	_session = session
	if _session == null:
		return
	_session.shop_updated.connect(refresh_ui)
	_session.economy_updated.connect(refresh_ui)
	_session.currency_changed.connect(func(_d: int, _g: int) -> void: refresh_ui())
	_session.bag_changed.connect(func(_c: int, _items: Array) -> void: refresh_ui())
	_session.shop_result.connect(_on_shop_result)
	refresh_ui()

func refresh_ui() -> void:
	if panel == null:
		return
	_shop_box.visible = (_tab == "shop")
	_ex_box.visible = (_tab == "exchange")
	if _session == null:
		return
	var dalant: int = int(_session.local_dalant)
	var gold: int = int(_session.local_gold)
	_money_lbl.text = Text.t("store.balance", {"dalant": str(dalant), "gold": str(gold)})

	var eco: Dictionary = _session.economy
	if eco.is_empty():
		_rate_lbl.text = Text.t("store.rate.pending")
	else:
		var tax_pct: int = int(round(float(eco.get("tax_rate", 0.10)) * 100.0))
		var ex_rate: int = int(round(float(eco.get("exchange_rate", 2000.0))))
		_rate_lbl.text = Text.t("store.rate.summary", {"tax": str(tax_pct), "rate": str(ex_rate)})

	if _tab == "shop":
		_rebuild_store_list()
		_rebuild_bag_sell_list()
	else:
		_refresh_exchange_preview()

func _rebuild_store_list() -> void:
	for c: Node in _store_list_box.get_children():
		c.queue_free()
	var stores: Array = _session.store_list
	var open_id: int = int(_session.shop.get("store_index", -1))
	if stores.is_empty():
		Kit.label(_store_list_box, Text.t("store.empty_list"), &"RfMuted", true)
	else:
		for s: Variant in stores:
			if not (s is Dictionary):
				continue
			var sd: Dictionary = s as Dictionary
			var sid: int = int(sd.get("store_index", 0))
			var row: HBoxContainer = Kit.row(_store_list_box, 6)
			var tag: String = Text.t("store.store_entry", {"id": str(sid)})
			var lbl: Label = Kit.label(row, tag, &"RfHead" if sid == open_id else &"")
			lbl.size_flags_horizontal = Control.SIZE_EXPAND_FILL
			Kit.button(row, Text.t("store.open"), func() -> void:
				_session.open_shop(sid)
			, &"RfSmall")
	var lim: Dictionary = _session.shop.get("limited", {})
	if open_id < 0:
		_limit_lbl.text = Text.t("store.select_prompt")
	elif lim.is_empty():
		_limit_lbl.text = Text.t("store.open_no_limits", {"id": str(open_id)})
	else:
		_limit_lbl.text = Text.t("store.open_with_limits", {"id": str(open_id), "count": str(lim.size())})

func _rebuild_bag_sell_list() -> void:
	for c: Node in _bag_sell_box.get_children():
		c.queue_free()
	var open_id: int = int(_session.shop.get("store_index", -1))
	var bag: Array = _session.bag_items
	if bag.is_empty():
		Kit.label(_bag_sell_box, Text.t("store.bag_empty"), &"RfMuted", true)
		return
	for entry: Variant in bag:
		if not (entry is Dictionary):
			continue
		var d: Dictionary = entry as Dictionary
		var tcode: int = int(d.get("table_code", 0))
		var iidx: int = int(d.get("item_index", 0))
		var ser: int = int(d.get("serial", 0))
		var amt: int = maxi(1, int(d.get("amount", 1)))
		var item_name: String = Items.name_of(tcode, iidx)
		var row: HBoxContainer = Kit.row(_bag_sell_box, 6)
		var lbl: Label = Kit.label(row, "%s x%d" % [item_name, amt])
		lbl.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		var sell_btn: Button = Kit.button(row, Text.t("store.sell"), func() -> void:
			_session.shop_sell([{"storage": 0, "serial": ser, "amount": mini(amt, 255)}], false, open_id)
		, &"RfSmall")
		sell_btn.disabled = (open_id < 0)

func _parse_exchange_amount() -> int:
	if _ex_input == null:
		return 0
	var cleaned: String = _ex_input.text.strip_edges().replace(",", "").replace("_", "")
	if cleaned.is_empty() or not cleaned.is_valid_int():
		return 0
	return maxi(0, int(cleaned))

func _refresh_exchange_preview() -> void:
	var amt: int = _parse_exchange_amount()
	var d2g: Dictionary = _session.preview_currency_exchange(true, amt)
	var g2d: Dictionary = _session.preview_currency_exchange(false, amt)
	_ex_to_gold_btn.disabled = d2g.is_empty()
	_ex_to_dalant_btn.disabled = g2d.is_empty()
	if amt <= 0:
		_ex_preview.text = Text.t("store.exchange.enter_amount")
		return
	var lines: PackedStringArray = PackedStringArray()
	if not d2g.is_empty():
		lines.append(Text.t("store.exchange.preview_d2g", {
			"cost": str(d2g["cost"]),
			"fee": str(d2g["fee"]),
			"receive": str(d2g["receive"]),
		}))
	if not g2d.is_empty():
		lines.append(Text.t("store.exchange.preview_g2d", {
			"cost": str(g2d["cost"]),
			"fee": str(g2d["fee"]),
			"receive": str(g2d["receive"]),
		}))
	_ex_preview.text = "\n".join(lines) if not lines.is_empty() else Text.t("store.exchange.below_min")

func _submit_exchange(to_gold: bool) -> void:
	var amt: int = _parse_exchange_amount()
	if amt <= 0 or _session == null:
		return
	_session.exchange_currency(to_gold, amt)

func _on_shop_result(op: String, code: int) -> void:
	if _status_lbl == null:
		return
	if code == 0:
		_status_lbl.text = Text.t("store.%s.ok" % op)
		return
	var specific_key: String = "store.%s.err.%d" % [op, code]
	var specific: String = Text.t(specific_key)
	if specific != specific_key:
		_status_lbl.text = specific
	else:
		_status_lbl.text = Text.t("store.err.generic", {"code": str(code)})
