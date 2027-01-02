extends RefCounted
## Auction House / Unmanned Trader window (`MSG_TYPE = 30`).
## Strictly server-authoritative: never fakes listings, purchases, or balances; zero sample data.

const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")
const Text: GDScript = preload("res://scripts/ui/text.gd")
const Items: GDScript = preload("res://scripts/ui/items/item_library.gd")
const WIDTH: float = 540.0
const LIST_HEIGHT: float = 220.0

var panel: PanelContainer = null
var _session: Node = null
var _tabs: Dictionary = {}
var _tab: String = "browse"

var _header_lbl: Label = null
var _store_input: LineEdit = null
var _div_input: LineEdit = null
var _cls_input: LineEdit = null
var _browse_box: VBoxContainer = null
var _sell_box: VBoxContainer = null
var _own_box: VBoxContainer = null
var _rows_box: VBoxContainer = null
var _page_lbl: Label = null
var _sell_price_input: LineEdit = null
var _sell_fee_lbl: Label = null
var _sell_bag_box: VBoxContainer = null
var _own_active_box: VBoxContainer = null
var _own_expired_box: VBoxContainer = null
var _status_lbl: Label = null

func build(parent: Node) -> void:
	var win: Dictionary = Kit.window(parent, "AuctionPanel", "economy", Text.t("auction.title"), WIDTH, Vector2.ZERO, false)
	panel = win["panel"]
	var body: VBoxContainer = win["body"]

	var top: HBoxContainer = Kit.row(body, 6)
	_header_lbl = Kit.label(top, "", &"RfNum", true)
	_header_lbl.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	Kit.button(top, Text.t("auction.refresh_tax"), func() -> void:
		if _session != null:
			_session.ask_auction_tax_rate()
	, &"RfSmall")

	_tabs = Kit.tabs(
		body,
		[
			["browse", Text.t("auction.tab.browse")],
			["sell", Text.t("auction.tab.sell")],
			["mine", Text.t("auction.tab.mine")],
		],
		func(id: String) -> void:
			_tab = id
			refresh_ui()
	)

	# --- Browse tab ---
	_browse_box = Kit.col(body, 6)
	var filt: HBoxContainer = Kit.row(_browse_box, 6)
	_store_input = _num_input("0", Text.t("auction.store_placeholder"), 64.0)
	_div_input = _num_input("0", Text.t("auction.div_placeholder"), 72.0)
	_cls_input = _num_input("0", Text.t("auction.cls_placeholder"), 72.0)
	filt.add_child(_store_input)
	filt.add_child(_div_input)
	filt.add_child(_cls_input)
	Kit.button(filt, Text.t("auction.search"), func() -> void: _do_search(0), &"RfPrimary")
	_page_lbl = Kit.label(_browse_box, "", &"RfMuted")
	_rows_box = Kit.scroll(_browse_box, LIST_HEIGHT)

	# --- Sell tab ---
	_sell_box = Kit.col(body, 6)
	var price_row: HBoxContainer = Kit.row(_sell_box, 6)
	_sell_price_input = _num_input("10000", Text.t("auction.price_placeholder"), 150.0)
	_sell_price_input.text_changed.connect(func(_t: String) -> void: _update_fee_preview())
	price_row.add_child(_sell_price_input)
	_sell_fee_lbl = Kit.label(price_row, "", &"RfMuted", true)
	_sell_fee_lbl.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_sell_bag_box = Kit.scroll(_sell_box, LIST_HEIGHT)

	# --- My Listings tab ---
	_own_box = Kit.col(body, 6)
	Kit.label(_own_box, Text.t("auction.own.active"), &"RfHead")
	_own_active_box = Kit.scroll(_own_box, 130.0)
	Kit.label(_own_box, Text.t("auction.own.expired"), &"RfHead")
	_own_expired_box = Kit.scroll(_own_box, 90.0)

	_status_lbl = Kit.label(body, "", &"RfMuted", true)
	Text.watch(panel, refresh_ui)

func _num_input(default_text: String, placeholder: String, min_w: float) -> LineEdit:
	var le: LineEdit = LineEdit.new()
	le.text = default_text
	le.placeholder_text = placeholder
	le.custom_minimum_size = Vector2(min_w, 0.0)
	return le

func bind(session: Node) -> void:
	_session = session
	if _session == null:
		return
	_session.auction_updated.connect(refresh_ui)
	_session.auction_result.connect(_on_auction_result)
	_session.auction_sold.connect(_on_auction_sold)
	_session.currency_changed.connect(func(_d: int, _g: int) -> void: refresh_ui())
	_session.bag_changed.connect(func(_c: int, _items: Array) -> void: refresh_ui())
	refresh_ui()

func refresh_ui() -> void:
	if panel == null:
		return
	_browse_box.visible = (_tab == "browse")
	_sell_box.visible = (_tab == "sell")
	_own_box.visible = (_tab == "mine")
	if _session == null:
		return
	var ah: Dictionary = _session.auction
	_header_lbl.text = Text.t("auction.header", {
		"dalant": str(int(_session.local_dalant)),
		"tax": str(int(ah.get("tax_rate", 5))),
	})
	_update_fee_preview()
	if _tab == "browse":
		_rebuild_browse()
	elif _tab == "sell":
		_rebuild_sell()
	else:
		_rebuild_own()

func _store_idx() -> int:
	return int(_store_input.text.strip_edges()) if _store_input.text.strip_edges().is_valid_int() else 0

func _div_idx() -> int:
	return int(_div_input.text.strip_edges()) if _div_input.text.strip_edges().is_valid_int() else 0

func _cls_idx() -> int:
	return int(_cls_input.text.strip_edges()) if _cls_input.text.strip_edges().is_valid_int() else 0

func _sell_price() -> int:
	var s: String = _sell_price_input.text.strip_edges()
	return int(s) if s.is_valid_int() else 0

func _update_fee_preview() -> void:
	if _sell_fee_lbl == null:
		return
	var p: int = maxi(0, _sell_price())
	var fee: int = int(p / 1000)
	_sell_fee_lbl.text = Text.t("auction.fee_preview", {"fee": str(fee)})

func _do_search(page: int) -> void:
	if _session == null:
		return
	_session.auction_search(_store_idx(), _div_idx(), _cls_idx(), 0, 0, 0, page, false)

func _rebuild_browse() -> void:
	for c: Node in _rows_box.get_children():
		c.queue_free()
	var search: Dictionary = _session.auction.get("search", {})
	var rows: Array = search.get("rows", [])
	var ver: int = int(search.get("ver", 0))
	var page: int = int(search.get("page", 0))
	var max_page: int = int(search.get("max_page", 0))
	_page_lbl.text = Text.t("auction.page_summary", {"page": str(page + 1), "max": str(maxi(1, max_page)), "ver": str(ver)})
	if rows.is_empty():
		Kit.label(_rows_box, Text.t("auction.empty_search"), &"RfMuted", true)
		return
	for entry: Variant in rows:
		if not (entry is Dictionary):
			continue
		var d: Dictionary = entry as Dictionary
		var reg: int = int(d.get("regist_serial", 0))
		var tcode: int = int(d.get("table_code", 0))
		var iidx: int = int(d.get("item_index", 0))
		var amt: int = maxi(1, int(d.get("amount", 1)))
		var price: int = int(d.get("price", 0))
		var owner: String = str(d.get("owner_name", ""))
		var row: HBoxContainer = Kit.row(_rows_box, 6)
		var lbl: Label = Kit.label(row, "%s x%d  |  %d Dalant (%s)" % [Items.name_of(tcode, iidx), amt, price, owner], &"RfNum")
		lbl.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		Kit.button(row, Text.t("auction.buy"), func() -> void:
			_session.auction_buy(
				_store_idx(),
				int(search.get("division", _div_idx())),
				int(search.get("class", _cls_idx())),
				[{"regist_serial": reg, "price": price}],
				ver
			)
		, &"RfSmall")

func _rebuild_sell() -> void:
	for c: Node in _sell_bag_box.get_children():
		c.queue_free()
	var bag: Array = _session.bag_items
	if bag.is_empty():
		Kit.label(_sell_bag_box, Text.t("store.bag_empty"), &"RfMuted", true)
		return
	for entry: Variant in bag:
		if not (entry is Dictionary):
			continue
		var d: Dictionary = entry as Dictionary
		var ser: int = int(d.get("serial", 0))
		var tcode: int = int(d.get("table_code", 0))
		var iidx: int = int(d.get("item_index", 0))
		var amt: int = maxi(1, int(d.get("amount", 1)))
		var row: HBoxContainer = Kit.row(_sell_bag_box, 6)
		var lbl: Label = Kit.label(row, "%s x%d" % [Items.name_of(tcode, iidx), amt], &"RfNum")
		lbl.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		Kit.button(row, Text.t("auction.list_btn"), func() -> void:
			var p: int = _sell_price()
			if p > 0:
				_session.auction_register(_store_idx(), ser, mini(amt, 255), p, false)
		, &"RfSmall")

func _rebuild_own() -> void:
	for c: Node in _own_active_box.get_children():
		c.queue_free()
	for c: Node in _own_expired_box.get_children():
		c.queue_free()
	var active: Array = _session.auction.get("own_active", [])
	if active.is_empty():
		Kit.label(_own_active_box, Text.t("auction.own.empty_active"), &"RfMuted", true)
	else:
		for entry: Variant in active:
			if not (entry is Dictionary):
				continue
			var d: Dictionary = entry as Dictionary
			var bag_ser: int = int(d.get("bag_serial", 0))
			var reg_ser: int = int(d.get("regist_serial", 0))
			var price: int = int(d.get("price", 0))
			var row: HBoxContainer = Kit.row(_own_active_box, 6)
			var lbl: Label = Kit.label(row, "#%d  |  %d Dalant" % [reg_ser, price], &"RfNum")
			lbl.size_flags_horizontal = Control.SIZE_EXPAND_FILL
			Kit.button(row, Text.t("auction.cancel_btn"), func() -> void:
				_session.auction_cancel(_store_idx(), bag_ser, reg_ser)
			, &"RfSmall")

	var expired: Array = _session.auction.get("own_expired", [])
	if expired.is_empty():
		Kit.label(_own_expired_box, Text.t("auction.own.empty_expired"), &"RfMuted", true)
	else:
		for entry: Variant in expired:
			if not (entry is Dictionary):
				continue
			var d: Dictionary = entry as Dictionary
			var bag_ser: int = int(d.get("bag_serial", 0))
			var reg_ser: int = int(d.get("regist_serial", 0))
			var price: int = int(d.get("price", 0))
			var row: HBoxContainer = Kit.row(_own_expired_box, 6)
			var lbl: Label = Kit.label(row, "#%d  |  %d Dalant" % [reg_ser, price], &"RfNum")
			lbl.size_flags_horizontal = Control.SIZE_EXPAND_FILL
			Kit.button(row, Text.t("auction.claim_btn"), func() -> void:
				_session.auction_claim_expired([{
					"bag_serial": bag_ser,
					"amount": 1,
					"table_code": 0,
					"item_index": 0,
					"price": price,
					"regist_serial": reg_ser,
				}])
			, &"RfSmall")

func _on_auction_result(op: String, code: int) -> void:
	if code == 0:
		_status_lbl.text = Text.t("auction.ok." + op)
		return
	if code == 52:
		_status_lbl.text = Text.t("auction.err.52")
		_do_search(0)
		return
	var key: String = "auction.err." + str(code)
	var msg: String = Text.t(key)
	_status_lbl.text = msg if msg != key else Text.t("auction.err.generic", {"code": str(code)})

func _on_auction_sold(info: Dictionary) -> void:
	var amount: int = int(info.get("added_dalant", info.get("total_sold", 0)))
	_status_lbl.text = Text.t("auction.sold_notice", {"dalant": str(amount)})
