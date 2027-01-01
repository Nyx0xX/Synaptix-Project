extends RefCounted
## The open trade window (contract Addition 7), filled from the Rust snapshot. Codes and values only.

signal updated
signal requested(info: Dictionary)
signal closed(done: bool, code: int)
signal refused(op: String, code: int)

## The session's dictionary: empty without a window.
var trade: Dictionary
## Open requests by the asker's serial, the newest last.
var requests: Dictionary = {}
## Serial -> name, given by the session.
var _name_of: Callable

func _init(shared: Dictionary, name_of: Callable) -> void:
	trade = shared
	_name_of = name_of

func reset() -> void:
	requests.clear()
	if trade.is_empty():
		return
	trade.clear()
	updated.emit()

## Takes an open request out: by serial, or the newest for serial 0.
func take(serial: int) -> Dictionary:
	if serial == 0:
		if requests.is_empty():
			return {}
		serial = requests.keys()[-1]
	var found: Dictionary = requests.get(serial, {})
	requests.erase(serial)
	return found

## `own` entries also say which bag (or force box) item they are.
static func _entries(raw: Array, own: bool) -> Array:
	var out: Array = []
	for o: Dictionary in raw:
		out.append({"place": int(o["place"]), "table_code": int(o["table_code"]), "item_index": int(o["item_index"]),
			"amount": int(o["amount"]), "upgrade": int(o["upgrade"])})
		if own:
			out[-1]["bag_serial"] = int(o["serial"])
	return out

static func _money(pair: Array) -> Dictionary:
	return {"dalant": int(pair[0]), "gold": int(pair[1])}

## One server message: `{"<Kind>": {...}}`. Returns the money `[Dalant, gold]` of a done trade, else empty.
func apply(event: Variant) -> Array:
	if not event is Dictionary or (event as Dictionary).is_empty():
		return []
	var kind: String = str((event as Dictionary).keys()[0])
	var d: Dictionary = event[kind]
	match kind:
		"Asked":
			var serial: int = int(d["serial"])
			var info: Dictionary = {"serial": serial, "name": str(_name_of.call(serial)), "net_index": int(d["asker_index"])}
			requests.erase(serial)
			requests[serial] = info
			requested.emit(info)
		"Window":
			var w: Dictionary = d["window"]
			trade.merge({"peer_serial": int(w["peer_serial"]), "peer_name": str(_name_of.call(int(w["peer_serial"]))),
				"own": _entries(w["own"], true), "other": _entries(w["other"], false),
				"own_money": _money(w["own_money"]), "other_money": _money(w["other_money"]),
				"own_locked": bool(w["own_locked"]), "other_locked": bool(w["other_locked"]),
				"own_ok": bool(w["own_ok"]), "other_ok": bool(w["other_ok"])}, true)
			updated.emit()
		"Closed":
			trade.clear()
			requests.clear()
			updated.emit()
			closed.emit(bool(d["done"]), int(d["code"]))
			var money: Array = d.get("money", [])
			return [int(money[0]), int(money[1])] if money.size() == 2 else []
		"Refused":
			refused.emit(str(d["op"]), int(d["code"]))
	return []
