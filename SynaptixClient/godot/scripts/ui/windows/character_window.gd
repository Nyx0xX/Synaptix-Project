extends RefCounted
## Character window: worn gear around the race picture on the left, stats, mastery and preview tools on the right.
## Combat values come from the server later, so they show "—" instead of made-up numbers.

const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")
const ARMOR: Array[Array] = [["helmet", "Helmet"], ["upper", "Upper armour"], ["lower", "Lower armour"], ["gauntlet", "Gloves"], ["shoe", "Shoes"]]
const ARMOR_ROW: Dictionary = {"bellato": 0, "cora": 5, "accretia": 10}
const WEAPON_CELLS: Array[int] = [15, 16, 15, -1]
const TIER_NAMES: Dictionary = {"t0_recruit": "Recruit", "t1_warrior": "Warrior", "t2_ranger": "Ranger", "t3_mystic": "Mystic"}
const PRESETS: Dictionary = {"BM": "Bellato man", "BF": "Bellato woman", "CM": "Cora man", "CF": "Cora woman", "AA": "Accretia"}
const PT: Array[Array] = [["melee", "Melee"], ["range", "Range"], ["force", "Force"], ["defense", "Defense"]]

var panel: PanelContainer = null
var active_tab: String = "STATS"
var _win: Dictionary = {}
var _tabs: Dictionary = {}
var _art: TextureRect = null
var _name: Label = null
var _sub: Label = null
var _gear: Dictionary = {}
var _pane: VBoxContainer = null

func build(parent_root: Control) -> void:
	_win = Kit.window(parent_root, "CharacterWindowPanel", "char", "Character", 566.0, Vector2(400.0, 130.0), false)
	panel = _win["panel"]
	var line: HBoxContainer = Kit.row(_win["body"], 16)
	var left: VBoxContainer = Kit.col(line, 8)
	var doll: HBoxContainer = Kit.row(left, 6)
	var col_a: VBoxContainer = Kit.col(doll, 4)
	for def: Array in ARMOR:
		_gear[def[0]] = _gear_slot(col_a, func() -> void: ClientSession.cycle_armor_slot_tier(str(def[0])))
	var frame: Control = Control.new()
	frame.custom_minimum_size = Vector2(176.0, 266.0)
	frame.clip_contents = true
	doll.add_child(frame)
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
	var col_b: VBoxContainer = Kit.col(doll, 4)
	_gear["weapon"] = _gear_slot(col_b, func() -> void: ClientSession.cycle_weapon_preset())
	for id: String in ["Shield", "Booster", "Ring", "Amulet"]:
		var empty: Button = _gear_slot(col_b, Callable())
		empty.set("word", "—")
		empty.tooltip_text = "%s: nothing worn" % id

	var right: VBoxContainer = Kit.col(line, 8)
	Kit.wide(right)
	_tabs = Kit.tabs(right, [["STATS", "Stats"], ["MASTERY", "Mastery"], ["TOOLS", "Preview"]], func(id: String) -> void:
		active_tab = id
		refresh_ui()
	)
	_pane = Kit.col(right, 7)
	refresh_ui()

func _gear_slot(parent: Node, pressed: Callable) -> Button:
	var s: Button = Kit.slot(parent, 50.0)
	if pressed.is_valid():
		s.pressed.connect(pressed)
	return s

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
	Kit.pick(_tabs, active_tab)
	_art.texture = Kit.race_picture(ClientSession.local_faction)
	_name.text = ClientSession.local_char_name
	_sub.text = "Level %d, %s" % [ClientSession.local_level, Kit.race_name(ClientSession.local_faction)]
	var first: int = int(ARMOR_ROW[Kit.race_id(ClientSession.local_faction)])
	var has_pack: bool = ModularArmorRig.has_any_race_armor(ClientSession.local_preset_code)
	for i: int in range(ARMOR.size()):
		var id: String = ARMOR[i][0]
		var tier: String = str(ClientSession.armor_slot_tiers.get(id, "t0_recruit"))
		var s: Button = _gear[id]
		s.set("art", Kit.icon(first + i))
		s.disabled = not has_pack
		s.set("count_text", tier.left(2).to_upper() if has_pack else "")
		s.set("grade", Color.TRANSPARENT if tier == "t0_recruit" or not has_pack else Kit.GRADES[[0, 4, 7, 2][maxi(0, ClientSession.ARMOR_TIER_ORDER.find(tier))]])
		s.tooltip_text = "%s: %s\nClick for the next look" % [ARMOR[i][1], TIER_NAMES.get(tier, tier)] if has_pack else "%s: no armour models for this character yet" % ARMOR[i][1]
	var w: Button = _gear["weapon"]
	var at: int = clampi(ClientSession.active_weapon_idx, 0, WEAPON_CELLS.size() - 1)
	w.set("art", Kit.icon(WEAPON_CELLS[at]))
	w.set("word", "—")
	w.set("plus_text", "+%d" % ClientSession.active_talic_level if ClientSession.active_talic_level > 0 else "")
	w.set("grade", ClientSession.active_talic_color if ClientSession.active_talic_level > 0 else Color.TRANSPARENT)
	w.tooltip_text = "%s\n%s\nClick for the next weapon [Ctrl+Shift+F7]" % [ClientSession.active_weapon_name, ClientSession.active_talic_name]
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
			var bon: Dictionary = ClientSession.collection_bonuses
			_pair("Relic bonus", "%d / %d" % [int(bon.get("unlocked", 0)), int(bon.get("total", 0))])
			Kit.label(_pane, "Attack +%d, defense +%d, HP +%d, FP +%d" % [int(bon.get("atk", 0)), int(bon.get("def", 0)), int(bon.get("hp", 0)), int(bon.get("fp", 0))], &"RfOk", true)
		"MASTERY":
			for def: Array in PT:
				var now: int = int(ClientSession.pt_masteries.get(def[0], 1))
				var line: HBoxContainer = Kit.row(_pane, 6)
				Kit.wide(Kit.label(line, str(def[1])))
				Kit.label(line, "%d / 99" % now, &"RfNum")
				Kit.bar(_pane, "accent_active", 8.0).call("put", now, 99)
		"TOOLS":
			Kit.label(_pane, "For trying looks on this computer. Nothing is sent to the server.", &"RfMuted", true)
			Kit.label(_pane, "Character", &"RfHead")
			var presets: Dictionary = {}
			var list: Array = []
			for code: String in ClientSession.PRESET_CYCLE:
				list.append([code, code])
			presets = Kit.tabs(_pane, list, func(code: String) -> void:
				ClientSession.set_player_preset(code)
				refresh_ui()
			, &"RfSeg")
			for code: String in presets:
				(presets[code] as Button).tooltip_text = str(PRESETS.get(code, code))
			Kit.pick(presets, ClientSession.local_preset_code)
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
