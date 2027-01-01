extends "res://scripts/core/layers/trade_layer.gd"
## Skills, class skills and forces that help or curse, and buff cancel (contract Addition 11).
## Attacking skills and forces are the attack requests.

signal cast_answered(info: Dictionary)
signal cast_seen(info: Dictionary)

const SkillsStore = preload("res://scripts/core/stores/skills_store.gd")

var _skills: SkillsStore = SkillsStore.new()

func _setup_layer() -> void:
	super._setup_layer()
	_skills.answered.connect(func(i: Dictionary) -> void: cast_answered.emit(i))
	_skills.seen.connect(func(i: Dictionary) -> void: cast_seen.emit(i))

func _apply_event(ev: Dictionary) -> bool:
	if ev.has("System") and str(ev["System"].get("name", "")) == "skills":
		_skills.apply(ev["System"].get("data", null))
		return true
	return super._apply_event(ev)

func _left_world() -> void:
	super._left_world()
	_skills.reset()

## `{kind, serial, net_index}`; empty means the own character.
func _send_cast(op: String, source: String, field: String, index: int, target: Dictionary) -> bool:
	var now: int = Time.get_ticks_msec()
	if not is_in_world() or index < 0 or _skills.waiting(source, index, now):
		return false
	var ref: Dictionary = target if not target.is_empty() else {"kind": 0, "net_index": _own_net_index(), "serial": _own_serial()}
	if not system_request("skills", {"op": op, field: index, "target": {"kind": int(ref["kind"]), "net_index": int(ref["net_index"]), "serial": int(ref["serial"])}}):
		return false
	_skills.sent(source, index, now)
	return true

func use_skill(index: int, target: Dictionary = {}) -> bool:
	return _send_cast("use_skill", "skill", "index", index, target)

func use_class_skill(index: int, target: Dictionary = {}) -> bool:
	return _send_cast("use_class_skill", "class_skill", "index", index, target)

## `force_serial` of the item in the force box.
func use_force(force_serial: int, target: Dictionary = {}) -> bool:
	return _send_cast("use_force", "force", "force_serial", force_serial, target)

## The answer is the buff's removal (`buffs_changed`); no removal means refused.
func cancel_buff(code: int) -> bool:
	return is_in_world() and system_request("skills", {"op": "cancel", "code": code})
