extends RefCounted
## Character window: the sixteen equipment places around the race picture, stats, mastery and preview tools on the right.
## In the world the places show only what the server sent; before that they are empty or the GM's own preview.
## Combat values come from the server later, so they show "—" instead of made-up numbers.

const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")
const GmGate: GDScript = preload("res://scripts/ui/gm_gate.gd")
const Gear: GDScript = preload("res://scripts/ui/windows/gear_slots.gd")
const Items: GDScript = preload("res://scripts/ui/items/item_library.gd")
const Slot: GDScript = preload("res://scripts/ui/items/item_slot.gd")
const Tooltip: GDScript = preload("res://scripts/ui/items/item_tooltip.gd")
const Text: GDScript = preload("res://scripts/ui/text.gd")
const SIDE: float = 44.0
const STEP: float = 48.0
## Space between the accessory columns and the armour and weapon columns.
const APART: float = 10.0
const ART_W: float = 176.0
const ARMOR_IDS: Array[String] = ["helmet", "upper", "lower", "gauntlet", "shoe"]
const TIER_NAMES: Dictionary = {"t0_recruit": "Recruit", "t1_warrior": "Warrior", "t2_ranger": "Ranger", "t3_mystic": "Mystic"}
const PT: Array[Array] = [["melee", "Melee"], ["range", "Range"], ["force", "Force"], ["defense", "Defense"]]

var panel: PanelContainer = null
var _doll: Control = null
var _frame: Control = null
var _note: Label = null
var active_tab: String = "STATS"
var _win: Dictionary = {}
var _tabs: Dictionary = {}
var _art: TextureRect = null
var _name: Label = null
var _sub: Label = null
var _gear: Dictionary = {}
var _pane: VBoxContainer = null

func build(parent_root: Control) -> void:
	_win = Kit.window(parent_root, "CharacterWindowPanel", "char", "Character", 640.0, Vector2(400.0, 130.0), false)
	panel = _win["panel"]
	var line: HBoxContainer = Kit.row(_win["body"], 16)
	var left: VBoxContainer = Kit.col(line, 6)
	_doll = Control.new()
	left.add_child(_doll)
	_note = Kit.label(left, "", &"RfMuted", true)
	_note.visible = false
	var frame: Control = Control.new()
	_frame = frame
	frame.clip_contents = true
	_doll.add_child(frame)
	_art = Kit.picture(frame, null, 10.0)
	_art.stretch_mode = TextureRect.STRETCH_KEEP_ASPECT_COVERED
	_art.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	var shade: Control = Control.new()
	shade.mouse_filter = Control.MOUSE_FILTER_IGNORE
	shade.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	shade.draw.connect(func() -> void:
		var s: Vector2 = shade.size
		var deep: Color = Kit.c("abyss", 0.94)
		var none: Color = Kit.c("abyss", 0.0)
		shade.draw_polygon(PackedVector2Array([Vector2(0.0, s.y - 110.0), Vector2(s.x, s.y - 110.0), s, Vector2(0.0, s.y)]), PackedColorArray([none, none, deep, deep]))
		shade.draw_rect(Rect2(0.5, 0.5, s.x - 1.0, s.y - 1.0), Kit.c("border_strong"), false, 1.0)
	)
	frame.add_child(shade)
	var names: VBoxContainer = Kit.col(frame, 0)
	names.set_anchors_and_offsets_preset(Control.PRESET_BOTTOM_WIDE)
	names.grow_vertical = Control.GROW_DIRECTION_BEGIN
	names.offset_left = 10.0
	names.offset_right = -10.0
	names.offset_bottom = -8.0
	_name = Kit.label(names, "", &"RfName")
	_name.text_overrun_behavior = TextServer.OVERRUN_TRIM_ELLIPSIS
	_sub = Kit.label(names, "")
	_sub.text_overrun_behavior = TextServer.OVERRUN_TRIM_ELLIPSIS
	for def: Dictionary in Gear.SLOTS:
		var id: String = def["id"]
		var s: Button = Slot.new()
		s.custom_minimum_size = Vector2(SIDE, SIDE)
		s.texture_filter = CanvasItem.TEXTURE_FILTER_LINEAR_WITH_MIPMAPS
		_doll.add_child(s)
		s.accepts = _accepts.bind(id)
		s.item_dropped.connect(func(data: Dictionary) -> void: ClientSession.equip_item(int(data["item"]["serial"])))
		s.tip = _tooltip.bind(id)
		s.set("line_art", true)
		s.set("art", Gear.art(id))
		s.size = Vector2(SIDE, SIDE)
		s.pressed.connect(_preview.bind(id))
		s.gui_input.connect(_slot_input.bind(id))
		_gear[id] = s
	_place()
	ClientSession.equipment_changed.connect(func(_items: Array) -> void:
		_note.visible = false
		refresh_ui()
	)
	ClientSession.phase_changed.connect(func(_phase: String, _detail: String) -> void: refresh_ui())
	ClientSession.item_request_result.connect(func(op: String, code: int) -> void:
		if op == "unequip" and code != 0:
			_note.text = "The server did not take it off (code %d)." % code
			_note.visible = true
	)

	var right: VBoxContainer = Kit.col(line, 8)
	Kit.wide(right)
	_tabs = Kit.tabs(right, [["STATS", "Stats"], ["MASTERY", "Mastery"], ["TOOLS", "Preview"]], func(id: String) -> void:
		active_tab = id
		refresh_ui()
	)
	_pane = Kit.col(right, 7)
	refresh_ui()

func _place() -> void:
	var end: Vector2 = Vector2.ZERO
	for def: Dictionary in Gear.SLOTS:
		var spot: Vector2 = def["at"]
		var x: float = [0.0, STEP + APART, 2.0 * STEP + APART + ART_W + 4.0, 3.0 * STEP + 2.0 * APART + ART_W + 4.0][int(spot.x)]
		var at: Vector2 = Vector2(x, spot.y * STEP)
		(_gear[def["id"]] as Button).position = at
		end = end.max(at + Vector2(SIDE, SIDE))
	_frame.position = Vector2(2.0 * STEP + APART, 0.0)
	_frame.size = Vector2(ART_W, maxf(266.0, end.y))
	_doll.custom_minimum_size = Vector2(end.x, _frame.size.y)

## A GM tries looks on this computer by clicking a place; nothing is sent to the server.
func _preview(id: String) -> void:
	if not GmGate.is_gm() or ClientSession.is_in_world():
		return
	if ARMOR_IDS.has(id):
		ClientSession.cycle_armor_slot_tier(id)
	elif id == "weapon":
		ClientSession.cycle_weapon_preset()

## A bag item of the right kind may be dragged onto its place. A mount goes only into the mount place.
func _accepts(data: Dictionary, id: String) -> bool:
	var item: Dictionary = data.get("item", {})
	if item.is_empty() or item.has("part") or not ClientSession.is_in_world():
		return false
	var table: int = int(item["table_code"])
	if Gear.is_mount(table, int(item["item_index"])):
		return id == "mount"
	return Gear.SLOTS.any(func(def: Dictionary) -> bool: return def["id"] == id and int(def["table"]) == table)

func _tooltip(id: String) -> Control:
	var tip: HBoxContainer = Tooltip.new()
	tip.show_item((_gear[id] as Button).get("item"), [], {"level": ClientSession.local_level, "worn": ClientSession.equipment_items})
	return tip

## Right click or double click takes a worn item off, as in the original.
func _slot_input(event: InputEvent, id: String) -> void:
	var click: InputEventMouseButton = event as InputEventMouseButton
	if click == null or not click.pressed or not ClientSession.is_in_world():
		return
	if click.button_index != MOUSE_BUTTON_RIGHT and not (click.button_index == MOUSE_BUTTON_LEFT and click.double_click):
		return
	var item: Dictionary = Gear.worn(ClientSession.equipment_items).get(id, {})
	if not item.is_empty():
		ClientSession.unequip_item(int(item["serial"]))

## Server name of an item. The loot code has the name table loaded already.
func _item_name(table: int, row: int) -> String:
	var names: Node = panel.get_tree().root.find_child("LootDirector", true, false) if panel.is_inside_tree() else null
	return str(names.call("item_name", table, row)) if names != null else "Item %d-%d" % [table, row]

func _fill_gear() -> void:
	var live: bool = ClientSession.is_in_world()
	var gm: bool = GmGate.is_gm()
	var worn: Dictionary = Gear.worn(ClientSession.equipment_items) if live else {}
	for def: Dictionary in Gear.SLOTS:
		var id: String = def["id"]
		var s: Button = _gear[id]
		var item: Dictionary = worn.get(id, {})
		var shown: String = "empty"
		var hint: String = ""
		if live:
			if not item.is_empty():
				shown = Items.name_of(int(item["table_code"]), int(item["item_index"]))
				hint = "\n" + Text.t("gear.take_off")
		elif gm and ARMOR_IDS.has(id) and ModularArmorRig.has_any_race_armor(ClientSession.local_preset_code):
			var tier: String = str(ClientSession.armor_slot_tiers.get(id, "t0_recruit"))
			shown = "%s (preview)" % TIER_NAMES.get(tier, tier)
			hint = "\nClick for the next look"
		elif gm and id == "weapon":
			shown = "%s (preview)" % ClientSession.active_weapon_name
			hint = "\nClick for the next weapon [Ctrl+Shift+F7]"
		var full: bool = shown != "empty"
		s.set_item(item)
		if item.is_empty():
			s.set("line_art", true)
			s.set("art", Gear.art(id))
			s.set("grade", Kit.c("accent_active") if full else Color.TRANSPARENT)
		s.set("dim", not full)
		s.set("count_text", str(int(item["amount"])) if not item.is_empty() and int(def["table"]) == 10 else "")
		# A third normal bullet sits in the special place and is still called a bullet.
		var label: String = str(def["name"])
		if id == "bullet3" and not item.is_empty() and not Gear.EFFECT_BULLETS.has(int(item["item_index"])):
			label = "Bullet"
		s.tooltip_text = "%s: %s%s" % [label, shown, hint]
		s.queue_redraw()

func set_key(key: String) -> void:
	Kit.set_key(_win, key)

func _pair(title: String, value: String, look: StringName = &"RfNum", tip: String = "") -> void:
	var line: HBoxContainer = Kit.row(_pane, 8)
	Kit.wide(Kit.label(line, title))
	var lbl: Label = Kit.label(line, value, look)
	if not tip.is_empty():
		lbl.tooltip_text = tip
		lbl.mouse_filter = Control.MOUSE_FILTER_STOP
	Kit.rule(_pane)

func refresh_vitals() -> void:
	if panel != null and panel.visible and active_tab == "STATS":
		_fill_pane()

func refresh_ui() -> void:
	if panel == null:
		return
	var gm: bool = GmGate.is_gm()
	(_tabs["TOOLS"] as Button).visible = gm
	if not gm and active_tab == "TOOLS":
		active_tab = "STATS"
	Kit.pick(_tabs, active_tab)
	_art.texture = Kit.race_picture(ClientSession.local_faction)
	_name.text = ClientSession.local_char_name
	_sub.text = "Level %d, %s" % [ClientSession.local_level, Kit.race_name(ClientSession.local_faction)]
	_fill_gear()
	_fill_pane()
	Kit.fit(panel)

func _fill_pane() -> void:
	Kit.clear(_pane)
	match active_tab:
		"STATS":
			for v: Array in [["HP", ClientSession.local_hp, ClientSession.local_max_hp], ["FP", ClientSession.local_fp, ClientSession.local_max_fp], ["SP", ClientSession.local_sp, ClientSession.local_max_sp], ["DP", ClientSession.local_dp, ClientSession.local_max_dp]]:
				_pair(str(v[0]), "%s / %s" % [Kit.money(int(v[1])), Kit.money(int(v[2]))])
			_pair("Attack", "—", &"RfNumMuted", "The server works this out. It is not sent to the client yet.")
			_pair("Defense", "—", &"RfNumMuted", "The server works this out. It is not sent to the client yet.")
		"MASTERY":
			for def: Array in PT:
				var now: int = int(ClientSession.pt_masteries.get(def[0], 1))
				var line: HBoxContainer = Kit.row(_pane, 6)
				Kit.wide(Kit.label(line, str(def[1])))
				Kit.label(line, "%d / 99" % now, &"RfNum")
				Kit.bar(_pane, "accent_active", 8.0).call("put", now, 99)
		"TOOLS":
			Kit.label(_pane, "For trying looks on this computer. Nothing is sent to the server.", &"RfMuted", true)
			Kit.label(_pane, "Weapon", &"RfHead")
			var weapons: Array = []
			for i: int in range(ClientSession.WEAPON_PRESETS.size()):
				weapons.append([i, str(ClientSession.WEAPON_PRESETS[i]["short"]).capitalize()])
			Kit.pick(Kit.tabs(_pane, weapons, func(i: int) -> void: ClientSession.set_weapon_preset_index(i), &"RfSeg"), ClientSession.active_weapon_idx)
			Kit.label(_pane, "Weapon upgrade", &"RfHead")
			var talics: Array = []
			for i: int in range(ClientSession.TALIC_TIERS.size()):
				talics.append([i, "+%d" % int(ClientSession.TALIC_TIERS[i]["level"])])
			Kit.pick(Kit.tabs(_pane, talics, func(i: int) -> void: ClientSession.set_talic_tier_index(i), &"RfSeg"), ClientSession.active_talic_tier_idx)
