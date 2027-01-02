extends "res://scripts/core/layers/mau_layer.gd"
## Cora Animus session layer (`MSG_TYPE = 22` + `[3, 15/18/26]`). Server-authoritative.

signal animus_updated()
signal animus_result(op: String, code: int)

const AnimusStore: GDScript = preload("res://scripts/core/stores/animus_store.gd")

var animus: Dictionary = {}
var _animus: RefCounted = AnimusStore.new(animus)

func _setup_layer() -> void:
	super._setup_layer()
	_animus.animus_updated.connect(func() -> void: animus_updated.emit())
	_animus.animus_result.connect(func(op: String, code: int) -> void: animus_result.emit(op, code))
	_animus.animus_world_event.connect(func(kind: String, info: Dictionary) -> void:
		if kind == "WorldGone":
			specialty_actor_gone.emit("animus", info)
		else:
			specialty_actor_spawned.emit("animus", info)
	)

func _apply_event(ev: Dictionary) -> bool:
	if ev.has("System") and str(ev["System"].get("name", "")) == "animus":
		_animus.apply(ev["System"].get("data", null))
		return true
	return super._apply_event(ev)

func _left_world() -> void:
	super._left_world()
	_animus.reset()

func _send_animus(req: Dictionary) -> bool:
	return is_in_world() and system_request("animus", req)

func animus_recall(item_serial: int, client_hp: int = 0, client_fp: int = 0) -> bool:
	return _send_animus({"op": "recall", "item_serial": item_serial, "client_hp": client_hp, "client_fp": client_fp})

func animus_return() -> bool:
	return _send_animus({"op": "return"})

func animus_command(code: int) -> bool:
	return _send_animus({"op": "command", "code": code})

func animus_target(object_id: int, object_index: int, object_serial: int) -> bool:
	return _send_animus({"op": "target", "object_id": object_id, "object_index": object_index, "object_serial": object_serial})
