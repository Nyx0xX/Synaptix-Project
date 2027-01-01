extends CanvasLayer
## Settings window: Interface, Graphics, Sound and Keys. The Option key opens it, `Shift+F6` steps through the presets.
## Every graphics choice goes through `GraphicsSettings`, which saves it. One changed value makes the preset "Custom".

const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")

const SHADOW_TIERS: Array[Dictionary] = [
	{"label": "Off", "enabled": false, "splits": 1, "dist": 50.0, "atlas": 1024},
	{"label": "85 m", "enabled": true, "splits": 2, "dist": 85.0, "atlas": 2048},
	{"label": "100 m", "enabled": true, "splits": 2, "dist": 100.0, "atlas": 2048},
	{"label": "200 m", "enabled": true, "splits": 4, "dist": 200.0, "atlas": 4096},
	{"label": "260 m", "enabled": true, "splits": 4, "dist": 260.0, "atlas": 4096},
]
const LEVELS: Array[String] = ["Low", "Medium", "High", "Ultra", "Extreme"]
const AA_NAMES: Dictionary = {"OFF": "Off", "FXAA": "FXAA", "TAA": "TAA", "MSAA_2X": "MSAA 2x", "MSAA_4X": "MSAA 4x"}
const FEATURES: Array[Array] = [
	["ssao_enabled", "Contact shadows (SSAO)", true], ["glow_enabled", "Glow", true],
	["ssil_enabled", "Bounced light (SSIL)", false], ["ssr_enabled", "Reflections (SSR)", false],
	["sdfgi_enabled", "Global light (SDFGI)", false], ["small_prop_shadows", "Shadows of small things", false],
	["occlusion_culling", "Skip hidden objects", true], ["vsync_enabled", "VSync", true],
]
## Name and four colours per look, in the order of F10.
const KEY_ROWS: Array[Array] = [
	["AVATAR_INFO_WINDOW", "Character"], ["INVENTORY", "Inventory"], ["SKILL_WINDOW", "Skills"], ["FORCE_WINDOW", "Forces"],
	["MACRO_WINDOW", "Macro and auto-potion"], ["JOURNAL_WINDOW", "Quest journal"], ["PARTY_WINDOW", "Party list"], ["GUILD_WINDOW", "Guild"],
	["BUDDY_WINDOW", "Buddies"], ["ANIMUS_WINDOW", "Animus deck"], ["COLLECTION_WINDOW", "Relic collection"], ["POST_WINDOW", "Post"],
	["GMREQUEST_WINDOW", "Support"], ["RADAR_WINDOW", "Radar"], ["MINIMAP", "Map"], ["OPTION_WINDOW", "Settings"], ["ALL_WINDOW_CLOSE", "Close all windows"],
	["HIDE_UI", "Hide the interface"], ["CHATING_MODE", "Direct chat"],
]
const FIXED_KEYS: Array[Array] = [
	["1 to 0", "Quickbar row 1"], ["F1 to F10", "Quickbar row 2"], ["Alt+1 to 0", "Quickbar row 3"], ["K", "Link Board"], ["Ctrl+\\", "Swap rows 1 and 2"],
	["Shift+F6", "Next graphics preset"],
	["Ctrl+Shift+F2", "Login and session"], ["Ctrl+Shift+F9", "Asset browser"], ["Ctrl+Shift+F10", "Next theme"],
]

var _root: Control = null
var _panel: PanelContainer = null
var _win: Dictionary = {}
var _tabs: Dictionary = {}
var _pages: Dictionary = {}
var _tab: String = "UI"
var _syncing: bool = false
var _cards: Array[PanelContainer] = []
var _groups: Dictionary = {}
var _switches: Dictionary = {}
var _motion: Button = null
var _dev: Button = null
var _smart: Button = null
var _smart_note: Label = null
var _volumes: Array[Array] = []
var _mute: Button = null
var _keys: GridContainer = null

func _ready() -> void:
	layer = 13
	add_to_group(&"settings_window")
	_build()
	_sync()
	GraphicsSettings.settings_changed.connect(func(_eff: Dictionary, _raw: Dictionary, _sw: bool) -> void: _sync())
	GraphicsSettings.audio_settings_changed.connect(func(_m: float, _b: float, _s: float, _mu: bool) -> void: _sync())
	GraphicsSettings.panel_toggle_requested.connect(func() -> void: _set_open(not is_open()))
	KeybindManager.control_mode_changed.connect(func(_new_mode: String, _mode_label: String) -> void: _sync())
	ThemeManager.theme_changed.connect(func(_id: String, _tok: Dictionary) -> void: _sync())
	ThemeManager.fx_level_changed.connect(func(_level: String) -> void: _sync())

func is_open() -> bool:
	return _panel != null and _panel.visible

func _set_open(open_state: bool) -> void:
	if open_state:
		Input.mouse_mode = Input.MOUSE_MODE_VISIBLE
		_sync()
	_panel.visible = open_state

func _unhandled_input(event: InputEvent) -> void:
	var ke: InputEventKey = event as InputEventKey
	if ke == null or not ke.pressed or ke.echo:
		return
	if ke.keycode == KEY_F6 and ke.shift_pressed and not ke.ctrl_pressed:
		GraphicsSettings.cycle_named_preset()
		ClientSession.push_system_chat("Graphics preset: %s" % GraphicsSettings.get_hud_badge_text(), "SYSTEM")
		get_viewport().set_input_as_handled()
	elif ke.keycode == KEY_ESCAPE and is_open():
		_set_open(false)
		get_viewport().set_input_as_handled()
	elif ke.keycode == KEY_F12 and is_open():
		_set_open(false)

func _build() -> void:
	_root = Kit.root(self, "SettingsRoot")
	var win: Dictionary = Kit.window(_root, "SettingsPanel", "settings", "Settings", 720.0, Vector2.ZERO)
	_panel = win["panel"]
	_win = win
	Kit.draggable(_panel)
	var body: VBoxContainer = win["body"]
	_tabs = Kit.tabs(body, [["UI", "Interface"], ["GFX", "Graphics"], ["SOUND", "Sound"], ["KEYS", "Keys"]], func(id: String) -> void:
		_tab = id
		_show_page()
	)
	for id: String in _tabs:
		_pages[id] = Kit.col(body, 7)
	_build_interface(_pages["UI"])
	_build_graphics(_pages["GFX"])
	_build_sound(_pages["SOUND"])
	_keys = Kit.grid(_pages["KEYS"], 2, 0)
	_keys.add_theme_constant_override("h_separation", 28)
	var foot: HBoxContainer = win["foot"]
	Kit.label(foot, "Changes are saved at once", &"RfMuted")
	Kit.gap(foot)
	Kit.button(foot, "Reset graphics to High", func() -> void:
		GraphicsSettings.set_chip_war_smart_mode(true)
		GraphicsSettings.apply_preset("high", true)
	)
	Kit.button(foot, "Done", func() -> void: _set_open(false), &"RfPrimary")
	_show_page()

func _show_page() -> void:
	Kit.pick(_tabs, _tab)
	for id: String in _pages:
		(_pages[id] as Control).visible = id == _tab
	Kit.fit(_panel)

## A setting with several choices: name on the left, choices on the right.
func _choice(page: Node, id: String, title: String, defs: Array, chosen: Callable) -> void:
	var line: HBoxContainer = Kit.option(page, title)
	var holder: HBoxContainer = Kit.row(line, 5)
	var out: Dictionary = {}
	for def: Array in defs:
		var value: Variant = def[0]
		var b: Button = Kit.button(holder, str(def[1]), func() -> void: chosen.call(value), &"RfSeg")
		b.toggle_mode = true
		b.toggled.connect(func(_on: bool) -> void: _sync.call_deferred())
		out[value] = b
	_groups[id] = out

func _build_interface(page: VBoxContainer) -> void:
	Kit.label(page, "Theme", &"RfHead")
	var line: HBoxContainer = Kit.row(page, 8)
	for i: int in range(ThemeManager.THEME_ORDER.size()):
		var card: PanelContainer = PanelContainer.new()
		Kit.wide(card)
		card.gui_input.connect(func(ev: InputEvent) -> void:
			var mb: InputEventMouseButton = ev as InputEventMouseButton
			if mb != null and mb.pressed and mb.button_index == MOUSE_BUTTON_LEFT:
				ThemeManager.set_theme_id(ThemeManager.THEME_ORDER[i])
		)
		line.add_child(card)
		_cards.append(card)
		var box: VBoxContainer = Kit.col(card, 9)
		var strip: HBoxContainer = Kit.row(box, 0)
		var info: Dictionary = ThemeManager.theme_info(ThemeManager.THEME_ORDER[i])
		for hex: String in info.get("swatches", []):
			var part: ColorRect = ColorRect.new()
			part.color = Color(hex)
			part.custom_minimum_size.y = 28.0
			part.mouse_filter = Control.MOUSE_FILTER_IGNORE
			strip.add_child(Kit.wide(part))
		Kit.label(box, str(info.get("card", ThemeManager.THEME_ORDER[i])), &"RfStrong")
	Kit.label(page, "Look", &"RfHead")
	var glass: Array = [["auto", "Like preset"]]
	for level: String in LEVELS:
		glass.append([level.to_lower(), level])
	_choice(page, "glass", "Glass and episode effects", glass, func(id: String) -> void: ThemeManager.set_fx_choice(id))
	_choice(page, "radar", "Radar size", [["small", "Small"], ["medium", "Medium"], ["large", "Large"]], func(id: String) -> void:
		var host: Node = get_node_or_null("../GameplayWindows")
		if host != null:
			host.call("set_radar_size", id)
	)
	_choice(page, "rows", "Quickbar", [[1, "1 row"], [2, "2 rows"]], func(count: int) -> void: get_tree().call_group(&"link_store", &"set_rows", count))
	_motion = Kit.toggle(Kit.option(page, "Reduce motion", "No snow, ash or moving light on the panels"), false, func(on: bool) -> void: ThemeManager.set_reduced_motion(on))
	_choice(page, "control", "Control", [[KeybindManager.MODE_KEYBOARD_NKM, "Keyboard"], [KeybindManager.MODE_MOUSE_CLASSIC, "Mouse"]], func(mode: String) -> void:
		KeybindManager.set_control_mode(mode)
	)
	_dev = Kit.toggle(Kit.option(page, "Developer panel", "FPS, position and network numbers next to the radar"), false, func(on: bool) -> void:
		get_tree().call_group(&"hud_shell", &"set_developer_panel", on)
	)
	_build_blocks(page)

## The server's four switches (contract Addition 7): a whole kind, never one player.
func _build_blocks(page: VBoxContainer) -> void:
	if not ClientSession.has_method("set_block"):
		return
	var text: GDScript = load("res://scripts/ui/text.gd")
	Kit.label(page, text.t("block.head"), &"RfHead")
	var switches: Dictionary = {}
	# Trade: the server does not check that switch yet, so it is not offered.
	for kind: String in ["whisper", "party", "guild_battle"]:
		switches[kind] = Kit.toggle(Kit.option(page, text.t("block." + kind)), false, func(on: bool) -> void: ClientSession.call("set_block", kind, on))
	var show: Callable = func() -> void:
		var now: Variant = ClientSession.get("blocks")
		for kind: String in switches:
			(switches[kind] as Button).set_pressed_no_signal(now is Dictionary and bool((now as Dictionary).get(kind, false)))
	if ClientSession.has_signal("blocks_updated"):
		ClientSession.connect("blocks_updated", show)
	show.call()

func _build_graphics(page: VBoxContainer) -> void:
	var presets: Array = []
	for level: String in LEVELS:
		presets.append([level.to_lower(), level])
	presets.append(["custom", "Custom"])
	_choice(page, "preset", "Preset", presets, func(id: String) -> void:
		if id == "custom":
			GraphicsSettings.set_custom_setting("aa_mode", str(GraphicsSettings.get_saved_config().get("aa_mode", "TAA")))
		else:
			GraphicsSettings.apply_preset(id, true)
	)
	var smart: HBoxContainer = Kit.option(page, "Smart mode in big fights", "Lowers light and shadows by itself from 80 players on")
	_smart_note = Kit.label(smart, "", &"RfOk")
	_smart = Kit.toggle(smart, true, func(on: bool) -> void: GraphicsSettings.set_chip_war_smart_mode(on, true))
	var aa: Array = []
	for id: String in GraphicsSettings.AA_MODES:
		aa.append([id, AA_NAMES.get(id, id)])
	_choice(page, "aa", "Edge smoothing", aa, func(id: String) -> void: GraphicsSettings.set_custom_setting("aa_mode", id, true))
	var shadows: Array = []
	for i: int in range(SHADOW_TIERS.size()):
		shadows.append([i, SHADOW_TIERS[i]["label"]])
	_choice(page, "shadow", "Sun shadows", shadows, func(i: int) -> void:
		var st: Dictionary = SHADOW_TIERS[i]
		GraphicsSettings.set_custom_setting("shadows_enabled", bool(st["enabled"]), false)
		GraphicsSettings.set_custom_setting("shadow_splits", int(st["splits"]), false)
		GraphicsSettings.set_custom_setting("shadow_distance", float(st["dist"]), false)
		GraphicsSettings.set_custom_setting("shadow_atlas_size", int(st["atlas"]), true)
	)
	var scales: Array = []
	for v: float in GraphicsSettings.RENDER_SCALES:
		scales.append([roundi(v * 100.0), "%d%%" % roundi(v * 100.0)])
	_choice(page, "scale", "3D resolution", scales, func(pct: int) -> void:
		for v: float in GraphicsSettings.RENDER_SCALES:
			if roundi(v * 100.0) == pct:
				GraphicsSettings.set_custom_setting("render_scale", v, true)
	)
	var far: Array = []
	for v: float in GraphicsSettings.FAR_CLIP_STEPS:
		far.append([int(v), "%d m" % int(v)])
	_choice(page, "far", "View distance", far, func(m: int) -> void: GraphicsSettings.set_custom_setting("camera_far", float(m), true))
	var caps: Array = []
	for v: int in GraphicsSettings.FPS_CAP_STEPS:
		caps.append([v, "No limit" if v == 0 else str(v)])
	_choice(page, "fps", "FPS limit", caps, func(v: int) -> void: GraphicsSettings.set_custom_setting("max_fps", v, true))
	var skies: Array = []
	for i: int in range(LEVELS.size()):
		skies.append([i, LEVELS[i]])
	_choice(page, "sky", "Sky, rain and aurora", skies, func(i: int) -> void: GraphicsSettings.set_custom_setting("atmo_tier", i, true))
	var cells: GridContainer = Kit.grid(page, 2, 6)
	cells.add_theme_constant_override("h_separation", 28)
	for f: Array in FEATURES:
		var line: HBoxContainer = Kit.row(Kit.wide(Kit.pad(cells, 0, 0, 0, 0)), 10)
		Kit.wide(Kit.label(line, str(f[1])))
		var key: String = f[0]
		_switches[key] = Kit.toggle(line, bool(f[2]), func(on: bool) -> void: GraphicsSettings.set_custom_setting(key, on, true))
	Kit.button(page, "Time and weather", func() -> void:
		_set_open(false)
		get_tree().call_group(&"atmosphere_drawer", &"set_open", true)
	, &"", "sky").size_flags_horizontal = Control.SIZE_SHRINK_BEGIN

func _build_sound(page: VBoxContainer) -> void:
	for i: int in range(3):
		var line: HBoxContainer = Kit.option(page, ["All sound", "Music", "Effects"][i])
		var s: HSlider = Kit.slider(line, 0.0, 1.0, 0.05, func(v: float) -> void:
			if _syncing:
				return
			var mix: Array[float] = [GraphicsSettings.master_volume, GraphicsSettings.bgm_volume, GraphicsSettings.sfx_volume]
			mix[i] = v
			GraphicsSettings.set_audio_settings(mix[0], mix[1], mix[2], GraphicsSettings.audio_muted, true)
		)
		s.size_flags_horizontal = Control.SIZE_SHRINK_END
		s.custom_minimum_size.x = 240.0
		var lbl: Label = Kit.label(line, "", &"RfNum")
		lbl.custom_minimum_size.x = 44.0
		lbl.horizontal_alignment = HORIZONTAL_ALIGNMENT_RIGHT
		_volumes.append([s, lbl])
	_mute = Kit.toggle(Kit.option(page, "Mute everything"), false, func(on: bool) -> void:
		GraphicsSettings.set_audio_settings(GraphicsSettings.master_volume, GraphicsSettings.bgm_volume, GraphicsSettings.sfx_volume, on, true)
	)

func _fill_keys() -> void:
	Kit.set_key(_win, Kit.hint("OPTION_WINDOW", "O"))
	Kit.clear(_keys)
	var rows: Array = []
	for def: Array in KEY_ROWS:
		if (load("res://scripts/ui/window_register.gd") as GDScript).call("allowed", str(def[0])):
			rows.append([Kit.hint(str(def[0]), "—"), def[1]])
	rows.append_array(FIXED_KEYS)
	for r: Array in rows:
		var box: VBoxContainer = Kit.col(_keys, 0)
		Kit.wide(box)
		var line: HBoxContainer = Kit.row(box, 8)
		line.custom_minimum_size.y = 28.0
		Kit.wide(Kit.label(line, str(r[1])))
		Kit.label(line, str(r[0]), &"RfKey")
		Kit.rule(box)

func _sync() -> void:
	if _panel == null or _volumes.is_empty() or not is_inside_tree(): # settings also change while the client quits
		return
	_syncing = true
	var saved: Dictionary = GraphicsSettings.get_saved_config()
	for i: int in range(_cards.size()):
		_cards[i].theme_type_variation = &"RfWellOn" if ThemeManager.THEME_ORDER[i] == ThemeManager.active_theme_id else &"RfWell"
	Kit.pick(_groups["glass"], ThemeManager.fx_choice)
	Kit.pick(_groups["control"], KeybindManager.MODE_KEYBOARD_NKM if KeybindManager.is_keyboard_mode() else KeybindManager.MODE_MOUSE_CLASSIC)
	Kit.pick(_groups["radar"], str(Kit.pref("radar_size", "small")))
	var links: Node = get_tree().get_first_node_in_group(&"link_store")
	Kit.pick(_groups["rows"], int(links.get("rows")) if links != null else 2)
	_motion.set_pressed_no_signal(ThemeManager.reduced_motion)
	var hud: Node = get_tree().get_first_node_in_group(&"hud_shell")
	_dev.set_pressed_no_signal(hud != null and bool(hud.call("is_developer_panel_on")))
	Kit.pick(_groups["preset"], GraphicsSettings.get_active_preset_id())
	Kit.pick(_groups["aa"], str(saved.get("aa_mode", "TAA")).to_upper())
	Kit.pick(_groups["shadow"], _shadow_tier(saved))
	Kit.pick(_groups["scale"], roundi(float(saved.get("render_scale", 1.0)) * 100.0))
	Kit.pick(_groups["far"], roundi(float(saved.get("camera_far", 1400.0))))
	Kit.pick(_groups["fps"], GraphicsSettings.max_fps)
	Kit.pick(_groups["sky"], int(saved.get("atmo_tier", 2)))
	_smart.set_pressed_no_signal(GraphicsSettings.chip_war_smart_mode)
	_smart_note.text = "Active now" if GraphicsSettings.chip_war_smart_mode and GraphicsSettings.smart_war_override_active else ""
	for f: Array in FEATURES:
		(_switches[f[0]] as Button).set_pressed_no_signal(GraphicsSettings.vsync_enabled if f[0] == "vsync_enabled" else bool(saved.get(f[0], f[2])))
	var mix: Array[float] = [GraphicsSettings.master_volume, GraphicsSettings.bgm_volume, GraphicsSettings.sfx_volume]
	for i: int in range(3):
		(_volumes[i][0] as HSlider).set_value_no_signal(mix[i])
		(_volumes[i][1] as Label).text = "%d%%" % roundi(mix[i] * 100.0)
	_mute.set_pressed_no_signal(GraphicsSettings.audio_muted)
	for b: Node in _panel.find_children("*", "Button", true, false):
		(b as Button).queue_redraw()
	_fill_keys()
	_syncing = false

func _shadow_tier(saved: Dictionary) -> int:
	if not bool(saved.get("shadows_enabled", true)):
		return 0
	for i: int in range(1, SHADOW_TIERS.size()):
		if int(SHADOW_TIERS[i]["splits"]) == int(saved.get("shadow_splits", 2)) and absf(float(SHADOW_TIERS[i]["dist"]) - float(saved.get("shadow_distance", 100.0))) <= 8.0:
			return i
	return -1
