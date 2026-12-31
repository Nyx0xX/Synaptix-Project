class_name SkillForceWindow
extends RefCounted
## Skills and forces (`ui/windows/skill_force_window.gd`), read from the game's own SkillForce.edf:
## one row per group, one column per tier, details on the right. Drag a skill to the quickbar or the Link Board, or choose it and click a slot on the right.

const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")
const TIERS: Array[String] = ["Basic", "Expert", "Elite", "Master"]
## Name, line icon or element cell offset, and the words that put a force category in this group.
const ELEMENTS: Array[Array] = [
	["Holy", 0, ["holy", "hallowed", "devine", "revival"]],
	["Dark", 5, ["dark", "death", "extinction", "hell"]],
	["Fire", 1, ["fire", "flame", "blaze", "hellfire"]],
	["Aqua", 2, ["aqua", "waterfall", "wave", "flood"]],
	["Terra", 3, ["earth", "stone", "shake", "shinking"]],
	["Wind", 4, ["air", "blast", "tornado", "gravity"]],
]
const ELEMENT_CELL: int = 259
const FAMILIES: Array[Array] = [["MELEE", "Melee", "melee"], ["RANGED", "Ranged", "range"], ["ANY", "Support", "support"]]
const PT: Array[Array] = [["melee", "Melee"], ["range", "Range"], ["force", "Force"], ["defense", "Defense"]]

var panel: PanelContainer = null
var active_tab: String = "SKILL"
var _win: Dictionary = {}
var _tabs: Dictionary = {}
var _matrix: GridContainer = null
var _note: Label = null
var _pt_row: HBoxContainer = null
var _bypass: Button = null
var _side: VBoxContainer = null
var _bar_slots: Array[Button] = []
var _cells: Dictionary = {}
var _shown: String = ""
var _query: String = ""
var _picked: Dictionary = {"SKILL": -1, "FORCE": -1}
var _store: Node = null

func build(parent_root: Control, store: Node) -> void:
	_store = store
	_win = Kit.window(parent_root, "SkillForcePanel", "skill", "Skill & Force", 1136.0, Vector2.ZERO)
	panel = _win["panel"]
	var body: VBoxContainer = _win["body"]
	_tabs = Kit.tabs(body, [["SKILL", "Skills"], ["FORCE", "Forces"]], set_active_tab)
	var line: HBoxContainer = Kit.row(body, 18)
	var left: VBoxContainer = Kit.col(line, 8)
	Kit.wide(left)
	_note = Kit.label(left, "", &"RfMuted", true)
	_matrix = Kit.grid(left, 5, 8)
	_matrix.add_theme_constant_override("v_separation", 10)
	var well: PanelContainer = PanelContainer.new()
	well.theme_type_variation = &"RfWell"
	well.custom_minimum_size.x = 250.0
	line.add_child(well)
	_side = Kit.col(well, 8)
	var foot: HBoxContainer = _win["foot"]
	var find: LineEdit = Kit.search(foot, "Search by name", func(txt: String) -> void:
		_query = txt.strip_edges().to_lower()
		_mark()
	)
	find.size_flags_horizontal = Control.SIZE_FILL
	find.custom_minimum_size.x = 200.0
	_pt_row = Kit.row(foot, 6)
	Kit.gap(foot)
	Kit.label(foot, "Practice: skip requirements", &"RfMuted")
	_bypass = Kit.toggle(foot, ClientSession.practice_bypass_prereqs, func(on: bool) -> void: ClientSession.set_practice_bypass_prereqs(on))
	refresh_content()

func toggle_tab(tab_id: String) -> bool:
	if panel == null:
		return false
	if panel.visible and active_tab == tab_id:
		panel.visible = false
		return false
	active_tab = tab_id
	refresh_content()
	panel.visible = true
	return true

func set_active_tab(tab_id: String) -> void:
	active_tab = tab_id
	refresh_content()

func refresh_hotbar() -> void:
	if not _bar_slots.is_empty():
		_fill_side()

func _catalog() -> Array[Dictionary]:
	return ClientSession.force_catalog if active_tab == "FORCE" else ClientSession.skill_catalog

## [row, column]. Forces have four categories per element, one per tier. Skills carry their tier in the table.
func _place_of(rec: Dictionary) -> Vector2i:
	var tier: int = clampi(int(rec.get("tier_grade", 0)), 0, 3)
	if active_tab == "SKILL":
		for i: int in range(FAMILIES.size()):
			if str(FAMILIES[i][0]) == str(rec.get("weapon_family", "ANY")):
				return Vector2i(i, tier)
		return Vector2i(FAMILIES.size() - 1, tier)
	var cat: String = str(rec.get("category", "")).to_lower()
	# Longest word first, so "hellfire" is not taken for "hell".
	var best: Vector2i = Vector2i(0, tier)
	var length: int = 0
	for i: int in range(ELEMENTS.size()):
		for word: String in ELEMENTS[i][2]:
			if cat.begins_with(word) and word.length() > length:
				best = Vector2i(i, (ELEMENTS[i][2] as Array).find(word))
				length = word.length()
	return best

func _title(rec: Dictionary) -> String:
	var entry: Array = Kit.skill_entry(active_tab == "FORCE", int(rec.get("index", -1)))
	return str(entry[1]) if not entry.is_empty() and not str(entry[1]).is_empty() else str(rec.get("name", ""))

func refresh_content() -> void:
	if panel == null:
		return
	Kit.set_key(_win, Kit.hint("FORCE_WINDOW", "F") if active_tab == "FORCE" else Kit.hint("SKILL_WINDOW", "L"))
	Kit.pick(_tabs, active_tab)
	var list: Array[Dictionary] = _catalog()
	var key: String = "%s%d" % [active_tab, list.size()]
	if key != _shown:
		_shown = key
		_build_matrix(list)
		Kit.fit(panel)
	_bypass.set_pressed_no_signal(ClientSession.practice_bypass_prereqs)
	_bypass.queue_redraw()
	Kit.clear(_pt_row)
	for def: Array in PT:
		var id: String = def[0]
		var b: Button = Kit.button(_pt_row, "%s %d" % [def[1], int(ClientSession.pt_masteries.get(id, 1))], func() -> void: ClientSession.adjust_pt_mastery.call_deferred(id, 10), &"RfSeg")
		b.tooltip_text = "Practice: +10 mastery, only on this computer"
	_mark()
	_fill_side()

func _build_matrix(list: Array[Dictionary]) -> void:
	Kit.clear(_matrix)
	_cells.clear()
	_note.visible = list.is_empty()
	_note.text = "The skill table is not loaded."
	if list.is_empty():
		return
	var is_force: bool = active_tab == "FORCE"
	Kit.label(_matrix, "")
	for tier: String in TIERS:
		var head: Label = Kit.label(_matrix, tier, &"RfMuted")
		head.custom_minimum_size.x = 193.0
	var groups: Array = ELEMENTS if is_force else FAMILIES
	for g: int in range(groups.size()):
		var name_row: HBoxContainer = Kit.row(_matrix, 7)
		name_row.custom_minimum_size.x = 86.0
		if is_force:
			Kit.picture(name_row, Kit.icon(ELEMENT_CELL + int(groups[g][1])), 24.0)
		else:
			Kit.symbol(name_row, str(groups[g][2]), 20.0)
		Kit.label(name_row, str(groups[g][0] if is_force else groups[g][1]), &"RfStrong")
		for t: int in range(TIERS.size()):
			var cell: GridContainer = Kit.grid(_matrix, 4, 3)
			for rec: Dictionary in list:
				if _place_of(rec) != Vector2i(g, t):
					continue
				var idx: int = int(rec.get("index", -1))
				var entry: Array = Kit.skill_entry(is_force, idx)
				var has_art: bool = not entry.is_empty() and int(entry[0]) >= 0
				var s: Button = Kit.slot(cell, 46.0, Kit.icon(int(entry[0])) if has_art else Kit.line_icon("ether" if is_force else str(groups[g][2])), _title(rec))
				s.set("line_art", not has_art) # The original game has no picture for these.
				s.pressed.connect(func() -> void:
					_picked[active_tab] = idx
					_mark()
					_fill_side()
				)
				_store.call("offer", s, {"t": "force" if is_force else "skill", "i": idx})
				_cells[idx] = [s, rec]
	if not _cells.has(_picked[active_tab]):
		_picked[active_tab] = _cells.keys()[0]

func _mark() -> void:
	for idx: int in _cells:
		var s: Button = _cells[idx][0]
		var rec: Dictionary = _cells[idx][1]
		var ok: bool = bool(ClientSession.validate_skill_prerequisites(idx, active_tab == "FORCE").get("allowed", false))
		var hit: bool = _query.is_empty() or (_title(rec) + " " + str(rec.get("name", ""))).to_lower().contains(_query)
		s.set("dim", not ok or not hit)
		s.set("selected", idx == int(_picked[active_tab]))
		s.queue_redraw()

func _fill_side() -> void:
	Kit.clear(_side)
	_bar_slots.clear()
	var idx: int = int(_picked[active_tab])
	if not _cells.has(idx):
		Kit.label(_side, "Choose a skill.", &"RfMuted")
		return
	var is_force: bool = active_tab == "FORCE"
	var rec: Dictionary = _cells[idx][1]
	var entry: Array = Kit.skill_entry(is_force, idx)
	var check: Dictionary = ClientSession.validate_skill_prerequisites(idx, is_force)
	var allowed: bool = bool(check.get("allowed", false))
	var top: HBoxContainer = Kit.row(_side, 10)
	Kit.slot(top, 56.0, Kit.icon(int(entry[0])) if not entry.is_empty() else null)
	var names: VBoxContainer = Kit.col(top, 1)
	Kit.wide(names)
	names.alignment = BoxContainer.ALIGNMENT_CENTER
	Kit.label(names, _title(rec), &"RfName", true)
	Kit.label(names, "%s %s" % [TIERS[_place_of(rec).y], "force" if is_force else "skill"], &"RfMuted")
	var text: String = str(entry[2]) if entry.size() > 2 else ""
	var about: Label = Kit.label(_side, "No description in the client table." if text.length() < 3 else text, &"", true)
	about.custom_minimum_size.y = 74.0
	for pair: Array in [["Group", str(rec.get("category", "—"))], ["Weapon", str(rec.get("weapon_family", "ANY")).capitalize()], ["Mastery needed", "%d PT" % int(rec.get("required_pt", 1))]]:
		var line: HBoxContainer = Kit.row(_side, 8)
		Kit.wide(Kit.label(line, str(pair[0]), &"RfMuted"))
		Kit.label(line, str(pair[1]), &"RfNum")
	Kit.label(_side, "Ready to use" if allowed else str(check.get("reason", "Locked")), &"RfOk" if allowed else &"RfBad", true)
	Kit.rule(_side)
	Kit.label(_side, "Place on row 1", &"RfHead")
	var bar: GridContainer = Kit.grid(_side, 5, 4)
	var me: Dictionary = {"t": "force" if is_force else "skill", "i": idx}
	for n: int in range(10):
		var s: Button = Kit.slot(bar, 40.0)
		_store.call("dress", s, n, true)
		s.tooltip_text = "%s\nClick to put %s here" % [str(_store.call("tip", n)).get_slice("\n", 0), _title(rec)]
		s.set("selected", (_store.get("links") as Array)[n] == me)
		s.pressed.connect(func() -> void: _place.call_deferred(n, me))
		_bar_slots.append(s)
	Kit.label(_side, "Or drag it to any slot of the quickbar or the Link Board.", &"RfMuted", true)

func _place(n: int, link: Dictionary) -> void:
	if bool(_store.call("set_link", n, link)):
		ClientSession.push_system_chat("%s is now on key %s." % [str(_store.call("title", link)), str(_store.call("key_name", n))], "SYSTEM")
