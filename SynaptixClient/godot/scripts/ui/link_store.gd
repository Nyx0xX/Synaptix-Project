extends Node
## The 50 links of the Link Board. The quickbar shows the first rows of the same list, so a change in one shows in the other.
## - A link is `{"t": type, "i": index}`: `base` (the client's eight own actions), `skill` or `force` (SkillForce.edf index), `macro`. Empty = `{}`.
## - Row 1 = `1` to `0`, row 2 = `F1` to `F10`, row 3 = `Alt+1` to `Alt+0`, rows 4 and 5 = mouse only.
## - The first eight slots of `combat_director` stay as they are, because walking up and Ctrl+Space use slot 1.
##   Each other skill gets its own slot behind them, so two links to one skill share one cooldown.
## - Saved per character on this computer. The server still sends an empty board.

signal changed
signal cooled
signal said(title: String, text: String)
signal board_key
signal browser_key

const SkillTargets: GDScript = preload("res://scripts/world/skill_targets.gd")
const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")
const COUNT: int = 50
const ROW: int = 10
const ROWS: int = 5
## The quickbar shows one or two rows. The other links stay on the board, and Alt+1 to Alt+0 still use row 3.
const BAR_ROWS: int = 2
const BASE_COUNT: int = 8
const SAVE_PATH: String = "user://link_board.cfg"
const TYPES: Array[String] = ["base", "skill", "force", "macro"]
## Pictures for the client's own actions that have no row in SkillForce.edf.
const KIND_ICONS: Dictionary = {"gen": 231, "buff_speed": 237, "buff_shield": 229, "heal": 243, "buff_overdrive": 228}

var links: Array[Dictionary] = []
var rows: int = 2
var locked: bool = false
## Pinned = ESC and F12 leave the board open.
var pinned: bool = false
## Swapped = the number keys use row 2 and the F keys row 1.
var swapped: bool = false

var _director: Callable = Callable()
var _run_macro: Callable = Callable()
var _macros: Callable = Callable()
var _slot_of: Dictionary = {}
var _cooldowns: Dictionary = {}
var _owner_name: String = ""
var _using: bool = false

func _enter_tree() -> void:
	add_to_group(&"link_store")

## `director(method, args)` calls the combat director, `macros()` returns the macro records.
func setup(director: Callable, macros: Callable, run_macro: Callable) -> void:
	_director = director
	_macros = macros
	_run_macro = run_macro
	_load(ClientSession.local_char_name)
	ClientSession.identity_changed.connect(func(who: String, _lv: int, _f: String, _p: String) -> void:
		if who != _owner_name:
			_load(who)
	)

# --- Reading ------------------------------------------------------------------

func _defs() -> Array:
	var defs: Variant = _director.call("get_skill_defs", [])
	return defs if defs is Array else []

func _record(link: Dictionary) -> Dictionary:
	if str(link.get("t", "")) in ["skill", "force"]:
		for rec: Dictionary in (ClientSession.force_catalog if link["t"] == "force" else ClientSession.skill_catalog):
			if int(rec.get("index", -1)) == int(link["i"]):
				return rec
	return {}

## The combat entry behind a link, or `{}`.
func _def(link: Dictionary) -> Dictionary:
	var defs: Array = _defs()
	if str(link.get("t", "")) == "base":
		return defs[int(link["i"])] if int(link["i"]) < defs.size() else {}
	var at: int = int(_slot_of.get(_id(link), 0))
	return defs[at - 1] if at > 0 and at <= defs.size() else {}

func _id(link: Dictionary) -> String:
	return "%s:%d" % [link["t"], int(link["i"])]

func macro_record(i: int) -> Dictionary:
	for rec: Dictionary in _macros.call():
		if int(rec["id"]) == i:
			return rec
	return {}

func title(link: Dictionary) -> String:
	match str(link.get("t", "")):
		"base":
			return str(_def(link).get("name", "Action"))
		"macro":
			return str(macro_record(int(link["i"])).get("name", "Macro"))
		"skill", "force":
			var entry: Array = Kit.skill_entry(link["t"] == "force", int(link["i"]))
			var text: String = str(entry[1]) if entry.size() > 1 else ""
			return text if not text.is_empty() else str(_record(link).get("name", "Skill %d" % int(link["i"])))
	return ""

## [picture, is a line icon]
func art(link: Dictionary) -> Array:
	match str(link.get("t", "")):
		"skill", "force":
			return _skill_art(link["t"] == "force", int(link["i"]))
		"base":
			var d: Dictionary = _def(link)
			var kind: String = str(d.get("kind", "gen"))
			if kind in ["skill", "force"]:
				return _skill_art(kind == "force", int(d.get("edf_index", -1)))
			return [Kit.icon(int(KIND_ICONS.get(kind, 231))), false]
		"macro":
			var rec: Dictionary = macro_record(int(link["i"]))
			return macro_art(rec)
	return [null, false]

func _skill_art(is_force: bool, idx: int) -> Array:
	var entry: Array = Kit.skill_entry(is_force, idx)
	if not entry.is_empty() and int(entry[0]) >= 0:
		return [Kit.icon(int(entry[0])), false]
	if is_force:
		return [Kit.line_icon("ether"), true]
	var family: String = str(_record({"t": "skill", "i": idx}).get("weapon_family", "ANY"))
	return [Kit.line_icon(str({"MELEE": "melee", "RANGED": "range"}.get(family, "support"))), true]

## A chosen picture (`cell:41`, `pic:chat` or a link such as `force:3`), or the first step that has one.
func macro_art(rec: Dictionary) -> Array:
	var chosen: String = str(rec.get("icon", ""))
	if not chosen.is_empty():
		var kind: String = chosen.get_slice(":", 0)
		var value: String = chosen.get_slice(":", 1)
		match kind:
			"cell":
				return [Kit.icon(int(value)), false]
			"pic":
				return [Kit.line_icon(value), not Kit.has_pic(value)]
		return art({"t": kind, "i": int(value)})
	for step: Dictionary in rec.get("steps", []):
		match str(step["do"]):
			"use":
				return art(step["link"])
			"potion":
				return [Kit.icon(int(step["cell"])), false]
	var steps: Array = rec.get("steps", [])
	return [Kit.line_icon("chat" if not steps.is_empty() and str(steps[0]["do"]) == "chat" else "macro"), true]

## The first skill of a macro. Its cooldown shows on the macro slot.
func _macro_link(rec: Dictionary) -> Dictionary:
	for step: Dictionary in rec.get("steps", []):
		if str(step["do"]) == "use":
			return step["link"]
	return {}

func key_name(n: int) -> String:
	var row: int = floori(n / float(ROW))
	if swapped and row < 2:
		row = 1 - row
	var at: int = n % ROW
	match row:
		0:
			return str((at + 1) % ROW)
		1:
			return "F%d" % (at + 1)
		2:
			return "A%d" % ((at + 1) % ROW)
	return ""

func tip(n: int) -> String:
	var link: Dictionary = links[n]
	var key: String = key_name(n).replace("A", "Alt+")
	if link.is_empty():
		return "Empty slot%s\nDrag a skill, force, potion or macro here" % ("" if key.is_empty() else "   [%s]" % key)
	var out: String = title(link) + ("" if key.is_empty() else "   [%s]" % key)
	var d: Dictionary = _def(link)
	var is_force: bool = str(link["t"]) == "force" or str(d.get("kind", "")) == "force"
	if link["t"] in ["skill", "force"] or str(d.get("kind", "")) in ["skill", "force"]:
		var idx: int = int(link["i"]) if link["t"] != "base" else int(d.get("edf_index", -1))
		var rec: Dictionary = _record({"t": "force" if is_force else "skill", "i": idx})
		if not rec.is_empty():
			out += "\n%s, needs %d PT" % [str(rec.get("weapon_family", "ANY")).capitalize(), int(rec.get("required_pt", 1))]
		var check: Dictionary = ClientSession.validate_skill_prerequisites(idx, is_force)
		if not bool(check.get("allowed", true)):
			out += "\nLocked: %s" % str(check.get("reason", ""))
	if link["t"] in ["skill", "force"]:
		var aid: Dictionary = SkillTargets.find(is_force, int(link["i"]))
		out += "\nTarget: %s" % ("an enemy" if aid.is_empty() else ("yourself" if str(aid["mode"]) == "self" else "a party member, or yourself"))
	if d.has("fp"):
		out += "\nFP %d   SP %d   Cooldown %.1f s" % [int(d.get("fp", 0)), int(d.get("sp", 0)), float(d.get("cd", 0.0))]
	return out + ("" if locked else "\nDrag to move, right click to clear")

func cooldown(n: int) -> float:
	return _cooldown_of(links[n])

func _cooldown_of(link: Dictionary) -> float:
	match str(link.get("t", "")):
		"base":
			return float(_cooldowns.get(int(link["i"]) + 1, 0.0))
		"skill", "force":
			return float(_cooldowns.get(int(_slot_of.get(_id(link), 0)), 0.0))
		"macro":
			return _cooldown_of(_macro_link(macro_record(int(link["i"]))))
	return 0.0

func update_cooldowns(cds: Dictionary) -> void:
	_cooldowns = cds
	cooled.emit()

# --- Changing -----------------------------------------------------------------

func _may_change() -> bool:
	if locked:
		said.emit("Link Board is locked", "Open the lock at the bottom of the board first.")
	return not locked

func set_link(n: int, link: Dictionary) -> bool:
	if n < 0 or n >= COUNT or not _may_change():
		return false
	links[n] = _clean(link)
	_after_change()
	return true

func swap_links(a: int, b: int) -> void:
	if a == b or not _may_change():
		return
	var kept: Dictionary = links[a]
	links[a] = links[b]
	links[b] = kept
	_after_change()

func set_rows(count: int) -> void:
	rows = clampi(count, 1, BAR_ROWS)
	_after_change()

func set_option(id: StringName, on: bool) -> void:
	set(id, on)
	_after_change()

func reset() -> void:
	if _may_change():
		links = _default_links()
		_after_change()

func _after_change() -> void:
	refresh()
	_save()

## A deleted macro also leaves the board, even when the board is locked.
func drop_macro(id: int) -> void:
	for n: int in range(COUNT):
		if str(links[n].get("t", "")) == "macro" and int(links[n]["i"]) == id:
			links[n] = {}
	_after_change()

## Also after the skill table arrives, because names and pictures come from it.
func refresh() -> void:
	for link: Dictionary in links:
		if str(link.get("t", "")) in ["skill", "force"]:
			_give_slot(link)
	changed.emit()

func _give_slot(link: Dictionary) -> void:
	var id: String = _id(link)
	var defs: Array = _defs()
	if _slot_of.has(id) or defs.size() < BASE_COUNT or _record(link).is_empty():
		return
	var is_force: bool = link["t"] == "force"
	var d: Dictionary = (defs[3 if is_force else 1] as Dictionary).duplicate(true)
	d["slot"] = defs.size() + 1
	d["name"] = title(link)
	d["kind"] = link["t"]
	d["picked"] = true
	d["edf_index"] = int(link["i"])
	d["range_m"] = 22.0 if is_force else 8.5
	d["mult"] = 2.15 if is_force else 1.85
	if not is_force:
		d["skill_id"] = int(link["i"])
	var aid: Dictionary = SkillTargets.find(is_force, int(link["i"]))
	if not aid.is_empty(): # Its own price, for the hover text.
		d["fp"] = aid["fp"]
		d["sp"] = aid["sp"]
		d["cd"] = aid["cd"]
	defs.append(d)
	_slot_of[id] = defs.size()

func _clean(raw: Variant) -> Dictionary:
	if raw is Dictionary and str(raw.get("t", "")) in TYPES:
		var i: int = int(raw.get("i", -1))
		var limit: int = {"base": BASE_COUNT, "macro": 100000}.get(raw["t"], 100000)
		if i >= 0 and i < limit:
			return {"t": str(raw["t"]), "i": i}
	return {}

func _default_links() -> Array[Dictionary]:
	var out: Array[Dictionary] = []
	for n: int in range(COUNT):
		if n < BASE_COUNT:
			out.append({"t": "base", "i": n})
		else:
			out.append({"t": "macro", "i": n - ROW} if n >= ROW and n < ROW * 2 else {})
	return out

func _load(who: String) -> void:
	_owner_name = who
	links = _default_links()
	rows = 2
	locked = false
	pinned = false
	swapped = false
	var cfg: ConfigFile = ConfigFile.new()
	var readable: bool = cfg.load(SAVE_PATH) == OK
	if readable and who == "Nyx" and not cfg.has_section(who): # The practice character had another name before.
		who = "VANGUARD"
	if readable and cfg.has_section(who):
		var saved: Variant = cfg.get_value(who, "links", [])
		if saved is Array and (saved as Array).size() == COUNT:
			for n: int in range(COUNT):
				links[n] = _clean(saved[n])
		rows = clampi(int(cfg.get_value(who, "rows", 2)), 1, BAR_ROWS)
		locked = bool(cfg.get_value(who, "locked", false))
		pinned = bool(cfg.get_value(who, "pinned", false))
		swapped = bool(cfg.get_value(who, "swapped", false))
	refresh()

func _save() -> void:
	if _owner_name.is_empty():
		return
	var cfg: ConfigFile = ConfigFile.new()
	cfg.load(SAVE_PATH) # Keeps the boards of the other characters.
	cfg.set_value(_owner_name, "links", links)
	for id: String in ["rows", "locked", "pinned", "swapped"]:
		cfg.set_value(_owner_name, id, get(id))
	if cfg.save(SAVE_PATH) != OK:
		push_warning("Link Board: could not write %s" % SAVE_PATH)

# --- Using --------------------------------------------------------------------

func use(n: int) -> void:
	if n < 0 or n >= COUNT or _using:
		return
	_using = true
	if str(links[n].get("t", "")) == "macro":
		_run_macro.call(int(links[n]["i"]))
	else:
		use_link(links[n])
	_using = false

## One skill, force or own action. Macros also come here, so a macro can never start a macro.
func use_link(link: Dictionary) -> void:
	match str(link.get("t", "")):
		"base":
			_director.call("trigger_hotbar_slot", [int(link["i"]) + 1])
		"skill", "force":
			_give_slot(link)
			_director.call("trigger_hotbar_slot", [int(_slot_of.get(_id(link), 0))])

## Runs before `_unhandled_input` of every other node, so the bar keys win over the old developer keys.
func _unhandled_key_input(event: InputEvent) -> void:
	var ke: InputEventKey = event as InputEventKey
	if ke == null or not ke.pressed:
		return
	var n: int = -1
	var focus: Control = get_viewport().gui_get_focus_owner()
	var typing: bool = focus is LineEdit or focus is TextEdit
	var code: Key = ke.keycode
	# The travel map is a tool of a game master. This runs before the portal code sees F11.
	if code == KEY_F11 and not (load("res://scripts/ui/gm_gate.gd") as GDScript).call("is_gm"):
		get_viewport().set_input_as_handled()
		return
	if code >= KEY_F1 and code <= KEY_F10 and not ke.alt_pressed and ke.ctrl_pressed == ke.shift_pressed:
		if ke.ctrl_pressed:
			if not ke.echo and _tools_allowed():
				_tool(code)
		else:
			n = int(code - KEY_F1) + (0 if swapped else ROW)
	elif code >= KEY_F1 and code <= KEY_F8 and ke.ctrl_pressed and not ke.alt_pressed:
		n = int(code - KEY_F1) # Ctrl+F1 to Ctrl+F8 of the original game: row 1.
	elif code >= KEY_0 and code <= KEY_9 and not ke.ctrl_pressed and not ke.shift_pressed and not typing:
		n = posmod(int(code - KEY_1), ROW) + (ROW * 2 if ke.alt_pressed else (ROW if swapped else 0))
	elif typing or ke.echo:
		return
	elif code == KEY_BACKSLASH and ke.ctrl_pressed and not ke.shift_pressed and not ke.alt_pressed:
		set_option(&"swapped", not swapped)
		said.emit("Bar rows swapped" if swapped else "Bar rows back to normal", "Number keys use row %d now." % (2 if swapped else 1))
	elif code == KEY_K and not KeybindManager.chatting_mode and not ke.ctrl_pressed and not ke.shift_pressed and not ke.alt_pressed:
		board_key.emit()
	else:
		return
	if n >= 0 and not typing and not ke.echo:
		use(n)
	get_viewport().set_input_as_handled()

func _tools_allowed() -> bool:
	var hud: Node = get_tree().get_first_node_in_group(&"hud_shell")
	return OS.is_debug_build() or (hud != null and bool(hud.call("is_developer_panel_on")))

## The old developer keys F2 to F10, now with Ctrl+Shift.
func _tool(code: Key) -> void:
	# Another race, sex or weapon is a preview of a game master.
	if code in [KEY_F3, KEY_F4, KEY_F7, KEY_F8, KEY_F9] and not (load("res://scripts/ui/gm_gate.gd") as GDScript).call("is_gm"):
		return
	match code:
		KEY_F2:
			ClientSession.request_lobby_overlay()
		KEY_F3:
			ClientSession.cycle_player_preset()
		KEY_F4:
			ClientSession.cycle_talic_tier()
		KEY_F5:
			_tree_call("ChipWarCrowdManager", &"toggle_500_chip_war_simulation", [ClientSession.local_godot_pos])
		KEY_F6:
			GraphicsSettings.request_toggle_panel()
		KEY_F7:
			ClientSession.cycle_weapon_preset()
		KEY_F8:
			_tree_call("", &"_cycle_sky_dome_variant", [])
		KEY_F9:
			browser_key.emit()
		KEY_F10:
			ThemeManager.toggle_theme()

func _tree_call(child: String, method: StringName, args: Array) -> void:
	var client: Node = get_parent().get_parent()
	var node: Node = client if child.is_empty() else client.get_node_or_null(child)
	if node != null and node.has_method(method):
		node.callv(method, args)

# --- Slots on screen ------------------------------------------------------------

## Shows link `n` in a slot button.
func dress(s: Button, n: int, with_key: bool) -> void:
	var picture: Array = art(links[n])
	s.set("line_art", picture[1])
	s.set("key_text", key_name(n) if with_key else "")
	s.set("art", picture[0])
	s.tooltip_text = tip(n)
	s.call("set_cooldown", cooldown(n))

## Click uses the link, drag moves it, right click clears it.
func bind(s: Button, n: int) -> void:
	s.pressed.connect(use.bind(n))
	s.gui_input.connect(func(ev: InputEvent) -> void:
		var mb: InputEventMouseButton = ev as InputEventMouseButton
		if mb != null and mb.pressed and mb.button_index == MOUSE_BUTTON_RIGHT and not links[n].is_empty():
			set_link(n, {})
	)
	s.set_drag_forwarding(
		func(_at: Vector2) -> Variant:
			if links[n].is_empty() or not _may_change():
				return null
			_show_drag(s, links[n])
			return {"link": links[n], "from": n}
	,
		func(_at: Vector2, data: Variant) -> bool: return data is Dictionary and (data as Dictionary).has("link")
	,
		func(_at: Vector2, data: Variant) -> void:
			if int(data["from"]) >= 0:
				swap_links(int(data["from"]), n)
			else:
				set_link(n, data["link"])
	)

## Makes any control a source for a link: skill cells, potions, macros.
func offer(source: Control, link: Dictionary) -> void:
	source.set_drag_forwarding(func(_at: Vector2) -> Variant:
		if not _may_change():
			return null
		_show_drag(source, link)
		return {"link": link, "from": -1}
	, Callable(), Callable())

func _show_drag(source: Control, link: Dictionary) -> void:
	var holder: Control = Control.new()
	var pic: TextureRect = Kit.picture(holder, art(link)[0], 40.0)
	pic.size = Vector2(40.0, 40.0)
	pic.position = Vector2(-20.0, -20.0)
	pic.modulate.a = 0.9
	source.set_drag_preview(holder)
