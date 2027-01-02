extends RefCounted
## Auction House / Unmanned Trader state (`MSG_TYPE = 30`). Codes and values only; zero player sentences.

signal auction_updated()
signal auction_result(op: String, code: int)
signal auction_sold(info: Dictionary)

## Shared with session layer: `{tax_rate, guild_name, search, own_active, own_expired, offline_sales, fixed_tax}`.
var auction: Dictionary

func _init(shared_auction: Dictionary) -> void:
	auction = shared_auction
	_init_dict()

func _init_dict() -> void:
	auction["tax_rate"] = 5
	auction["guild_name"] = ""
	auction["fixed_tax"] = false
	auction["search"] = {
		"ret": -1,
		"division": 0,
		"class": 0,
		"sub_class": 0,
		"sort_type": 0,
		"ver": 0,
		"page": 0,
		"max_page": 0,
		"rows": [],
	}
	auction["own_active"] = []
	auction["own_expired"] = []
	auction["offline_sales"] = []

func reset() -> void:
	_init_dict()
	auction_updated.emit()

## Applies one server `AuctionEvent` (`{"<Kind>": {...}}`).
## Returns `[dalant]` when the server sent an authoritative Dalant balance, else `[]`.
func apply(event: Variant) -> Array:
	if not (event is Dictionary) or (event as Dictionary).is_empty():
		return []
	var ev: Dictionary = event as Dictionary
	var kind: String = str(ev.keys()[0])
	var d: Dictionary = ev[kind]
	match kind:
		"TaxRate":
			auction["tax_rate"] = int(d.get("tax_rate", 5))
			auction["guild_name"] = str(d.get("guild_name", ""))
			auction_updated.emit()
		"SearchPage":
			var ret: int = int(d.get("ret", -1))
			var search: Dictionary = auction["search"]
			search["ret"] = ret
			search["division"] = int(d.get("division", 0))
			search["class"] = int(d.get("class", 0))
			search["sub_class"] = int(d.get("sub_class", 0))
			search["sort_type"] = int(d.get("sort_type", 0))
			if ret == 0:
				search["ver"] = int(d.get("ver", 0))
				search["page"] = int(d.get("page", 0))
				search["max_page"] = int(d.get("max_page", 0))
				search["rows"] = _copy_rows(d.get("rows", []))
			elif ret == 62:
				search["rows"] = []
				search["max_page"] = 0
			auction_updated.emit()
			auction_result.emit("search", ret)
		"OwnListings":
			auction["own_active"] = _copy_own(d.get("active", []))
			auction_updated.emit()
		"RegisterResult":
			var ok: bool = bool(d.get("ok", false))
			var ret: int = int(d.get("ret", -1))
			if ok:
				var sepa: int = int(d.get("sepa_serial", 65535))
				var listed_serial: int = sepa if sepa != 65535 else int(d.get("bag_serial", 0))
				var active: Array = auction["own_active"]
				active.append({
					"waiting_register": false,
					"bag_serial": listed_serial,
					"regist_serial": int(d.get("regist_serial", 0)),
					"price": int(d.get("price", 0)),
					"left_sec": 72 * 3600,
					"list_index": int(d.get("list_index", 0)),
				})
				auction_updated.emit()
				auction_result.emit("register", 0)
				return [int(d.get("dalant", 0))]
			auction_result.emit("register", ret)
		"AdjustPriceResult":
			var ret: int = int(d.get("ret", -1))
			if ret == 0:
				var reg_ser: int = int(d.get("regist_serial", 0))
				var new_price: int = int(d.get("new_price", 0))
				for entry: Variant in auction["own_active"]:
					if entry is Dictionary and int((entry as Dictionary).get("regist_serial", -1)) == reg_ser:
						(entry as Dictionary)["price"] = new_price
				auction_updated.emit()
				auction_result.emit("adjust_price", 0)
				return [int(d.get("dalant", 0))]
			auction_result.emit("adjust_price", ret)
		"CancelResult":
			var ret: int = int(d.get("ret", -1))
			if ret == 0:
				var reg_ser: int = int(d.get("regist_serial", 0))
				auction["own_active"] = _remove_by_regist(auction["own_active"], reg_ser)
				auction_updated.emit()
			auction_result.emit("cancel", ret)
		"BuyResult":
			var ret: int = int(d.get("ret", -1))
			var entries: Array = d.get("entries", [])
			var emit_code: int = ret
			if ret == 255 and not entries.is_empty():
				var ok_count: int = 0
				var first_err: int = 0
				for entry: Variant in entries:
					if entry is Dictionary:
						var er: int = int((entry as Dictionary).get("ret", 0))
						if er == 0:
							ok_count += 1
						elif first_err == 0:
							first_err = er
				if ok_count == 0 and first_err != 0:
					emit_code = first_err
			auction_updated.emit()
			auction_result.emit("buy", emit_code)
			if ret == 0 or ret == 255:
				return [int(d.get("dalant", 0))]
		"ClaimResult":
			var entries: Array = d.get("entries", [])
			var any_err: int = 0
			for entry: Variant in entries:
				if entry is Dictionary:
					var ed: Dictionary = entry as Dictionary
					var eret: int = int(ed.get("ret", 0))
					if eret == 0:
						var reg_ser: int = int(ed.get("regist_serial", 0))
						auction["own_expired"] = _remove_by_regist(auction["own_expired"], reg_ser)
					elif any_err == 0:
						any_err = eret
			auction_updated.emit()
			auction_result.emit("claim", any_err)
			return [int(d.get("dalant", 0))]
		"SoldOnline":
			var bag_ser: int = int(d.get("bag_serial", -1))
			var kept: Array = []
			for entry: Variant in auction["own_active"]:
				if entry is Dictionary and int((entry as Dictionary).get("bag_serial", -2)) != bag_ser:
					kept.append(entry)
			auction["own_active"] = kept
			auction_updated.emit()
			auction_sold.emit({
				"online": true,
				"bag_serial": bag_ser,
				"added_dalant": int(d.get("added_dalant", 0)),
				"tax_dalant": int(d.get("tax_dalant", 0)),
				"total_dalant": int(d.get("total_dalant", 0)),
			})
			return [int(d.get("total_dalant", 0))]
		"SoldOffline":
			var raw_entries: Array = d.get("entries", [])
			auction["offline_sales"] = raw_entries.duplicate(true)
			var total_sold: int = int(d.get("total_sold", 0))
			if total_sold > 0 or not raw_entries.is_empty():
				auction_sold.emit({
					"online": false,
					"total_sold": total_sold,
					"total_tax": int(d.get("total_tax", 0)),
					"dalant": int(d.get("dalant", 0)),
					"entries": raw_entries.duplicate(true),
				})
				auction_updated.emit()
				return [int(d.get("dalant", 0))]
		"ExpiredOnline":
			var reg_ser: int = int(d.get("regist_serial", 0))
			auction["own_active"] = _remove_by_regist(auction["own_active"], reg_ser)
			var exp_list: Array = auction["own_expired"]
			exp_list.append({
				"bag_serial": int(d.get("bag_serial", 0)),
				"regist_serial": reg_ser,
				"price": int(d.get("price", 0)),
			})
			auction_updated.emit()
		"ExpiredOffline":
			var raw_exp: Array = d.get("entries", [])
			var exp_list: Array = auction["own_expired"]
			for entry: Variant in raw_exp:
				if entry is Dictionary:
					var ed: Dictionary = entry as Dictionary
					exp_list.append({
						"bag_serial": int(ed.get("bag_serial", 0)),
						"regist_serial": int(ed.get("regist_serial", 0)),
						"price": int(ed.get("price", 0)),
					})
			auction_updated.emit()
		"FixedTaxNotice":
			auction["fixed_tax"] = bool(d.get("enabled", false))
	return []

func _remove_by_regist(list: Array, regist_serial: int) -> Array:
	var out: Array = []
	for entry: Variant in list:
		if entry is Dictionary and int((entry as Dictionary).get("regist_serial", -1)) != regist_serial:
			out.append(entry)
	return out

func _copy_rows(raw: Variant) -> Array:
	var out: Array = []
	if not (raw is Array):
		return out
	for entry: Variant in raw as Array:
		if entry is Dictionary:
			var d: Dictionary = entry as Dictionary
			out.append({
				"regist_serial": int(d.get("regist_serial", 0)),
				"table_code": int(d.get("table_code", 0)),
				"item_index": int(d.get("item_index", 0)),
				"amount": int(d.get("amount", 0)),
				"upgrade": int(d.get("upgrade", 0)),
				"price": int(d.get("price", 0)),
				"owner_serial": int(d.get("owner_serial", 0)),
				"owner_name": str(d.get("owner_name", "")),
				"left_sec": int(d.get("left_sec", 0)),
			})
	return out

func _copy_own(raw: Variant) -> Array:
	var out: Array = []
	if not (raw is Array):
		return out
	for entry: Variant in raw as Array:
		if entry is Dictionary:
			var d: Dictionary = entry as Dictionary
			out.append({
				"waiting_register": bool(d.get("waiting_register", false)),
				"bag_serial": int(d.get("bag_serial", 0)),
				"regist_serial": int(d.get("regist_serial", 0)),
				"price": int(d.get("price", 0)),
				"left_sec": int(d.get("left_sec", 0)),
				"list_index": int(d.get("list_index", 0)),
			})
	return out
