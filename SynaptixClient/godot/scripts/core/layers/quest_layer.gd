extends "res://scripts/core/layers/guild_layer.gd"
## Quest / Journal session layer (`MSG_TYPE = 24` + `[3, 12/57]`). Server-authoritative.

signal quest_updated()
signal quest_result(op: String, code: int)

const QuestStore: GDScript = preload("res://scripts/core/stores/quest_store.gd")

var quest: Dictionary = {}
var _quest: RefCounted = QuestStore.new(quest)

func _setup_layer() -> void:
	super._setup_layer()
	_quest.quest_updated.connect(func() -> void: quest_updated.emit())
	_quest.quest_result.connect(func(op: String, code: int) -> void: quest_result.emit(op, code))

func _apply_event(ev: Dictionary) -> bool:
	if ev.has("System") and str(ev["System"].get("name", "")) == "quest":
		_quest.apply(ev["System"].get("data", null))
		return true
	return super._apply_event(ev)

func _left_world() -> void:
	super._left_world()
	_quest.reset()

func _send_quest(req: Dictionary) -> bool:
	return is_in_world() and system_request("quest", req)

func quest_npc_list(store_index: int) -> bool:
	return _send_quest({"op": "npc_quest_list", "store_index": store_index})

func quest_npc_dialog(store_index: int) -> bool:
	return _send_quest({"op": "npc_dialog", "store_index": store_index})

func quest_accept_npc(store_index: int, quest_index: int) -> bool:
	return _send_quest({"op": "accept_npc_quest", "store_index": store_index, "quest_index": quest_index})

func quest_select_waited(index: int) -> bool:
	return _send_quest({"op": "select_waited", "index": index})

func quest_select_reward(slot: int, item_index: int, link_index: int = 0) -> bool:
	return _send_quest({"op": "select_reward", "slot": slot, "item_index": item_index, "link_index": link_index})

func quest_give_up(slot: int) -> bool:
	return _send_quest({"op": "give_up", "slot": slot})
