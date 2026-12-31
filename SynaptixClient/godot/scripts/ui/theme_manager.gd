extends Node
## Layered theme tokens. `v0 Default Upgraded` is the base; `v1 Ether of Heaven` and `v2 Cauldron of Ash` list only
## what they change. `F10` cycles v0 -> v1 -> v2.
## The race colour is never global: ask for it with `get_active_accent(Scope.RACE)` on identity marks only
## (portrait ring, level badge, race name, own map arrow, chosen character).
## Also: DPI scaling, reduced motion, and the glass panels with the episode ornaments (snow in v1, ash and lava in v2).
## All panels share one blurred copy of the world, made once per frame (no `hint_screen_texture`).

signal theme_changed(theme_id: String, tokens: Dictionary)
signal race_changed(race_id: String)
signal reduced_motion_changed(enabled: bool)
signal fx_level_changed(level: String)

enum Scope { NEUTRAL, RACE }

const HudGlassShader: Shader = preload("res://shaders/hud_obsidian_glass.gdshader")
const PanelGlassShader: Shader = preload("res://shaders/ui_panel_glass.gdshader")
const PanelBox: GDScript = preload("res://scripts/ui/rf_panel_box.gd")
const BlurEffect: GDScript = preload("res://scripts/ui/ui_blur_effect.gd")
const Motes: GDScript = preload("res://scripts/ui/ui_motes.gd")

## Glass and effects level: blur in px at 1080p, rows of the blurred copy, frames per
## blurred copy, snow or ember specks, movement.
const FX_LEVELS: Dictionary = {
	"low": {"blur": 0.0, "rows": 0, "every": 1, "motes": 0, "motion": false},
	"medium": {"blur": 8.0, "rows": 270, "every": 2, "motes": 40, "motion": true},
	"high": {"blur": 14.0, "rows": 270, "every": 2, "motes": 80, "motion": true},
	"ultra": {"blur": 14.0, "rows": 270, "every": 2, "motes": 130, "motion": true},
	"extreme": {"blur": 14.0, "rows": 360, "every": 1, "motes": 200, "motion": true},
}
## Follow the graphics preset.
const FX_AUTO: String = "auto"
## Window sizes this close to the 1920x1080 design are not scaled.
const SNAP_LOW: float = 0.88
const SNAP_HIGH: float = 1.08
const FX_CONFIG_PATH: String = "user://ui_theme.cfg"
const FX_TEXTURES: Dictionary = {
	"none": {},
	"ether": {"cap": "snow_cap", "low": "icicles", "corner": "frost_corner", "header": "aurora"},
	"ash": {"cap": "ash_cap", "low": "lava_seam", "corner": "lava_corner", "header": "lava_head"},
}

const THEME_V0_DEFAULT: String = "default-upgraded"
const THEME_V1_ETHER: String = "ether-of-heaven"
const THEME_V2_CAULDRON: String = "cauldron-of-ash"
const THEME_ORDER: Array[String] = [THEME_V0_DEFAULT, THEME_V1_ETHER, THEME_V2_CAULDRON]

## Older role names still used by the windows. They follow the interface accent, so no window stays gold.
## Money, VIP and tier badges must ask for `value_gold`.
const ROLE_ALIASES: Dictionary = {
	"accent_gold": "accent_active",
	"accent_gold_high": "accent_active_high",
	"bg_inset": "inset",
	"border_subtle": "border_hairline",
}

var _base_v0: Dictionary = {
	"label": "Default Upgraded",
	"episode_fx": "none",
	"abyss": Color("#04070d"),
	"surface": Color("#070c15"),
	"elevated": Color("#0b1220"),
	"inset": Color("#101a2b"),
	"glass_alpha": 0.82,
	"border_hairline": Color(207.0 / 255.0, 222.0 / 255.0, 239.0 / 255.0, 0.14),
	"border_strong": Color(238.0 / 255.0, 245.0 / 255.0, 253.0 / 255.0, 0.26),
	"border_accent": Color(201.0 / 255.0, 214.0 / 255.0, 227.0 / 255.0, 0.36),
	"top_highlight": Color(238.0 / 255.0, 245.0 / 255.0, 253.0 / 255.0, 0.12),
	"text_primary": Color("#eef5fd"),
	"text_secondary": Color("#d4e2f2"),
	"text_muted": Color("#93a9c4"),
	"text_dim": Color("#5a7390"),
	"accent": Color("#c9d6e3"),
	"accent_high": Color("#e8f0f7"),
	"on_accent": Color("#070c15"),
	"accent_active": Color("#c9d6e3"),
	"accent_active_high": Color("#e8f0f7"),
	"accent_secondary": Color("#d4e2f2"),
	"accent_tertiary": Color("#93a9c4"),
	"value_gold": Color("#d8b065"),
	"value_gold_high": Color("#f0d7a0"),
	"status_ok": Color("#7fd6a4"),
	"status_warn": Color("#e0b25a"),
	"status_danger": Color("#e07a86"),
	"gauge_hp": Color("#c23b40"),
	"gauge_fp": Color("#2c6fc4"),
	"gauge_sp": Color("#8c8166"),
	"gauge_dp": Color("#7d90a4"),
	"faction_bellato": Color("#e3c27a"),
	"faction_cora": Color("#a98fd4"),
	"faction_accretia": Color("#d9606c"),
	"env_ambient": Color("#1b2a42"),
	"env_fog": Color("#0b1322"),
	"sun_tint": Color("#eaf3ff"),
}

## Only the differences from `_base_v0`. A key that the base does not have is reported at start-up.
var _layers: Dictionary = {
	THEME_V0_DEFAULT: {},
	THEME_V1_ETHER: {
		"label": "Episode I — Ether of Heaven",
		"episode_fx": "ether",
		"border_accent": Color(143.0 / 255.0, 201.0 / 255.0, 234.0 / 255.0, 0.42),
		"accent_active": Color("#8fc9ea"),
		"accent_active_high": Color("#c4e6f7"),
		"accent_secondary": Color("#7ee0dc"),
		"accent_tertiary": Color("#a98fd4"),
		"gauge_dp": Color("#4f8fb0"),
	},
	THEME_V2_CAULDRON: {
		"label": "Episode II — Cauldron of Ash",
		"episode_fx": "ash",
		"abyss": Color("#0a0605"),
		"surface": Color("#130b09"),
		"elevated": Color("#1c110e"),
		"inset": Color("#241612"),
		"border_hairline": Color(227.0 / 255.0, 203.0 / 255.0, 192.0 / 255.0, 0.16),
		"border_strong": Color(224.0 / 255.0, 159.0 / 255.0, 76.0 / 255.0, 0.46),
		"border_accent": Color(224.0 / 255.0, 159.0 / 255.0, 76.0 / 255.0, 0.46),
		"top_highlight": Color(253.0 / 255.0, 242.0 / 255.0, 236.0 / 255.0, 0.10),
		"text_primary": Color("#fdf2ec"),
		"text_secondary": Color("#e8d2c7"),
		"text_muted": Color("#b5998f"),
		"text_dim": Color("#7d655d"),
		"accent": Color("#e09f4c"),
		"accent_high": Color("#f5c784"),
		"on_accent": Color("#130b09"),
		"accent_active": Color("#e09f4c"),
		"accent_active_high": Color("#f5c784"),
		"accent_secondary": Color("#e86a48"),
		"accent_tertiary": Color("#c87d55"),
		"status_ok": Color("#76be8f"),
		"status_warn": Color("#e09f4c"),
		"status_danger": Color("#ee7a72"),
		"gauge_sp": Color("#b98529"),
		"gauge_dp": Color("#9a5f40"),
		"env_ambient": Color("#331b14"),
		"env_fog": Color("#170c09"),
		"sun_tint": Color("#ffe4cc"),
	},
}

var active_theme_id: String = THEME_V0_DEFAULT
var active_race_id: String = ""
var reduced_motion: bool = false
var _active: Dictionary = {}
var _shared_hud_glass_mat: ShaderMaterial = null
## What the player chose: `FX_AUTO` or a key of `FX_LEVELS`.
var fx_choice: String = FX_AUTO
var _fx_level: String = ""
var _panel_mat: ShaderMaterial = null
var _panel_boxes: Dictionary = {}
var _blur_effect: CompositorEffect = null
var _compositor: Compositor = null
var _blur_camera: Camera3D = null
var _blur_ticks: int = 0
var _motes: Node2D = null

func _ready() -> void:
	for theme_id: String in _layers:
		var layer: Dictionary = _layers[theme_id]
		for role: String in layer:
			if not _base_v0.has(role):
				push_error("ThemeManager: layer '%s' has unknown role '%s'" % [theme_id, role])
	_panel_mat = ShaderMaterial.new()
	_panel_mat.shader = PanelGlassShader
	var cfg: ConfigFile = ConfigFile.new()
	if cfg.load(FX_CONFIG_PATH) == OK:
		var saved: String = str(cfg.get_value("ui", "fx_level", FX_AUTO))
		fx_choice = saved if FX_LEVELS.has(saved) else FX_AUTO
	_rebuild_active()
	_connect_session.call_deferred()
	get_window().size_changed.connect(_snap_scale)
	_snap_scale()

## A window a little smaller than 1920x1080 (maximised, with its title bar) would shrink the whole interface
## to about 93% and blur every letter and line. Close to full size, one unit of the interface stays one pixel.
func _snap_scale() -> void:
	var win: Window = get_window()
	var base: Vector2 = Vector2(win.content_scale_size)
	if base.x <= 0.0 or base.y <= 0.0 or win.size.x <= 0:
		return
	var fit: float = minf(win.size.x / base.x, win.size.y / base.y)
	var want: float = 1.0 / fit if fit > SNAP_LOW and fit < SNAP_HIGH else 1.0
	if not is_equal_approx(win.content_scale_factor, want):
		win.content_scale_factor = want

## `ClientSession` loads after this autoload, so it is looked up once the tree is ready.
func _connect_session() -> void:
	if DisplayServer.get_name() != "headless":
		var air: CanvasLayer = CanvasLayer.new()
		air.layer = 8 # above the world, below every panel
		add_child(air)
		_motes = Motes.new()
		air.add_child(_motes)
		var timer: Timer = Timer.new()
		timer.wait_time = 0.25
		timer.timeout.connect(_watch_blur)
		add_child(timer)
		timer.start()
	var gfx: Node = get_node_or_null("/root/GraphicsSettings")
	if gfx != null:
		gfx.connect("settings_changed", func(_eff: Dictionary, _raw: Dictionary, _war: bool) -> void: _apply_fx())
	_apply_fx()
	var session: Node = get_node_or_null("/root/ClientSession")
	if session == null or not session.has_signal("identity_changed"):
		return
	session.connect("identity_changed", _on_identity_changed)
	set_race_from_faction(str(session.get("local_faction")))

func _on_identity_changed(_char_name: String, _level: int, faction: String, _preset_code: String) -> void:
	set_race_from_faction(faction)

func _rebuild_active() -> void:
	_active = _base_v0.duplicate()
	_active["id"] = active_theme_id
	_active.merge(_layers[active_theme_id], true)
	for old_role: String in ROLE_ALIASES:
		_active[old_role] = _active[ROLE_ALIASES[old_role]]
	_sync_shared_hud_glass_uniforms()
	_refresh_panel_boxes()

## The level in use. In a Chip War the smart mode keeps it at `medium` or lower.
func get_fx_level() -> String:
	var level: String = fx_choice
	var gfx: Node = get_node_or_null("/root/GraphicsSettings")
	if level == FX_AUTO:
		level = str(gfx.call("get_active_preset_id")) if gfx != null else "high"
		if not FX_LEVELS.has(level):
			level = "high"
	if gfx != null and bool(gfx.get("smart_war_override_active")) and level != "low":
		level = "medium"
	return level

func set_fx_choice(choice: String) -> void:
	if choice != FX_AUTO and not FX_LEVELS.has(choice):
		return
	fx_choice = choice
	var cfg: ConfigFile = ConfigFile.new()
	cfg.load(FX_CONFIG_PATH)
	cfg.set_value("ui", "fx_level", choice)
	cfg.save(FX_CONFIG_PATH)
	_apply_fx()

func _apply_fx() -> void:
	var level: String = get_fx_level()
	var changed: bool = level != _fx_level
	_fx_level = level
	var fx: Dictionary = FX_LEVELS[level]
	var episode: String = str(get_tokens()["episode_fx"])
	var moving: bool = bool(fx["motion"]) and not reduced_motion
	_panel_mat.set_shader_parameter("motion", 1.0 if moving else 0.0)
	if _motes != null:
		_motes.call("setup", int(fx["motes"]) if moving and episode != "none" else 0, episode == "ash")
	if float(fx["blur"]) > 0.0 and _blur_effect == null and _motes != null and RenderingServer.get_rendering_device() != null:
		_blur_effect = BlurEffect.new()
		_compositor = Compositor.new()
		_compositor.compositor_effects = [_blur_effect]
	if _blur_effect != null:
		_blur_effect.enabled = float(fx["blur"]) > 0.0
		if _blur_effect.enabled:
			_blur_effect.set("sigma_px", float(fx["blur"]))
			_blur_effect.set("rows", int(fx["rows"]))
			_blur_effect.set("every", int(fx["every"]))
	_watch_blur()
	if changed:
		_refresh_panel_boxes()
		fx_level_changed.emit(level)

## Keeps the blur on the camera in use. If it stops (no 3D picture yet, or no support), panels show their plain tint.
func _watch_blur() -> void:
	var on: bool = false
	if _blur_effect != null and _blur_effect.enabled:
		var cam: Camera3D = get_viewport().get_camera_3d()
		if cam != _blur_camera:
			if is_instance_valid(_blur_camera) and _blur_camera.compositor == _compositor:
				_blur_camera.compositor = null
			_blur_camera = cam
			if cam != null and cam.compositor == null:
				cam.compositor = _compositor
		var ticks: int = int(_blur_effect.get("ticks"))
		on = ticks != _blur_ticks and ticks > 0
		_blur_ticks = ticks
		var picture: RID = _blur_effect.get("result")
		if picture.is_valid() and picture != _blur_effect.get("shown"):
			var view: Texture2DRD = Texture2DRD.new()
			view.texture_rd_rid = picture
			_panel_mat.set_shader_parameter("blur_tex", view)
			_blur_effect.set("shown", picture)
		var world: World3D = get_viewport().find_world_3d()
		var env: Environment = world.environment if world != null else null
		if env != null:
			_blur_effect.set("exposure", env.tonemap_exposure)
			_blur_effect.set("tonemap", float(env.tonemap_mode))
			_blur_effect.set("white", env.tonemap_white)
	_panel_mat.set_shader_parameter("blur_on", 1.0 if on else 0.0)

func _refresh_panel_boxes() -> void:
	for key: String in _panel_boxes:
		_fill_panel_box(_panel_boxes[key], key.ends_with("+"))

func _fill_panel_box(box: StyleBox, accent_border: bool) -> void:
	var episode: String = str(get_tokens()["episode_fx"])
	var glass: Color = get_color("surface").lerp(get_color("abyss"), 0.37) # tint and scrim in one colour
	glass.a = float(get_tokens()["glass_alpha"])
	var top: Color = get_color("elevated")
	var bottom: Color = get_color("surface")
	top.a = 0.97
	bottom.a = 0.97
	box.set("glass", glass)
	box.set("top", top)
	box.set("bottom", bottom)
	box.set("blur", float((FX_LEVELS[get_fx_level()] as Dictionary)["blur"]) > 0.0)
	box.set("fx", episode)
	box.set("material", _panel_mat.get_rid())
	(box.get("line") as StyleBoxFlat).border_color = get_color("border_accent" if accent_border else "border_hairline")
	var tex: Dictionary = {}
	for part: String in FX_TEXTURES[episode]:
		tex[part] = load("res://assets/ui_fx/%s.res" % FX_TEXTURES[episode][part])
	box.set("tex", tex)
	box.emit_changed()

func get_tokens() -> Dictionary:
	if _active.is_empty():
		_rebuild_active()
	return _active

func get_color(role: String, fallback: Color = Color.WHITE) -> Color:
	var tokens: Dictionary = get_tokens()
	if tokens.has(role):
		return tokens[role]
	return fallback

## Theme accent by default. The race colour only when the caller asks for it and a race is known.
func get_active_accent(scope: Scope = Scope.NEUTRAL) -> Color:
	if scope == Scope.RACE and not active_race_id.is_empty():
		return get_color("faction_" + active_race_id)
	return get_color("accent_active")

func set_race_from_faction(faction: String) -> void:
	var race_id: String = ""
	for candidate: String in ["bellato", "cora", "accretia"]:
		if faction.to_lower().contains(candidate):
			race_id = candidate
	if race_id == active_race_id:
		return
	active_race_id = race_id
	race_changed.emit(active_race_id)

func set_theme_id(theme_id: String) -> void:
	if not _layers.has(theme_id) or active_theme_id == theme_id:
		return
	active_theme_id = theme_id
	_rebuild_active()
	_apply_fx()
	theme_changed.emit(active_theme_id, get_tokens())

func toggle_theme() -> void:
	set_theme_id(THEME_ORDER[(THEME_ORDER.find(active_theme_id) + 1) % THEME_ORDER.size()])

func set_reduced_motion(enabled: bool) -> void:
	if reduced_motion == enabled:
		return
	reduced_motion = enabled
	_apply_fx()
	reduced_motion_changed.emit(reduced_motion)

## Returns a single shared zero-copy `ShaderMaterial` across all custom glass surfaces (0 `hint_screen_texture` copies).
func get_shared_hud_glass_material() -> ShaderMaterial:
	if _shared_hud_glass_mat == null:
		_shared_hud_glass_mat = ShaderMaterial.new()
		_shared_hud_glass_mat.shader = HudGlassShader
		_sync_shared_hud_glass_uniforms()
	return _shared_hud_glass_mat

func _sync_shared_hud_glass_uniforms() -> void:
	if _shared_hud_glass_mat == null:
		return
	var alpha: float = float(get_tokens().get("glass_alpha", 0.80))
	var top_c: Color = get_color("elevated")
	top_c.a = alpha
	var bot_c: Color = get_color("surface")
	bot_c.a = minf(0.94, alpha + 0.06)
	_shared_hud_glass_mat.set_shader_parameter("surface_top", top_c)
	_shared_hud_glass_mat.set_shader_parameter("surface_bottom", bot_c)
	_shared_hud_glass_mat.set_shader_parameter("top_edge_highlight", get_color("top_highlight"))

## Computes clean UI scale multiplier for 1080p (1.0x), 1440p (1.33x), and 4K (2.0x) viewports.
func compute_hud_scale(viewport_size: Vector2) -> float:
	if viewport_size.y <= 0.0:
		return 1.0
	return clampf(viewport_size.y / 1080.0, 0.85, 2.25)

## `surface`, `abyss`, `window` and `hud` are panels: they share one glass box each, so do not change what you get back.
## `window` is always nearly solid, `hud` is always glass, and both have no inner margin: their content brings its own.
## Other roles build a sharp StyleBoxFlat (`2px` radius, `1px` hairline border) that belongs to the caller.
func make_panel_stylebox(surface_role: String = "surface", accent_border: bool = false) -> StyleBox:
	if surface_role in ["surface", "abyss", "window", "hud"]:
		var key: String = surface_role + ("+" if accent_border else "")
		if not _panel_boxes.has(key):
			_panel_boxes[key] = PanelBox.new()
			if surface_role in ["window", "hud"]:
				_panel_boxes[key].call("set_kind", surface_role)
			_fill_panel_box(_panel_boxes[key], accent_border)
		return _panel_boxes[key]
	var sb: StyleBoxFlat = StyleBoxFlat.new()
	var bg: Color = get_color(surface_role, Color("#070c15"))
	bg.a = float(get_tokens().get("glass_alpha", 0.78))
	sb.bg_color = bg
	sb.border_width_left = 1
	sb.border_width_top = 1
	sb.border_width_right = 1
	sb.border_width_bottom = 1
	sb.border_color = get_color("border_accent" if accent_border else "border_hairline")
	sb.corner_radius_top_left = 2
	sb.corner_radius_top_right = 2
	sb.corner_radius_bottom_right = 2
	sb.corner_radius_bottom_left = 2
	sb.content_margin_left = 12.0
	sb.content_margin_right = 12.0
	sb.content_margin_top = 10.0
	sb.content_margin_bottom = 10.0
	return sb
