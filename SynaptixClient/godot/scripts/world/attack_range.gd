extends RefCounted
## How far an attack reaches, in metres, by the server's rule (zs-sim/src/player_attack.rs):
##   normal  weapon distance + 40 (bare hands: 40) + half the target's width
##   skill   the same plus the skill's bonus distance
##   force   the force's distance + 40 + half the target's width
## Bonuses from effects and equipment only make the server's range longer, so they are left out here.

const DATA_PATH: String = "res://data/combat_ranges.json"
const WEAPON_PART: int = 6

static var _data: Dictionary = {}

static func _table(name: String) -> Dictionary:
	if _data.is_empty():
		var parsed: Variant = JSON.parse_string(FileAccess.get_file_as_string(DATA_PATH))
		if parsed is Dictionary:
			_data = parsed as Dictionary
		else:
			push_warning("Range data missing or unreadable: %s" % DATA_PATH)
			_data = {"missing": {}}
	return _data.get(name, {}) as Dictionary

static func _weapon_reach(equipment: Array) -> int:
	for item: Dictionary in equipment:
		if int(item.get("part", -1)) == WEAPON_PART:
			var key: String = str(int(item.get("item_index", -1)))
			if _table("weapon_dst").has(key):
				return int(float(_table("weapon_dst")[key]) + 40.0)
	return 40

## Seconds between two normal attacks, by the server's rule: 1000 ms plus the attack speed number of every worn
## armour piece, the weapon and the shield. Effects that change it are not known here.
static func delay_sec(equipment: Array) -> float:
	var total: int = 1000
	for item: Dictionary in equipment:
		total += int(_table("equip_delay").get("%d:%d" % [int(item.get("part", -1)), int(item.get("item_index", -1))], 0))
	return maxf(0.5, float(total) / 1000.0)

## `monster_row` is the monster's table row, or -1 for a player or an unknown body.
static func target_width(monster_row: int) -> float:
	var key: String = str(monster_row)
	if _table("monster_width").has(key):
		return float(_table("monster_width")[key])
	return float(_table("player_width").get("0", 6.0))

## `fallback_m` is used when the data cannot answer (no file, or a force without a distance).
static func metres(kind: String, index: int, equipment: Array, width: float, fallback_m: float, rf_to_m: float) -> float:
	if _table("weapon_dst").is_empty():
		return fallback_m
	var reach: float = 0.0
	match kind:
		"gen":
			reach = float(_weapon_reach(equipment))
		"skill":
			reach = float(_weapon_reach(equipment)) + float(_table("skill_bonus").get(str(index), 0))
		"force":
			if not _table("force_distance").has(str(index)):
				return fallback_m
			reach = floorf(float(_table("force_distance")[str(index)]) + 40.0)
		_:
			return fallback_m
	return (reach + width / 2.0) * rf_to_m
