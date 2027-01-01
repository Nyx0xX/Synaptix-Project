extends "res://scripts/core/layers/friends_layer.gd"
## Direct trade (contract Addition 7).

signal trade_requested(info: Dictionary)
signal trade_updated()
signal trade_closed(done: bool, code: int)
signal trade_refused(op: String, code: int)

const TradeStore = preload("res://scripts/core/stores/trade_store.gd")

var trade: Dictionary = {}
var _trade: TradeStore = TradeStore.new(trade, func(serial: int) -> String: return _player_name(serial))

func _setup_layer() -> void:
	super._setup_layer()
	_trade.updated.connect(func() -> void: trade_updated.emit())
	_trade.requested.connect(func(i: Dictionary) -> void: trade_requested.emit(i))
	_trade.closed.connect(func(done: bool, code: int) -> void: trade_closed.emit(done, code))
	_trade.refused.connect(func(op: String, code: int) -> void: trade_refused.emit(op, code))

func _apply_event(ev: Dictionary) -> bool:
	if ev.has("System") and str(ev["System"].get("name", "")) == "trade":
		var money: Array = _trade.apply(ev["System"].get("data", null))
		if money.size() == 2:
			_set_money(money[0], money[1])
		return true
	return super._apply_event(ev)

func _left_world() -> void:
	super._left_world()
	_trade.reset()

func _send_trade(request: Dictionary) -> bool:
	return is_in_world() and system_request("trade", request)

## The server checks: same race and map, at most 100 units apart.
func ask_trade(net_index: int) -> bool:
	return _send_trade({"op": "ask", "net_index": net_index})

## 0: the newest open request. The server has no "no": a declined request is only forgotten.
func answer_trade(accept: bool, serial: int = 0) -> void:
	var r: Dictionary = _trade.take(serial)
	if accept and not r.is_empty():
		_send_trade({"op": "answer", "asker_index": r["net_index"], "asker_serial": r["serial"]})

## `bag_serial` of the bag or the force box, `place` 0 to 14.
func trade_put(bag_serial: int, amount: int, place: int) -> bool:
	return not trade.is_empty() and _send_trade({"op": "put", "place": place, "bag_serial": bag_serial, "amount": clampi(amount, 1, 255)})

func trade_take(place: int) -> bool:
	return not trade.is_empty() and _send_trade({"op": "take", "place": place})

## The whole offer of one unit (0 Dalant, 1 gold), not an addition.
func trade_money(unit: int, amount: int) -> bool:
	return not trade.is_empty() and amount >= 0 and _send_trade({"op": "money", "unit": unit, "amount": amount})

func trade_lock() -> bool:
	return not trade.is_empty() and not trade["own_locked"] and _send_trade({"op": "lock"})

## Only after both have locked.
func trade_ok() -> bool:
	return not trade.is_empty() and trade["own_locked"] and trade["other_locked"] and _send_trade({"op": "ok"})

func trade_cancel() -> bool:
	return not trade.is_empty() and _send_trade({"op": "cancel"})
