class_name PartyFrameWindow
extends RefCounted
## Party list on the left (`ui/windows/party_frame.gd`): the other members (up to 11, two columns from six on), the
## loot rule, lock, invite, leave, and the leader's buttons. Invitations and requests to join are asked in a dialog.
## State and requests are the session's (client contract section 7); nothing changes here until the server answers.
## What the server did not send is not shown.

const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")
const Text: GDScript = preload("res://scripts/ui/text.gd")
const Ignore: GDScript = preload("res://scripts/ui/social/ignore_list.gd")
const Dialogs: GDScript = preload("res://scripts/ui/items/item_dialogs.gd")
const Card: GDScript = preload("res://scripts/ui/party_card.gd")
const Items: GDScript = preload("res://scripts/ui/items/item_library.gd")
## From this many others on the list has two columns.
const TWO_FROM: int = 6
const CELL: float = 190.0
const NARROW: float = 250.0
const LOOT: Array[String] = ["killer", "leader", "turns"]

var panel: PanelContainer = null
var _count: Label = null
var _leave: Button = null
var _rules: Control = null
var _loot: Array[Button] = []
var _lock: Button = null
var _disband: Button = null
var _empty: Control = null
var _grid: GridContainer = null
var _dialogs: Control = null
## Invitations and requests to join.
var _card: Control = null
## Who leads, in the head of the frame.
var _crown: Control = null
var _chief: Label = null
var _say: Callable = Callable()
## serial -> the parts of its cell that change.
var _cells: Dictionary = {}
var _shape: String = ""
## Questions waiting for the dialog: Callables that open it.
var _waiting: Array[Callable] = []

## `say(title, text)` is the short message of the HUD; it also goes to the chat.
func build(parent_root: Control, say: Callable = Callable()) -> void:
	_say = say
	panel = Kit.hud_panel(parent_root, "PartyFramePanel", NARROW)
	panel.position = Vector2(Kit.GUTTER, 134.0)
	var box: VBoxContainer = Kit.col(panel, 0)
	var head: HBoxContainer = Kit.row(Kit.pad(box, 10, 5, 6, 3), 4)
	Kit.label(head, Text.t("party.title"), &"RfMuted")
	_count = Kit.label(head, "", &"RfNumMuted")
	_crown = Kit.symbol(head, "leader", 16.0, "accent_active")
	_chief = Kit.label(head, "", &"RfStrong")
	_chief.clip_text = true
	_chief.text_overrun_behavior = TextServer.OVERRUN_TRIM_ELLIPSIS
	_chief.custom_minimum_size.x = 90.0
	Kit.gap(head)
	Kit.icon_button(head, "plus", Text.t("party.invite.tip"), _invite, Vector2(22.0, 22.0), 14)
	_leave = Kit.icon_button(head, "x", Text.t("party.leave.tip"), func() -> void:
		_ask(Text.t("party.leave.title"), Text.t("party.leave.ask"), ClientSession.send_party_leave)
	, Vector2(22.0, 22.0), 14)
	var rules: HBoxContainer = Kit.row(Kit.pad(box, 10, 0, 6, 4), 3)
	_rules = rules.get_parent() as Control
	Kit.label(rules, Text.t("party.loot"), &"RfMuted")
	for mode: int in range(LOOT.size()):
		var b: Button = Kit.button(rules, Text.t("party.loot." + LOOT[mode]), _set_loot.bind(mode), &"RfSmall")
		b.toggle_mode = true
		b.tooltip_text = Text.t("party.loot.%s.tip" % LOOT[mode]) + "\n" + Text.t("party.loot.stored")
		_loot.append(b)
	Kit.gap(rules)
	_lock = Kit.button(rules, Text.t("party.lock"), _toggle_lock, &"RfSmall")
	_lock.toggle_mode = true
	_lock.tooltip_text = Text.t("party.lock.tip")
	Kit.rule(box)
	_grid = GridContainer.new()
	_grid.add_theme_constant_override("h_separation", 0)
	_grid.add_theme_constant_override("v_separation", 0)
	box.add_child(_grid)
	_empty = Kit.pad(box, 10, 6, 10, 9)
	Kit.label(_empty, Text.t("hud.party_empty"), &"RfMuted", true)
	var foot: HBoxContainer = Kit.row(Kit.pad(box, 10, 2, 6, 5), 4)
	Kit.gap(foot)
	_disband = Kit.button(foot, Text.t("party.disband"), func() -> void:
		_ask(Text.t("party.disband"), Text.t("party.disband.ask"), func() -> void: _request("disband_party"))
	, &"RfSmall")

	_dialogs = Dialogs.new()
	parent_root.add_child(_dialogs)
	_dialogs.visibility_changed.connect(_next_question, CONNECT_DEFERRED)
	_card = Card.new()
	parent_root.add_child(_card)
	# The session forgets the party on these; a card left open would answer nothing.
	for gone: String in ["left_field", "returned_to_lobby", "entered_field", "map_portal_moved"]:
		if ClientSession.has_signal(gone):
			var args: int = _arguments(gone)
			ClientSession.connect(gone, _drop_cards.unbind(args) if args > 0 else _drop_cards)
	for pair: Array in [["party_invited", _invited], ["party_applied", _applied], ["party_notice", _notice]]:
		if ClientSession.has_signal(pair[0]):
			ClientSession.connect(pair[0], pair[1])

func _drop_cards() -> void:
	_card.call("drop", "invite")
	_card.call("drop", "apply")

func _arguments(signal_name: String) -> int:
	for info: Dictionary in ClientSession.get_signal_list():
		if info["name"] == signal_name:
			return (info["args"] as Array).size()
	return 0

## Requests of the party contract; a client without them does nothing.
func _request(method: String, args: Array = []) -> void:
	if ClientSession.has_method(method):
		ClientSession.callv(method, args)

func refresh_list(members: Array) -> void:
	if _grid == null:
		return
	# Without a server there is no party; the core's sample members are for tests.
	if not ClientSession.is_in_world():
		members = []
	var own: Dictionary = members[0] if not members.is_empty() else {}
	var others: Array = members.slice(1)
	var lead: bool = bool(own.get("is_leader", false)) and not others.is_empty()
	# Joined by any way: the invitation is over. No longer the leader: nothing to answer for an applicant.
	if not others.is_empty():
		_card.call("drop", "invite")
	if not lead:
		_card.call("drop", "apply")
	# Buttons must survive the constant updates of the gauges: build again only when the list itself changes.
	var shape: String = "%s|%s|%d" % [others.map(func(m: Dictionary) -> String: return "%d%s%s" % [int(m.get("serial", 0)), m.get("name", ""), m.get("is_leader", false)]), lead, int(others.size() >= TWO_FROM)]
	if shape != _shape:
		_shape = shape
		Kit.clear(_grid)
		_cells.clear()
		_grid.columns = 2 if others.size() >= TWO_FROM else 1
		for m: Dictionary in others:
			_cells[int(m.get("serial", 0))] = _cell(m, lead, _grid.columns == 2)
	for m: Dictionary in others:
		_fill(_cells[int(m.get("serial", 0))], m, own)
	var most: Variant = ClientSession.get("party_max")
	var size: int = 0 if others.is_empty() else members.size()
	_count.text = "" if size == 0 else ("%d / %d" % [size, int(most)] if most != null and int(most) > 0 else str(size))
	_empty.visible = others.is_empty()
	var chief: String = ""
	if not others.is_empty():
		for m: Dictionary in members:
			if bool(m.get("is_leader", false)):
				chief = Text.t("party.you_lead") if m == own else str(m.get("name", ""))
	_crown.visible = not chief.is_empty()
	_chief.text = chief
	_leave.visible = not others.is_empty()
	var known: bool = ClientSession.get("party_loot_mode") != null
	_rules.visible = known and not others.is_empty()
	(_disband.get_parent().get_parent() as Control).visible = lead and ClientSession.has_method("disband_party")
	if known:
		for mode: int in range(_loot.size()):
			_loot[mode].set_pressed_no_signal(int(ClientSession.get("party_loot_mode")) == mode)
			_loot[mode].disabled = not lead
		_lock.set_pressed_no_signal(bool(ClientSession.get("party_locked")))
		_lock.disabled = not lead
	Kit.fit(panel)

func _cell(m: Dictionary, lead: bool, narrow: bool) -> Dictionary:
	var serial: int = int(m.get("serial", 0))
	var who: String = str(m.get("name", ""))
	var margin: MarginContainer = Kit.pad(_grid, 8, 3, 6, 4)
	margin.custom_minimum_size.x = CELL if narrow else NARROW
	margin.mouse_filter = Control.MOUSE_FILTER_PASS
	margin.gui_input.connect(func(event: InputEvent) -> void:
		var click: InputEventMouseButton = event as InputEventMouseButton
		if click != null and click.pressed and click.button_index == MOUSE_BUTTON_RIGHT:
			margin.get_tree().call_group(&"player_menu", &"open", {"name": who, "serial": serial, "net_index": int(m.get("net_index", -1))})
	)
	var box: VBoxContainer = Kit.col(margin, 2)
	var top: HBoxContainer = Kit.row(box, 3)
	top.custom_minimum_size.y = 18.0
	if bool(m.get("is_leader", false)):
		Kit.symbol(top, "leader", 14.0, "accent_active").tooltip_text = Text.t("party.leader")
	var level: Label = Kit.label(top, "", &"RfNumMuted")
	var name_label: Label = Kit.label(top, who if not who.is_empty() else Text.t("party.unnamed"), &"RfStrong")
	name_label.text_overrun_behavior = TextServer.OVERRUN_TRIM_ELLIPSIS
	Kit.wide(name_label)
	# The name has the row to itself; a very wide one gets a smaller letter before it is cut.
	name_label.resized.connect(_fit_name.bind(name_label))
	_fit_name.call_deferred(name_label)
	# Second place: distance or map, and the leader's buttons while the pointer is on the member.
	var under: HBoxContainer = Kit.row(box, 3)
	under.custom_minimum_size.y = 16.0
	var where: Label = Kit.label(under, "", &"RfNumMuted")
	Kit.gap(under)
	var tools: HBoxContainer = Kit.row(under, 3)
	tools.visible = false
	if lead:
		Kit.icon_button(tools, "leader", Text.t("party.hand_over.tip", {"player": who}), func() -> void:
			_ask(Text.t("party.hand_over.title"), Text.t("party.hand_over.ask", {"player": who}), func() -> void: _request("hand_over_party", [serial]))
		, Vector2(18.0, 18.0), 12)
		Kit.icon_button(tools, "x", Text.t("party.kick.tip", {"player": who}), func() -> void:
			_ask(Text.t("party.kick.title"), Text.t("party.kick.ask", {"player": who}), func() -> void: _request("kick_member", [serial]))
		, Vector2(18.0, 18.0), 11)
	var out: Dictionary = {"box": margin, "level": level, "where": where,
		"hp": Kit.bar(box, "gauge_hp", 7.0), "fp": Kit.bar(box, "gauge_fp", 3.0), "sp": Kit.bar(box, "gauge_sp", 3.0)}
	var effects: HBoxContainer = Kit.row(box, 2)
	effects.custom_minimum_size.y = 0.0 if narrow else 16.0
	effects.visible = not narrow
	out["effects"] = effects
	out["shown"] = []
	if lead:
		# Every part of the cell reports the pointer: a bar or a button takes it from the cell itself.
		var look: Callable = func() -> void:
			var at: Control = margin.get_viewport().gui_get_hovered_control()
			tools.visible = at != null and (at == margin or margin.is_ancestor_of(at))
		var over: Callable = func() -> void: look.call_deferred()
		var parts: Array = margin.find_children("*", "Control", true, false)
		parts.append(margin)
		for part: Node in parts:
			(part as Control).mouse_entered.connect(over)
			(part as Control).mouse_exited.connect(over)
	return out

## Changes the size only when another one fits better: a change resizes the label, which comes back here.
func _fit_name(label: Label) -> void:
	if not is_instance_valid(label) or label.size.x <= 0.0:
		return
	if not label.has_meta(&"size"):
		label.set_meta(&"size", label.get_theme_font_size("font_size"))
	var font: Font = label.get_theme_font("font")
	var px: int = label.get_meta(&"size")
	while px > 11 and font.get_string_size(label.text, HORIZONTAL_ALIGNMENT_LEFT, -1.0, px).x > label.size.x:
		px -= 1
	if px != label.get_theme_font_size("font_size"):
		label.add_theme_font_size_override("font_size", px)

func _fill(cell: Dictionary, m: Dictionary, own: Dictionary) -> void:
	var level: int = int(m.get("level", 0))
	(cell["level"] as Label).text = "L%d" % level if level > 0 else ""
	for key: String in ["hp", "fp", "sp"]:
		(cell[key] as Control).call("put", clampf(float(m.get(key + "_ratio", 1.0)), 0.0, 1.0), 1.0)
	# Place: the server sends it when a member enters another sector or map, so the distance is a rough one.
	var where: String = ""
	var map: int = int(m.get("map_index", -1))
	var mine: int = int(own.get("map_index", -1))
	var at: Vector2 = m.get("pos", Vector2.ZERO)
	if map >= 0 and mine >= 0:
		if map != mine:
			where = Text.t("party.other_map")
		elif at != Vector2.ZERO:
			var me: Vector3 = ClientSession.local_godot_pos
			where = "~%d m" % (roundi(at.distance_to(Vector2(me.x, me.z)) / 10.0) * 10)
	(cell["where"] as Label).text = where
	var names: PackedStringArray = []
	var codes: Array = []
	for effect: Dictionary in m.get("effects", []):
		codes.append(int(effect["code"]))
		var entry: Array = _effect_entry(effect)
		if entry.size() > 1:
			names.append(str(entry[1]))
	(cell["box"] as Control).tooltip_text = "\n".join(names)
	var row: HBoxContainer = cell["effects"]
	if row.visible and codes != cell["shown"]:
		cell["shown"] = codes
		Kit.clear(row)
		for effect: Dictionary in (m.get("effects", []) as Array).slice(0, 10):
			var entry: Array = _effect_entry(effect)
			if not entry.is_empty() and int(entry[0]) >= 0:
				Kit.picture(row, Kit.icon(int(entry[0])), 16.0)

## Groups 0 and 1 of an effect code are the skill and the force table; other groups have no picture here.
func _effect_entry(effect: Dictionary) -> Array:
	var group: int = int(effect.get("group", -1))
	return Kit.skill_entry(group == 1, int(effect.get("index", -1))) if group == 0 or group == 1 else []

func _set_loot(mode: int) -> void:
	# The button shows the server's value, not the click.
	_loot[mode].set_pressed_no_signal(int(ClientSession.get("party_loot_mode")) == mode)
	_request("set_loot_mode", [mode])

func _toggle_lock() -> void:
	var locked: bool = bool(ClientSession.get("party_locked"))
	_lock.set_pressed_no_signal(locked)
	_request("lock_party", [not locked])

## A targeted player is invited; without one a name is asked for.
func _invite() -> void:
	var target: Dictionary = ClientSession.active_target
	if not target.is_empty() and not bool(target.get("is_monster", true)) and not bool(target.get("is_self", false)) and str(target.get("kind", "player")) == "player" and target.has("net_index"):
		ClientSession.send_party_invite(int(target["net_index"]))
	elif ClientSession.has_method("invite_by_name"):
		_question(func() -> void:
			_dialogs.call("text_entry", Text.t("party.invite.title"), Text.t("party.invite.name"), func(entered: String) -> void: _request("invite_by_name", [entered]))
		)

func _ask(title: String, text: String, yes: Callable) -> void:
	_question(func() -> void: _dialogs.call("ask", title, text, yes))

func _question(open: Callable) -> void:
	_waiting.append(open)
	_next_question()

func _next_question() -> void:
	if not _dialogs.visible and not _waiting.is_empty():
		(_waiting.pop_front() as Callable).call()

func _invited(info: Dictionary) -> void:
	var who: String = str(info.get("leader_name", ""))
	if Ignore.has(who):
		return
	var serial: int = int(info.get("leader_serial", 0))
	var text: String = Text.t("party.invited", {"player": who}) if not who.is_empty() else Text.t("party.invited.unnamed")
	_card.call("offer", "invite", Text.t("party.invite.title"), text, func() -> void: _request("answer_party_invite", [true, serial]),
		func() -> void: _request("answer_party_invite", [false, serial]))

func _applied(info: Dictionary) -> void:
	var who: String = str(info.get("name", ""))
	if Ignore.has(who):
		return
	var serial: int = int(info.get("applicant_serial", 0))
	var text: String = Text.t("party.applied", {"player": who}) if not who.is_empty() else Text.t("party.applied.unnamed")
	_card.call("offer", "apply", Text.t("party.title"), text, func() -> void: _request("answer_application", [true, serial]),
		func() -> void: _request("answer_application", [false, serial]))

## The session gives a code and values; the words are made here.
func _notice(code: String, info: Dictionary) -> void:
	var who: String = str(info.get("name", ""))
	var self_too: bool = bool(info.get("is_self", false))
	if who.is_empty():
		who = Text.t("party.unnamed")
	var key: String = "party.note." + code
	var values: Dictionary = {"player": who}
	match code:
		"joined", "left", "kicked", "leader":
			if self_too:
				key += ".self"
		"locked":
			key += ".on" if bool(info.get("locked", false)) else ".off"
		"loot_mode":
			values["rule"] = Text.t("party.loot." + LOOT[clampi(int(info.get("mode", 0)), 0, LOOT.size() - 1)])
		"refused":
			var reason: String = "party.refused.%d" % int(info.get("code", -1))
			key = reason if str(info.get("op", "")) == "invite_by_name" and Text.has(reason) else "party.note.refused"
		"loot_taken":
			values["item"] = Items.name_of(int(info.get("table_code", 0)), int(info.get("item_index", 0)))
			values["count"] = int(info.get("amount", 0))
			if self_too or str(values["item"]).is_empty():
				return
	if Text.has(key) and _say.is_valid():
		_say.call(Text.t("party.title"), Text.t(key, values))
