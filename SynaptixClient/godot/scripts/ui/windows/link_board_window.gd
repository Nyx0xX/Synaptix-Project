extends RefCounted
## Link Board (`ui/windows/link_board_window.gd`): all 50 links as 5 rows of 10, the same list as the quickbar.

const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")
const SLOT: float = 36.0
## From the right edge: the inventory (533 wide, 310 from the edge) and a gap of 12.
const LEFT_OF_BAG: float = -855.0

var panel: PanelContainer = null
var _store: Node = null
var _slots: Array[Button] = []
var _row_names: Array[Label] = []
var _options: Dictionary = {}
var _row_choice: Dictionary = {}
var _reset: Button = null

func build(parent_root: Control, store: Node) -> void:
	_store = store
	var win: Dictionary = Kit.window(parent_root, "LinkBoardPanel", "link", "Link Board", 452.0, Vector2(LEFT_OF_BAG, -190.0))
	panel = win["panel"]
	Kit.set_key(win, "K")
	_reset = Kit.button(win["extra"], "Reset", _ask_reset, &"RfMini")
	_reset.tooltip_text = "Puts the first links back"
	var grid: GridContainer = Kit.grid(win["body"], 11, 3)
	Kit.label(grid, "").custom_minimum_size.x = 26.0
	for i: int in range(10):
		Kit.label(grid, str((i + 1) % 10), &"RfNumMuted").horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	for n: int in range(50):
		if n % 10 == 0:
			_row_names.append(Kit.label(grid, "", &"RfNumMuted"))
		var s: Button = Kit.slot(grid, SLOT)
		_store.call("bind", s, n)
		_slots.append(s)

	var foot: HBoxContainer = win["foot"]
	for def: Array in [
		["lock", &"locked", "Lock the links in place"], ["pin", &"pinned", "Keep open: Esc and F12 do not close it"],
		["swap", &"swapped", "Swap the number row and the F row   [Ctrl+\\]"],
	]:
		var id: StringName = def[1]
		var b: Button = Kit.icon_button(foot, str(def[0]), str(def[2]), func() -> void: pass)
		b.toggle_mode = true
		b.toggled.connect(func(on: bool) -> void: _store.call("set_option", id, on))
		_options[id] = b
	Kit.gap(foot)
	Kit.label(foot, "Quickbar", &"RfMuted")
	_row_choice = Kit.tabs(foot, [[1, "1 row"], [2, "2 rows"]], func(count: int) -> void: _store.call("set_rows", count), &"RfSeg")
	((_row_choice[1] as Button).get_parent() as Control).custom_minimum_size.x = 124.0

	_store.connect("changed", refresh_ui)
	_store.connect("cooled", _show_cooldowns)
	panel.visibility_changed.connect(_show_cooldowns)
	refresh_ui()

## Two clicks, because it replaces the player's own order.
func _ask_reset() -> void:
	if _reset.text == "Reset":
		_reset.text = "Sure?"
		panel.get_tree().create_timer(3.0).timeout.connect(func() -> void: _reset.text = "Reset")
		return
	_reset.text = "Reset"
	_store.call("reset")

## First place: right above the quickbar, whatever its number of rows.
func set_room_below(px: float) -> void:
	panel.set_meta(&"home", Vector2(LEFT_OF_BAG, -px))

func _show_cooldowns() -> void:
	if panel.visible:
		for n: int in range(_slots.size()):
			_slots[n].call("set_cooldown", float(_store.call("cooldown", n)))

func refresh_ui() -> void:
	var rows: int = int(_store.get("rows"))
	var swapped: bool = bool(_store.get("swapped"))
	var names: Array[String] = ["F" if swapped else "Key", "Key" if swapped else "F", "Alt", "", ""]
	for r: int in range(_row_names.size()):
		_row_names[r].text = names[r]
		_row_names[r].theme_type_variation = &"RfNum" if r < rows else &"RfNumMuted"
	for n: int in range(_slots.size()):
		_store.call("dress", _slots[n], n, false)
	for id: StringName in _options:
		(_options[id] as Button).set_pressed_no_signal(bool(_store.get(id)))
	Kit.pick(_row_choice, rows)
