class_name MacroWindow
extends RefCounted
## Auto-potion rules and the macro editor. The macros live in `ui/macro_store.gd`, the rules in `ui/potion_store.gd`.

const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")
const Store: GDScript = preload("res://scripts/ui/macro_store.gd")
const Potions: GDScript = preload("res://scripts/ui/potion_store.gd")
const HOLD_H: float = 330.0
## Pictures the player can choose for a macro, next to the ones of its own steps.
const CHOICES: Array[String] = ["pic:macro", "pic:chat", "pic:skill", "pic:melee", "pic:range", "pic:ether", "pic:foe", "pic:social", "pic:animus", "pic:char", "pic:leader", "pic:war", "pic:sun", "pic:moon", "pic:storm", "pic:snow", "pic:ecl", "cell:41", "cell:44", "cell:47", "cell:48", "cell:49", "cell:18", "cell:22", "cell:50", "cell:79"]

var panel: PanelContainer = null
var active_tab: String = "MACRO"

var _data: RefCounted = Store.new()
var _rules: RefCounted = Potions.new()
var _win: Dictionary = {}
var _tabs: Dictionary = {}
var _potion_box: VBoxContainer = null
var _macro_box: HBoxContainer = null
var _list: VBoxContainer = null
var _edit: VBoxContainer = null
var _potion_foot: HBoxContainer = null
var _macro_foot: HBoxContainer = null
var _master: Button = null
var _status: Label = null
var _rule_list: VBoxContainer = null
var _add_rule: Button = null
## The potion slot and the countdown text of each rule.
var _clocks: Array[Array] = []
var _clock_wait: float = 0.0
var _changed: Callable = Callable()
var _links: Node = null
var _picked: int = 0
## What the right side shows: steps, or a picker (icon, skill, potion, slot).
var _view: String = "steps"
var _delete: Button = null

## `changed` gets the rule store, for the auto-potion slots. `links` is the Link Board: macros can be dragged onto it.
func build(parent_root: Control, changed: Callable, links: Node) -> void:
	_changed = changed
	_links = links
	_win = Kit.window(parent_root, "MacroWindowPanel", "macro", "Macro & Auto-Potion", 640.0, Vector2(500.0, -190.0))
	panel = _win["panel"]
	var body: VBoxContainer = _win["body"]
	_tabs = Kit.tabs(body, [["MACRO", "Macros"], ["POTION", "Auto-potion"]], func(id: String) -> void:
		active_tab = id
		_view = "steps"
		refresh_ui()
		Kit.fit(panel)
	)
	_potion_box = Kit.col(body, 8)
	Kit.label(_potion_box, "Each bar uses the first rule from the top that fits. Potions raise the bars on this computer only, until the server sends the real bag.", &"RfMuted", true)
	_rule_list = Kit.scroll(_potion_box, HOLD_H - 12.0)
	_macro_box = Kit.row(body, 14)
	_list = Kit.scroll(_macro_box, HOLD_H)
	var list_box: Control = _list.get_parent() as Control
	list_box.size_flags_horizontal = Control.SIZE_FILL
	list_box.custom_minimum_size.x = 206.0
	_edit = Kit.col(_macro_box, 8)
	Kit.wide(_edit)

	_potion_foot = Kit.wide(Kit.row(_win["foot"], 10))
	_master = Kit.toggle(_potion_foot, true, func(on: bool) -> void: _rules.call("set_enabled", on))
	Kit.label(_potion_foot, "Auto-potion")
	_status = Kit.label(_potion_foot, "", &"RfMuted")
	Kit.gap(_potion_foot)
	Kit.button(_potion_foot, "Test: lose 60%", func() -> void:
		ClientSession.adjust_local_vitals(-int(ClientSession.local_max_hp * 0.6), -int(ClientSession.local_max_fp * 0.6), -int(ClientSession.local_max_sp * 0.6), 0)
	).tooltip_text = "Lowers your own bars on this computer, to try the auto-potion"
	_add_rule = Kit.button(_potion_foot, "Add rule", func() -> void: _rules.call("add"), &"RfPrimary")

	_macro_foot = Kit.wide(Kit.row(_win["foot"], 8))
	Kit.button(_macro_foot, "New", func() -> void: _pick_new(int(_data.call("add"))))
	Kit.button(_macro_foot, "Copy", func() -> void:
		if not _rec().is_empty():
			_pick_new(int(_data.call("add", _rec())))
	)
	_delete = Kit.button(_macro_foot, "Delete", _ask_delete)
	Kit.gap(_macro_foot)
	Kit.button(_macro_foot, "Test", func() -> void: run_macro(_picked), &"RfPrimary").tooltip_text = "Runs the macro once"

	_data.connect("changed", _on_changed)
	_data.call("setup", _links)
	_rules.connect("changed", func() -> void: refresh_ui.call_deferred())
	_rules.call("setup")
	refresh_ui()

func get_store() -> RefCounted:
	return _data

func get_rules() -> RefCounted:
	return _rules

func set_key(key: String) -> void:
	Kit.set_key(_win, key)

func get_macros() -> Array[Dictionary]:
	return _data.call("all")

func run_macro(id: int) -> void:
	_data.call("run", id)

func _rec() -> Dictionary:
	var n: int = int(_data.call("at", _picked))
	return get_macros()[n] if n >= 0 else {}

func _on_changed() -> void:
	_links.call("refresh") # Names and pictures on the bar.
	refresh_ui.call_deferred()

func _pick_new(id: int) -> void:
	if id >= 0:
		_picked = id
		_view = "steps"
		refresh_ui.call_deferred()

## Two clicks, because the macro also leaves the board.
func _ask_delete() -> void:
	if _delete.text == "Delete":
		_delete.text = "Sure?"
		panel.get_tree().create_timer(3.0).timeout.connect(func() -> void: _delete.text = "Delete")
		return
	_delete.text = "Delete"
	var n: int = int(_data.call("at", _picked))
	_data.call("remove", _picked)
	var left: Array[Dictionary] = get_macros()
	_picked = int(left[clampi(n, 0, left.size() - 1)]["id"]) if not left.is_empty() else -1

# --- Auto-potion --------------------------------------------------------------

func _fill_rules() -> void:
	Kit.clear(_rule_list)
	_clocks.clear()
	var rules: Array[Dictionary] = _rules.get("rules")
	for n: int in range(rules.size()):
		_fill_rule(n, rules[n])
	if rules.is_empty():
		Kit.label(_rule_list, "No rules. Press Add rule.", &"RfMuted", true)
	_add_rule.disabled = rules.size() >= Potions.MAX_RULES

func _fill_rule(n: int, rec: Dictionary) -> void:
	var line: HBoxContainer = Kit.item(_rule_list)
	var num: Label = Kit.label(line, str(n + 1), &"RfNumMuted")
	num.custom_minimum_size.x = 16.0
	num.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	var box: VBoxContainer = Kit.col(line, 6)
	Kit.wide(box)

	# Which bar, with which potion.
	var top: HBoxContainer = Kit.row(box, 5)
	for bar: String in Potions.BARS:
		_choice(top, bar, bar == str(rec["bar"]), func() -> void: _rules.call("put", n, "bar", bar))
	var space: Control = Control.new()
	space.custom_minimum_size.x = 4.0
	top.add_child(space)
	var used: Button = null
	for cell: int in Potions.potions_for(str(rec["bar"])):
		var p: Dictionary = Store.potion(cell)
		var s: Button = Kit.slot(top, 32.0, Kit.icon(cell), "%s\n+%d %s" % [p["name"], int(p["amount"]), p["bar"]])
		s.pressed.connect(func() -> void: _rules.call("put", n, "cell", cell))
		s.set("selected", cell == int(rec["cell"]))
		if cell == int(rec["cell"]):
			used = s
	Kit.wide(Kit.label(top, str(Store.potion(int(rec["cell"]))["name"]), &"RfMuted"))
	_sign(top, "up", "Earlier", func() -> void: _rules.call("move", n, -1))
	_sign(top, "down", "Later", func() -> void: _rules.call("move", n, 1))
	_sign(top, "x", "Remove this rule", func() -> void: _rules.call("remove", n))

	# When, and how long it rests afterwards.
	var low: HBoxContainer = Kit.row(box, 5)
	var kind: String = rec["when"]
	for def: Array in [["percent", "Under %"], ["amount", "Under amount"], ["every", "Every"]]:
		_choice(low, def[1], def[0] == kind, func() -> void: _rules.call("put", n, "when", def[0]))
	var span: Array = Potions.RANGES[kind]
	_number(low, n, "value", float(span[2]), 0, {"percent": "%", "every": "s"}.get(kind, ""))
	Kit.gap(low)
	if kind != "every":
		Kit.label(low, "Wait", &"RfMuted").tooltip_text = "Rest after a potion of this rule"
		_number(low, n, "pause", 0.5, 1, "s")

	var end: VBoxContainer = Kit.col(line, 4)
	end.custom_minimum_size.x = 46.0
	end.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	var on: Button = Kit.toggle(end, bool(rec["on"]), func(v: bool) -> void: _rules.call("put", n, "on", v))
	on.size_flags_horizontal = Control.SIZE_SHRINK_CENTER
	var left: Label = Kit.label(end, "", &"RfNum")
	left.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	_clocks.append([used, left])

func _choice(parent: Node, text: String, on: bool, pressed: Callable) -> void:
	var b: Button = Kit.button(parent, text, pressed, &"RfSeg")
	b.toggle_mode = true
	b.set_pressed_no_signal(on)

## Minus, a number that can be typed, plus, and the unit. `key` is "value" or "pause" of rule `n`.
func _number(parent: Node, n: int, key: String, step: float, digits: int, unit: String) -> void:
	var read: Callable = func() -> float: return float((_rules.get("rules") as Array)[n][key])
	Kit.button(parent, "−", func() -> void: _rules.call("put", n, key, read.call() - step), &"RfMini").custom_minimum_size = Vector2(22.0, 22.0)
	var e: LineEdit = LineEdit.new()
	e.text = String.num(read.call(), digits)
	e.max_length = 6
	e.alignment = HORIZONTAL_ALIGNMENT_CENTER
	e.custom_minimum_size = Vector2(64.0, 28.0)
	e.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	e.text_changed.connect(func(text: String) -> void:
		var typed: String = text.strip_edges().replace(",", ".")
		if typed.is_valid_float():
			_rules.call("put", n, key, typed.to_float(), true)
	)
	e.text_submitted.connect(func(_t: String) -> void: e.release_focus())
	e.focus_exited.connect(func() -> void:
		if not e.is_queued_for_deletion():
			_rules.call("touch") # Shows the number that is really used.
	)
	parent.add_child(e)
	Kit.button(parent, "+", func() -> void: _rules.call("put", n, key, read.call() + step), &"RfMini").custom_minimum_size = Vector2(22.0, 22.0)
	if not unit.is_empty():
		Kit.label(parent, unit, &"RfMuted")

func tick(delta: float) -> void:
	_data.call("tick", delta)
	_rules.call("tick", delta, func(cell: int) -> void: _data.call("drink", cell))
	_clock_wait -= delta
	if _clock_wait <= 0.0 and active_tab == "POTION" and panel.visible:
		_clock_wait = 0.1
		_show_clocks()

func _show_clocks() -> void:
	_status.text = "used %d time%s" % [int(_rules.get("used")), "" if int(_rules.get("used")) == 1 else "s"]
	for n: int in range(_clocks.size()):
		var left: float = float(_rules.call("left", n))
		(_clocks[n][0] as Button).call("set_cooldown", left)
		(_clocks[n][1] as Label).text = "%.1f s" % left if left > 0.05 else ("ready" if bool(_rules.call("is_active", n)) else "off")

func refresh_ui() -> void:
	if panel == null:
		return
	Kit.pick(_tabs, active_tab)
	(_tabs["MACRO"] as Button).text = "Macros %d" % get_macros().size()
	var on_macros: bool = active_tab == "MACRO"
	_potion_box.visible = not on_macros
	_potion_foot.visible = not on_macros
	_macro_box.visible = on_macros
	_macro_foot.visible = on_macros
	_master.set_pressed_no_signal(bool(_rules.get("enabled")))
	if on_macros:
		_fill_list()
		_fill_edit()
	else:
		_fill_rules()
		_show_clocks()
	if _changed.is_valid():
		_changed.call(_rules)

# --- Macros: list on the left -------------------------------------------------

func _fill_list() -> void:
	Kit.clear(_list)
	for rec: Dictionary in get_macros():
		var id: int = rec["id"]
		var line: HBoxContainer = Kit.item(_list, id == _picked, func() -> void: _pick_new(id))
		line.add_theme_constant_override("separation", 8)
		var link: Dictionary = {"t": "macro", "i": id}
		var s: Button = _art_slot(line, 32.0, _links.call("art", link), "Drag it to the quickbar or the Link Board")
		s.pressed.connect(func() -> void: _pick_new(id))
		_links.call("offer", s, link)
		var count: int = (rec["steps"] as Array).size()
		Kit.name_block(line, str(rec["name"]), "%d step%s" % [count, "" if count == 1 else "s"])
	if get_macros().is_empty():
		Kit.label(_list, "No macros. Press New.", &"RfMuted", true)

# --- Macros: editor on the right ----------------------------------------------

func _show_view(id: String) -> void:
	_view = "steps" if _view == id else id
	refresh_ui.call_deferred()

func _fill_edit() -> void:
	Kit.clear(_edit)
	var rec: Dictionary = _rec()
	if rec.is_empty():
		Kit.label(_edit, "Choose a macro on the left, or make a new one.", &"RfMuted", true)
		return
	var top: HBoxContainer = Kit.row(_edit, 8)
	var face: Button = _art_slot(top, 44.0, _links.call("macro_art", rec), "Choose a picture")
	face.set("selected", _view == "icon")
	face.pressed.connect(_show_view.bind("icon"))
	var title: LineEdit = LineEdit.new()
	title.text = str(rec["name"])
	title.placeholder_text = "Name"
	title.max_length = Store.NAME_LENGTH
	title.custom_minimum_size.y = 32.0
	title.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	Kit.wide(title)
	title.text_changed.connect(func(text: String) -> void:
		rec["name"] = text
		_data.call("touch", true)
	)
	title.text_submitted.connect(func(_t: String) -> void: title.release_focus())
	title.focus_exited.connect(func() -> void: _data.call("touch"))
	top.add_child(title)
	_sign(top, "up", "Move the macro up", func() -> void: _data.call("move", _picked, -1))
	_sign(top, "down", "Move the macro down", func() -> void: _data.call("move", _picked, 1))

	var hold: VBoxContainer = Kit.scroll(_edit, HOLD_H - 44.0 - 38.0 - 16.0)
	match _view:
		"icon":
			_fill_icons(hold, rec)
		"skill":
			_fill_skills(hold)
		"potion":
			_fill_potions(hold)
		"slot":
			_fill_slots(hold)
		_:
			_fill_steps(hold, rec)
	var adds: HBoxContainer = Kit.row(_edit, 5)
	Kit.label(adds, "Add", &"RfMuted")
	for def: Array in [["skill", "Skill"], ["potion", "Potion"], ["slot", "Link slot"]]:
		var id: String = def[0]
		var b: Button = Kit.button(adds, str(def[1]), _show_view.bind(id), &"RfSeg")
		b.toggle_mode = true
		b.set_pressed_no_signal(_view == id)
	Kit.button(adds, "Wait", func() -> void: _add_step({"do": "wait", "sec": 1.0}), &"RfSeg")
	Kit.button(adds, "Chat line", func() -> void: _add_step({"do": "chat", "to": "PARTY", "text": ""}), &"RfSeg")

func _add_step(step: Dictionary) -> void:
	_view = "steps"
	_data.call("add_step", _picked, step)

## Small text button for up, down and delete.
func _sign(parent: Node, id: String, tip: String, pressed: Callable) -> void:
	var b: Button = Kit.button(parent, {"up": "▲", "down": "▼"}.get(id, ""), pressed, &"RfMini", "x" if id == "x" else "")
	b.custom_minimum_size = Vector2(24.0, 24.0)
	b.tooltip_text = tip
	if id == "x":
		b.icon_alignment = HORIZONTAL_ALIGNMENT_CENTER
		b.add_theme_constant_override("icon_max_width", 12)

func _fill_steps(hold: VBoxContainer, rec: Dictionary) -> void:
	var steps: Array = rec["steps"]
	if steps.is_empty():
		Kit.label(hold, "No steps yet. Add a skill, a potion, a waiting time or a chat line below. The steps run once, from top to bottom.", &"RfMuted", true)
	for n: int in range(steps.size()):
		var step: Dictionary = steps[n]
		var line: HBoxContainer = Kit.item(hold)
		line.add_theme_constant_override("separation", 7)
		var num: Label = Kit.label(line, str(n + 1), &"RfNumMuted")
		num.custom_minimum_size.x = 16.0
		match str(step["do"]):
			"use":
				_art_slot(line, 30.0, _links.call("art", step["link"]))
				Kit.wide(Kit.label(line, str(_links.call("title", step["link"]))))
			"slot":
				var link: Dictionary = (_links.get("links") as Array)[int(step["n"])]
				_art_slot(line, 30.0, _links.call("art", link))
				var key: String = str(_links.call("key_name", int(step["n"]))).replace("A", "Alt+")
				Kit.wide(Kit.label(line, "Link slot %s" % (key if not key.is_empty() else str(int(step["n"]) + 1))))
			"potion":
				Kit.slot(line, 30.0, Kit.icon(int(step["cell"])))
				Kit.wide(Kit.label(line, str(Store.potion(int(step["cell"]))["name"])))
			"wait":
				_art_slot(line, 30.0, [Kit.line_icon("wait"), true])
				Kit.wide(Kit.label(line, "Wait"))
				Kit.button(line, "−", func() -> void: _change_wait(step, -0.5), &"RfMini").custom_minimum_size = Vector2(22.0, 22.0)
				var sec: Label = Kit.label(line, "%.1f s" % float(step["sec"]), &"RfNum")
				sec.custom_minimum_size.x = 44.0
				sec.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
				Kit.button(line, "+", func() -> void: _change_wait(step, 0.5), &"RfMini").custom_minimum_size = Vector2(22.0, 22.0)
			"chat":
				_art_slot(line, 30.0, [Kit.line_icon("chat"), true])
				Kit.button(line, str(step["to"]).capitalize(), func() -> void:
					step["to"] = Store.CHANNELS[(Store.CHANNELS.find(str(step["to"])) + 1) % Store.CHANNELS.size()]
					_data.call("touch")
				, &"RfSeg").tooltip_text = "Change the channel"
				var text: LineEdit = LineEdit.new()
				text.text = str(step["text"])
				text.placeholder_text = "Your text"
				text.max_length = Store.CHAT_LENGTH
				text.custom_minimum_size.y = 28.0
				Kit.wide(text)
				text.text_changed.connect(func(t: String) -> void:
					step["text"] = t
					_data.call("touch", true)
				)
				text.text_submitted.connect(func(_t: String) -> void: text.release_focus())
				line.add_child(text)
		_sign(line, "up", "Earlier", func() -> void: _data.call("move_step", _picked, n, -1))
		_sign(line, "down", "Later", func() -> void: _data.call("move_step", _picked, n, 1))
		_sign(line, "x", "Remove this step", func() -> void: _data.call("remove_step", _picked, n))

func _change_wait(step: Dictionary, by: float) -> void:
	step["sec"] = clampf(snappedf(float(step["sec"]) + by, 0.5), 0.5, 60.0)
	_data.call("touch")

func _cells(hold: VBoxContainer, title: String) -> Control:
	Kit.label(hold, title, &"RfMuted")
	return Kit.flow(hold, 4)

func _fill_icons(hold: VBoxContainer, rec: Dictionary) -> void:
	var flow: Control = _cells(hold, "Picture of this macro")
	var ids: Array[String] = [""]
	for step: Dictionary in rec["steps"]:
		if str(step["do"]) == "use":
			ids.append("%s:%d" % [step["link"]["t"], int(step["link"]["i"])])
	ids.append_array(CHOICES)
	for id: String in ids:
		var look: Dictionary = {"icon": id, "steps": rec["steps"]}
		var s: Button = _art_slot(flow, 38.0, _links.call("macro_art", look), "Automatic: the picture of the first step" if id.is_empty() else "")
		s.set("selected", str(rec["icon"]) == id)
		s.pressed.connect(func() -> void:
			rec["icon"] = id
			_view = "steps"
			_data.call("touch")
		)

func _fill_skills(hold: VBoxContainer) -> void:
	var groups: Array[Array] = [["Own actions", "base", range(8)], ["Skills", "skill", ClientSession.skill_catalog], ["Forces", "force", ClientSession.force_catalog]]
	for g: Array in groups:
		if (g[2] as Array).is_empty():
			continue
		var flow: Control = _cells(hold, str(g[0]))
		for entry: Variant in g[2]:
			var link: Dictionary = {"t": g[1], "i": int(entry) if g[1] == "base" else int(entry.get("index", -1))}
			var s: Button = _art_slot(flow, 34.0, _links.call("art", link), str(_links.call("title", link)))
			s.pressed.connect(func() -> void: _add_step({"do": "use", "link": link}))

func _fill_potions(hold: VBoxContainer) -> void:
	Kit.label(hold, "Potions raise the bars on this computer only, until the server sends the real bag.", &"RfMuted", true)
	for p: Dictionary in Store.POTIONS:
		var line: HBoxContainer = Kit.item(hold, false, func() -> void: _add_step({"do": "potion", "cell": int(p["cell"])}))
		Kit.picture(line, Kit.icon(int(p["cell"])), 28.0)
		Kit.wide(Kit.label(line, str(p["name"])))
		Kit.label(line, "+%d %s" % [int(p["amount"]), p["bar"]], &"RfNum")

func _fill_slots(hold: VBoxContainer) -> void:
	Kit.label(hold, "The step uses whatever is on this place of the Link Board", &"RfMuted", true)
	var grid: GridContainer = Kit.grid(hold, 10, 3)
	var links: Array = _links.get("links")
	for n: int in range(links.size()):
		var is_macro: bool = str(links[n].get("t", "")) == "macro"
		var s: Button = _art_slot(grid, 32.0, _links.call("art", links[n]), "A macro cannot start a macro" if is_macro else str(_links.call("title", links[n])))
		s.set("key_text", _links.call("key_name", n))
		s.set("dim", is_macro)
		s.disabled = is_macro
		s.pressed.connect(func() -> void: _add_step({"do": "slot", "n": n}))

## A slot with a picture from the link store: [picture, is a line sign].
static func _art_slot(parent: Node, px: float, picture: Array, tip: String = "") -> Button:
	var s: Button = Kit.slot(parent, px, picture[0], tip)
	s.set("line_art", bool(picture[1]))
	return s
