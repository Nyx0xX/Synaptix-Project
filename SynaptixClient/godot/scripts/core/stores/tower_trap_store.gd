extends RefCounted
## Guard Towers & Stealth Traps state (`MSG_TYPE = 17` + `[3, 19/27/208/213]`).

signal tower_trap_updated()
signal tower_trap_result(op: String, code: int)
signal tower_trap_world_event(kind: String, info: Dictionary)

var tower_trap: Dictionary

func _init(shared_tt: Dictionary) -> void:
	tower_trap = shared_tt
	_init_dict()

func _init_dict() -> void:
	tower_trap["towers"] = []
	tower_trap["traps"] = []
	tower_trap["trap_count"] = 0

func reset() -> void:
	_init_dict()
	tower_trap_updated.emit()

func apply(event: Variant) -> void:
	if not (event is Dictionary) or (event as Dictionary).is_empty():
		return
	var ev: Dictionary = event as Dictionary
	var kind: String = str(ev.keys()[0])
	var d: Dictionary = ev[kind]
	match kind:
		"MakeTowerResult":
			var err: int = int(d.get("err", -1))
			if err == 0:
				(tower_trap["towers"] as Array).append({
					"serial": int(d.get("tower_serial", 0)),
					"hp": 0,
					"complete": false,
				})
				tower_trap_updated.emit()
			tower_trap_result.emit("make_tower", err)
		"BackTowerResult":
			var err: int = int(d.get("err", -1))
			tower_trap_updated.emit()
			tower_trap_result.emit("back_tower", err)
		"TowerHp":
			var hp: int = int(d.get("left_hp", 0))
			if not (tower_trap["towers"] as Array).is_empty():
				((tower_trap["towers"] as Array)[0] as Dictionary)["hp"] = hp
				tower_trap_updated.emit()
		"TowerComplete":
			var ser: int = int(d.get("tower_serial", 0))
			for t: Variant in tower_trap["towers"]:
				if t is Dictionary and int((t as Dictionary).get("serial", -1)) == ser:
					(t as Dictionary)["complete"] = true
			tower_trap_updated.emit()
		"MakeTrapResult":
			var err: int = int(d.get("err", -1))
			if err == 0:
				(tower_trap["traps"] as Array).append({
					"serial": int(d.get("trap_serial", 0)),
					"complete": false,
				})
				tower_trap_updated.emit()
			tower_trap_result.emit("make_trap", err)
		"TrapCount":
			tower_trap["trap_count"] = int(d.get("count", 0))
			tower_trap_updated.emit()
		"BackTrapResult":
			tower_trap_result.emit("back_trap", int(d.get("err", -1)))
		"TrapComplete":
			var ser: int = int(d.get("trap_serial", 0))
			for tr: Variant in tower_trap["traps"]:
				if tr is Dictionary and int((tr as Dictionary).get("serial", -1)) == ser:
					(tr as Dictionary)["complete"] = true
			tower_trap_updated.emit()
		"TowerSpawned", "TowerGone", "TrapSpawned", "TrapGone":
			if kind == "TowerGone":
				var ser: int = int(d.get("serial", -1))
				var kept: Array = []
				for t: Variant in tower_trap["towers"]:
					if t is Dictionary and int((t as Dictionary).get("serial", -2)) != ser:
						kept.append(t)
				tower_trap["towers"] = kept
				tower_trap_updated.emit()
			elif kind == "TrapGone":
				var ser: int = int(d.get("serial", -1))
				var kept_tr: Array = []
				for tr: Variant in tower_trap["traps"]:
					if tr is Dictionary and int((tr as Dictionary).get("serial", -2)) != ser:
						kept_tr.append(tr)
				tower_trap["traps"] = kept_tr
				tower_trap_updated.emit()
			tower_trap_world_event.emit(kind, d.duplicate(true))
