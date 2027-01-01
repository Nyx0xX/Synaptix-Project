extends CanvasLayer
## The window after death. It opens on `ClientSession.local_died` and closes on `local_revived`. The one way back
## the core has is `revive_player()` (back at the start point). It tells the core that it exists, so the R key
## stays the radar.

const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")
const WIDTH: float = 400.0
const ANSWER_WAIT: float = 3.0
## The world behind the window while dead: seconds of the fade, then brightness and colour.
const FADE: float = 1.2
const DEAD_BRIGHT: float = 0.45
const DEAD_COLOUR: float = 0.12

var _panel: PanelContainer = null
var _box: VBoxContainer = null
var _waiting: bool = false
var _note: String = ""
## The environment that is darkened and how it was: `[enabled, brightness, saturation]`.
var _env: Environment = null
var _env_was: Array = []
var _fade: Tween = null

func _ready() -> void:
	layer = 11
	add_to_group(&"death_window")
	var win: Dictionary = Kit.window(Kit.root(self, "DeathRoot"), "DeathPanel", "war", "You have fallen", WIDTH, Vector2.ZERO, false)
	_panel = win["panel"]
	_box = win["body"]
	# No close button: the window stays until the character is alive again.
	(win["close"] as Button).visible = false
	if ClientSession.has_signal(&"local_died"):
		ClientSession.local_died.connect(open_death)
	if ClientSession.has_signal(&"local_revived"):
		ClientSession.local_revived.connect(func(_pos: Vector3, _level: int, _map_changed: bool) -> void: close_death())
	if ClientSession.has_signal(&"revive_refused"):
		ClientSession.connect(&"revive_refused", _on_refused)
	if "death_window_present" in ClientSession:
		ClientSession.set("death_window_present", true)
	if "is_dead" in ClientSession and bool(ClientSession.get("is_dead")):
		open_death.call_deferred()

func _on_refused(ret_code: int) -> void:
	_waiting = false
	_note = "Not possible now (code %d)." % ret_code
	_fill()

func is_open() -> bool:
	return _panel.visible

func open_death() -> void:
	_waiting = false
	_note = ""
	_panel.visible = true
	_darken()
	Input.mouse_mode = Input.MOUSE_MODE_VISIBLE
	_fill()

func close_death() -> void:
	_waiting = false
	_panel.visible = false
	_lighten()

func _exit_tree() -> void:
	_restore()

## Fades the 3D picture only; the HUD, chat and this window stay as they are. No copy of the screen.
func _darken() -> void:
	if _env == null:
		var world: World3D = get_viewport().find_world_3d()
		_env = world.environment if world != null else null
		if _env == null:
			return
		_env_was = [_env.adjustment_enabled, _env.adjustment_brightness, _env.adjustment_saturation]
		if not _env.adjustment_enabled:
			_env.adjustment_brightness = 1.0
			_env.adjustment_saturation = 1.0
			_env.adjustment_enabled = true
	_fade_to(DEAD_BRIGHT, DEAD_COLOUR)

func _lighten() -> void:
	if _env == null:
		return
	var was_on: bool = _env_was[0]
	_fade_to(float(_env_was[1]) if was_on else 1.0, float(_env_was[2]) if was_on else 1.0)
	_fade.chain().tween_callback(_restore)

func _fade_to(bright: float, colour: float) -> void:
	if _fade != null:
		_fade.kill()
	_fade = create_tween().set_parallel(true)
	_fade.tween_property(_env, "adjustment_brightness", bright, FADE)
	_fade.tween_property(_env, "adjustment_saturation", colour, FADE)

func _restore() -> void:
	if _env == null:
		return
	_env.adjustment_brightness = _env_was[1]
	_env.adjustment_saturation = _env_was[2]
	_env.adjustment_enabled = _env_was[0]
	_env = null

func _fill() -> void:
	Kit.clear(_box)
	Kit.label(_box, "You come back at the start point.", &"RfMuted", true)
	var back: Button = Kit.button(_box, "Please wait..." if _waiting else "Revive", _revive, &"RfPrimary")
	back.disabled = _waiting
	back.custom_minimum_size.y = 34.0
	if not _note.is_empty():
		Kit.label(_box, _note, &"RfBad", true)
	Kit.fit(_panel)
	_center.call_deferred()

func _revive() -> void:
	var sent: bool = ClientSession.has_method("revive_player") and bool(ClientSession.call("revive_player"))
	_waiting = sent
	_note = "" if sent else "The request could not be sent."
	_fill()
	if not sent:
		return
	get_tree().create_timer(ANSWER_WAIT).timeout.connect(func() -> void:
		if _waiting:
			_waiting = false
			_note = "The server does not answer. Try again."
			_fill()
	)

func _center() -> void:
	_panel.reset_size()
	var room: Vector2 = (_panel.get_parent() as Control).size
	_panel.position = Vector2((room.x - _panel.size.x) * 0.5, room.y * 0.62 - _panel.size.y * 0.5).round()
