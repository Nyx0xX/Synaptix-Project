extends "res://scripts/core/layers/store_layer.gd"
## Bank / Account Trunk (`MSG_TYPE = 34`, `CONTRACT_ECONOMY_SHOP_BANK_AH.md` Section C).
## Strictly server-authoritative: money and items change only after server replies.
## Passwords and hint answers are never logged.

signal bank_updated()
signal bank_result(op: String, code: int)
signal bank_hint_index(code: int, index: int)
signal bank_password_recovered(code: int, password: String)

const TrunkStore: GDScript = preload("res://scripts/core/stores/trunk_store.gd")
const STORAGE_TRUNK: int = 5
const STORAGE_EXT_TRUNK: int = 7

var bank: Dictionary = {}
var _trunk: RefCounted = TrunkStore.new(bank)

func _setup_layer() -> void:
	super._setup_layer()
	_trunk.bank_updated.connect(func() -> void: bank_updated.emit())
	_trunk.bank_result.connect(func(op: String, code: int) -> void: bank_result.emit(op, code))
	_trunk.bank_hint_index.connect(func(code: int, index: int) -> void: bank_hint_index.emit(code, index))
	_trunk.bank_password_recovered.connect(func(code: int, password: String) -> void: bank_password_recovered.emit(code, password))

func _apply_event(ev: Dictionary) -> bool:
	if ev.has("System") and str(ev["System"].get("name", "")) == "trunk":
		var money: Array = _trunk.apply(ev["System"].get("data", null))
		if money.size() == 2:
			_set_money(int(money[0]), int(money[1]))
		elif money.size() == 1:
			_set_money(int(money[0]), int(self.get("local_gold")))
		return true
	return super._apply_event(ev)

func _left_world() -> void:
	super._left_world()
	_trunk.reset()

func _send_trunk(request: Dictionary) -> bool:
	return is_in_world() and system_request("trunk", request)

func bank_state() -> int:
	return int(_trunk.bank_state)

func ask_bank_state() -> bool:
	return _send_trunk({"op": "query_cost"})

func create_bank(password: String, hint_index: int, hint_answer: String) -> bool:
	return _send_trunk({
		"op": "establish",
		"password": password,
		"hint_index": hint_index,
		"hint_answer": hint_answer,
	})

func open_bank(password: String) -> bool:
	return _send_trunk({"op": "open", "password": password})

func close_bank() -> void:
	_trunk.close_view()

func bank_move(src_storage: int, dst_storage: int, serial: int, dst_slot: int) -> bool:
	return _send_trunk({
		"op": "move",
		"src_storage": src_storage,
		"dst_storage": dst_storage,
		"serial": serial,
		"dst_slot": dst_slot,
	})

func bank_swap(src_storage: int, dst_storage: int, src_serial: int, dst_serial: int) -> bool:
	return _send_trunk({
		"op": "swap",
		"src_storage": src_storage,
		"dst_storage": dst_storage,
		"src_serial": src_serial,
		"dst_serial": dst_serial,
	})

func bank_merge(src_storage: int, dst_storage: int, src_serial: int, dst_serial: int, amount: int) -> bool:
	if amount <= 0 or amount > 98:
		return false
	return _send_trunk({
		"op": "merge",
		"src_storage": src_storage,
		"dst_storage": dst_storage,
		"src_serial": src_serial,
		"dst_serial": dst_serial,
		"amount": amount,
	})

func bank_divide(potion: bool, storage: int, src_serial: int, dst_serial: int, amount: int) -> bool:
	if amount <= 0 or amount > 98:
		return false
	return _send_trunk({
		"op": "divide",
		"potion": potion,
		"storage": storage,
		"src_serial": src_serial,
		"dst_serial": dst_serial,
		"amount": amount,
	})

func bank_alter_slot(storage: int, serial: int, slot: int) -> bool:
	return _send_trunk({
		"op": "alter_slot",
		"storage": storage,
		"serial": serial,
		"slot": slot,
	})

func bank_money(deposit: bool, dalant: int, gold: int) -> bool:
	if dalant < 0 or gold < 0 or (dalant == 0 and gold == 0):
		return false
	return _send_trunk({
		"op": "money",
		"deposit": deposit,
		"dalant": dalant,
		"gold": gold,
	})

func extend_bank() -> bool:
	return _send_trunk({"op": "extend"})

func change_bank_password(prev: String, next: String, hint_index: int, hint_answer: String) -> bool:
	return _send_trunk({
		"op": "change_password",
		"prev": prev,
		"next": next,
		"hint_index": hint_index,
		"hint_answer": hint_answer,
	})

func ask_bank_hint() -> bool:
	return _send_trunk({"op": "query_hint"})

func answer_bank_hint(answer: String) -> bool:
	return _send_trunk({"op": "answer_hint", "answer": answer})
