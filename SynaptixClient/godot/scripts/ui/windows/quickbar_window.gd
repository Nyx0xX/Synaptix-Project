class_name QuickbarWindow
extends RefCounted
## Quickbar at the bottom centre (`ui/windows/quickbar_window.gd`): auto-potion block, one or two rows of ten links, Link Board button.
## The links live in `ui/link_store.gd`. This file only shows them. The number of rows is chosen on the Link Board and in the settings.

const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")
const SLOT: float = 50.0

var panel: PanelContainer = null
var _store: Node = null
var _bar: HBoxContainer = null
var _rows: Array[HBoxContainer] = []
var _slots: Array[Button] = []
var _potions: Array[Button] = []
var _board_btn: Button = null
var _rules: RefCounted = null
## Numbers of the rules on the two potion slots.
var _shown: Array[int] = []

func build(parent_root: Control, store: Node, open_macro: Callable, open_board: Callable) -> void:
	_store = store
	_bar = Kit.row(parent_root, 8)
	_bar.name = "QuickbarRow"
	_bar.mouse_filter = Control.MOUSE_FILTER_IGNORE
	_bar.set_anchors_and_offsets_preset(Control.PRESET_CENTER_BOTTOM)
	_bar.grow_horizontal = Control.GROW_DIRECTION_BOTH
	_bar.grow_vertical = Control.GROW_DIRECTION_BEGIN
	_bar.offset_bottom = -30.0

	var potion_panel: PanelContainer = Kit.hud_panel(_bar, "AutoPotionPanel", 0.0)
	potion_panel.size_flags_vertical = Control.SIZE_SHRINK_END
	var potion_box: VBoxContainer = Kit.col(Kit.pad(potion_panel, 8, 8, 8, 8), 4)
	for i: int in range(2):
		var p: Button = Kit.slot(potion_box, SLOT)
		p.pressed.connect(open_macro)
		_potions.append(p)

	panel = Kit.hud_panel(_bar, "QuickbarWindowPanel", 0.0)
	panel.size_flags_vertical = Control.SIZE_SHRINK_END
	var box: VBoxContainer = Kit.col(Kit.pad(panel, 8, 8, 8, 8), 4)
	for r: int in range(2):
		var line: HBoxContainer = Kit.row(box, 4)
		box.move_child(line, 0) # Row 1 is the lowest.
		_rows.append(line)
		for i: int in range(10):
			var s: Button = Kit.slot(line, SLOT)
			_store.call("bind", s, r * 10 + i)
			_slots.append(s)

	var side: PanelContainer = Kit.hud_panel(_bar, "QuickbarSide", 0.0)
	side.size_flags_vertical = Control.SIZE_SHRINK_END
	var side_box: VBoxContainer = Kit.col(Kit.pad(side, 4, 5, 4, 5), 2)
	_board_btn = Kit.icon_button(side_box, "link", "Link Board   [K]", open_board, Vector2(28.0, 28.0), 18)
	_store.connect("changed", refresh)
	_store.connect("cooled", _show_cooldowns)
	ClientSession.phase_changed.connect(func(_phase: String, _detail: String) -> void: refresh())
	refresh()

func refresh() -> void:
	var count: int = int(_store.get("rows"))
	for r: int in range(_rows.size()):
		_rows[r].visible = r < count
	for n: int in range(_slots.size()):
		_store.call("dress", _slots[n], n, true)
		# Without a server the links are only the client's own defaults: show the places empty.
		if not ClientSession.is_in_world():
			_slots[n].set("art", null)
			_slots[n].set("word", "")
			_slots[n].tooltip_text = ""
	panel.reset_size.call_deferred()
	_bar.reset_size.call_deferred()

func _show_cooldowns() -> void:
	for n: int in range(int(_store.get("rows")) * 10):
		_slots[n].call("set_cooldown", float(_store.call("cooldown", n)))

## Called by the macro window after a change. The two slots show the first two rules that are switched on.
func refresh_potions(rules: RefCounted) -> void:
	_rules = rules
	_shown.clear()
	var all: Array[Dictionary] = rules.get("rules")
	for wanted: bool in [true, false]:
		for n: int in range(all.size()):
			if bool(all[n]["on"]) == wanted and _shown.size() < _potions.size():
				_shown.append(n)
	for i: int in range(_potions.size()):
		var p: Button = _potions[i]
		var rec: Dictionary = all[_shown[i]] if i < _shown.size() else {}
		var active: bool = not rec.is_empty() and bool(rules.call("is_active", _shown[i]))
		p.set("art", Kit.icon(int(rec["cell"])) if not rec.is_empty() else null)
		p.set("count_text", str(rules.call("short", rec)) if not rec.is_empty() else "")
		p.set("selected", active)
		p.set("dim", not active)
		p.tooltip_text = "Auto-potion: %s\n%s. Click to change the rules" % [rules.call("sentence", rec), "On" if active else "Off"] if not rec.is_empty() else "Auto-potion: no rule. Click to add one"
		p.queue_redraw()

## Countdown on the two potion slots.
func tick() -> void:
	for i: int in range(_shown.size()):
		_potions[i].call("set_cooldown", float(_rules.call("left", _shown[i])))
