extends RefCounted
## NPC Shop & Currency Exchange state (`MSG_TYPE = 12`). Codes and values only; zero player sentences.

signal shop_updated()
signal economy_updated()
signal shop_result(op: String, code: int)

## Shared with the session layer: empty when no shop is open.
var shop: Dictionary
var economy: Dictionary
var store_list: Array
var pvp_cash: float = 0.0
var act_points: Array[int] = [0, 0, 0]

func _init(shared_shop: Dictionary, shared_economy: Dictionary, shared_list: Array) -> void:
	shop = shared_shop
	economy = shared_economy
	store_list = shared_list

func reset() -> void:
	shop.clear()
	economy.clear()
	store_list.clear()
	pvp_cash = 0.0
	act_points = [0, 0, 0]
	shop_updated.emit()
	economy_updated.emit()

func set_open_store(store_index: int) -> void:
	var pos: Array = [0.0, 0.0, 0.0]
	for entry: Variant in store_list:
		if entry is Dictionary and int((entry as Dictionary).get("store_index", -1)) == store_index:
			pos = (entry as Dictionary).get("pos", pos)
			break
	shop["store_index"] = store_index
	shop["pos"] = pos
	if not shop.has("limited") or not (shop["limited"] is Dictionary):
		shop["limited"] = {}
	shop_updated.emit()

func close_store() -> void:
	if shop.is_empty():
		return
	shop.clear()
	shop_updated.emit()

## Applies one server `StoreEvent` (`{"<Kind>": {...}}`).
## Returns `[dalant, gold]` when the server sent an authoritative money balance, else empty.
func apply(event: Variant) -> Array:
	if not (event is Dictionary) or (event as Dictionary).is_empty():
		return []
	var ev: Dictionary = event as Dictionary
	var kind: String = str(ev.keys()[0])
	var d: Dictionary = ev[kind]
	match kind:
		"Stores":
			store_list.clear()
			var raw: Array = d.get("stores", [])
			for s: Variant in raw:
				if s is Dictionary:
					var sd: Dictionary = s as Dictionary
					store_list.append({
						"store_index": int(sd.get("store_index", 0)),
						"pos": sd.get("pos", [0.0, 0.0, 0.0]),
					})
			shop_updated.emit()
		"Limits":
			var sid: int = int(d.get("store_index", -1))
			var lim: Dictionary = {}
			var raw_items: Array = d.get("items", [])
			for li: Variant in raw_items:
				if li is Dictionary:
					var ld: Dictionary = li as Dictionary
					lim[int(ld.get("limit_index", 0))] = int(ld.get("left", 0))
			if not shop.is_empty() and int(shop.get("store_index", -1)) == sid:
				shop["limited"] = lim
			elif shop.is_empty():
				shop["store_index"] = sid
				shop["limited"] = lim
			shop_updated.emit()
		"EconomyRate":
			economy["start"] = bool(d.get("start", false))
			economy["exchange_rate"] = float(d.get("exchange_rate", 2000.0))
			economy["tax_rate"] = float(d.get("tax_rate", 0.10))
			economy["mgr_value"] = int(d.get("mgr_value", 0))
			economy["guides"] = d.get("guides", [0, 0, 0])
			economy["ore_sell_rate"] = float(d.get("ore_sell_rate", 1.0))
			economy_updated.emit()
		"EconomyHistory":
			economy["history"] = d.get("guides", [])
			economy_updated.emit()
		"BuyResult":
			var ok: bool = bool(d.get("ok", false))
			var err: int = int(d.get("err", 0))
			pvp_cash = float(d.get("pvp_cash", pvp_cash))
			var ap: Array = d.get("act_points", [])
			if ap.size() == 3:
				act_points = [int(ap[0]), int(ap[1]), int(ap[2])]
			shop["last_discount_rate"] = int(d.get("discount_rate", 0))
			shop_updated.emit()
			shop_result.emit("buy", 0 if ok else err)
			return [int(d.get("dalant", 0)), int(d.get("gold", 0))]
		"SellResult":
			var ok: bool = bool(d.get("ok", false))
			var err: int = int(d.get("err", 0))
			shop["last_profit_dalant"] = int(d.get("profit_dalant", 0))
			shop["last_profit_gold"] = int(d.get("profit_gold", 0))
			shop["last_discount_rate"] = int(d.get("discount_rate", 0))
			shop_updated.emit()
			shop_result.emit("sell", 0 if ok else err)
			return [int(d.get("dalant", 0)), int(d.get("gold", 0))]
		"ExchangeResult":
			var err: int = int(d.get("err", 0))
			shop_result.emit("exchange", err)
			return [int(d.get("dalant", 0)), int(d.get("gold", 0))]
	return []
