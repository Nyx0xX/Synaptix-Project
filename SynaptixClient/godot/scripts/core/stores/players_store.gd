extends RefCounted
## Other players (contract section 6): serial -> player. Filled from the bridge events;
## the dictionary is never replaced, so a reference to it stays valid.

signal player_seen(player: Dictionary)
signal player_changed(player: Dictionary)
signal player_gone(serial: int, reason: int)

## At most one shape request for a player in this time, whatever the gear numbers say.
const SHAPE_RETRY_MS: int = 5000
const NO_GUILD: int = 4294967295
const PART_SLOTS: int = 8

var players: Dictionary = {}
var _ask: Callable  # (net_index: int, kind: int)
var _to_godot: Callable  # (x, y, z) -> Vector3

func _init(ask: Callable, to_godot: Callable) -> void:
	_ask = ask
	_to_godot = to_godot

func clear() -> void:
	for serial: int in players.keys():
		players.erase(serial)
		player_gone.emit(serial, -1)

func gone(d: Dictionary) -> void:
	var serial: int = int(d.get("serial", 0))
	players.erase(serial)
	player_gone.emit(serial, int(d.get("state", 0)))

func sighted(d: Dictionary) -> void:
	var serial: int = int(d.get("serial", 0))
	if serial == 0:
		return
	var p: Array = d.get("pos", [0.0, 0.0, 0.0])
	var fresh: bool = not players.has(serial)
	if fresh:
		var parts: Array = []
		for slot: int in range(PART_SLOTS):
			parts.append({"part_index": 65535, "level": 0})
		players[serial] = {"serial": serial, "name": "", "guild_serial": 0, "face": 0, "hair": 0, "record_index": -1,
			"user_grade": 0, "honor_rank": 0, "parts": parts, "unit_parts": [], "shape_ver": -1, "asked_ms": 0}
	var rec: Dictionary = players[serial]
	rec["net_index"] = int(d.get("net_index", 0))
	rec["race_code"] = int(d.get("race_code", 0))
	rec["equip_ver"] = int(d.get("equip_ver", 0))
	rec["state_bits"] = int(d.get("state_bits", 0))
	rec["color"] = int(d.get("color", 0))
	rec["pos"] = _to_godot.call(float(p[0]), float(p[1]), float(p[2]))
	if fresh:
		player_seen.emit(rec)
	_ask_shape(rec)

## Asks once for a new player and again when the gear number moved; a lost answer is asked again later.
func _ask_shape(rec: Dictionary) -> void:
	if int(rec["shape_ver"]) == int(rec["equip_ver"]):
		return
	var now: int = Time.get_ticks_msec()
	if int(rec["asked_ms"]) != 0 and now - int(rec["asked_ms"]) < SHAPE_RETRY_MS:
		return
	rec["asked_ms"] = now
	_ask.call(int(rec["net_index"]), 0 if str(rec["name"]).is_empty() else 1)

func shape(d: Dictionary) -> void:
	var serial: int = int(d.get("serial", 0))
	if not players.has(serial):
		return
	var rec: Dictionary = players[serial]
	for key: String in ["name", "guild_serial", "record_index", "face", "hair", "user_grade", "color", "honor_rank", "unit_parts"]:
		var v: Variant = d.get(key, null)
		if v == null:
			continue
		rec[key] = v if v is String or v is Array else int(v)
	if int(rec["guild_serial"]) == NO_GUILD:
		rec["guild_serial"] = 0
	for part: Dictionary in d.get("parts", []):
		var slot: int = int(part.get("slot", -1))
		if slot >= 0 and slot < PART_SLOTS:
			rec["parts"][slot] = {"part_index": int(part["part_index"]), "level": int(part["level"])}
	if d.get("equip_ver", null) != null:
		rec["shape_ver"] = int(d["equip_ver"])
	player_changed.emit(rec)
