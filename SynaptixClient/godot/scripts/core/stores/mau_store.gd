extends RefCounted
## Bellato MAU / Unit state (`MSG_TYPE = 23` + `[3, 14/21/29/35]`). Codes and values only.

signal mau_updated()
signal mau_result(op: String, code: int)
signal mau_world_event(kind: String, info: Dictionary)

var mau: Dictionary

func _init(shared_mau: Dictionary) -> void:
	mau = shared_mau
	_init_dict()

func _init_dict() -> void:
	mau["units"] = []
	mau["mounted"] = false
	mau["parking_serial"] = 0
	mau["last_repair_quote"] = {}

func reset() -> void:
	_init_dict()
	mau_updated.emit()

## Returns `[]`, `[dalant]`, or `[dalant, gold]`.
func apply(event: Variant) -> Array:
	if not (event is Dictionary) or (event as Dictionary).is_empty():
		return []
	var ev: Dictionary = event as Dictionary
	var kind: String = str(ev.keys()[0])
	var d: Dictionary = ev[kind]
	match kind:
		"Downloaded":
			mau["units"] = (d.get("units", []) as Array).duplicate(true)
			mau_updated.emit()
		"BuyResult":
			var ret: int = int(d.get("ret", -1))
			if ret == 0:
				(mau["units"] as Array).append({
					"slot": int(d.get("slot", 0)),
					"frame": int(d.get("frame_code", 0)),
					"gauge": 0,
					"parts": [255, 255, 255, 255, 255, 255],
					"bullets": [0, 0],
					"spares": [0, 0, 0, 0, 0, 0, 0, 0],
					"pulling_fee": 0,
					"cut_time": 0,
					"booster": 0,
				})
				mau_updated.emit()
				mau_result.emit("buy", 0)
				return [int(d.get("left_dalant", 0)), int(d.get("left_gold", 0))]
			mau_result.emit("buy", ret)
		"SellResult":
			var ret: int = int(d.get("ret", -1))
			if ret == 0:
				_remove_slot(int(d.get("slot", -1)))
				mau_updated.emit()
				mau_result.emit("sell", 0)
				return [int(d.get("left_dalant", 0)), int(d.get("left_gold", 0))]
			mau_result.emit("sell", ret)
		"TuneResult":
			var ret: int = int(d.get("ret", -1))
			if ret == 0:
				var u: Dictionary = _find_slot(int(d.get("slot", -1)))
				if not u.is_empty():
					u["parts"] = (d.get("parts", []) as Array).duplicate(true)
					u["bullets"] = (d.get("bullets", []) as Array).duplicate(true)
				mau_updated.emit()
				mau_result.emit("tune", 0)
				return [int(d.get("left_dalant", 0)), int(d.get("left_gold", 0))]
			mau_result.emit("tune", ret)
		"RepairResult":
			var ret: int = int(d.get("ret", -1))
			var slot: int = int(d.get("slot", -1))
			var new_gauge: int = int(d.get("new_gauge", 0))
			var cost: int = int(d.get("consumed_dalant", 0))
			mau["last_repair_quote"] = {"ret": ret, "slot": slot, "gauge": new_gauge, "cost": cost}
			if ret == 0:
				var u: Dictionary = _find_slot(slot)
				if not u.is_empty():
					u["gauge"] = new_gauge
				mau_updated.emit()
				mau_result.emit("repair", 0)
				return [int(d.get("left_dalant", 0))]
			mau_updated.emit()
			mau_result.emit("repair", ret)
		"BulletFillResult":
			var ret: int = int(d.get("ret", -1))
			mau_result.emit("fill_bullet", ret)
			if ret == 0:
				return [int(d.get("left_dalant", 0))]
		"PackFillResult":
			var ret: int = int(d.get("ret", -1))
			mau_result.emit("fill_pack", ret)
			if ret == 0:
				return [int(d.get("left_dalant", 0))]
		"DeliveryResult":
			var ret: int = int(d.get("ret", -1))
			if ret == 0:
				mau["parking_serial"] = int(d.get("parking_serial", 0))
				mau_updated.emit()
				mau_result.emit("deliver", 0)
				return [int(d.get("left_dalant", 0))]
			mau_result.emit("deliver", ret)
		"ReturnResult":
			var ret: int = int(d.get("ret", -1))
			if ret == 0:
				mau["parking_serial"] = 0
				mau["mounted"] = false
				mau_updated.emit()
				mau_result.emit("return", 0)
				return [int(d.get("left_dalant", 0))]
			mau_result.emit("return", ret)
		"TakeResult":
			var ret: int = int(d.get("ret", -1))
			if ret == 0:
				mau["mounted"] = true
				mau_updated.emit()
			mau_result.emit("take", ret)
		"LeaveResult":
			var ret: int = int(d.get("ret", -1))
			if ret == 0:
				mau["mounted"] = false
				mau_updated.emit()
			mau_result.emit("leave", ret)
		"BulletReplaceResult":
			mau_result.emit("replace_bullet", int(d.get("ret", -1)))
		"Destroyed":
			_remove_slot(int(d.get("slot", -1)))
			mau["mounted"] = false
			mau["parking_serial"] = 0
			mau_updated.emit()
			mau_result.emit("destroyed", 0)
		"ParkingSpawned", "ParkingGone", "RideChanged":
			mau_world_event.emit(kind, d.duplicate(true))
	return []

func _find_slot(slot: int) -> Dictionary:
	for u: Variant in mau["units"]:
		if u is Dictionary and int((u as Dictionary).get("slot", -2)) == slot:
			return u as Dictionary
	return {}

func _remove_slot(slot: int) -> void:
	var kept: Array = []
	for u: Variant in mau["units"]:
		if u is Dictionary and int((u as Dictionary).get("slot", -2)) != slot:
			kept.append(u)
	mau["units"] = kept
