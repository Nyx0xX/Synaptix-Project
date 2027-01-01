extends CanvasLayer
## Always visible HUD: player block (top left), menu (bottom right), EXP bar (bottom edge) and the developer panel.
## `HIDE_UI` hides everything. Click the player block for numbers or percent.
## Target, party, chat, quickbar, radar and all windows live in `gameplay_windows.gd`.

const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")
const Register: GDScript = preload("res://scripts/ui/window_register.gd")
const DEV_KEY: String = "developer_panel"
const ExitWindow: GDScript = preload("res://scripts/ui/windows/exit_window.gd")
const TravelWindow: GDScript = preload("res://scripts/ui/windows/travel_window.gd")
const DeathWindow: GDScript = preload("res://scripts/ui/windows/death_window.gd")
const GmPanel: GDScript = preload("res://scripts/ui/windows/gm_panel_window.gd")
## Two rows: icon, action, name, key when the action has none in the keymap. Related entries stand
## side by side or above each other. The last three of the lower row are Settings, Support, Exit.
const MENU: Array[Array] = [
	["char", "AVATAR_INFO_WINDOW", "Character", "C"],
	["inv", "INVENTORY", "Inventory", "I"],
	["skill", "SKILL_WINDOW", "Skills and forces", "L"],
	["animus", "ANIMUS_WINDOW", "Animus deck", "U"],
	["social", "BUDDY_WINDOW", "Friends", "B"],
	["chat", "CHAT", "Chat", "Ctrl+Shift+H"],
	["post", "POST_WINDOW", "Post", "N"],
	["quest", "JOURNAL_WINDOW", "Quest journal", "J"],
	["relic", "COLLECTION_WINDOW", "Relic collection", "V"],
	["macro", "MACRO_WINDOW", "Macro and auto-potion", "Y"],
	["radar", "RADAR_WINDOW", "Radar and quest list", ""],
	["settings", "OPTION_WINDOW", "Settings", "O"],
	["npc", "GMREQUEST_WINDOW", "Support", ""],
	["?", "HELP_WINDOW", "Help", ""],
	["gate", "EXIT", "Exit", ""],
]

var crowd_manager_path: NodePath = NodePath("../ChipWarCrowdManager")
var show_percent_mode: bool = false

var _root: Control = null
var _exit: CanvasLayer = null
var _face: TextureRect = null
var _level: Label = null
var _name: Label = null
var _race: Label = null
var _bars: Dictionary = {}
var _menu: Dictionary = {}
var _badges: Dictionary = {}
var _dev: PanelContainer = null
var _dev_lines: Array[Label] = []
var _ctrl_btn: Button = null
var _wait: float = 0.0
var _p95_ms: float = 0.0
var _draw_calls: int = 0
var _crowd_count: int = 0

func _ready() -> void:
	add_child((preload("res://scripts/ui/world_text.gd") as GDScript).new()) # Names and numbers of the world, drawn sharp.
	layer = 9 # Same layer as the windows and earlier in the tree, so windows open above the HUD.
	add_to_group(&"hud_shell")
	_root = Kit.root(self, "HudRoot")
	_build_player()
	_build_menu()
	_build_exp()
	_build_dev()
	_exit = ExitWindow.new()
	_exit.name = "ExitWindow"
	add_child(_exit)
	var gm: CanvasLayer = GmPanel.new()
	gm.name = "GmPanelWindow"
	add_child(gm)
	var travel: CanvasLayer = TravelWindow.new()
	travel.name = "TravelWindow"
	add_child(travel)
	var death: CanvasLayer = DeathWindow.new()
	death.name = "DeathWindow"
	add_child(death)
	_refresh_identity()
	_refresh_vitals()
	ThemeManager.race_changed.connect(func(_id: String) -> void: _refresh_identity())
	KeybindManager.control_mode_changed.connect(func(_m: String, _lbl: String) -> void: _refresh_hints())
	ClientSession.identity_changed.connect(func(_n: String, _lv: int, _fac: String, _pr: String) -> void: _refresh_identity())
	ClientSession.vitals_changed.connect(func(_hp: int, _mhp: int, _fp: int, _mfp: int, _sp: int, _msp: int, _dp: int, _mdp: int) -> void: _refresh_vitals())
	ClientSession.hud_visibility_changed.connect(func(vis: bool) -> void: _root.visible = vis)
	_bind_crowd_manager.call_deferred()

func _bind_crowd_manager() -> void:
	var crowd: Node = get_node_or_null(crowd_manager_path)
	if crowd != null and crowd.has_signal("crowd_metrics_updated"):
		crowd.connect("crowd_metrics_updated", func(m: Dictionary) -> void:
			_p95_ms = float(m.get("p95_ms", 0.0))
			_draw_calls = int(m.get("draw_calls", 0))
			_crowd_count = int(m.get("crowd_count", 0))
		)

func _unhandled_input(event: InputEvent) -> void:
	var ke: InputEventKey = event as InputEventKey
	if ke == null or not ke.pressed or ke.echo:
		return
	var focus_owner: Control = get_viewport().gui_get_focus_owner()
	var typing: bool = (focus_owner is LineEdit) or (focus_owner is TextEdit)
	if KeybindManager.matches_action(ke, "HIDE_UI", typing):
		ClientSession.set_hud_chrome_visible(not ClientSession.hud_chrome_visible)
		get_viewport().set_input_as_handled()

func _process(delta: float) -> void:
	_wait -= delta
	if _wait > 0.0 or not _root.visible:
		return
	_wait = 0.2
	_refresh_menu()
	if _dev.visible:
		_refresh_dev()

# --- Player ------------------------------------------------------------------

func _build_player() -> void:
	var panel: PanelContainer = Kit.hud_panel(_root, "PlayerPanel", 360.0)
	panel.position = Vector2(Kit.GUTTER, Kit.GUTTER)
	panel.tooltip_text = "Click for numbers or percent"
	panel.gui_input.connect(func(ev: InputEvent) -> void:
		var mb: InputEventMouseButton = ev as InputEventMouseButton
		if mb != null and mb.pressed and mb.button_index == MOUSE_BUTTON_LEFT:
			show_percent_mode = not show_percent_mode
			_refresh_vitals()
	)
	var line: HBoxContainer = Kit.row(Kit.pad(panel, 9, 9, 12, 10), 10)
	var face_box: Control = Control.new()
	face_box.custom_minimum_size = Vector2(78.0, 78.0)
	face_box.mouse_filter = Control.MOUSE_FILTER_STOP
	face_box.tooltip_text = "Select yourself"
	face_box.gui_input.connect(func(ev: InputEvent) -> void:
		var mb: InputEventMouseButton = ev as InputEventMouseButton
		if mb != null and mb.pressed and mb.button_index == MOUSE_BUTTON_LEFT:
			get_tree().call_group(&"combat_director", &"select_self")
	)
	face_box.draw.connect(func() -> void:
		face_box.draw_rect(Rect2(Vector2.ZERO, face_box.size), Kit.c("abyss"))
	)
	line.add_child(face_box)
	_face = Kit.picture(face_box, null, 74.0)
	_face.position = Vector2(2.0, 2.0)
	_face.size = Vector2(74.0, 74.0)
	var ring: Control = Control.new()
	ring.mouse_filter = Control.MOUSE_FILTER_IGNORE
	ring.size = Vector2(78.0, 78.0)
	ring.draw.connect(func() -> void: ring.draw_rect(Rect2(1.0, 1.0, 76.0, 76.0), ThemeManager.get_active_accent(ThemeManager.Scope.RACE), false, 2.0))
	face_box.add_child(ring)
	_level = Kit.label(face_box, "", &"RfLevel")
	_level.set_anchors_and_offsets_preset(Control.PRESET_CENTER_BOTTOM)
	_level.grow_horizontal = Control.GROW_DIRECTION_BOTH
	_level.grow_vertical = Control.GROW_DIRECTION_BEGIN

	var box: VBoxContainer = Kit.col(line, 3)
	Kit.wide(box)
	var top: HBoxContainer = Kit.row(box, 8)
	_name = Kit.label(top, "", &"RfName")
	_name.text_overrun_behavior = TextServer.OVERRUN_TRIM_ELLIPSIS
	Kit.wide(_name)
	_race = Kit.label(top, "", &"RfRace")
	_bars["DP"] = Kit.bar(box, "gauge_dp", 4.0)
	_bars["HP"] = Kit.bar(box, "gauge_hp", 18.0)
	_bars["FP"] = Kit.bar(box, "gauge_fp", 14.0)
	_bars["SP"] = Kit.bar(box, "gauge_sp", 14.0)

func _refresh_identity() -> void:
	_face.texture = Kit.race_picture(ClientSession.local_faction)
	_level.text = str(ClientSession.local_level)
	_name.text = ClientSession.local_char_name
	_race.text = Kit.race_name(ClientSession.local_faction)

func _put(id: String, now: int, full: int) -> void:
	var safe: int = maxi(1, full)
	var text: String = "%.1f%%" % (100.0 * now / safe) if show_percent_mode else "%s / %s" % [Kit.money(now), Kit.money(safe)]
	(_bars[id] as Control).call("put", now, safe, id, text)

func _refresh_vitals() -> void:
	_put("HP", ClientSession.local_hp, ClientSession.local_max_hp)
	_put("FP", ClientSession.local_fp, ClientSession.local_max_fp)
	_put("SP", ClientSession.local_sp, ClientSession.local_max_sp)
	_put("DP", ClientSession.local_dp, ClientSession.local_max_dp)

# --- Menu --------------------------------------------------------------------

func _build_menu() -> void:
	var panel: PanelContainer = Kit.hud_panel(_root, "MenuPanel", Kit.MENU_W)
	panel.set_anchors_and_offsets_preset(Control.PRESET_BOTTOM_RIGHT)
	panel.grow_horizontal = Control.GROW_DIRECTION_BEGIN
	panel.grow_vertical = Control.GROW_DIRECTION_BEGIN
	panel.offset_right = -Kit.GUTTER
	panel.offset_bottom = -30.0
	var cells: GridContainer = Kit.grid(Kit.pad(panel, 5, 5, 5, 5), 8, 0)
	for def: Array in MENU:
		var action: String = str(def[1])
		var b: Button = Kit.icon_button(cells, str(def[0]), "", func() -> void: _open(action), Vector2(33.0, 36.0), 20)
		if str(def[0]) == "?": # No sign for it in the sheet.
			b.icon = null
			b.text = "?"
		b.toggle_mode = true
		b.toggled.connect(func(_on: bool) -> void: _refresh_menu.call_deferred())
		var badge: Label = Kit.label(b, "", &"RfNum")
		var red: StyleBoxFlat = StyleBoxFlat.new()
		red.bg_color = Kit.c("badge")
		red.set_corner_radius_all(2)
		red.content_margin_left = 3.0
		red.content_margin_right = 3.0
		badge.add_theme_stylebox_override("normal", red)
		badge.add_theme_color_override("font_color", Kit.c("on_badge"))
		badge.add_theme_font_size_override("font_size", 11)
		badge.position = Vector2(21.0, 0.0)
		badge.visible = false
		_menu[action] = b
		_badges[action] = badge
	_refresh_hints()
	_refresh_menu.call_deferred()
	if ClientSession.has_signal(&"gm_state_changed"):
		ClientSession.connect(&"gm_state_changed", func(_on: bool) -> void: _refresh_menu.call_deferred())

func _refresh_hints() -> void:
	for def: Array in MENU:
		var key: String = Kit.hint(str(def[1]), str(def[3]))
		(_menu[def[1]] as Button).tooltip_text = str(def[2]) + ("" if key.is_empty() else "   [%s]" % key)
	if _ctrl_btn != null:
		_ctrl_btn.text = "Keyboard" if KeybindManager.is_keyboard_mode() else "Mouse"

func _open(action: String) -> void:
	match action:
		"EXIT":
			_exit.call("toggle")
		_:
			var gw: Node = get_node_or_null("../GameplayWindows")
			if gw != null:
				gw.call("dispatch_keymap_window_action", action)

func _is_open(action: String) -> bool:
	match action:
		"EXIT":
			return bool(_exit.call("is_open"))
		"OPTION_WINDOW":
			var panel: Node = get_tree().get_first_node_in_group(&"settings_window")
			return panel != null and bool(panel.call("is_open"))
	var gw: Node = get_node_or_null("../GameplayWindows")
	return gw != null and bool(gw.call("is_window_open", action))

func _refresh_menu() -> void:
	var gw: Node = get_node_or_null("../GameplayWindows")
	for action: String in _menu:
		(_menu[action] as Button).visible = Register.allowed(action)
		(_menu[action] as Button).set_pressed_no_signal(_is_open(action))
		var count: int = int(gw.call("get_window_badge", action)) if gw != null else 0
		var badge: Label = _badges[action]
		badge.visible = count > 0
		badge.text = str(count)

# --- EXP ---------------------------------------------------------------------

## The server sends no experience value to this client yet, so the bar stays empty instead of showing a made-up number.
func _build_exp() -> void:
	var bar: Control = Kit.bar(_root, "accent_active", 16.0)
	bar.name = "ExpBar"
	bar.set("ticks", true)
	bar.set_anchors_and_offsets_preset(Control.PRESET_BOTTOM_WIDE)
	bar.offset_top = -16.0
	bar.mouse_filter = Control.MOUSE_FILTER_PASS
	bar.tooltip_text = "Experience is not sent to this client yet."
	var text: Label = Kit.label(bar, "EXP —", &"RfNumMuted")
	text.set_anchors_and_offsets_preset(Control.PRESET_CENTER)
	text.grow_horizontal = Control.GROW_DIRECTION_BOTH
	text.grow_vertical = Control.GROW_DIRECTION_BOTH

# --- Developer panel ---------------------------------------------------------

func _build_dev() -> void:
	_dev = Kit.hud_panel(_root, "DeveloperPanel", 400.0)
	_dev.set_anchors_and_offsets_preset(Control.PRESET_TOP_RIGHT)
	_dev.grow_horizontal = Control.GROW_DIRECTION_BEGIN
	set_radar_room(0.0)
	_dev.offset_top = Kit.GUTTER
	var box: VBoxContainer = Kit.col(Kit.pad(_dev, 11, 8, 11, 9), 3)
	for i: int in range(5):
		var lbl: Label = Kit.label(box, "", &"RfNum" if i == 0 else &"RfNumMuted")
		lbl.text_overrun_behavior = TextServer.OVERRUN_TRIM_ELLIPSIS
		_dev_lines.append(lbl)
	var line: HBoxContainer = Kit.row(box, 6)
	_ctrl_btn = Kit.button(line, "", func() -> void: KeybindManager.toggle_control_mode(), &"RfSeg")
	_ctrl_btn.tooltip_text = "Keyboard or mouse control"
	Kit.button(line, "Crowd test [F5]", func() -> void:
		var crowd: Node = get_node_or_null(crowd_manager_path)
		if crowd != null and crowd.has_method("toggle_500_chip_war_simulation"):
			crowd.call("toggle_500_chip_war_simulation", ClientSession.local_godot_pos)
	, &"RfSeg")
	Kit.button(line, "Hide", func() -> void: set_developer_panel(false), &"RfSeg")
	_refresh_hints()
	var cfg: ConfigFile = ConfigFile.new()
	_dev.visible = cfg.load(ThemeManager.FX_CONFIG_PATH) == OK and bool(cfg.get_value("ui", DEV_KEY, false))

## The developer panel stands left of the radar, whatever its size.
func set_radar_room(width: float) -> void:
	if _dev != null:
		_dev.offset_left = -Kit.GUTTER * 2.0 - width - 400.0
		_dev.offset_right = -Kit.GUTTER * 2.0 - width

func is_developer_panel_on() -> bool:
	return _dev.visible

func set_developer_panel(on: bool) -> void:
	_dev.visible = on
	var cfg: ConfigFile = ConfigFile.new()
	cfg.load(ThemeManager.FX_CONFIG_PATH)
	cfg.set_value("ui", DEV_KEY, on)
	cfg.save(ThemeManager.FX_CONFIG_PATH)

func _refresh_dev() -> void:
	var fps: float = Engine.get_frames_per_second()
	var rf: Vector3 = ClientSession.godot_to_rf_pos(ClientSession.local_godot_pos)
	var calls: int = _draw_calls if _draw_calls > 0 else int(Performance.get_monitor(Performance.RENDER_TOTAL_DRAW_CALLS_IN_FRAME))
	var net: Dictionary = ClientSession.telemetry_snapshot
	_dev_lines[0].text = "%d FPS  %.2f ms%s" % [int(fps), 1000.0 / maxf(1.0, fps), "  P95 %.1f" % _p95_ms if _p95_ms > 0.01 else ""]
	_dev_lines[1].text = "Graphics %s  Crowd %d  Draw calls %d" % [GraphicsSettings.get_hud_badge_text(), _crowd_count, calls]
	_dev_lines[2].text = "%s  %s" % [ClientSession.active_phase, ClientSession.get_license_badge_text()]
	_dev_lines[3].text = "RF %.0f, %.0f, %.0f" % [rf.x, rf.y, rf.z]
	_dev_lines[4].text = "RX %d  TX %d  SH %d" % [int(net.get("rx_packets", 0)), int(net.get("tx_packets", 0)), int(net.get("pending_speed_challenges", 0))]
