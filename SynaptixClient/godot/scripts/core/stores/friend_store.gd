extends RefCounted
## The friend list (contract Addition 6). `list` is the session's array. Notices are codes and values.

signal updated
signal requested(info: Dictionary)
signal notice(code: String, info: Dictionary)

var list: Array[Dictionary]
## Open requests by the asker's serial, the newest last.
var requests: Dictionary = {}

func _init(shared: Array[Dictionary]) -> void:
	list = shared

func reset() -> void:
	requests.clear()
	if list.is_empty():
		return
	list.clear()
	updated.emit()

## Takes an open request out: by serial, or the newest for serial 0.
func take(serial: int) -> Dictionary:
	if serial == 0:
		if requests.is_empty():
			return {}
		serial = requests.keys()[-1]
	var found: Dictionary = requests.get(serial, {})
	requests.erase(serial)
	return found

func _at(serial: int) -> int:
	for i: int in range(list.size()):
		if int(list[i]["serial"]) == serial:
			return i
	return -1

static func _entry(serial: int, name: String, online: bool, map_index: int, region: int) -> Dictionary:
	return {"serial": serial, "name": name, "online": online, "map_index": map_index, "region": region}

## One server message: `{"<Kind>": {...}}`. `own_serial` is this character.
func apply(event: Variant, own_serial: int) -> void:
	if not event is Dictionary or (event as Dictionary).is_empty():
		return
	var kind: String = str((event as Dictionary).keys()[0])
	var d: Dictionary = event[kind]
	var serial: int = int(d.get("serial", 0))
	var name: String = str(d.get("name", ""))
	var at: int = _at(serial)
	match kind:
		"List":
			list.clear()
			for f: Dictionary in d.get("friends", []):
				list.append(_entry(int(f["serial"]), str(f["name"]), bool(f["online"]), int(f["map_index"]), int(f["region"])))
			updated.emit()
		"Online", "Place":
			# The server also tells the place after a refused request, about somebody who is no friend.
			if at >= 0:
				var was: bool = bool(list[at]["online"])
				list[at].merge({"online": true, "map_index": int(d.get("map_index", -1)), "region": int(d.get("region", 255))}, true)
				updated.emit()
				if kind == "Online" and not was:
					notice.emit("online", {"serial": serial, "name": list[at]["name"]})
		"Offline":
			if at >= 0:
				list[at].merge({"online": false, "map_index": -1, "region": 255}, true)
				updated.emit()
				notice.emit("offline", {"serial": serial, "name": list[at]["name"]})
		"Asked":
			requests.erase(serial)
			requests[serial] = {"serial": serial, "name": name, "index": int(d.get("asker_index", 0))}
			requested.emit({"serial": serial, "name": name})
		"Refused":
			notice.emit("refused", {"op": "add", "code": int(d.get("code", 0)), "name": name})
		"Answered":
			if int(d.get("code", 0)) != 0:
				notice.emit("refused", {"op": "answer", "code": int(d.get("code", 0)), "name": ""})
			elif bool(d.get("accepted", false)):
				var entry: Dictionary = _entry(serial, name, true, -1, 255)
				if at >= 0:
					list[at] = entry
				else:
					list.append(entry)
				updated.emit()
				notice.emit("added", {"serial": serial, "name": name})
			elif int(d.get("asker_serial", 0)) == own_serial:
				notice.emit("declined", {"serial": serial, "name": name})
		"Removed":
			var gone: String = str(list[at]["name"]) if at >= 0 else ""
			if int(d.get("code", 0)) != 0:
				notice.emit("refused", {"op": "remove", "code": int(d.get("code", 0)), "name": gone})
			elif at >= 0:
				list.remove_at(at)
				updated.emit()
				notice.emit("removed", {"serial": serial, "name": gone})
		"Renamed":
			if at >= 0:
				var old: String = str(list[at]["name"])
				list[at]["name"] = name
				updated.emit()
				notice.emit("renamed", {"serial": serial, "name": name, "old_name": old})
