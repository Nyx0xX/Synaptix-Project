class_name ArsenalWindow
extends RefCounted
## Inventory: the bag the server sent, on one page of 10 x 10. Right click uses or wears, drag moves, a drop
## on the ground asks first. The order in the bag is ours (the server has no message for it): it is kept per
## character on this computer. Worn gear is in the character window.

const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")
const Text: GDScript = preload("res://scripts/ui/text.gd")
const Items: GDScript = preload("res://scripts/ui/items/item_library.gd")
const Slot: GDScript = preload("res://scripts/ui/items/item_slot.gd")
const Tooltip: GDScript = preload("res://scripts/ui/items/item_tooltip.gd")
const Dialogs: GDScript = preload("res://scripts/ui/items/item_dialogs.gd")
const Refusals: GDScript = preload("res://scripts/ui/items/refusals.gd")
const DragWatch: GDScript = preload("res://scripts/ui/items/drag_watch.gd")
const Gear: GDScript = preload("res://scripts/ui/windows/gear_slots.gd")
const CELLS: int = 100
const POTION_TABLE: int = 13
## Tab id -> server item tables. "" is everything, "other" what no other tab has.
const TABS: Dictionary = {"": [], "weapon": [6], "armour": [0, 1, 2, 3, 4, 5, 7], "jewel": [8, 9, 10], "potion": [13], "material": [17, 18], "other": []}
## A test keeps its bag order apart.
static var order_file: String = "user://bag_order.cfg"

var panel: PanelContainer = null
var dialogs: Control = null
var _win: Dictionary = {}
var _tabs: Dictionary = {}
var _filter: String = ""
var _query: String = ""
var _slots: Array[Button] = []
var _money: Array[Label] = []
var _count: Label = null
var _note: Label = null
## Cell of each bag item by serial.
var _cell_of: Dictionary = {}
var _owner: String = ""

func build(parent_root: Control, _store: Node) -> void:
	Items.warm()
	_win = Kit.window(parent_root, "ArsenalPanel", "inv", Text.t("bag.title"), 533.0, Vector2(-310.0, 100.0))
	panel = _win["panel"]
	var body: VBoxContainer = _win["body"]
	var defs: Array = []
	for id: String in TABS:
		defs.append([id, Text.t("bag.tab_" + (id if not id.is_empty() else "all"))])
	_tabs = Kit.tabs(body, defs, func(id: String) -> void:
		_filter = id
		refresh_ui()
	)
	var tools: HBoxContainer = Kit.row(body, 8)
	Kit.search(tools, Text.t("bag.search"), func(txt: String) -> void:
		_query = txt.strip_edges().to_lower()
		refresh_ui()
	)
	Kit.button(tools, Text.t("bag.sort"), sort, &"", "sort")
	var grid: GridContainer = Kit.grid(body, 10, 3)
	for i: int in range(CELLS):
		var slot: Button = Slot.new()
		slot.custom_minimum_size = Vector2(46.0, 46.0)
		slot.texture_filter = CanvasItem.TEXTURE_FILTER_LINEAR_WITH_MIPMAPS
		slot.accepts = _accepts.bind(i)
		slot.item_dropped.connect(_dropped.bind(i))
		slot.right_clicked.connect(func(_at: Vector2) -> void: _use(i))
		slot.gui_input.connect(_slot_input.bind(i))
		slot.tip = _tooltip.bind(i)
		grid.add_child(slot)
		_slots.append(slot)
	_note = Kit.label(body, "", &"RfMuted", true)
	_note.custom_minimum_size.x = 480.0
	var foot: HBoxContainer = _win["foot"]
	for key: String in ["bag.dalant", "bag.gold"]:
		Kit.label(foot, Text.t(key), &"RfMuted")
		_money.append(Kit.label(foot, "", &"RfGold"))
	Kit.gap(foot)
	_count = Kit.label(foot, "", &"RfNumMuted")
	dialogs = Dialogs.new()
	parent_root.add_child(dialogs)
	var watch: Node = DragWatch.new()
	watch.connect("dropped_outside", _drop_to_ground)
	parent_root.add_child(watch)
	ClientSession.bag_changed.connect(func(_n: int, _items: Array) -> void: refresh_ui())
	ClientSession.equipment_changed.connect(func(_items: Array) -> void: refresh_ui())
	ClientSession.phase_changed.connect(func(_phase: String, _detail: String) -> void: refresh_ui())
	ClientSession.item_request_result.connect(func(op: String, code: int) -> void:
		if code != 0 and op != "unequip":
			_say(Text.t("bag.refused", {"why": Refusals.text(op, code)}))
	)
	refresh_ui()

func set_key(key: String) -> void:
	Kit.set_key(_win, key)

func _say(text: String) -> void:
	_note.text = text

## The bag as the server sent it; nothing outside the world.
func _bag() -> Array:
	return ClientSession.bag_items if ClientSession.is_in_world() else []

## The item in a cell, or empty.
func item_at(cell: int) -> Dictionary:
	for item: Dictionary in _bag():
		if int(_cell_of.get(int(item["serial"]), -1)) == cell:
			return item
	return {}

## Keeps every known item where it was and gives new ones the first free cell.
func _arrange() -> void:
	var who: String = ClientSession.local_char_name
	var store: ConfigFile = ConfigFile.new()
	store.load(order_file)
	if who != _owner:
		_owner = who
		_cell_of = {}
		for serial: String in (store.get_value("bag", who, {}) as Dictionary):
			_cell_of[int(serial)] = int(store.get_value("bag", who)[serial])
	var bag: Array = _bag()
	if bag.is_empty():
		return
	var taken: Dictionary = {}
	var placed: Dictionary = {}
	for item: Dictionary in bag:
		var serial: int = int(item["serial"])
		var cell: int = int(_cell_of.get(serial, -1))
		if cell >= 0 and cell < CELLS and not taken.has(cell):
			taken[cell] = true
			placed[serial] = cell
	var free: int = 0
	for item: Dictionary in bag:
		if placed.has(int(item["serial"])):
			continue
		while taken.has(free):
			free += 1
		taken[free] = true
		placed[int(item["serial"])] = free
	if placed != _cell_of:
		_cell_of = placed
		_keep()

func _keep() -> void:
	var store: ConfigFile = ConfigFile.new()
	store.load(order_file)
	var out: Dictionary = {}
	for serial: int in _cell_of:
		out[str(serial)] = _cell_of[serial]
	store.set_value("bag", _owner, out)
	store.save(order_file)

## Weapons first, then armour and the rest by table; higher grades first, then by name.
func sort() -> void:
	var list: Array = _bag().duplicate()
	var rank: Callable = func(item: Dictionary) -> Array:
		var table: int = int(item["table_code"])
		var row: int = int(item["item_index"])
		return [0 if table == 6 else table + 1, -int(Items.facts(table, row).get("grade", 0)), Items.name_of(table, row), int(item["serial"])]
	list.sort_custom(func(a: Dictionary, b: Dictionary) -> bool: return rank.call(a) < rank.call(b))
	_cell_of = {}
	for i: int in range(mini(list.size(), CELLS)):
		_cell_of[int(list[i]["serial"])] = i
	_keep()
	refresh_ui()

func _shown(item: Dictionary) -> bool:
	var table: int = int(item["table_code"])
	var fits: bool = _filter.is_empty() or (TABS[_filter] as Array).has(table)
	if _filter == "other":
		fits = not TABS.values().any(func(tables: Array) -> bool: return tables.has(table))
	return fits and (_query.is_empty() or Items.name_of(table, int(item["item_index"])).to_lower().contains(_query))

func refresh_money() -> void:
	if _money.size() == 2:
		var live: bool = ClientSession.is_in_world()
		_money[0].text = Kit.money(ClientSession.local_dalant) if live else "—"
		_money[1].text = Kit.money(ClientSession.local_gold) if live else "—"

func refresh_ui() -> void:
	if panel == null:
		return
	Kit.pick(_tabs, _filter)
	var live: bool = ClientSession.is_in_world()
	_arrange()
	_note.text = Text.t("bag.hint" if live else "bag.offline")
	_count.text = Text.t("bag.count", {"used": _bag().size(), "all": CELLS}) if live else ""
	for i: int in range(CELLS):
		var item: Dictionary = item_at(i)
		var slot: Button = _slots[i]
		slot.set_item(item)
		slot.set("dim", not item.is_empty() and not _shown(item))
		slot.tooltip_text = " " if not item.is_empty() else ""
		slot.queue_redraw()
	refresh_money()

func _tooltip(cell: int) -> Control:
	var item: Dictionary = item_at(cell)
	var tip: HBoxContainer = Tooltip.new()
	var worn: Array = []
	var table: int = int(item.get("table_code", -1))
	if table >= 0 and table <= 10:
		for other: Dictionary in ClientSession.equipment_items:
			if int(other["table_code"]) == table:
				worn.append(other)
	tip.show_item(item, worn, {"level": ClientSession.local_level, "worn": ClientSession.equipment_items})
	return tip

## Right click: drink a potion, wear what can be worn.
func _use(cell: int) -> void:
	var item: Dictionary = item_at(cell)
	if item.is_empty():
		return
	if int(item["table_code"]) == POTION_TABLE:
		ClientSession.use_potion(int(item["serial"]))
	elif int(item["table_code"]) <= 10:
		ClientSession.equip_item(int(item["serial"]))

## Shift-click splits a stack, once the core can.
func _slot_input(event: InputEvent, cell: int) -> void:
	var click: InputEventMouseButton = event as InputEventMouseButton
	if click == null or not click.pressed or click.button_index != MOUSE_BUTTON_LEFT or not click.shift_pressed:
		return
	var item: Dictionary = item_at(cell)
	if int(item.get("amount", 0)) > 1 and int(item.get("table_code", 0)) > 10 and ClientSession.has_method("split_item"):
		dialogs.amount(Text.t("bag.split_title"), int(item["amount"]) - 1, func(n: int) -> void: ClientSession.call("split_item", int(item["serial"]), n))

func _accepts(data: Dictionary, _cell: int) -> bool:
	return ClientSession.is_in_world() and not (data.get("item", {}) as Dictionary).is_empty()

## From the bag: move, swap or put on the same stack. From the character window: take off.
func _dropped(data: Dictionary, cell: int) -> void:
	var item: Dictionary = data["item"]
	if item.has("part"):
		ClientSession.unequip_item(int(item["serial"]))
		return
	var from: int = int(item["serial"])
	var there: Dictionary = item_at(cell)
	var same: bool = not there.is_empty() and int(there["table_code"]) == int(item["table_code"]) and int(there["item_index"]) == int(item["item_index"])
	if same and int(item["table_code"]) > 10 and ClientSession.has_method("merge_items"):
		ClientSession.call("merge_items", from, int(there["serial"]), int(item["amount"]))
		return
	if not there.is_empty():
		_cell_of[int(there["serial"])] = _cell_of.get(from, cell)
	_cell_of[from] = cell
	_keep()
	refresh_ui()

## Names the item and the amount before anything leaves the bag.
func _drop_to_ground(data: Dictionary) -> void:
	var item: Dictionary = data["item"]
	if item.has("part") or not ClientSession.is_in_world():
		return
	var table: int = int(item["table_code"])
	var ask: Callable = func(count: int) -> void:
		dialogs.ask(Text.t("bag.drop_title"), Text.t("bag.drop_ask", {"item": Items.name_of(table, int(item["item_index"])), "count": count}), func() -> void:
			ClientSession.drop_item(int(item["serial"]), count), Text.t("bag.drop_yes"), Text.t("dialog.cancel"))
	# For equipment `amount` is its durability, not a count.
	if table > 9 and int(item["amount"]) > 1:
		dialogs.amount(Text.t("bag.drop_title"), int(item["amount"]), func(n: int) -> void: ask.call_deferred(n))
	else:
		ask.call(1 if table <= 9 else int(item["amount"]))
