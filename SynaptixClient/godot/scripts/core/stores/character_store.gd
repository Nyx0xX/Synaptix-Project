extends RefCounted
## The own character's effects, stats and potion waits (contract sections 2 and 3). Filled from the
## bridge events. The containers are never replaced, so a reference to them stays valid.

signal buffs_changed(buffs: Array)
signal buff_added(buff: Dictionary)
signal buff_removed(code: int)
signal stats_changed(stats: Dictionary)
signal potion_delays_changed(delays: Dictionary)

const STAT_COUNT: int = 80

var buffs: Array = []
var stats: Dictionary = {}
var potion_delays: Dictionary = {}  # potion group -> ticks (ms) when it is ready again
var _values: Array = []

## The server's effects on the own character. `code` is group * 4096 + number.
func track_buff(d: Dictionary) -> void:
	var code: int = int(d.get("effect_index", 0))
	if code == 0:
		return
	var at: int = -1
	for i: int in range(buffs.size()):
		if int(buffs[i]["code"]) == code:
			at = i
	var left: int = int(d.get("left_time_sec", 0))
	if not bool(d.get("active", false)):
		if at < 0:
			return
		buffs.remove_at(at)
		buff_removed.emit(code)
		buffs_changed.emit(buffs)
		return
	var old: Dictionary = buffs[at] if at >= 0 else {}
	var level: int = int(d.get("effect_code", 0))
	var caster: String = str(d.get("caster_name", ""))
	var buff: Dictionary = {"code": code, "group": code >> 12, "index": code & 0x0FFF,
		"level": level if level > 0 else int(old.get("level", 0)),
		"ends_at_ms": Time.get_ticks_msec() + left * 1000 if left > 0 else 0,
		"caster_serial": 0, "caster_name": caster if not caster.is_empty() else str(old.get("caster_name", ""))}
	if at >= 0:
		buffs[at] = buff
	else:
		buffs.append(buff)
		buff_added.emit(buff)
	buffs_changed.emit(buffs)

func clear_buffs() -> void:
	if buffs.is_empty():
		return
	buffs.clear()
	buffs_changed.emit(buffs)

func set_stats(values: Array) -> void:
	_values = []
	for n: Variant in values:
		_values.append(int(n))
	_publish_stats()

func set_stat(index: int, value: int) -> void:
	if index >= 0 and index < _values.size():
		_values[index] = value
		_publish_stats()

func set_potion_delays(pairs: Array) -> void:
	potion_delays.clear()
	for pair: Array in pairs:
		potion_delays[int(pair[0])] = Time.get_ticks_msec() + int(pair[1])
	potion_delays_changed.emit(potion_delays)

func _publish_stats() -> void:
	if _values.size() != STAT_COUNT:
		return
	stats.clear()
	stats.merge({"weapon_mastery": _values.slice(0, 2), "defence": _values[2], "shield": _values[3], "skill": _values.slice(4, 52),
		"force": _values.slice(52, 76), "make": _values.slice(76, 79), "special": _values[79]})
	stats_changed.emit(stats)
