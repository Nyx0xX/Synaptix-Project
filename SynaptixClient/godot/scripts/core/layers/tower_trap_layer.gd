extends "res://scripts/core/layers/mining_layer.gd"
## Guard Towers & Stealth Traps session layer (`MSG_TYPE = 17` + `[3, 19/27/208/213]`).

signal tower_trap_updated()
signal tower_trap_result(op: String, code: int)

const TowerTrapStore: GDScript = preload("res://scripts/core/stores/tower_trap_store.gd")

var tower_trap: Dictionary = {}
var _tower_trap: RefCounted = TowerTrapStore.new(tower_trap)

func _setup_layer() -> void:
	super._setup_layer()
	_tower_trap.tower_trap_updated.connect(func() -> void: tower_trap_updated.emit())
	_tower_trap.tower_trap_result.connect(func(op: String, code: int) -> void: tower_trap_result.emit(op, code))
	_tower_trap.tower_trap_world_event.connect(func(kind: String, info: Dictionary) -> void:
		if kind == "TowerGone":
			specialty_actor_gone.emit("tower", info)
		elif kind == "TrapGone":
			specialty_actor_gone.emit("trap", info)
		elif kind == "TowerSpawned":
			specialty_actor_spawned.emit("tower", info)
		elif kind == "TrapSpawned":
			specialty_actor_spawned.emit("trap", info)
	)

func _apply_event(ev: Dictionary) -> bool:
	if ev.has("System") and str(ev["System"].get("name", "")) == "tower_trap":
		_tower_trap.apply(ev["System"].get("data", null))
		return true
	return super._apply_event(ev)

func _left_world() -> void:
	super._left_world()
	_tower_trap.reset()

func _send_tower_trap(req: Dictionary) -> bool:
	return is_in_world() and system_request("tower_trap", req)

func tower_make(skill_index: int, pos: Array, tower_item_serial: int, materials: Array = []) -> bool:
	return _send_tower_trap({
		"op": "make_tower",
		"skill_index": skill_index,
		"pos": pos,
		"tower_item_serial": tower_item_serial,
		"materials": materials,
	})

func tower_back(tower_obj_serial: int) -> bool:
	return _send_tower_trap({"op": "back_tower", "tower_obj_serial": tower_obj_serial})

func trap_make(skill_index: int, pos: Array, trap_item_serial: int) -> bool:
	return _send_tower_trap({
		"op": "make_trap",
		"skill_index": skill_index,
		"pos": pos,
		"trap_item_serial": trap_item_serial,
	})

func trap_back(trap_obj_serial: int, add_serial: int = 65535) -> bool:
	return _send_tower_trap({"op": "back_trap", "trap_obj_serial": trap_obj_serial, "add_serial": add_serial})
