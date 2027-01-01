extends RefCounted
## The own party (contract section 7). `members` is the session's array: the own entry first, then
## the others in the server's order. Without a party it holds only the own entry.
## Notices are codes and values; the windows make the text.

signal updated
signal invited(info: Dictionary)
signal applied(info: Dictionary)
signal notice(code: String, info: Dictionary)
signal buff_added(serial: int, buff: Dictionary)
signal buff_removed(serial: int, code: int)

const NO_SERIAL: int = 4294967295
const SIZE_UNTIL_TOLD: int = 12

var members: Array[Dictionary]
var loot_mode: int = 0
var locked: bool = false
## From the server's capabilities; lists are never cut at this number.
var max_members: int = SIZE_UNTIL_TOLD
## Open invitations and applications by the other's serial, the newest last.
var invites: Dictionary = {}
var applications: Dictionary = {}

var _own: Dictionary
var _order: Array = []  # serials, the leader first; empty without a party
var _others: Dictionary = {}  # serial -> entry
var _name_of: Callable  # (serial) -> String
var _to_godot: Callable  # (x, y, z) -> Vector3

func _init(list: Array[Dictionary], name_of: Callable, to_godot: Callable) -> void:
	members = list
	_own = _entry(0, 0, "")
	_own["is_self"] = true
	_name_of = name_of
	_to_godot = to_godot
	members.clear()
	members.append(_own)

static func _entry(serial: int, net_index: int, name: String) -> Dictionary:
	return {"serial": serial, "net_index": net_index, "name": name, "is_leader": false, "is_self": false,
		"level": 0, "hp_ratio": 1.0, "fp_ratio": 1.0, "sp_ratio": 1.0, "map_index": -1, "pos": Vector2.ZERO, "effects": []}

func in_party() -> bool:
	return not _order.is_empty()

## Takes one open request out: by serial, or the newest one for serial 0. Empty when there is none.
static func take(open: Dictionary, serial: int) -> Dictionary:
	if serial == 0:
		if open.is_empty():
			return {}
		serial = open.keys()[-1]
	var found: Dictionary = open.get(serial, {})
	open.erase(serial)
	return found

static func _keep(open: Dictionary, serial: int, info: Dictionary) -> void:
	open.erase(serial)  # asked again: it is the newest now
	open[serial] = info

## The own entry, as the session knows it.
func set_own(values: Dictionary) -> void:
	_own.merge(values, true)
	if in_party():
		updated.emit()

## Forgets the party without a notice (lobby, logout).
func reset() -> void:
	invites.clear()
	applications.clear()
	if not in_party():
		return
	_drop()

func _drop() -> void:
	_order.clear()
	_others.clear()
	loot_mode = 0
	locked = false
	_publish()

func _publish() -> void:
	members.clear()
	_own["is_leader"] = not _order.is_empty() and int(_order[0]) == int(_own["serial"])
	members.append(_own)
	for serial: int in _order:
		if serial != int(_own["serial"]):
			var m: Dictionary = _others[serial]
			m["is_leader"] = serial == int(_order[0])
			members.append(m)
	updated.emit()

func _add(serial: int, net_index: int, name: String) -> Dictionary:
	var m: Dictionary = _others.get(serial, _entry(serial, net_index, name))
	m["net_index"] = net_index if net_index >= 0 else int(m["net_index"])
	if not name.is_empty():
		m["name"] = name
	_others[serial] = m
	if not _order.has(serial):
		_order.append(serial)
	return m

func _remove(serial: int, why: String) -> void:
	if serial == int(_own["serial"]):
		_drop()
		notice.emit(why, {"serial": serial, "is_self": true})
		return
	if not _others.has(serial):
		return
	var name: String = str(_others[serial]["name"])
	var led: bool = not _order.is_empty() and int(_order[0]) == serial
	_order.erase(serial)
	_others.erase(serial)
	notice.emit(why, {"serial": serial, "name": name, "is_self": false})
	# The server ends a party of two by itself, without a message of its own.
	if _order.size() <= 1:
		_drop()
		notice.emit("disbanded", {})
		return
	if led:
		locked = false
		notice.emit("leader", _who(int(_order[0])))
	_publish()

func _who(serial: int) -> Dictionary:
	var own: bool = serial == int(_own["serial"])
	var entry: Dictionary = _own if own else _others.get(serial, {})
	return {"serial": serial, "name": str(entry.get("name", "")), "is_self": own}

func _refused(op: String, code: int = -1) -> void:
	notice.emit("refused", {"op": op, "code": code})

## One server message: the dictionary of the bridge event, `{"<Kind>": {...}}` or a bare kind name.
func apply(event: Variant) -> void:
	if event is String:
		if event == "LevelGap":
			notice.emit("level_gap", {})
		return
	if not event is Dictionary or (event as Dictionary).is_empty():
		return
	var kind: String = str((event as Dictionary).keys()[0])
	var d: Dictionary = event[kind]
	var serial: int = int(d.get("serial", 0))
	match kind:
		"Invited":
			var leader: int = int(d.get("leader_serial", 0))
			var name: String = str(d.get("leader_name", ""))
			var invite: Dictionary = {"leader_index": int(d.get("leader_index", 0)), "leader_serial": leader,
				"leader_name": name if not name.is_empty() else str(_name_of.call(leader)), "by_name": bool(d.get("by_name", false))}
			_keep(invites, leader, invite)
			invited.emit(invite)
		"Applied":
			var who: int = int(d.get("applicant_serial", 0))
			var application: Dictionary = {"applicant_index": int(d.get("applicant_index", 0)), "applicant_serial": who, "name": str(_name_of.call(who))}
			_keep(applications, who, application)
			applied.emit(application)
		"List":
			_order.clear()
			_others.clear()
			for m: Dictionary in d.get("members", []):
				_add(int(m["serial"]), int(m["net_index"]), str(m["name"]))
			_order.append(int(_own["serial"]))
			invites.clear()
			applications.clear()
			loot_mode = int(d.get("loot_mode", 0))
			_publish()
			notice.emit("joined", _who(int(_own["serial"])))
		"Joined":
			var m: Dictionary = d.get("member", {})
			applications.erase(int(m.get("serial", 0)))
			if _order.is_empty():
				invites.clear()
				_order.append(int(_own["serial"]))  # the first to join: this client is the leader
			_add(int(m.get("serial", 0)), int(m.get("net_index", 0)), str(m.get("name", "")))
			loot_mode = int(d.get("loot_mode", loot_mode))
			_publish()
			notice.emit("joined", _who(int(m.get("serial", 0))))
		"Left":
			if serial == NO_SERIAL:
				_refused("leave")
			else:
				_remove(serial, "left")
		"Kicked":
			if serial == NO_SERIAL:
				_refused("kick")
			else:
				_remove(serial, "kicked")
		"Disbanded":
			if not bool(d.get("ok", false)):
				_refused("disband")
			elif in_party():
				_drop()
				notice.emit("disbanded", {})
		"Leader":
			if serial == NO_SERIAL:
				_refused("leader")
			elif _order.has(serial) and int(_order[0]) != serial:
				_order.erase(serial)
				_order.push_front(serial)
				locked = false
				_publish()
				notice.emit("leader", _who(serial))
		"Lock":
			if d.get("locked", null) == null:
				_refused("lock")
			else:
				locked = bool(d["locked"])
				updated.emit()
				notice.emit("locked", {"locked": locked})
		"LootMode":
			if d.get("mode", null) == null:
				_refused("loot_mode")
			else:
				loot_mode = int(d["mode"])
				updated.emit()
				notice.emit("loot_mode", {"mode": loot_mode})
		"State", "Vital", "Level", "Place", "Effect":
			_member_change(kind, serial, d)
		"LootTaken":
			var info: Dictionary = _who(serial)
			info.merge({"table_code": int(d.get("table_code", 0)), "item_index": int(d.get("item_index", 0)), "amount": int(d.get("amount", 0))})
			notice.emit("loot_taken", info)
		"Refused":
			# The same message answers a sent invitation with code 0.
			if int(d.get("code", -1)) == 0:
				notice.emit("invite_sent", {})
			else:
				_refused("invite_by_name", int(d.get("code", -1)))

func _member_change(kind: String, serial: int, d: Dictionary) -> void:
	# News of somebody outside the list is dropped: the list decides who is a member.
	if serial == int(_own["serial"]) or not _others.has(serial):
		return
	var m: Dictionary = _others[serial]
	match kind:
		"State":
			for key: String in ["hp_ratio", "fp_ratio", "sp_ratio"]:
				m[key] = float(d.get(key, 1.0))
			m["level"] = int(d.get("level", 0))
			_place(m, d)
			var now: Array = []
			for pair: Array in d.get("effects", []):
				now.append(_effect(int(pair[0]), int(pair[1])))
			var before: Array = (m["effects"] as Array).map(func(b: Dictionary) -> int: return int(b["code"]))
			var after: Array = now.map(func(b: Dictionary) -> int: return int(b["code"]))
			m["effects"] = now
			for b: Dictionary in now:
				if not before.has(int(b["code"])):
					buff_added.emit(serial, b)
			for code: int in before:
				if not after.has(code):
					buff_removed.emit(serial, code)
		"Vital":
			var key: String = ["hp_ratio", "fp_ratio", "sp_ratio"][clampi(int(d.get("kind", 0)), 0, 2)]
			m[key] = float(d.get("ratio", 1.0))
		"Level":
			m["level"] = int(d.get("level", 0))
		"Place":
			_place(m, d)
		"Effect":
			var code: int = int(d.get("code", 0))
			var list: Array = m["effects"]
			var at: int = -1
			for i: int in range(list.size()):
				if int(list[i]["code"]) == code:
					at = i
			if bool(d.get("added", false)):
				var buff: Dictionary = _effect(code, int(d.get("level", 0)))
				if at >= 0:
					list[at] = buff
				else:
					list.append(buff)
					buff_added.emit(serial, buff)
			elif at >= 0:
				list.remove_at(at)
				buff_removed.emit(serial, code)
	updated.emit()

func _place(m: Dictionary, d: Dictionary) -> void:
	m["map_index"] = int(d.get("map_index", -1))
	var p: Vector3 = _to_godot.call(float(d.get("x", 0)), 0.0, float(d.get("z", 0)))
	m["pos"] = Vector2(p.x, p.z)

## The server sends no time for the effects of others.
static func _effect(code: int, level: int) -> Dictionary:
	return {"code": code, "group": code >> 12, "index": code & 0x0FFF, "level": level, "ends_at_ms": 0,
		"caster_serial": 0, "caster_name": ""}
