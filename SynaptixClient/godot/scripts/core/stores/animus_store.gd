extends RefCounted
## Cora Animus state (`MSG_TYPE = 22` + `[3, 15/18/26]`). Codes and values only.

signal animus_updated()
signal animus_result(op: String, code: int)
signal animus_world_event(kind: String, info: Dictionary)

var animus: Dictionary

func _init(shared_animus: Dictionary) -> void:
	animus = shared_animus
	_init_dict()

func _init_dict() -> void:
	animus["charms"] = []
	animus["active_serial"] = 0
	animus["hp"] = 0
	animus["fp"] = 0
	animus["exp"] = 0
	animus["mode"] = 0

func reset() -> void:
	_init_dict()
	animus_updated.emit()

func apply(event: Variant) -> void:
	if not (event is Dictionary) or (event as Dictionary).is_empty():
		return
	var ev: Dictionary = event as Dictionary
	var kind: String = str(ev.keys()[0])
	var d: Dictionary = ev[kind]
	match kind:
		"Downloaded":
			animus["charms"] = (d.get("charms", []) as Array).duplicate(true)
			animus_updated.emit()
		"RecallResult":
			var ret: int = int(d.get("ret", -1))
			if ret == 0:
				animus["active_serial"] = int(d.get("serial", 0))
				animus["hp"] = int(d.get("hp", 0))
				animus["fp"] = int(d.get("fp", 0))
				animus["exp"] = int(d.get("exp", 0))
				animus_updated.emit()
			animus_result.emit("recall", ret)
		"ReturnResult":
			var ret: int = int(d.get("ret", -1))
			if ret == 0:
				animus["active_serial"] = 0
				animus_updated.emit()
			animus_result.emit("return", ret)
		"CommandInform":
			animus["mode"] = int(d.get("state_code", 0))
			animus_updated.emit()
		"TargetResult":
			animus_result.emit("target", int(d.get("ret", -1)))
		"HpInform":
			animus["hp"] = int(d.get("hp", 0))
			animus_updated.emit()
		"FpInform":
			animus["fp"] = int(d.get("fp", 0))
			animus_updated.emit()
		"ExpInform":
			animus["exp"] = int(d.get("exp", 0))
			animus_updated.emit()
		"WorldSpawned", "WorldGone":
			animus_world_event.emit(kind, d.duplicate(true))
