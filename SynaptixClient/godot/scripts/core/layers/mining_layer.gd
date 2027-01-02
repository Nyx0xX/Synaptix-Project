extends "res://scripts/core/layers/animus_layer.gd"
## Mining & Ore Processing session layer (`MSG_TYPE = 14`). Server-authoritative.

signal mining_updated()
signal mining_result(op: String, code: int)

const MiningStore: GDScript = preload("res://scripts/core/stores/mining_store.gd")

var mining: Dictionary = {}
var _mining: RefCounted = MiningStore.new(mining)

func _setup_layer() -> void:
	super._setup_layer()
	_mining.mining_updated.connect(func() -> void: mining_updated.emit())
	_mining.mining_result.connect(func(op: String, code: int) -> void: mining_result.emit(op, code))

func _apply_event(ev: Dictionary) -> bool:
	if ev.has("System") and str(ev["System"].get("name", "")) == "mining":
		var money: Array = _mining.apply(ev["System"].get("data", null))
		if money.size() == 1:
			_set_money(int(money[0]), int(self.get("local_gold")))
		elif money.size() == 2 and str(money[0]) == "gold":
			_set_money(int(self.get("local_dalant")), int(money[1]))
		return true
	return super._apply_event(ev)

func _left_world() -> void:
	super._left_world()
	_mining.reset()

func _send_mining(req: Dictionary) -> bool:
	return is_in_world() and system_request("mining", req)

func mining_start(mine_index: int, ore_index: int, battery_serial: int) -> bool:
	return _send_mining({"op": "start", "mine_index": mine_index, "ore_index": ore_index, "battery_serial": battery_serial})

func mining_cancel() -> bool:
	return _send_mining({"op": "cancel"})

func mining_cut_ore(cutting_house: int, ore_serial: int, process_num: int) -> bool:
	return _send_mining({"op": "cut_ore", "cutting_house": cutting_house, "ore_serial": ore_serial, "process_num": process_num})

func mining_ore_into_bag(res_index: int, serial: int, amount: int) -> bool:
	return _send_mining({"op": "ore_into_bag", "res_index": res_index, "serial": serial, "amount": amount})

func mining_cutting_complete(npc_race: int) -> bool:
	return _send_mining({"op": "cutting_complete", "npc_race": npc_race})
