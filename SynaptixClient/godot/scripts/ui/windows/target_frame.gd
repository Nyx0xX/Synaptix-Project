class_name TargetFrameWindow
extends RefCounted
## Target block at the top centre, and the buff row below the player block (`ui/windows/target_frame.gd`).

const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")
const Text: GDScript = preload("res://scripts/ui/text.gd")
const Facts: GDScript = preload("res://scripts/ui/lobby/lobby_facts.gd")
const Style: GDScript = preload("res://scripts/ui/name_style.gd")
## Pictures for the client's own buffs, by effect id. Server buffs arrive as "FORCE #<n>".
const BUFF_ICONS: Dictionary = {301: 237, 302: 229, 303: 228}
const LOW_SEC: int = 10

var target_panel: PanelContainer = null
var _face: TextureRect = null
var _name: Label = null
var _level: Label = null
var _sub: Label = null
var _dist: Label = null
var _hp: Control = null
var _buffs: HBoxContainer = null
var _cells: Dictionary = {}

func build(parent_root: Control) -> void:
	target_panel = Kit.hud_panel(parent_root, "TargetFramePanel", 470.0)
	target_panel.set_anchors_and_offsets_preset(Control.PRESET_CENTER_TOP)
	target_panel.grow_horizontal = Control.GROW_DIRECTION_BOTH
	target_panel.offset_top = Kit.GUTTER
	target_panel.visible = false
	var box: VBoxContainer = Kit.col(Kit.pad(target_panel, 11, 8, 11, 10), 6)
	var head: HBoxContainer = Kit.row(box, 9)
	_face = Kit.symbol(head, "foe", 30.0, "status_danger")
	var names: VBoxContainer = Kit.col(head, 0)
	Kit.wide(names)
	var top: HBoxContainer = Kit.row(names, 8)
	_name = Kit.label(top, "", &"RfName")
	_level = Kit.label(top, "", &"RfChip")
	_sub = Kit.label(names, "", &"RfMuted")
	var right: VBoxContainer = Kit.col(head, 0)
	right.alignment = BoxContainer.ALIGNMENT_CENTER
	_dist = Kit.label(right, "", &"RfNumMuted")
	_dist.horizontal_alignment = HORIZONTAL_ALIGNMENT_RIGHT
	Kit.icon_button(head, "x", "Clear target", func() -> void: ClientSession.clear_active_target(), Vector2(24.0, 24.0), 15)
	_hp = Kit.bar(box, "gauge_hp", 20.0)

	_buffs = Kit.row(parent_root, 6)
	_buffs.name = "BuffRow"
	_buffs.position = Vector2(Kit.GUTTER + 2.0, 122.0)
	_buffs.mouse_filter = Control.MOUSE_FILTER_IGNORE

func refresh_target(tinfo: Dictionary) -> void:
	if target_panel == null:
		return
	target_panel.visible = not tinfo.is_empty()
	if tinfo.is_empty():
		return
	var lv: int = int(tinfo.get("level", 1))
	var hp: int = int(tinfo.get("hp", 0))
	var full: int = maxi(1, int(tinfo.get("max_hp", 1)))
	var monster: bool = bool(tinfo.get("is_monster", true))
	var kind: String = Style.kind_of(tinfo)
	var npc: bool = kind == "npc"
	var own: bool = bool(tinfo.get("is_self", false))
	# Never a level or HP the server did not send. Own values and monsters are known; for anybody else the
	# core says so with `has_level` / `has_hp`.
	var knows_level: bool = own or monster or bool(tinfo.get("has_level", false))
	var knows_hp: bool = own or (monster and not npc) or bool(tinfo.get("has_hp", false))
	Kit.show_pic(_face, "foe" if monster else "char", "status_danger" if monster else "accent_active")
	_name.text = str(tinfo.get("name", Text.t("target.unnamed")))
	_level.visible = not npc and knows_level and lv > 0
	_level.text = Text.t("target.level", {"level": lv})
	_level.remove_theme_color_override("font_color")
	if monster:
		_level.add_theme_color_override("font_color", Style.level_colour(lv, ClientSession.local_level))
	_sub.text = Text.t("target.monster") if monster else (Text.t("target.self") if own else _player_line(int(tinfo.get("serial", 0))))
	_name.remove_theme_color_override("font_color")
	_sub.remove_theme_font_size_override("font_size")
	_sub.remove_theme_color_override("font_color")
	if not kind.is_empty():
		_name.add_theme_color_override("font_color", Style.colour(kind))
	if npc:
		# What the NPC does, large; who it is, small and quiet below.
		var role: String = str(tinfo.get("role", ""))
		_name.text = role if not role.is_empty() else _name.text
		_sub.text = str(tinfo.get("own_name", ""))
		_sub.add_theme_font_size_override("font_size", maxi(12, _name.get_theme_font_size("font_size") - 3))
		_sub.add_theme_color_override("font_color", Color("#e8edf7"))
	_dist.text = "%.0f m" % float(tinfo.get("distance_m", 0.0))
	_hp.visible = knows_hp
	if knows_hp:
		_hp.call("put", hp, full, Text.t("target.hp", {"hp": Kit.money(hp), "max": Kit.money(full), "percent": roundi(100.0 * hp / full)}))

## Race and guild of another player, as far as `ClientSession.players` has them (core package 2b).
func _player_line(serial: int) -> String:
	var players: Variant = ClientSession.get("players")
	var who: Dictionary = (players as Dictionary).get(serial, {}) if players is Dictionary else {}
	var parts: PackedStringArray = [Text.t("target.player")]
	if who.has("race_code"):
		var race: int = Facts.race_of(int(who["race_code"]))
		if race >= 0 and race < 3:
			parts.append(Text.t("race." + ["bellato", "cora", "accretia"][race]))
	if int(who.get("guild_serial", 0)) > 0:
		parts.append(Text.t("target.in_guild"))
	return ", ".join(parts)

## Only new or ended buffs change the row. The seconds are written into the existing cells.
func refresh_buffs() -> void:
	if _buffs == null:
		return
	var seen: Dictionary = {}
	for b: Dictionary in ClientSession.active_buffs:
		var id: int = int(b.get("effect_index", 0))
		var left: int = int(b.get("left_sec", 0))
		seen[id] = true
		if not _cells.has(id):
			var box: VBoxContainer = Kit.col(_buffs, 1)
			var art: Texture2D = Kit.icon(int(BUFF_ICONS[id])) if BUFF_ICONS.has(id) else null
			if art == null:
				# From 10000 on: own skills, from 20000 on: own forces (combat_director.gd). Below: force numbers of the server.
				var entry: Array = Kit.skill_entry(id < 10000 or id >= 20000, id % 10000)
				art = Kit.icon(int(entry[0])) if not entry.is_empty() and int(entry[0]) >= 0 else null
			Kit.slot(box, 32.0, art if art != null else Kit.line_icon("support"), str(b.get("title", "Buff"))).set("line_art", art == null)
			var time: Label = Kit.label(box, "", &"RfNum")
			time.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
			time.add_theme_constant_override("outline_size", 4)
			time.add_theme_color_override("font_outline_color", Color(0.0, 0.0, 0.0, 0.7))
			_cells[id] = [box, time]
		var lbl: Label = _cells[id][1]
		lbl.text = "%d:%02d" % [floori(left / 60.0), left % 60]
		lbl.theme_type_variation = &"RfWarn" if left <= LOW_SEC else &"RfNum"
	for id: int in _cells.keys():
		if not seen.has(id):
			(_cells[id][0] as Node).queue_free()
			_cells.erase(id)
