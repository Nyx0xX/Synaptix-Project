extends CanvasLayer
## Sky window (Shift+F8). It is narrow on purpose, so the sky stays in view.
## All choices are local. During a Chip War the war sky wins and the choice follows after it.

const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")
const Commands: GDScript = preload("res://scripts/world/atmosphere/atmosphere_commands.gd")
const SPEEDS: Array[float] = [1.0, 10.0, 60.0]
const TIER_NAMES: Array[String] = ["Low", "Medium", "High", "Ultra", "Extreme"]
const WAR_LABELS: Array[String] = ["Off", "Omen", "War", "Climax", "End"]

var _director: Node = null
var _root: Control = null
var _panel: PanelContainer = null
var _open: bool = false
var _syncing: bool = false
var _wait: float = 0.0

var _face: TextureRect = null
var _now: Label = null
var _place: Label = null
var _clock: Label = null
var _note: Label = null
var _hour: HSlider = null
var _clouds: HSlider = null
var _clouds_lbl: Label = null
var _wind: HSlider = null
var _wind_lbl: Label = null
var _flashes: Button = null
var _time_btns: Dictionary = {}
var _weather_btns: Dictionary = {}
var _style_btns: Dictionary = {}
var _war_btns: Dictionary = {}
var _war_box: Control = null

func setup(director: Node) -> void:
	_director = director

func _ready() -> void:
	layer = 10
	add_to_group(&"atmosphere_drawer")
	_build()
	ClientSession.hud_visibility_changed.connect(func(vis: bool) -> void: _panel.visible = _open and vis)

func is_open() -> bool:
	return _open

func toggle() -> void:
	set_open(not _open)

func set_open(open_state: bool) -> void:
	_open = open_state and _director != null and (load("res://scripts/ui/gm_gate.gd") as GDScript).call("is_gm") as bool
	if _open:
		_refresh()
	_panel.visible = _open
	if not _open and _director != null:
		_director.call("save_prefs")

func _unhandled_input(event: InputEvent) -> void:
	var ke: InputEventKey = event as InputEventKey
	if ke == null or not ke.pressed or ke.echo:
		return
	if ke.keycode == KEY_F8 and ke.shift_pressed and not ke.ctrl_pressed and not ke.alt_pressed:
		toggle()
		get_viewport().set_input_as_handled()
	elif _panel.visible and ke.keycode == KEY_ESCAPE:
		set_open(false)
		get_viewport().set_input_as_handled()
	elif _open and ke.keycode == KEY_F12:
		# F12 closes every window, so the others must still hear it.
		set_open(false)

func _process(delta: float) -> void:
	if not _panel.visible:
		return
	_wait -= delta
	if _wait <= 0.0:
		_wait = 0.2
		_refresh()

func _build() -> void:
	_root = Kit.root(self, "AtmosphereRoot")
	var win: Dictionary = Kit.window(_root, "AtmospherePanel", "sky", "Atmosphere", 390.0, Vector2(-304.0, 14.0), false)
	_panel = win["panel"]
	Kit.set_key(win, "Shift+F8")
	Kit.draggable(_panel)
	(win["close"] as Button).pressed.connect(func() -> void: set_open(false))
	var body: VBoxContainer = win["body"]

	var well: PanelContainer = PanelContainer.new()
	well.theme_type_variation = &"RfWell"
	body.add_child(well)
	var head: HBoxContainer = Kit.row(well, 12)
	_face = Kit.symbol(head, "sun", 30.0, "accent_active")
	var names: VBoxContainer = Kit.name_block(head, " ", " ")
	_now = names.get_child(0) as Label
	_place = names.get_child(1) as Label
	_clock = Kit.label(head, "", &"RfBig")
	_note = Kit.label(body, "", &"RfWarn", true)
	_note.visible = false

	Kit.label(body, "Time of day", &"RfHead")
	_hour = Kit.slider(body, 0.0, 24.0, 0.25, func(v: float) -> void:
		if not _syncing:
			_director.call("set_world_time", fposmod(v, 24.0) / 24.0)
			_clock.text = str(Commands.call("clock_text", v))
	)
	var speeds: Array = [["AUTO", "World time"], ["PAUSE", "Pause"]]
	for speed: float in SPEEDS:
		speeds.append([speed, "x%d" % int(speed)])
	_time_btns = Kit.tabs(body, speeds, _set_time, &"RfSeg")
	(_time_btns["AUTO"] as Button).tooltip_text = "Shared time, the same for every player"

	Kit.label(body, "Weather", &"RfHead")
	Kit.label(body, "These buttons change only your own picture. World weather returns to the shared one.", &"RfMuted", true)
	var kinds: Array = [[&"", "World weather"]]
	for id: StringName in _director.call("get_weather_choices"):
		kinds.append([id, str(id).capitalize()])
	_weather_btns = Kit.tabs(body, kinds, func(id: StringName) -> void:
		if id == &"":
			_director.call("set_weather_auto")
		else:
			_director.call("set_weather_state", id, 1.0, 8.0)
		_refresh()
	, &"RfSeg")
	(_weather_btns[&""] as Button).tooltip_text = "Shared weather, the same for every player on this map"

	Kit.label(body, "My view", &"RfHead")
	var made: Array = _slider_row(body, "Clouds", -1.0, 1.0, "cloud_amount", "Fewer or more clouds than the weather brings. Rain and snow stop when the sky opens.")
	_clouds = made[0]
	_clouds_lbl = made[1]
	made = _slider_row(body, "Wind", 0.0, 2.0, "wind_amount", "")
	_wind = made[0]
	_wind_lbl = made[1]
	var flash_row: HBoxContainer = Kit.option(body, "Soft lightning", "One glow instead of flickering")
	_flashes = Kit.toggle(flash_row, false, func(on: bool) -> void:
		_director.set("reduce_flashes", on)
		_director.call("save_prefs")
	)
	var style_row: HBoxContainer = Kit.row(body, 10)
	Kit.wide(Kit.label(style_row, "Sky style"))
	_style_btns = Kit.tabs(style_row, [[true, "Dynamic"], [false, "Classic RF"]], func(on: bool) -> void:
		_director.call("set_procedural", on)
		_refresh()
	, &"RfSeg")
	((_style_btns[true] as Button).get_parent() as Control).custom_minimum_size.x = 176.0

	_war_box = Kit.col(body, 10)
	Kit.label(_war_box, "Chip War preview", &"RfHead")
	var phases: Array = []
	for phase: int in range(WAR_LABELS.size()):
		phases.append([phase, WAR_LABELS[phase]])
	_war_btns = Kit.tabs(_war_box, phases, func(phase: int) -> void:
		_director.call("preview_chip_war", phase)
		_refresh()
	, &"RfSeg")

func _slider_row(body: Node, title: String, low: float, high: float, field: String, tip: String) -> Array:
	var line: HBoxContainer = Kit.row(body, 12)
	Kit.label(line, title).custom_minimum_size.x = 110.0
	var s: HSlider = Kit.slider(line, low, high, 0.05, func(v: float) -> void:
		if not _syncing:
			_director.set(field, v)
			_refresh()
	)
	s.tooltip_text = tip
	var lbl: Label = Kit.label(line, "", &"RfNum")
	lbl.custom_minimum_size.x = 44.0
	lbl.horizontal_alignment = HORIZONTAL_ALIGNMENT_RIGHT
	return [s, lbl]

func _set_time(id: Variant) -> void:
	if id is float:
		_director.call("set_clock_paused", false)
		_director.call("set_clock_speed", id)
	elif str(id) == "PAUSE":
		_director.call("set_clock_paused", int(_director.call("get_clock_mode")) != 2)
	else:
		_director.call("set_clock_auto")
	_refresh()

func _refresh() -> void:
	if _director == null:
		return
	_syncing = true
	var note: String = str(_director.call("get_note"))
	var free: bool = note.is_empty()
	var hour: float = float(_director.call("current_day_fraction")) * 24.0
	var now: StringName = _director.call("get_weather_id") as StringName
	var mode: int = int(_director.call("get_clock_mode"))
	var night: bool = hour < 6.0 or hour >= 18.5
	Kit.show_pic(_face, "moon" if night else "sun", "accent_active")
	_now.text = "Indoors" if now == &"none" else str(now).capitalize()
	_place.text = "%s, sky quality %s" % [MapCatalog.get_display_name(ClientSession.active_map_name), TIER_NAMES[int(_director.call("get_tier"))]]
	var said: String = note if free else note.left(1).to_upper() + note.substr(1) + "."
	if _note.text != said:
		_note.text = said
		_note.visible = not free
		Kit.fit(_panel)
	if not _dragging(_hour):
		_hour.value = hour
		_clock.text = str(Commands.call("clock_text", hour))
	_clouds.value = float(_director.get("cloud_amount"))
	_wind.value = float(_director.get("wind_amount"))
	_clouds_lbl.text = "%+d%%" % roundi(_clouds.value * 100.0)
	_wind_lbl.text = "%d%%" % roundi(_wind.value * 100.0)
	_flashes.set_pressed_no_signal(bool(_director.get("reduce_flashes")))
	for s: HSlider in [_hour, _clouds, _wind]:
		s.editable = free
	var speed: float = float(_director.call("get_clock_speed"))
	var time_id: Variant = "PAUSE" if mode == 2 else ("AUTO" if mode != 1 else null)
	for id: Variant in _time_btns:
		_mark(_time_btns[id], is_equal_approx(speed, id) if mode == 1 and id is float else (time_id != null and not id is float and str(id) == str(time_id)), free)
	var pinned: bool = bool(_director.call("is_weather_pinned"))
	for id: StringName in _weather_btns:
		_mark(_weather_btns[id], (not pinned) if id == &"" else (pinned and id == now), free)
	Kit.pick(_style_btns, bool(_director.get("procedural_enabled")))
	var war_map: bool = bool(_director.call("is_war_map"))
	if _war_box.visible != war_map:
		_war_box.visible = war_map
		Kit.fit(_panel)
	for phase: int in _war_btns:
		_mark(_war_btns[phase], phase == int(_director.call("get_chip_war_phase")), not bool(_director.call("is_war_live")))
	_syncing = false

func _mark(b: Button, active: bool, enabled: bool) -> void:
	b.set_pressed_no_signal(active)
	b.disabled = not enabled

func _dragging(s: HSlider) -> bool:
	return Input.is_mouse_button_pressed(MOUSE_BUTTON_LEFT) and s.get_global_rect().grow(6.0).has_point(s.get_global_mouse_position())
