extends RefCounted
## Direct trade (core contract Addition 7). Built for one thing: nobody can be cheated.
## Every change the other side makes stays marked until it was looked at; no lock while something is unseen;
## OK only when both are locked and nothing changed in the last moment. Opened by the server, never from a menu.
## Hiding the window by any way (cross, Esc, "close all") cancels the trade.

const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")
const Text: GDScript = preload("res://scripts/ui/text.gd")
const Dialogs: GDScript = preload("res://scripts/ui/items/item_dialogs.gd")
const Slot: GDScript = preload("res://scripts/ui/items/item_slot.gd")
const Tooltip: GDScript = preload("res://scripts/ui/items/item_tooltip.gd")
const Items: GDScript = preload("res://scripts/ui/items/item_library.gd")
const Ignore: GDScript = preload("res://scripts/ui/social/ignore_list.gd")
const PLACES: int = 15
const CELL: float = 46.0
## From this sum on a money value is shown in the warning colour.
const LARGE: int = 10000000
## No OK this long after the last change of the other side.
const STILL_MS: int = 1200
const UNIT_KEY_TABLE: int = 19
## Before the own lock a mark goes when the pointer has rested this long on it. Crossing it is not looking.
const REST_S: float = 0.5
const MONEY: Array[String] = ["dalant", "gold"]

var panel: PanelContainer = null
var _root: Node = null
var _session: Node = null
var _dialogs: Control = null
var _win: Dictionary = {}
var _own_slots: Array[Button] = []
var _other_slots: Array[Button] = []
var _own_money: Dictionary = {}
var _other_money: Dictionary = {}
var _inputs: Dictionary = {}
var _own_state: Label = null
var _other_state: Label = null
var _other_head: Label = null
var _alert: PanelContainer = null
var _alert_head: Label = null
var _alert_lines: VBoxContainer = null
var _hint: Label = null
var _lock: Button = null
var _ok: Button = null
## What the other side showed last: place -> item, and money.
var _seen_items: Dictionary = {}
var _seen_money: Dictionary = {"dalant": 0, "gold": 0}
var _seen_locked: bool = false
## Changes not yet looked at: key ("item:3", "dalant", "gold", "lock") -> sentence.
var _unseen: Dictionary = {}
var _changed_at: int = -STILL_MS
## own place -> bag serial that was put there.
var _put: Dictionary = {}
var _peer: String = ""
var _cancelled: bool = false
## What the pointer rests on, and a count that tells one visit from the next.
var _hover: String = ""
var _hover_visit: int = 0

func build(parent: Node) -> void:
	_root = parent
	_win = Kit.window(parent, "TradePanel", "social", Text.t("trade.title"), 2.0 * (5.0 * CELL + 16.0) + 40.0, Vector2(-210.0, -30.0))
	panel = _win["panel"]
	var body: VBoxContainer = _win["body"]
	var sides: HBoxContainer = Kit.row(body, 20)
	_own_state = _side(Kit.col(sides, 5), true)
	_other_state = _side(Kit.col(sides, 5), false)
	_alert = PanelContainer.new()
	_alert.theme_type_variation = &"RfWell"
	body.add_child(_alert)
	var box: VBoxContainer = Kit.col(_alert, 3)
	_alert_head = Kit.label(box, "", &"RfWarn", true)
	_alert_lines = Kit.col(box, 1)
	var seen: Button = Kit.button(box, Text.t("trade.seen"), _look_all, &"RfSmall")
	seen.name = "seen"
	seen.size_flags_horizontal = Control.SIZE_SHRINK_END
	_hint = Kit.label(body, Text.t("trade.hint"), &"RfMuted", true)
	var foot: HBoxContainer = _win["foot"]
	Kit.button(foot, Text.t("trade.cancel"), func() -> void: panel.visible = false)
	Kit.gap(foot)
	_lock = Kit.button(foot, Text.t("trade.lock"), func() -> void: _ask_server("trade_lock"))
	_ok = Kit.button(foot, Text.t("dialog.ok"), _confirm, &"RfPrimary")
	panel.visibility_changed.connect(_hidden)
	_dialogs = Dialogs.new()
	parent.add_child(_dialogs)

## One side: name, places, money and state. Returns the state label.
func _side(column: VBoxContainer, own: bool) -> Label:
	var head: Label = Kit.label(column, Text.t("trade.you"), &"RfHead")
	if not own:
		_other_head = head
	var grid: GridContainer = Kit.grid(column, 5, 4)
	for place: int in range(PLACES):
		var slot: Button = Slot.new()
		slot.custom_minimum_size = Vector2(CELL, CELL)
		slot.name = "%s_%d" % ["own" if own else "other", place]
		grid.add_child(slot)
		slot.tip = _tooltip.bind(own, place)
		if own:
			slot.accepts = _accepts
			slot.item_dropped.connect(_dropped.bind(place))
			slot.right_clicked.connect(func(_at: Vector2) -> void: _take(place))
			_own_slots.append(slot)
		else:
			_watch(slot, "item:%d" % place)
			_mark_frame(slot)
			_other_slots.append(slot)
	for unit: String in MONEY:
		var line: HBoxContainer = Kit.row(column, 6)
		var title: Label = Kit.label(line, Text.t("trade." + unit), &"RfMuted")
		title.custom_minimum_size.x = 56.0
		var value: Label = Kit.label(line, "0", &"RfNum")
		value.name = "%s_%s" % ["own" if own else "other", unit]
		value.horizontal_alignment = HORIZONTAL_ALIGNMENT_RIGHT
		value.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		if own:
			_own_money[unit] = value
		else:
			_other_money[unit] = value
			value.mouse_filter = Control.MOUSE_FILTER_STOP
			_watch(value, unit)
	# Both columns have these rows, so that they stay level.
	for unit: String in MONEY:
		var line: HBoxContainer = Kit.row(column, 6)
		if not own:
			line.custom_minimum_size.y = 28.0
			continue
		var input: LineEdit = LineEdit.new()
		input.placeholder_text = Text.t("trade.enter_" + unit)
		input.max_length = 11
		input.custom_minimum_size.y = 28.0
		input.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		input.custom_minimum_size.x = 0.0
		input.text_submitted.connect(func(_t: String) -> void: _set_money(unit))
		line.add_child(input)
		# The number as it will be sent, while it is typed.
		var read: Label = Kit.label(line, "", &"RfNum")
		read.name = "read_" + unit
		read.custom_minimum_size.x = 86.0
		read.horizontal_alignment = HORIZONTAL_ALIGNMENT_RIGHT
		input.text_changed.connect(func(typed: String) -> void: _preview_money(read, typed))
		Kit.button(line, Text.t("trade.set"), _set_money.bind(unit), &"RfSmall").name = "set_" + unit
		_inputs[unit] = input
	return Kit.label(column, "", &"RfMuted")

func _mark_frame(slot: Button) -> void:
	var frame: ReferenceRect = ReferenceRect.new()
	frame.name = "changed"
	frame.editor_only = false
	frame.border_width = 3.0
	frame.border_color = Kit.c("status_warn")
	frame.mouse_filter = Control.MOUSE_FILTER_IGNORE
	frame.set_anchors_preset(Control.PRESET_FULL_RECT)
	frame.visible = false
	slot.add_child(frame)

func bind(session: Node) -> void:
	_session = session
	if not session.has_signal("trade_updated"):
		return
	session.connect("trade_updated", _updated)
	if session.has_signal("trade_requested"):
		session.connect("trade_requested", _requested)
	if session.has_signal("trade_closed"):
		session.connect("trade_closed", _closed)
	if session.has_signal("trade_refused"):
		session.connect("trade_refused", _refused)

func refresh_ui() -> void:
	if panel != null and panel.visible:
		_show()

func _trade() -> Dictionary:
	var now: Variant = _session.get("trade") if _session != null else null
	return now if now is Dictionary else {}

func _requested(info: Dictionary) -> void:
	var who: String = str(info.get("name", ""))
	var serial: int = int(info.get("serial", 0))
	if Ignore.has(who):
		return
	var card: Node = _root.get_tree().get_first_node_in_group(&"side_card")
	if card == null:
		return
	card.call("offer", "trade", Text.t("trade.title"), Text.t("trade.asked", {"player": who}),
		func() -> void: _session.call("answer_trade", true, serial),
		func() -> void: _session.call("answer_trade", false, serial))

func _open() -> void:
	_seen_items = {}
	_seen_money = {"dalant": 0, "gold": 0}
	_seen_locked = false
	_unseen = {}
	_put = {}
	_cancelled = false
	_changed_at = -STILL_MS
	for unit: String in _inputs:
		(_inputs[unit] as LineEdit).clear()
		((_inputs[unit] as LineEdit).get_parent().get_child(1) as Label).text = ""
	panel.visible = true
	panel.move_to_front()
	var windows: Node = _root.get_tree().get_first_node_in_group(&"gameplay_windows_gm")
	if windows != null and not bool(windows.call("is_window_open", "INVENTORY")):
		windows.call("dispatch_keymap_window_action", "INVENTORY")
	if windows != null:
		# The bag gets its size and place first.
		panel.get_tree().create_timer(0.1).timeout.connect(_beside.bind((windows.get("_arsenal_win") as Object).get("panel")))

## Left of the bag, and above it when the screen is too narrow for both: the other side's offer is never covered.
func _beside(bag: Control) -> void:
	if not panel.visible:
		return
	panel.set_meta(&"moved", true)
	panel.position = Vector2(maxf(8.0, bag.position.x - panel.size.x - 10.0), maxf(8.0, minf(bag.position.y, (panel.get_parent() as Control).size.y - panel.size.y - 8.0))).round()
	panel.move_to_front()

func _updated() -> void:
	var trade: Dictionary = _trade()
	if trade.is_empty():
		return
	if not panel.visible:
		if _cancelled:
			return
		_open()
	_peer = str(trade.get("peer_name", ""))
	_compare(trade)
	_show()

## Notes what the other side did since the last look.
func _compare(trade: Dictionary) -> void:
	var now: Dictionary = {}
	for item: Dictionary in trade.get("other", []):
		now[int(item["place"])] = item.duplicate()
	var changed: bool = false
	for place: int in range(PLACES):
		var before: Dictionary = _seen_items.get(place, {})
		var after: Dictionary = now.get(place, {})
		if _same(before, after):
			continue
		changed = true
		var values: Dictionary = {"player": _peer, "old": _named(before), "new": _named(after)}
		var key: String = "trade.added" if before.is_empty() else ("trade.took" if after.is_empty() else "trade.swapped")
		_unseen["item:%d" % place] = Text.t(key, values)
	_seen_items = now
	var money: Dictionary = trade.get("other_money", {})
	for unit: String in MONEY:
		var value: int = int(money.get(unit, 0))
		if value != int(_seen_money[unit]):
			changed = true
			_unseen[unit] = Text.t("trade.money_changed", {"player": _peer, "unit": Text.t("trade." + unit), "old": Kit.money(int(_seen_money[unit])), "new": Kit.money(value)})
			_seen_money[unit] = value
	var locked: bool = bool(trade.get("other_locked", false))
	if _seen_locked and not locked:
		changed = true
		_unseen["lock"] = Text.t("trade.unlocked", {"player": _peer})
	elif locked:
		_unseen.erase("lock")
	_seen_locked = locked
	if changed:
		_changed_at = Time.get_ticks_msec()
		panel.get_tree().create_timer(float(STILL_MS) / 1000.0 + 0.05).timeout.connect(refresh_ui)

func _same(a: Dictionary, b: Dictionary) -> bool:
	if a.is_empty() or b.is_empty():
		return a.is_empty() and b.is_empty()
	return ["table_code", "item_index", "amount", "upgrade"].all(func(k: String) -> bool: return int(a.get(k, 0)) == int(b.get(k, 0)))

func _named(item: Dictionary) -> String:
	if item.is_empty():
		return ""
	var table: int = int(item["table_code"])
	var name: String = Items.name_of(table, int(item["item_index"]))
	var level: int = Items.talics(int(item.get("upgrade", 0x0FFFFFFF))).size() if table <= 7 else 0
	if level > 0:
		name += " +%d" % level
	# For equipment `amount` is its durability, not a count.
	if table > 9 and int(item.get("amount", 1)) > 1:
		name += " x%d" % int(item["amount"])
	return name

func _watch(control: Control, key: String) -> void:
	control.mouse_entered.connect(func() -> void:
		_hover = key
		_hover_visit += 1
		control.get_tree().create_timer(REST_S).timeout.connect(_rested.bind(key, _hover_visit))
	)
	control.mouse_exited.connect(func() -> void:
		if _hover == key:
			_hover = ""
	)

## After the own lock only the button clears a mark.
func _rested(key: String, visit: int) -> void:
	if visit != _hover_visit or _hover != key or not panel.visible or bool(_trade().get("own_locked", false)):
		return
	if _unseen.erase(key):
		_show()

func _look_all() -> void:
	_unseen = {}
	_show()

func _show() -> void:
	var trade: Dictionary = _trade()
	if trade.is_empty():
		return
	_other_head.text = _peer
	var own: Dictionary = {}
	for item: Dictionary in trade.get("own", []):
		own[int(item["place"])] = item
	for place: int in range(PLACES):
		_fill(_own_slots[place], own.get(place, {}))
		_fill(_other_slots[place], _seen_items.get(place, {}))
		(_other_slots[place].get_node("changed") as ReferenceRect).visible = _unseen.has("item:%d" % place)
		# Confirmed by the server: its own list, with the bag serial, says it from now on.
		if own.has(place):
			_put.erase(place)
	for unit: String in MONEY:
		_money(_own_money[unit], int((trade.get("own_money", {}) as Dictionary).get(unit, 0)), false)
		_money(_other_money[unit], int(_seen_money[unit]), _unseen.has(unit))
	var own_locked: bool = bool(trade.get("own_locked", false))
	var other_locked: bool = bool(trade.get("other_locked", false))
	_state(_own_state, own_locked, bool(trade.get("own_ok", false)))
	_state(_other_state, other_locked, bool(trade.get("other_ok", false)))
	for unit: String in _inputs:
		(_inputs[unit] as LineEdit).editable = not own_locked
		((_inputs[unit] as LineEdit).get_parent().get_child(2) as Button).disabled = own_locked
	_alert.visible = not _unseen.is_empty()
	_alert_head.text = Text.t("trade.changed_after_lock" if own_locked else "trade.changed", {"player": _peer})
	Kit.clear(_alert_lines)
	for key: String in _unseen:
		Kit.label(_alert_lines, str(_unseen[key]), &"", true)
	_lock.disabled = own_locked or not _unseen.is_empty()
	_ok.disabled = not (own_locked and other_locked) or bool(trade.get("own_ok", false)) or not _unseen.is_empty() or Time.get_ticks_msec() - _changed_at < STILL_MS
	_hint.text = Text.t("trade.hint_locked" if own_locked else "trade.hint")
	Kit.fit(panel)

func _fill(slot: Button, item: Dictionary) -> void:
	slot.set_item(item)
	slot.tooltip_text = " " if not item.is_empty() else ""
	slot.queue_redraw()

func _money(label: Label, value: int, marked: bool) -> void:
	label.text = ("! " if marked else "") + Kit.money(value)
	label.theme_type_variation = &"RfWarn" if marked or value >= LARGE else &"RfNum"

func _state(label: Label, locked: bool, ok: bool) -> void:
	label.text = Text.t("trade.state_ok" if ok else ("trade.state_locked" if locked else "trade.state_open"))
	label.theme_type_variation = &"RfOk" if locked or ok else &"RfMuted"

func _tooltip(own: bool, place: int) -> Control:
	var item: Dictionary = {}
	if own:
		for entry: Dictionary in _trade().get("own", []):
			if int(entry["place"]) == place:
				item = entry
	else:
		item = _seen_items.get(place, {})
	var tip: HBoxContainer = Tooltip.new()
	tip.show_item(item, [], {"level": ClientSession.local_level, "worn": ClientSession.equipment_items})
	return tip

func _ask_server(method: String, args: Array = []) -> bool:
	return _session != null and _session.has_method(method) and _session.callv(method, args) != false

func _confirm() -> void:
	# The button is disabled in these cases already; a change between two frames must not slip through.
	if not _unseen.is_empty() or Time.get_ticks_msec() - _changed_at < STILL_MS:
		return
	_ask_server("trade_ok")

## Only bag items go into a trade: nothing worn, no unit key, nothing twice.
func _accepts(data: Dictionary) -> bool:
	var item: Dictionary = data.get("item", {})
	if item.is_empty() or item.has("part") or not item.has("serial") or bool(_trade().get("own_locked", true)):
		return false
	return int(item["table_code"]) != UNIT_KEY_TABLE and not _offered(int(item["serial"]))

## Already in the offer, by the server's list or on its way there.
func _offered(serial: int) -> bool:
	return _put.values().has(serial) or (_trade().get("own", []) as Array).any(func(e: Dictionary) -> bool: return int(e.get("bag_serial", -1)) == serial)

## The first free place, or the one dropped on when it is free.
func _free_place(wanted: int) -> int:
	var used: Dictionary = {}
	for entry: Dictionary in _trade().get("own", []):
		used[int(entry["place"])] = true
	if not used.has(wanted) and not _put.has(wanted):
		return wanted
	for place: int in range(PLACES):
		if not used.has(place) and not _put.has(place):
			return place
	return -1

func _dropped(data: Dictionary, wanted: int) -> void:
	if not _accepts(data):
		return
	var item: Dictionary = data["item"]
	var serial: int = int(item["serial"])
	var put: Callable = func(count: int) -> void:
		var place: int = _free_place(wanted)
		if place < 0 or _offered(serial) or _trade().is_empty():
			return
		if _ask_server("trade_put", [serial, count, place]):
			_put[place] = serial
	if int(item["table_code"]) > 9 and int(item.get("amount", 1)) > 1:
		_dialogs.call("amount", Text.t("trade.title"), int(item["amount"]), put)
	else:
		put.call(1)

func _take(place: int) -> void:
	var trade: Dictionary = _trade()
	if bool(trade.get("own_locked", true)) or not (trade.get("own", []) as Array).any(func(e: Dictionary) -> bool: return int(e["place"]) == place):
		return
	_ask_server("trade_take", [place])

## The whole number in `typed`, or -1. Separators only as groups of three, one kind: "1.500" or "1,500", never "1.5".
static func read_number(typed: String) -> int:
	var text: String = typed.strip_edges()
	var separator: String = "," if text.contains(",") else "."
	var groups: PackedStringArray = text.split(separator)
	for i: int in range(groups.size()):
		var group: String = groups[i]
		if group.is_empty() or not group.lstrip("0123456789").is_empty():
			return -1
		if groups.size() > 1 and (group.length() > 3 if i == 0 else group.length() != 3):
			return -1
	var digits: String = "".join(groups)
	return int(digits) if digits.length() <= 12 else -1

func _preview_money(read: Label, typed: String) -> void:
	var value: int = read_number(typed)
	read.text = "" if typed.strip_edges().is_empty() else ("?" if value < 0 else Kit.money(value))
	read.theme_type_variation = &"RfWarn" if value < 0 or value >= LARGE else &"RfNum"

func _set_money(unit: String) -> void:
	var input: LineEdit = _inputs[unit]
	var typed: int = read_number(input.text)
	if bool(_trade().get("own_locked", true)) or typed < 0:
		_hint.text = Text.t("trade.bad_number")
		return
	var have: int = int(_session.get("local_dalant" if unit == "dalant" else "local_gold"))
	# More than the own purse would make the server close the window for both.
	if typed > have:
		_hint.text = Text.t("trade.not_enough", {"unit": Text.t("trade." + unit), "have": Kit.money(have)})
		return
	if _ask_server("trade_money", [MONEY.find(unit), typed]):
		input.clear()
		(input.get_parent().get_child(1) as Label).text = ""

func _hidden() -> void:
	if panel.visible:
		return
	_dialogs.call("close")
	if not _trade().is_empty() and not _cancelled:
		_cancelled = true
		_ask_server("trade_cancel")

## Code of a trade that did not go through: 0 you cancelled, 1 the other did (or left), 2 the server, no reason given.
func _closed(done: bool, code: int) -> void:
	var key: String = "trade.done" if done else str({0: "trade.you_cancelled", 1: "trade.they_cancelled"}.get(code, "trade.was_closed"))
	_cancelled = true
	panel.visible = false
	_dialogs.call("close")
	_root.get_tree().call_group(&"side_card", &"drop", "trade")
	ClientSession.push_system_chat(Text.t(key, {"player": _peer}))
	_cancelled = false

func _refused(op: String, code: int) -> void:
	var key: String = "trade.refused.%d" % code if op == "ask" else ""
	ClientSession.push_system_chat(Text.t(key) if not key.is_empty() and Text.has(key) else Text.t("trade.refused"))
