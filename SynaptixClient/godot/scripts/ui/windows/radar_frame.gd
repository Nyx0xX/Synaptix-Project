extends RefCounted
## Radar block at the top right with map name, weather, world time and Chip War row, and the quest list below it.
## The size (small, medium, large) is a choice in the settings. The quest list is as wide as the radar.

const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")
const GmGate: GDScript = preload("res://scripts/ui/gm_gate.gd")
const RadarCanvas: GDScript = preload("res://scripts/ui/radar_canvas.gd")
const Commands: GDScript = preload("res://scripts/world/atmosphere/atmosphere_commands.gd")
const WAR_NAMES: Array[String] = ["", "Omen", "War", "Climax", "Ending"]
const SIZES: Dictionary = {"small": Vector2(190.0, 172.0), "medium": Vector2(230.0, 208.0), "large": Vector2(274.0, 250.0), "map": Vector2(560.0, 520.0)}
const TRACKED: int = 3
## First match wins.
const WEATHER_PICS: Array[Array] = [["storm", "storm"], ["thunder", "storm"], ["rain", "rain"], ["snow", "snow"], ["blizz", "snow"], ["ash", "dust"], ["sand", "dust"], ["dust", "dust"], ["fog", "fog"], ["mist", "fog"], ["cloud", "fog"], ["overcast", "fog"], ["ecl", "ecl"]]

var panel: PanelContainer = null
var _sky: Button = null
var _gm: Button = null
var _browser: Button = null
var _map: Button = null
var canvas: Control = null
var _column: VBoxContainer = null
var _title: Label = null
var _coord: Label = null
var _filters: HBoxContainer = null
var _zoom: HBoxContainer = null
var _weather_icon: TextureRect = null
var _weather: Label = null
var _time: Label = null
var _war: Label = null
var _tracker: PanelContainer = null
var _quests: VBoxContainer = null
var _quest_count: Label = null
var _fold: Button = null
var _folded: bool = false
var _wait: float = 0.0

func build(parent_root: Control, open_map: Callable, open_sky: Callable) -> void:
	_column = Kit.col(parent_root, 16)
	_column.name = "RadarColumn"
	_column.mouse_filter = Control.MOUSE_FILTER_IGNORE
	_column.set_anchors_and_offsets_preset(Control.PRESET_TOP_RIGHT)
	_column.grow_horizontal = Control.GROW_DIRECTION_BEGIN
	_column.offset_right = -Kit.GUTTER
	_column.offset_top = Kit.GUTTER
	panel = Kit.hud_panel(_column, "RadarPanel", 0.0)
	var box: VBoxContainer = Kit.col(panel, 0)
	var head: HBoxContainer = Kit.row(Kit.pad(box, 8, 3, 3, 3), 4)
	_title = Kit.label(head, "", &"RfStrong")
	_title.text_overrun_behavior = TextServer.OVERRUN_TRIM_ELLIPSIS
	_title.mouse_filter = Control.MOUSE_FILTER_STOP
	Kit.wide(_title)
	_gm = Kit.icon_button(head, "leader", "GM panel", func() -> void: panel.get_tree().call_group(&"gm_panel", &"toggle"), Vector2(24.0, 24.0), 16)
	_browser = Kit.icon_button(head, "eye", "Asset browser   [Ctrl+Shift+F9]", func() -> void: panel.get_tree().call_group(&"gameplay_windows_gm", &"open_asset_browser"), Vector2(24.0, 24.0), 16)
	_map = Kit.icon_button(head, "map", "Travel map   [F11]", open_map, Vector2(24.0, 24.0), 16)

	canvas = RadarCanvas.new()
	canvas.clip_contents = true
	Kit.pad(box, 1, 0, 1, 0).add_child(canvas)
	_filters = Kit.row(canvas, 2)
	_filters.position = Vector2(4.0, 4.0)
	_filter("foe", "Monsters", &"show_monsters")
	_filter("social", "Players", &"show_players")
	_zoom = Kit.row(canvas, 2)
	Kit.icon_button(_zoom, "plus", "Zoom in", func() -> void: canvas.call("zoom", 0.5), Vector2(20.0, 20.0), 12, &"RfMini")
	Kit.icon_button(_zoom, "minus", "Zoom out", func() -> void: canvas.call("zoom", 2.0), Vector2(20.0, 20.0), 12, &"RfMini")
	_coord = Kit.label(canvas, "", &"RfNum")
	_coord.add_theme_constant_override("outline_size", 5)
	_coord.add_theme_color_override("font_outline_color", Color(0.0, 0.0, 0.0, 0.7))

	Kit.rule(box)
	var sky: HBoxContainer = Kit.row(Kit.pad(box, 5, 2, 8, 2), 6)
	_sky = Kit.icon_button(sky, "sky", "", open_sky, Vector2(24.0, 24.0), 20)
	_sky.icon = null
	_weather_icon = Kit.symbol(_sky, "sun", 16.0)
	_weather_icon.position = Vector2(4.0, 4.0)
	_weather = Kit.label(sky, "")
	_weather.text_overrun_behavior = TextServer.OVERRUN_TRIM_ELLIPSIS
	Kit.wide(_weather)
	_time = Kit.label(sky, "", &"RfNum")
	_time.tooltip_text = "World time"
	_time.mouse_filter = Control.MOUSE_FILTER_STOP
	Kit.rule(box)
	var war: HBoxContainer = Kit.row(Kit.pad(box, 7, 2, 8, 3), 6)
	Kit.symbol(war, "war", 16.0)
	Kit.wide(Kit.label(war, "Chip War"))
	_war = Kit.label(war, "—", &"RfNum")
	_war.tooltip_text = "The server does not send a war schedule yet."
	_war.mouse_filter = Control.MOUSE_FILTER_STOP

	_tracker = Kit.hud_panel(_column, "QuestTracker", 0.0)
	var list: VBoxContainer = Kit.col(_tracker, 0)
	var top: HBoxContainer = Kit.row(Kit.pad(list, 6, 2, 3, 2), 6)
	Kit.symbol(top, "quest", 16.0)
	Kit.wide(Kit.label(top, "Quests", &"RfMuted"))
	_quest_count = Kit.label(top, "", &"RfNumMuted")
	_fold = Kit.icon_button(top, "minus", "", func() -> void: _set_folded(not _folded), Vector2(22.0, 22.0), 12)
	_quests = Kit.col(list, 0)
	_folded = bool(Kit.pref("quests_folded", false))
	_show_fold()
	set_size(str(Kit.pref("radar_size", "small")))
	ClientSession.phase_changed.connect(func(_phase: String, _detail: String) -> void: refresh_gm())
	if ClientSession.has_signal(&"gm_state_changed"):
		ClientSession.connect(&"gm_state_changed", func(_is_gm: bool) -> void: refresh_gm())
	refresh_gm()

## For a player the weather picture is only a picture: no click, no hover, no hand, no words about a window.
## A GM account opens the sky window there and has the GM panel, asset browser and travel map in the radar head.
func refresh_gm() -> void:
	var gm: bool = GmGate.is_gm()
	_sky.mouse_filter = Control.MOUSE_FILTER_STOP if gm else Control.MOUSE_FILTER_IGNORE
	_sky.tooltip_text = "Sky and weather   [Shift+F8]" if gm else ""
	_gm.visible = gm
	_browser.visible = gm
	_map.visible = gm

func set_size(id: String) -> void:
	var box: Vector2 = SIZES.get(id, SIZES["small"])
	canvas.custom_minimum_size = box
	_zoom.position = Vector2(box.x - 46.0, box.y - 24.0)
	_coord.position = Vector2(6.0, box.y - 22.0)
	panel.custom_minimum_size.x = box.x + 2.0
	_tracker.custom_minimum_size.x = box.x + 2.0
	_column.offset_left = -Kit.GUTTER - box.x - 2.0
	_column.reset_size.call_deferred()

func get_width() -> float:
	return panel.custom_minimum_size.x

func _set_folded(on: bool) -> void:
	_folded = on
	Kit.set_pref("quests_folded", on)
	_show_fold()

func _show_fold() -> void:
	_quests.visible = not _folded
	_fold.icon = Kit.line_icon("plus" if _folded else "minus")
	_fold.tooltip_text = "Open the quest list" if _folded else "Fold the quest list"
	_tracker.reset_size.call_deferred()
	_column.reset_size.call_deferred()

func _filter(id: String, tip: String, field: StringName) -> void:
	var b: Button = Kit.icon_button(_filters, id, tip, func() -> void: pass, Vector2(22.0, 22.0), 14, &"RfMini")
	b.toggle_mode = true
	b.button_pressed = true
	b.toggled.connect(func(on: bool) -> void:
		canvas.set(field, on)
		b.modulate.a = 1.0 if on else 0.45
	)

func tick(delta: float, sky: Node) -> void:
	_wait -= delta
	if _wait > 0.0 or not panel.is_visible_in_tree():
		return
	_wait = 0.25
	var map_id: String = ClientSession.active_map_name
	_title.text = str(MapCatalog.get_display_name(map_id))
	_title.tooltip_text = _title.text
	var rf: Vector3 = ClientSession.godot_to_rf_pos(ClientSession.local_godot_pos)
	_coord.text = "%.0f, %.0f" % [rf.x, rf.z]
	if sky == null:
		return
	var hour: float = float(sky.call("current_day_fraction")) * 24.0
	_time.text = str(Commands.call("clock_text", hour))
	var id: String = str(sky.call("get_weather_id"))
	_weather.text = "Indoors" if id == "none" else id.capitalize()
	var pic: String = "moon" if hour < 6.0 or hour >= 18.5 else "sun"
	for pair: Array in WEATHER_PICS:
		if id.contains(str(pair[0])):
			pic = str(pair[1])
			break
	Kit.show_pic(_weather_icon, pic)
	var phase: int = clampi(int(sky.call("get_chip_war_phase")), 0, WAR_NAMES.size() - 1)
	_war.text = "—" if phase == 0 else WAR_NAMES[phase]
	_war.theme_type_variation = &"RfNum" if phase == 0 else &"RfWarn"

## `quests`: open quests from the journal, each {title, text, progress, goal}. One line each, the text shows on hover.
func refresh_tracker(quests: Array[Dictionary], shown: bool, open_journal: Callable) -> void:
	Kit.clear(_quests)
	_tracker.visible = shown and not quests.is_empty()
	_quest_count.text = str(quests.size())
	for i: int in range(mini(TRACKED, quests.size())):
		var q: Dictionary = quests[i]
		var done: bool = int(q["progress"]) >= int(q["goal"])
		var line: HBoxContainer = Kit.item(_quests, false, open_journal)
		line.add_theme_constant_override("separation", 6)
		var note: Control = line.get_parent() as Control
		note.mouse_filter = Control.MOUSE_FILTER_STOP
		note.tooltip_text = "%s\n%s" % [q["title"], "Done. Claim your reward in the journal." if done else str(q["text"])]
		var title: Label = Kit.label(line, str(q["title"]))
		title.text_overrun_behavior = TextServer.OVERRUN_TRIM_ELLIPSIS
		Kit.wide(title)
		Kit.label(line, "Done" if done else "%d / %d" % [int(q["progress"]), int(q["goal"])], &"RfOk" if done else &"RfNum")
	_tracker.reset_size.call_deferred()
	_column.reset_size.call_deferred()
