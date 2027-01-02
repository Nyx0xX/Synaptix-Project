extends "res://scripts/core/layers/quest_layer.gd"
## Bellato MAU / Unit session layer (`MSG_TYPE = 23` + `[3, 14/21/29/35]`). Server-authoritative.

signal mau_updated()
signal mau_result(op: String, code: int)
signal specialty_actor_spawned(kind: String, info: Dictionary)
signal specialty_actor_gone(kind: String, info: Dictionary)

const MauStore: GDScript = preload("res://scripts/core/stores/mau_store.gd")

var mau: Dictionary = {}
var _mau: RefCounted = MauStore.new(mau)

func _setup_layer() -> void:
	super._setup_layer()
	_mau.mau_updated.connect(func() -> void: mau_updated.emit())
	_mau.mau_result.connect(func(op: String, code: int) -> void: mau_result.emit(op, code))
	_mau.mau_world_event.connect(func(kind: String, info: Dictionary) -> void:
		if kind == "ParkingGone":
			specialty_actor_gone.emit("mau", info)
		else:
			specialty_actor_spawned.emit("mau_" + kind.to_lower(), info)
	)

func _apply_event(ev: Dictionary) -> bool:
	if ev.has("System") and str(ev["System"].get("name", "")) == "mau":
		var money: Array = _mau.apply(ev["System"].get("data", null))
		if money.size() == 2:
			_set_money(int(money[0]), int(money[1]))
		elif money.size() == 1:
			_set_money(int(money[0]), int(self.get("local_gold")))
		return true
	return super._apply_event(ev)

func _left_world() -> void:
	super._left_world()
	_mau.reset()

func _send_mau(req: Dictionary) -> bool:
	return is_in_world() and system_request("mau", req)

func mau_buy(frame_code: int, use_npc_link: bool = false) -> bool:
	return _send_mau({"op": "buy_frame", "frame_code": frame_code, "use_npc_link": use_npc_link})

func mau_sell(slot: int, use_npc_link: bool = false) -> bool:
	return _send_mau({"op": "sell_frame", "slot": slot, "use_npc_link": use_npc_link})

func mau_tune(slot: int, parts: Array, use_npc_link: bool = false) -> bool:
	return _send_mau({"op": "tune_parts", "slot": slot, "use_npc_link": use_npc_link, "parts": parts})

func mau_repair(slot: int, price_only: bool = false, use_npc_link: bool = false) -> bool:
	return _send_mau({"op": "repair_frame", "slot": slot, "price_only": price_only, "use_npc_link": use_npc_link})

func mau_fill_bullet(slot: int, b0: int, b1: int, use_npc_link: bool = false) -> bool:
	return _send_mau({"op": "fill_bullet", "slot": slot, "bullet_indices": [b0, b1], "use_npc_link": use_npc_link})

func mau_deliver(slot: int, store_index: int, pos: Array, use_npc_link: bool = false) -> bool:
	return _send_mau({"op": "deliver", "slot": slot, "store_index": store_index, "pos": pos, "use_npc_link": use_npc_link})

func mau_return() -> bool:
	return _send_mau({"op": "return"})

func mau_take() -> bool:
	return _send_mau({"op": "take"})

func mau_leave(pos: Array) -> bool:
	return _send_mau({"op": "leave", "pos": pos})

func mau_replace_bullet(slot: int, pack_index: int, bullet_part: int) -> bool:
	return _send_mau({"op": "replace_bullet", "slot": slot, "pack_index": pack_index, "bullet_part": bullet_part})
