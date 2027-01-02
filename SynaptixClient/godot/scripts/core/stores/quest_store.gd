extends RefCounted
## Quest / Journal state (`MSG_TYPE = 24` + `[3, 12/57]`). Codes and values only; zero player sentences.

signal quest_updated()
signal quest_result(op: String, code: int)

var quest: Dictionary

func _init(shared_quest: Dictionary) -> void:
	quest = shared_quest
	_init_dict()

func _init_dict() -> void:
	quest["active"] = []
	quest["history"] = []
	quest["npc_quests"] = []
	quest["pending_reward_slot"] = -1

func reset() -> void:
	_init_dict()
	quest_updated.emit()

func apply(event: Variant) -> void:
	if not (event is Dictionary) or (event as Dictionary).is_empty():
		return
	var ev: Dictionary = event as Dictionary
	var kind: String = str(ev.keys()[0])
	var d: Dictionary = ev[kind]
	match kind:
		"Downloaded":
			if int(d.get("ret", -1)) == 0:
				quest["active"] = (d.get("quests", []) as Array).duplicate(true)
				quest_updated.emit()
		"HistoryDownloaded":
			quest["history"] = (d.get("history", []) as Array).duplicate(true)
			quest_updated.emit()
		"Inserted":
			var q: Variant = d.get("quest", null)
			if q is Dictionary:
				var qd: Dictionary = (q as Dictionary).duplicate(true)
				var slot: int = int(qd.get("slot", -1))
				var act: Array = quest["active"]
				var replaced: bool = false
				for i: int in range(act.size()):
					if act[i] is Dictionary and int((act[i] as Dictionary).get("slot", -2)) == slot:
						act[i] = qd
						replaced = true
						break
				if not replaced:
					act.append(qd)
				quest_updated.emit()
				quest_result.emit("inserted", 0)
		"Progress":
			var slot: int = int(d.get("slot", -1))
			var act_idx: int = int(d.get("act_index", 0))
			var cnt: int = int(d.get("count", 0))
			for q: Variant in quest["active"]:
				if q is Dictionary and int((q as Dictionary).get("slot", -2)) == slot:
					var counts: Array = (q as Dictionary).get("counts", [0, 0, 0])
					if act_idx >= 0 and act_idx < counts.size():
						counts[act_idx] = cnt
					break
			quest_updated.emit()
		"Completed":
			var slot: int = int(d.get("slot", -1))
			_remove_slot(slot)
			if int(quest.get("pending_reward_slot", -1)) == slot:
				quest["pending_reward_slot"] = -1
			quest_updated.emit()
			quest_result.emit("complete", 0)
		"Failed":
			var slot: int = int(d.get("slot", -1))
			_remove_slot(slot)
			quest_updated.emit()
			quest_result.emit("failed", int(d.get("code", 1)))
		"SelectRewardPrompt":
			quest["pending_reward_slot"] = int(d.get("slot", -1))
			quest_updated.emit()
		"NpcQuestResult":
			var ok: bool = bool(d.get("success", false))
			quest_result.emit("accept", 0 if ok else 1)
		"HistoryAdded":
			var entry: Variant = d.get("entry", null)
			if entry is Dictionary:
				(quest["history"] as Array).append((entry as Dictionary).duplicate(true))
				quest_updated.emit()
		"NpcQuestList":
			quest["npc_quests"] = (d.get("quest_indices", []) as Array).duplicate(true)
			quest_updated.emit()
		"GiveUpResult":
			var slot: int = int(d.get("slot", 255))
			if slot != 255:
				_remove_slot(slot)
				quest_updated.emit()
				quest_result.emit("give_up", 0)
			else:
				quest_result.emit("give_up", 1)

func _remove_slot(slot: int) -> void:
	var kept: Array = []
	for q: Variant in quest["active"]:
		if q is Dictionary and int((q as Dictionary).get("slot", -2)) != slot:
			kept.append(q)
	quest["active"] = kept
