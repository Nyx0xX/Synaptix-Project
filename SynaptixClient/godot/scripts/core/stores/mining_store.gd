extends RefCounted
## Mining & Ore Processing state (`MSG_TYPE = 14`). Codes and values only.

signal mining_updated()
signal mining_result(op: String, code: int)

var mining: Dictionary

func _init(shared_mining: Dictionary) -> void:
	mining = shared_mining
	_init_dict()

func _init_dict() -> void:
	mining["active"] = false
	mining["remain_rate"] = 100
	mining["transfer_count"] = 0
	mining["last_ore"] = {}
	mining["cut_results"] = []

func reset() -> void:
	_init_dict()
	mining_updated.emit()

## Returns `[]`, `[dalant]`, or `["gold", left_gold]`.
func apply(event: Variant) -> Array:
	if not (event is Dictionary) or (event as Dictionary).is_empty():
		return []
	var ev: Dictionary = event as Dictionary
	var kind: String = str(ev.keys()[0])
	var d: Dictionary = ev[kind]
	match kind:
		"StartResult":
			var err: int = int(d.get("err", -1))
			if err == 0:
				mining["active"] = true
				mining_updated.emit()
			mining_result.emit("start", err)
		"CancelResult":
			mining["active"] = false
			mining_updated.emit()
			mining_result.emit("cancel", int(d.get("code", 0)))
		"Complete":
			var err: int = int(d.get("err", -1))
			mining["active"] = false
			mining["last_ore"] = {
				"equip_left_dur": int(d.get("equip_left_dur", 0)),
				"battery_left_dur": int(d.get("battery_left_dur", 0)),
				"ore_index": int(d.get("ore_index", 0)),
				"ore_serial": int(d.get("ore_serial", 0)),
				"ore_dur": int(d.get("ore_dur", 0)),
			}
			mining_updated.emit()
			mining_result.emit("complete", err)
		"CutResult":
			var err: int = int(d.get("err", -1))
			if err == 0:
				mining["cut_results"] = (d.get("resources", []) as Array).duplicate(true)
				mining_updated.emit()
				mining_result.emit("cut", 0)
				return [int(d.get("left_dalant", 0))]
			mining_result.emit("cut", err)
		"OreIntoBagResult":
			mining_result.emit("ore_into_bag", int(d.get("err", -1)))
		"CuttingCompleteResult":
			var ret: int = int(d.get("ret", -1))
			if ret == 0:
				mining["cut_results"] = []
				mining_updated.emit()
			mining_result.emit("cutting_complete", ret)
			if ret == 0:
				return ["gold", int(d.get("left_gold", 0))]
		"RemainOreRate":
			mining["remain_rate"] = int(d.get("percent", 0))
			mining_updated.emit()
		"TransferCount":
			mining["transfer_count"] = int(d.get("count", 0))
			mining_updated.emit()
	return []
