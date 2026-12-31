extends RefCounted
## The auto-potion rules of one character. Every rule is free: a bar, a potion and one condition.
## - `percent`: the bar is under n percent. `amount`: under a number. `every`: each n seconds, while the bar is not full.
## - Rules are read from top to bottom. Each bar drinks at most one potion at a time: the first rule that fits.
## - After a potion a rule rests for its own waiting time. An `every` rule rests for its interval.
## - Saved per character on this computer.

signal changed
signal drank

const SAVE_PATH: String = "user://auto_potion.cfg"
const MacroStore: GDScript = preload("res://scripts/ui/macro_store.gd")
const BARS: Array[String] = ["HP", "FP", "SP"]
const KINDS: Array[String] = ["percent", "amount", "every"]
## Lowest, highest, step and start value of each condition.
const RANGES: Dictionary = {"percent": [1, 99, 5, 50], "amount": [50, 99999, 500, 5000], "every": [1, 3600, 5, 30]}
const PAUSE_LOW: float = 0.5
const PAUSE_HIGH: float = 600.0
const MAX_RULES: int = 12

var rules: Array[Dictionary] = []
var enabled: bool = true
var used: int = 0
var _left: Array[float] = []
var _owner_name: String = ""

func setup() -> void:
	_load(ClientSession.local_char_name)
	ClientSession.identity_changed.connect(func(who: String, _lv: int, _f: String, _p: String) -> void:
		if who != _owner_name:
			_load(who)
	)

static func examples() -> Array[Dictionary]:
	return [
		{"on": true, "bar": "HP", "cell": 41, "when": "percent", "value": 65, "pause": 2.5},
		{"on": true, "bar": "FP", "cell": 44, "when": "percent", "value": 50, "pause": 2.5},
		{"on": true, "bar": "SP", "cell": 47, "when": "percent", "value": 50, "pause": 2.5},
	]

static func potions_for(bar: String) -> Array[int]:
	var out: Array[int] = []
	for rec: Dictionary in MacroStore.POTIONS:
		if str(rec["bar"]) == bar:
			out.append(int(rec["cell"]))
	return out

# --- Changing -----------------------------------------------------------------

func add() -> bool:
	if rules.size() >= MAX_RULES:
		return false
	rules.append({"on": true, "bar": "HP", "cell": 41, "when": "percent", "value": 50, "pause": 2.5})
	_left.append(0.0)
	touch()
	return true

func remove(n: int) -> void:
	if n >= rules.size():
		return
	rules.remove_at(n)
	_left.remove_at(n)
	touch()

func move(n: int, by: int) -> void:
	if n >= rules.size():
		return
	var to: int = clampi(n + by, 0, rules.size() - 1)
	if to != n:
		var rec: Dictionary = rules[n]
		var rest: float = _left[n]
		rules.remove_at(n)
		_left.remove_at(n)
		rules.insert(to, rec)
		_left.insert(to, rest)
		touch()

## Changes one part of a rule and keeps the others valid. `quiet`: while typing, the window is not built again.
func put(n: int, key: String, value: Variant, quiet: bool = false) -> void:
	if n >= rules.size():
		return
	var rec: Dictionary = rules[n].duplicate()
	rec[key] = value
	if key == "bar":
		rec["cell"] = potions_for(str(value))[0]
	elif key == "when":
		rec["value"] = RANGES[value][3]
	rules[n] = _clean(rec)
	if key in ["on", "when", "value"]:
		_left[n] = float(rules[n]["value"]) if str(rules[n]["when"]) == "every" and rules[n]["on"] else 0.0
	if quiet:
		_save()
	else:
		touch()

func set_enabled(on: bool) -> void:
	enabled = on
	_start_clocks()
	touch()

func touch() -> void:
	_save()
	changed.emit()

## A timer begins with its full interval, so nothing is drunk at the moment of switching it on.
func _start_clocks() -> void:
	_left.clear()
	for rec: Dictionary in rules:
		_left.append(float(rec["value"]) if str(rec["when"]) == "every" else 0.0)

# --- Running ------------------------------------------------------------------

func is_active(n: int) -> bool:
	return enabled and n < rules.size() and bool(rules[n]["on"])

## Seconds until rule `n` may drink again. 0 = ready.
func left(n: int) -> float:
	return _left[n] if is_active(n) else 0.0

## `drink` gets the cell of a potion.
func tick(delta: float, drink: Callable) -> void:
	if not enabled:
		return
	var now: Dictionary = {"HP": ClientSession.local_hp, "FP": ClientSession.local_fp, "SP": ClientSession.local_sp}
	var full: Dictionary = {"HP": ClientSession.local_max_hp, "FP": ClientSession.local_max_fp, "SP": ClientSession.local_max_sp}
	var served: Dictionary = {}
	for n: int in range(rules.size()):
		var rec: Dictionary = rules[n]
		if not bool(rec["on"]):
			continue
		_left[n] = maxf(0.0, _left[n] - delta)
		var bar: String = rec["bar"]
		if _left[n] > 0.0 or served.has(bar) or int(now["HP"]) <= 0 or not _fits(rec, int(now[bar]), int(full[bar])):
			continue
		served[bar] = true
		_left[n] = float(rec["value"]) if str(rec["when"]) == "every" else float(rec["pause"])
		used += 1
		drink.call(int(rec["cell"]))
	if not served.is_empty():
		drank.emit()

static func _fits(rec: Dictionary, now: int, full: int) -> bool:
	if full <= 0 or now >= full:
		return false
	match str(rec["when"]):
		"percent":
			return 100.0 * now / full < float(rec["value"])
		"amount":
			return now < int(rec["value"])
	return true

## Short text for a quickbar slot: 65%, <5k, 30s.
static func short(rec: Dictionary) -> String:
	var value: int = int(rec["value"])
	match str(rec["when"]):
		"percent":
			return "%d%%" % value
		"amount":
			return "<%sk" % str(snappedf(value / 1000.0, 0.1)).trim_suffix(".0") if value >= 1000 else "<%d" % value
	return "%ds" % value

static func sentence(rec: Dictionary) -> String:
	var value: int = int(rec["value"])
	match str(rec["when"]):
		"percent":
			return "%s under %d%%" % [rec["bar"], value]
		"amount":
			return "%s under %d" % [rec["bar"], value]
	return "%s every %d s" % [rec["bar"], value]

# --- Saving -------------------------------------------------------------------

func _load(who: String) -> void:
	_owner_name = who
	rules = examples()
	enabled = true
	var cfg: ConfigFile = ConfigFile.new()
	if cfg.load(SAVE_PATH) == OK and cfg.has_section_key(who, "rules"):
		var saved: Variant = cfg.get_value(who, "rules", [])
		enabled = bool(cfg.get_value(who, "enabled", true))
		rules = []
		if saved is Array:
			for raw: Variant in (saved as Array).slice(0, MAX_RULES):
				if raw is Dictionary:
					rules.append(_clean(raw))
	_start_clocks()
	changed.emit()

func _save() -> void:
	if _owner_name.is_empty():
		return
	var cfg: ConfigFile = ConfigFile.new()
	cfg.load(SAVE_PATH) # Keeps the rules of the other characters.
	cfg.set_value(_owner_name, "rules", rules)
	cfg.set_value(_owner_name, "enabled", enabled)
	if cfg.save(SAVE_PATH) != OK:
		push_warning("Auto-potion: could not write %s" % SAVE_PATH)

static func _clean(raw: Dictionary) -> Dictionary:
	var bar: String = str(raw.get("bar", "HP"))
	bar = bar if BARS.has(bar) else "HP"
	var when: String = str(raw.get("when", "percent"))
	when = when if KINDS.has(when) else "percent"
	var cells: Array[int] = potions_for(bar)
	var cell: int = int(raw.get("cell", 0))
	var span: Array = RANGES[when]
	return {
		"on": bool(raw.get("on", true)), "bar": bar, "cell": cell if cells.has(cell) else cells[0], "when": when,
		"value": clampi(int(raw.get("value", span[3])), span[0], span[1]),
		"pause": clampf(snappedf(float(raw.get("pause", 2.5)), 0.5), PAUSE_LOW, PAUSE_HIGH),
	}
