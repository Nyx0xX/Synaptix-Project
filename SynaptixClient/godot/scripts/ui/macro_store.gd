extends RefCounted
## The player's macros: a name, a picture and a list of steps. One start runs the steps once, from the first to the last.
## - A macro is `{"id", "name", "icon", "steps"}`. The id never changes, so links on the board stay right after moving or deleting.
## - Steps: `use` (a link: own action, skill or force), `slot` (a place on the Link Board), `potion`, `wait` (seconds), `chat`.
## - No step can start a macro, so nothing runs in circles. A running macro ignores a second start.
## - Saved per character on this computer.

signal changed
signal said(title: String, text: String)

const ChatGuard: GDScript = preload("res://scripts/ui/chat_guard.gd")
const Text: GDScript = preload("res://scripts/ui/text.gd")
const SAVE_PATH: String = "user://macros.cfg"
const MAX_MACROS: int = 40
const MAX_STEPS: int = 12
const NAME_LENGTH: int = 24
const CHAT_LENGTH: int = 90
const CHANNELS: Array[String] = ["NORMAL", "PARTY", "GUILD", "RACE"]
## Potions of the original game: cell in the icon atlas, bar, amount.
const POTIONS: Array[Dictionary] = [
	{"cell": 41, "bar": "HP", "amount": 5000, "name": "Bless HP Potion 5000"},
	{"cell": 42, "bar": "HP", "amount": 3000, "name": "Bless HP Potion 3000"},
	{"cell": 43, "bar": "HP", "amount": 1000, "name": "Bless HP Potion 1000"},
	{"cell": 44, "bar": "FP", "amount": 2500, "name": "Aid FP Potion 2500"},
	{"cell": 45, "bar": "FP", "amount": 1000, "name": "Aid FP Potion 1000"},
	{"cell": 47, "bar": "SP", "amount": 800, "name": "Care Stamina Potion 800"},
]

var macros: Array[Dictionary] = []
var _links: Node = null
var _owner_name: String = ""
var _runs: Array[Dictionary] = []

func setup(links: Node) -> void:
	_links = links
	_load(ClientSession.local_char_name)
	ClientSession.identity_changed.connect(func(who: String, _lv: int, _f: String, _p: String) -> void:
		if who != _owner_name:
			_load(who)
	)

## The ten macros of the first version, now free to change or delete. "Quick Loot Sweep" and "Emergency Recall" sent
## commands nobody answers, so Attack and Defence took their places.
static func examples() -> Array[Dictionary]:
	var rows: Array[Array] = [
		["HP potion", [_potion(41)]],
		["FP potion", [_potion(44)]],
		["SP potion", [_potion(47)]],
		["Combat Buff Cycle", [_own(3)]],
		["Primary Slash", [_own(0)]],
		["Force Burst", [_own(1)]],
		["Tactical Guard", [_own(2)]],
		["Attack", [_own(0), _wait(1.0), _own(1)]],
		["Party Assist Call", [{"do": "chat", "to": "PARTY", "text": "Focusing primary target!"}]],
		["Defence", [_own(4), _wait(0.5), _own(2)]],
	]
	var out: Array[Dictionary] = []
	for i: int in range(rows.size()):
		out.append({"id": i, "name": rows[i][0], "icon": "", "steps": rows[i][1]})
	return out

static func _own(i: int) -> Dictionary:
	return {"do": "use", "link": {"t": "base", "i": i}}

static func _potion(cell: int) -> Dictionary:
	return {"do": "potion", "cell": cell}

static func _wait(sec: float) -> Dictionary:
	return {"do": "wait", "sec": sec}

static func potion(cell: int) -> Dictionary:
	for rec: Dictionary in POTIONS:
		if int(rec["cell"]) == cell:
			return rec
	return POTIONS[0]

func all() -> Array[Dictionary]:
	return macros

func at(id: int) -> int:
	for n: int in range(macros.size()):
		if int(macros[n]["id"]) == id:
			return n
	return -1

# --- Changing -----------------------------------------------------------------

func add(source: Dictionary = {}) -> int:
	if macros.size() >= MAX_MACROS:
		said.emit("Macro list is full", "%d macros are the limit." % MAX_MACROS)
		return -1
	var id: int = 0
	for rec: Dictionary in macros:
		id = maxi(id, int(rec["id"]) + 1)
	var made: Dictionary = source.duplicate(true) if not source.is_empty() else {"name": "New macro", "icon": "", "steps": []}
	if not source.is_empty():
		made["name"] = (str(made["name"]).left(NAME_LENGTH - 5) + " copy")
	made["id"] = id
	macros.insert(at(int(source["id"])) + 1 if not source.is_empty() else macros.size(), made)
	touch()
	return id

func remove(id: int) -> void:
	if at(id) < 0:
		return
	macros.remove_at(at(id))
	_runs = _runs.filter(func(run: Dictionary) -> bool: return int(run["id"]) != id)
	_links.call("drop_macro", id)
	touch()

func move(id: int, by: int) -> void:
	var from: int = at(id)
	var to: int = clampi(from + by, 0, macros.size() - 1)
	if from >= 0 and from != to:
		var rec: Dictionary = macros[from]
		macros.remove_at(from)
		macros.insert(to, rec)
		touch()

func add_step(id: int, step: Dictionary) -> void:
	var steps: Array = macros[at(id)]["steps"]
	if steps.size() >= MAX_STEPS:
		said.emit("Macro is full", "%d steps are the limit." % MAX_STEPS)
		return
	steps.append(step)
	touch()

func remove_step(id: int, n: int) -> void:
	(macros[at(id)]["steps"] as Array).remove_at(n)
	touch()

func move_step(id: int, n: int, by: int) -> void:
	var steps: Array = macros[at(id)]["steps"]
	var to: int = clampi(n + by, 0, steps.size() - 1)
	if to != n:
		var step: Dictionary = steps[n]
		steps.remove_at(n)
		steps.insert(to, step)
		touch()

## After any change of a macro. `quiet` = a text is being typed, so the lists stay as they are.
func touch(quiet: bool = false) -> void:
	save()
	if not quiet:
		changed.emit()

# --- Saving -------------------------------------------------------------------

func _load(who: String) -> void:
	_owner_name = who
	_runs.clear()
	macros = examples()
	var cfg: ConfigFile = ConfigFile.new()
	if cfg.load(SAVE_PATH) == OK and cfg.has_section_key(who, "macros"):
		var saved: Variant = cfg.get_value(who, "macros", [])
		macros = []
		if saved is Array:
			for raw: Variant in saved:
				var rec: Dictionary = _clean(raw)
				if not rec.is_empty() and at(int(rec["id"])) < 0:
					macros.append(rec)
	changed.emit()

func save() -> void:
	if _owner_name.is_empty():
		return
	var cfg: ConfigFile = ConfigFile.new()
	cfg.load(SAVE_PATH) # Keeps the macros of the other characters.
	cfg.set_value(_owner_name, "macros", macros)
	if cfg.save(SAVE_PATH) != OK:
		push_warning("Macros: could not write %s" % SAVE_PATH)

static func _clean(raw: Variant) -> Dictionary:
	if not raw is Dictionary or not raw.has("id"):
		return {}
	var steps: Array = []
	var given: Variant = raw.get("steps", [])
	if given is Array:
		for step: Variant in given:
			if step is Dictionary and steps.size() < MAX_STEPS:
				var clean: Dictionary = _clean_step(step)
				if not clean.is_empty():
					steps.append(clean)
	return {"id": int(raw["id"]), "name": str(raw.get("name", "Macro")).left(NAME_LENGTH), "icon": str(raw.get("icon", "")), "steps": steps}

static func _clean_step(step: Dictionary) -> Dictionary:
	match str(step.get("do", "")):
		"use":
			var link: Variant = step.get("link", {})
			if link is Dictionary and str(link.get("t", "")) in ["base", "skill", "force"]:
				return {"do": "use", "link": {"t": str(link["t"]), "i": int(link.get("i", 0))}}
		"slot":
			return {"do": "slot", "n": clampi(int(step.get("n", 0)), 0, 49)}
		"potion":
			return {"do": "potion", "cell": int(potion(int(step.get("cell", 0)))["cell"])}
		"wait":
			return {"do": "wait", "sec": clampf(float(step.get("sec", 1.0)), 0.1, 60.0)}
		"chat":
			var to: String = str(step.get("to", "NORMAL"))
			return {"do": "chat", "to": to if CHANNELS.has(to) else "NORMAL", "text": str(step.get("text", "")).left(CHAT_LENGTH)}
	return {}

# --- Running ------------------------------------------------------------------

func is_running(id: int) -> bool:
	return _runs.any(func(run: Dictionary) -> bool: return int(run["id"]) == id)

func run(id: int) -> void:
	var n: int = at(id)
	if n < 0 or is_running(id):
		return
	var steps: Array = macros[n]["steps"]
	if steps.is_empty():
		said.emit(str(macros[n]["name"]), "This macro has no steps yet.")
		return
	var started: Dictionary = {"id": id, "steps": steps.duplicate(true), "next": 0, "wait": 0.0, "name": str(macros[n]["name"])}
	_runs.append(started)
	_advance(started)

func stop(id: int) -> void:
	_runs = _runs.filter(func(run: Dictionary) -> bool: return int(run["id"]) != id)

func tick(delta: float) -> void:
	for started: Dictionary in _runs.duplicate():
		started["wait"] = float(started["wait"]) - delta
		if float(started["wait"]) <= 0.0:
			_advance(started)

func _advance(started: Dictionary) -> void:
	var steps: Array = started["steps"]
	while int(started["next"]) < steps.size():
		var step: Dictionary = steps[int(started["next"])]
		started["next"] = int(started["next"]) + 1
		if str(step["do"]) == "wait":
			started["wait"] = float(step["sec"])
			return
		_do(step, started)
	_runs.erase(started)

func _do(step: Dictionary, started: Dictionary) -> void:
	match str(step["do"]):
		"use":
			_links.call("use_link", step["link"])
		"slot":
			var link: Dictionary = (_links.get("links") as Array)[int(step["n"])]
			if str(link.get("t", "")) == "macro":
				said.emit("Step skipped", "A macro cannot start another macro.")
			else:
				_links.call("use_link", link)
		"potion":
			drink(int(step["cell"]))
		"chat":
			var line: String = str(step["text"])
			if ChatGuard.is_slash(line):
				var why: String = ChatGuard.handle(line)
				if not why.is_empty():
					ClientSession.push_system_chat(Text.t("macro.held", {"name": started["name"], "step": started["next"], "why": Text.t(why)}))
			elif not line.strip_edges().is_empty():
				ClientSession.send_chat_message(str(step["to"]), line)

## Raises the bar on this computer only. The server does not send the real bag yet.
func drink(cell: int) -> void:
	var rec: Dictionary = potion(cell)
	var amount: int = int(rec["amount"])
	match str(rec["bar"]):
		"HP":
			ClientSession.adjust_local_vitals(amount, 0, 0, 0)
		"FP":
			ClientSession.adjust_local_vitals(0, amount, 0, 0)
		"SP":
			ClientSession.adjust_local_vitals(0, 0, amount, 0)
	ClientSession.push_system_chat("%s used, +%d %s." % [rec["name"], amount, rec["bar"]], "COMBAT")
