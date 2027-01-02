extends "res://scripts/core/layers/skills_layer.gd"
## NPC Shop & Currency Exchange (`MSG_TYPE = 12`, `CONTRACT_ECONOMY_SHOP_BANK_AH.md` Section A).
## Strictly server-authoritative: money and inventory change only after server replies.

signal shop_updated()
signal economy_updated()
signal shop_result(op: String, code: int)

const StoreStore: GDScript = preload("res://scripts/core/stores/store_store.gd")
const STORE_REPAIR_SUPPORTED: bool = false

var shop: Dictionary = {}
var economy: Dictionary = {}
var store_list: Array = []
var _store: RefCounted = StoreStore.new(shop, economy, store_list)

func _setup_layer() -> void:
	super._setup_layer()
	_store.shop_updated.connect(func() -> void: shop_updated.emit())
	_store.economy_updated.connect(func() -> void: economy_updated.emit())
	_store.shop_result.connect(func(op: String, code: int) -> void: shop_result.emit(op, code))

func _apply_event(ev: Dictionary) -> bool:
	if ev.has("System") and str(ev["System"].get("name", "")) == "store":
		var money: Array = _store.apply(ev["System"].get("data", null))
		if money.size() == 2:
			_set_money(int(money[0]), int(money[1]))
		return true
	return super._apply_event(ev)

func _left_world() -> void:
	super._left_world()
	_store.reset()

func _send_store(request: Dictionary) -> bool:
	return is_in_world() and system_request("store", request)

func request_store_list() -> bool:
	return _send_store({"op": "list_stores"})

func open_shop(store_index: int) -> bool:
	if store_index < 0:
		return false
	_store.set_open_store(store_index)
	return _send_store({"op": "query_limits", "store_index": store_index})

func close_shop() -> void:
	_store.close_store()

func shop_buy(items: Array, use_npc_link: bool = false, store_index: int = -1) -> bool:
	var sid: int = store_index if store_index >= 0 else int(shop.get("store_index", -1))
	if sid < 0 or items.is_empty():
		return false
	var payload_items: Array = []
	for entry: Variant in items:
		if not (entry is Dictionary):
			return false
		var d: Dictionary = entry as Dictionary
		var amt: int = int(d.get("amount", 1))
		if amt <= 0 or amt > 255:
			return false
		payload_items.append({
			"storage": int(d.get("storage", 0)),
			"good_serial": int(d.get("good_serial", 0)),
			"amount": amt,
			"table_code": int(d.get("table_code", 0)),
			"item_index": int(d.get("item_index", 0)),
		})
	return _send_store({
		"op": "buy",
		"store_index": sid,
		"use_npc_link": use_npc_link,
		"items": payload_items,
	})

func shop_sell(items: Array, use_npc_link: bool = false, store_index: int = -1) -> bool:
	var sid: int = store_index if store_index >= 0 else int(shop.get("store_index", -1))
	if sid < 0 or items.is_empty():
		return false
	var payload_items: Array = []
	for entry: Variant in items:
		if not (entry is Dictionary):
			return false
		var d: Dictionary = entry as Dictionary
		var amt: int = int(d.get("amount", 1))
		if amt <= 0 or amt > 255:
			return false
		payload_items.append({
			"storage": int(d.get("storage", 0)),
			"serial": int(d.get("serial", 0)),
			"amount": amt,
		})
	return _send_store({
		"op": "sell",
		"store_index": sid,
		"use_npc_link": use_npc_link,
		"items": payload_items,
	})

func exchange_currency(to_gold: bool, amount: int) -> bool:
	var prev: Dictionary = preview_currency_exchange(to_gold, amount)
	if prev.is_empty():
		return false
	return _send_store({"op": "exchange", "to_gold": to_gold, "amount": amount})

## Exact client preview matching `store_and_trunk.rs:479-541` (`10%` fee, clamped rate `1000..=3000`).
## Returns empty Dictionary when `amount == 0` or (Dalant -> Gold) `amount < rate`.
func preview_currency_exchange(to_gold: bool, amount: int) -> Dictionary:
	if amount <= 0:
		return {}
	var raw_rate: float = float(economy.get("exchange_rate", 2000.0))
	var rate: int = int(clampf(raw_rate, 1000.0, 3000.0))
	if rate <= 0:
		return {}
	if to_gold:
		if amount < rate:
			return {}
		var price: int = amount - (amount % rate)
		var gold_out: int = int(price / rate)
		var fee: int = int(floor(float(price) * 0.10))
		return {"rate": rate, "cost": price + fee, "receive": gold_out, "fee": fee}
	var gross: int = rate * amount
	var fee_g: int = int(floor(float(gross) * 0.10))
	return {"rate": rate, "cost": amount, "receive": maxi(0, gross - fee_g), "fee": fee_g}

## Fail-closed `money_type` localization key (`0..=6`). Empty string on unknown values.
static func money_type_key(money_type: int) -> String:
	match money_type:
		0:
			return "store.money.dalant"
		1:
			return "store.money.gold"
		2, 3:
			return "store.money.pvp"
		4:
			return "store.money.processing"
		5:
			return "store.money.kill"
		6:
			return "store.money.gold_point"
		_:
			return ""

func store_pvp_cash() -> float:
	return float(_store.pvp_cash)

func store_action_points() -> Array[int]:
	return _store.act_points
