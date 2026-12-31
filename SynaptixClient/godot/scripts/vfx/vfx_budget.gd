extends RefCounted
## Limits for the remastered effects: what each quality level may show, and who gets it in a crowd.
## Order: self, target, attacker, archon and council, party, nearest. Pure data and sorting, no nodes.

enum Relation { SELF, TARGET, ATTACKER, PARTY, OTHER }
enum Mode { NONE, CROWD, FULL }

## One light costs as much as a whole aura on a laptop GPU, and the floor circle already lights the ground,
## so lights start at Ultra. extras = light pillar and second pair of wings of the archon.
## Index = `vfx_tier` 0..4 (Low..Extreme). full = complete effects at once.
const TIERS: Array[Dictionary] = [
	{"full": 2, "lights": 0, "sparks": 0, "detail": 0.0, "curtain": false, "extras": false, "disc": true, "crowd_m": 90.0},
	{"full": 3, "lights": 0, "sparks": 24, "detail": 1.0, "curtain": false, "extras": false, "disc": true, "crowd_m": 120.0},
	{"full": 4, "lights": 0, "sparks": 60, "detail": 1.0, "curtain": true, "extras": false, "disc": true, "crowd_m": 160.0},
	{"full": 8, "lights": 2, "sparks": 150, "detail": 1.0, "curtain": true, "extras": true, "disc": true, "crowd_m": 200.0},
	{"full": 16, "lights": 6, "sparks": 400, "detail": 1.0, "curtain": true, "extras": true, "disc": true, "crowd_m": 260.0},
]
const FULL_RANGE_M: float = 45.0
const WAR_FULL: int = 3
const WAR_SPARK_SHARE: float = 0.25
const OTHERS_BRIGHTNESS: float = 0.6
const KEEP_BONUS: float = 0.8   # a full effect stays full until another is clearly closer

static func limits(eff: Dictionary) -> Dictionary:
	var tier: int = clampi(int(eff.get("vfx_tier", 2)), 0, TIERS.size() - 1)
	var out: Dictionary = TIERS[tier].duplicate()
	out["tier"] = tier
	out["war"] = bool(eff.get("smart_war_override_active", false))
	if bool(out["war"]):
		out["full"] = mini(int(out["full"]), WAR_FULL)
		out["lights"] = 0
		out["sparks"] = int(float(int(out["sparks"])) * WAR_SPARK_SHARE)
		out["extras"] = false
		out["curtain"] = false
		out["disc"] = false
	return out

static func brightness(relation: int, war: bool, is_council: bool) -> float:
	if relation == Relation.SELF or (is_council and not war):
		return 1.0
	return OTHERS_BRIGHTNESS

static func score(relation: int, is_council: bool, distance: float, was_full: bool) -> float:
	var group: int = 5
	match relation:
		Relation.SELF:
			group = 0
		Relation.TARGET:
			group = 1
		Relation.ATTACKER:
			group = 2
		_:
			group = 3 if is_council else (4 if relation == Relation.PARTY else 5)
	return float(group) * 10000.0 + distance * (KEEP_BONUS if was_full else 1.0)

## Gives every entry a "mode". Entries need: relation, council, distance, mode (the current one).
## An entry with "locked" (a force that already started) keeps its mode and its share of the full effects.
static func assign(entries: Array[Dictionary], lim: Dictionary) -> void:
	for e: Dictionary in entries:
		e["score"] = score(int(e["relation"]), bool(e["council"]), float(e["distance"]), int(e["mode"]) == Mode.FULL)
	entries.sort_custom(func(a: Dictionary, b: Dictionary) -> bool: return float(a["score"]) < float(b["score"]))
	var left: int = int(lim["full"])
	for e: Dictionary in entries:
		left -= 1 if int(e.get("locked", Mode.NONE)) == Mode.FULL else 0
	for e: Dictionary in entries:
		if e.has("locked"):
			e["mode"] = e["locked"]
			continue
		var dist: float = float(e["distance"])
		# In war a full race skill circle is only for yourself: it is the largest effect on the ground.
		var ring: bool = bool(lim["war"]) and str(e.get("kind", "")) == "skill" and int(e["relation"]) != Relation.SELF
		if left > 0 and dist <= FULL_RANGE_M and not ring:
			e["mode"] = Mode.FULL
			left -= 1
		else:
			e["mode"] = Mode.CROWD if dist <= float(lim["crowd_m"]) else Mode.NONE
