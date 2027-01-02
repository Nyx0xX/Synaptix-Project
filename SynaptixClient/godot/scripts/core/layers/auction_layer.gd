extends "res://scripts/core/layers/trunk_layer.gd"
## Auction House / Unmanned Trader (`MSG_TYPE = 30`, `CONTRACT_ECONOMY_SHOP_BANK_AH.md` Section D).
## Strictly server-authoritative: money, listings, and bag items change only after server replies.

signal auction_updated()
signal auction_result(op: String, code: int)
signal auction_sold(info: Dictionary)

const AuctionStore: GDScript = preload("res://scripts/core/stores/auction_store.gd")
const MAX_AUCTION_PRICE: int = 2000000000

var auction: Dictionary = {}
var _auction: RefCounted = AuctionStore.new(auction)

func _setup_layer() -> void:
	super._setup_layer()
	_auction.auction_updated.connect(func() -> void: auction_updated.emit())
	_auction.auction_result.connect(func(op: String, code: int) -> void: auction_result.emit(op, code))
	_auction.auction_sold.connect(func(info: Dictionary) -> void: auction_sold.emit(info))

func _apply_event(ev: Dictionary) -> bool:
	if ev.has("System") and str(ev["System"].get("name", "")) == "auction":
		var money: Array = _auction.apply(ev["System"].get("data", null))
		if money.size() == 1:
			_set_money(int(money[0]), int(self.get("local_gold")))
		return true
	return super._apply_event(ev)

func _left_world() -> void:
	super._left_world()
	_auction.reset()

func _send_auction(request: Dictionary) -> bool:
	return is_in_world() and system_request("auction", request)

func ask_auction_tax_rate() -> bool:
	return _send_auction({"op": "tax_rate"})

func auction_search(
	store_index: int,
	division: int,
	item_class: int,
	sub_class: int = 0,
	sort_type: int = 0,
	ver: int = 0,
	page: int = 0,
	use_npc_link: bool = false
) -> bool:
	return _send_auction({
		"op": "search",
		"store_index": store_index,
		"division": division,
		"class": item_class,
		"sub_class": sub_class,
		"sort_type": sort_type,
		"ver": ver,
		"page": page,
		"use_npc_link": use_npc_link,
	})

func auction_register(
	store_index: int,
	bag_serial: int,
	amount: int,
	price: int,
	use_npc_link: bool = false
) -> bool:
	if amount <= 0 or amount > 255 or price <= 0 or price > MAX_AUCTION_PRICE:
		return false
	return _send_auction({
		"op": "register",
		"store_index": store_index,
		"bag_serial": bag_serial,
		"amount": amount,
		"price": price,
		"use_npc_link": use_npc_link,
	})

func auction_adjust_price(store_index: int, bag_serial: int, regist_serial: int, new_price: int) -> bool:
	if new_price <= 0 or new_price > MAX_AUCTION_PRICE:
		return false
	return _send_auction({
		"op": "adjust_price",
		"store_index": store_index,
		"bag_serial": bag_serial,
		"regist_serial": regist_serial,
		"new_price": new_price,
	})

func auction_cancel(store_index: int, bag_serial: int, regist_serial: int) -> bool:
	return _send_auction({
		"op": "cancel",
		"store_index": store_index,
		"bag_serial": bag_serial,
		"regist_serial": regist_serial,
	})

func auction_buy(
	store_index: int,
	division: int,
	item_class: int,
	items: Array,
	ver: int = -1,
	sub_class: int = 0,
	use_npc_link: bool = false
) -> bool:
	if items.is_empty() or items.size() > 10:
		return false
	var use_ver: int = ver if ver >= 0 else int((auction.get("search", {}) as Dictionary).get("ver", 0))
	var payload_items: Array = []
	for entry: Variant in items:
		if not (entry is Dictionary):
			return false
		var d: Dictionary = entry as Dictionary
		payload_items.append({
			"regist_serial": int(d.get("regist_serial", 0)),
			"price": int(d.get("price", 0)),
		})
	return _send_auction({
		"op": "buy",
		"store_index": store_index,
		"division": division,
		"class": item_class,
		"sub_class": sub_class,
		"ver": use_ver,
		"use_npc_link": use_npc_link,
		"items": payload_items,
	})

func auction_claim_expired(items: Array) -> bool:
	if items.is_empty() or items.size() > 10:
		return false
	var payload_items: Array = []
	for entry: Variant in items:
		if not (entry is Dictionary):
			return false
		var d: Dictionary = entry as Dictionary
		payload_items.append({
			"bag_serial": int(d.get("bag_serial", 0)),
			"amount": maxi(1, int(d.get("amount", 1))),
			"table_code": int(d.get("table_code", 0)),
			"item_index": int(d.get("item_index", 0)),
			"price": int(d.get("price", 0)),
			"regist_serial": int(d.get("regist_serial", 0)),
		})
	return _send_auction({
		"op": "claim_expired",
		"items": payload_items,
	})

## 0.1% registration / reprice fee (`price / 1000`).
static func preview_auction_fee(price: int) -> int:
	return maxi(0, int(price / 1000))
