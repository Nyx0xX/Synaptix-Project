extends RefCounted
## Bank / Account Trunk state (`MSG_TYPE = 34`). Codes and values only; zero player sentences.

signal bank_updated()
signal bank_result(op: String, code: int)
signal bank_hint_index(code: int, index: int)
signal bank_password_recovered(code: int, password: String)

## `-1` unknown, `0` free to create, `1` paid (100,000 Dalant), `2` already exists.
var bank_state: int = -1
## Shared with the session layer: `{open, dalant, gold, main_packs, ext_packs, items}`.
var bank: Dictionary

func _init(shared_bank: Dictionary) -> void:
	bank = shared_bank
	_init_bank_dict()

func _init_bank_dict() -> void:
	bank["open"] = false
	bank["dalant"] = 0.0
	bank["gold"] = 0.0
	bank["main_packs"] = 0
	bank["ext_packs"] = 0
	bank["items"] = []

func reset() -> void:
	bank_state = -1
	_init_bank_dict()
	bank_updated.emit()

func close_view() -> void:
	if not bool(bank.get("open", false)):
		return
	_init_bank_dict()
	bank_updated.emit()

## Applies one server `TrunkEvent` (`{"<Kind>": {...}}`).
## Returns `[]` (no char money change), `[dalant]` (Dalant-only change), or `[dalant, gold]`.
func apply(event: Variant) -> Array:
	if not (event is Dictionary) or (event as Dictionary).is_empty():
		return []
	var ev: Dictionary = event as Dictionary
	var kind: String = str(ev.keys()[0])
	var d: Dictionary = ev[kind]
	match kind:
		"CostState":
			bank_state = int(d.get("state", -1))
			bank_updated.emit()
		"EstablishResult":
			var ret: int = int(d.get("ret", -1))
			if ret == 0:
				bank_state = 2
			bank_updated.emit()
			bank_result.emit("establish", ret)
			if ret == 0:
				return [int(d.get("left_dalant", 0))]
		"Downloaded":
			var ret: int = int(d.get("ret", -1))
			if ret == 0:
				bank_state = 2
				bank["open"] = true
				bank["dalant"] = float(d.get("dalant", 0.0))
				bank["gold"] = float(d.get("gold", 0.0))
				bank["main_packs"] = int(d.get("main_packs", 0))
				bank["ext_packs"] = int(d.get("ext_packs", 0))
				bank["items"] = _copy_items(d.get("items", []))
			bank_updated.emit()
			bank_result.emit("open", ret)
		"Items":
			bank["items"] = _copy_items(d.get("items", []))
			bank_updated.emit()
		"ChangePasswordResult":
			bank_result.emit("change_password", int(d.get("ret", -1)))
		"ExtendResult":
			var ret: int = int(d.get("ret", -1))
			if ret == 0:
				bank["main_packs"] = int(d.get("main_packs", int(bank.get("main_packs", 0))))
				bank_updated.emit()
			bank_result.emit("extend", ret)
			if ret == 0:
				return [int(d.get("left_dalant", 0))]
		"PotionExtendResult":
			var ret: int = int(d.get("ret", -1))
			if ret == 0:
				bank["ext_packs"] = int(d.get("ext_pack_num", int(bank.get("ext_packs", 0))))
				var added_main: int = int(d.get("added_main_pack_num", 0))
				if added_main > 0:
					bank["main_packs"] = mini(5, int(bank.get("main_packs", 0)) + added_main)
				bank_updated.emit()
			bank_result.emit("potion_extend", ret)
		"IoResult":
			var case_id: int = int(d.get("case", 0))
			var ret: int = int(d.get("ret", -1))
			var op: String = "move"
			if case_id == 1:
				op = "swap"
			elif case_id == 2:
				op = "merge"
			bank_result.emit(op, ret)
			if ret == 0:
				return [int(d.get("left_dalant", 0))]
		"DivideResult":
			bank_result.emit("divide", int(d.get("err", -1)))
		"MoneyResult":
			var ret: int = int(d.get("ret", -1))
			if ret == 0:
				bank["dalant"] = float(d.get("trunk_dalant", float(bank.get("dalant", 0.0))))
				bank["gold"] = float(d.get("trunk_gold", float(bank.get("gold", 0.0))))
				bank_updated.emit()
			bank_result.emit("money", ret)
			if ret == 0:
				return [int(d.get("char_dalant", 0)), int(d.get("char_gold", 0))]
		"HintIndexResult":
			bank_hint_index.emit(int(d.get("ret", -1)), int(d.get("hint_index", 0)))
		"HintAnswerResult":
			bank_password_recovered.emit(int(d.get("ret", -1)), str(d.get("password", "")))
	return []

func _copy_items(raw: Variant) -> Array:
	var out: Array = []
	if not (raw is Array):
		return out
	for entry: Variant in raw as Array:
		if entry is Dictionary:
			var d: Dictionary = entry as Dictionary
			out.append({
				"storage": int(d.get("storage", 5)),
				"place": int(d.get("place", 0)),
				"client_index": int(d.get("client_index", 0)),
				"serial": int(d.get("serial", 0)),
				"table_code": int(d.get("table_code", 0)),
				"item_index": int(d.get("item_index", 0)),
				"amount": int(d.get("amount", 0)),
				"upgrade": int(d.get("upgrade", 0)),
				"race": int(d.get("race", 255)),
				"cs_method": int(d.get("cs_method", 0)),
				"expire_t": int(d.get("expire_t", 0)),
			})
	return out
