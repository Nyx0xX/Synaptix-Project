extends RefCounted
## Small animus block next to the menu. Visible only while an animus is called.

const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")

var panel: PanelContainer = null
var _face: TextureRect = null
var _name: Label = null
var _sub: Label = null
var _stances: Dictionary = {}
var _shown: String = ""

func build(parent_root: Control, set_stance: Callable, open_window: Callable) -> void:
	panel = Kit.hud_panel(parent_root, "AnimusFramePanel", 208.0)
	panel.set_anchors_and_offsets_preset(Control.PRESET_BOTTOM_RIGHT)
	panel.grow_horizontal = Control.GROW_DIRECTION_BEGIN
	panel.grow_vertical = Control.GROW_DIRECTION_BEGIN
	panel.offset_right = -Kit.GUTTER * 2.0 - Kit.MENU_W
	panel.offset_bottom = -30.0
	panel.visible = false
	var box: VBoxContainer = Kit.col(Kit.pad(panel, 8, 8, 8, 8), 7)
	var top: HBoxContainer = Kit.row(box, 9)
	_face = Kit.picture(top, null, 40.0)
	var names: VBoxContainer = Kit.col(top, 0)
	Kit.wide(names)
	_name = Kit.label(names, "", &"RfStrong")
	_sub = Kit.label(names, "", &"RfMuted")
	Kit.icon_button(top, "animus", "Animus deck", open_window, Vector2(24.0, 24.0), 16)
	_stances = Kit.tabs(box, [["ATTK", "Attack"], ["HOLD", "Hold"], ["FOLLOW", "Follow"]], set_stance, &"RfSeg")
	for id: String in _stances:
		(_stances[id] as Button).add_theme_constant_override("h_separation", 0)

func show_state(rec: Dictionary, stance: String) -> void:
	var key: String = str(rec.get("slug", "")) + stance
	if key == _shown:
		return
	_shown = key
	panel.visible = not rec.is_empty()
	if rec.is_empty():
		return
	_face.texture = rec["art"]
	_name.text = str(rec["name"])
	_sub.text = str(rec["role"])
	Kit.pick(_stances, stance)
