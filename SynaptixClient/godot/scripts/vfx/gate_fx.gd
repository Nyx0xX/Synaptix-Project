extends Node3D
## One travel gate, origin on the floor. `setup` once, then `set_state(&"far" / &"near" / &"travelling")`.
## Far: faint floor light and a thin thread of light. Near: runes, veil and motes fade in.
## Travelling: the light is pulled in and up. Where the player arrives, a short burst opens at their feet:
## the server's arrival point is often not on a gate, so the gates of the new map start it.

const WorldFx: GDScript = preload("res://scripts/vfx/rf_world_fx.gd")
const FADE_SEC: float = 0.8
const DEPART_SEC: float = 1.2
const ARRIVE_SEC: float = 1.1
const ARRIVE_WINDOW_MSEC: int = 30000
const ARRIVE_MOVED_M: float = 8.0       # a travel moves the player further than this
const ARRIVE_STILL_SEC: float = 0.5     # and the burst waits until the placement has settled

static var _departed_msec: int = 0      # set by the gate that sent the player away
static var _departed_from: Vector3 = Vector3.ZERO
static var _departed_tint: Vector3 = Vector3.ONE

var _radius: float = 1.55
var _tint: Vector3 = Vector3.ONE
var _parts: Array[MeshInstance3D] = []
var _goal: float = 0.0
var _near: float = 0.0
var _travel: float = 0.0
var _travelling: bool = false
var _player: Node3D = null
var _last_pos: Vector3 = Vector3.ZERO
var _still: float = 0.0
var _burst: Node3D = null
var _burst_parts: Array[MeshInstance3D] = []
var _arrive: float = 0.0

func setup(color: Color, radius_m: float) -> void:
	_radius = radius_m
	_tint = _linear(color)
	_parts = [WorldFx.ground(radius_m * 1.7, false), WorldFx.air(false, 70)]
	for mi: MeshInstance3D in _parts:
		mi.set_instance_shader_parameter("tint", _tint)
		add_child(mi)
	_apply()

func refresh_arrival_window() -> void:
	if _departed_msec != 0:
		_departed_msec = Time.get_ticks_msec()

func set_state(state: StringName) -> void:
	var was_travelling: bool = _travelling
	_travelling = state == &"travelling"
	_goal = 0.0 if state == &"far" else 1.0
	if _travelling:
		_departed_msec = Time.get_ticks_msec()
		_departed_from = global_position
		_departed_tint = _tint
	elif was_travelling:
		_departed_msec = 0      # refused or lost: nobody arrives

func _process(delta: float) -> void:
	var before: Vector2 = Vector2(_near, _travel)
	_near = move_toward(_near, _goal, delta / FADE_SEC)
	_travel = move_toward(_travel, 1.0 if _travelling else 0.0, delta / DEPART_SEC)
	if before != Vector2(_near, _travel):
		_apply()
	if _burst != null:
		_step_burst(delta)
	elif _departed_msec != 0 and not _travelling:
		_look_for_arrival(delta)

func _look_for_arrival(delta: float) -> void:
	var since: int = Time.get_ticks_msec() - _departed_msec
	if since > ARRIVE_WINDOW_MSEC:
		_departed_msec = 0
		return
	if _player == null or not is_instance_valid(_player):
		_player = get_tree().root.find_child("LocalPlayer", true, false) as Node3D
	if _player == null:
		return
	var at: Vector3 = _player.global_position
	_still = _still + delta if at.distance_to(_last_pos) < 0.3 else 0.0
	_last_pos = at
	if _still < ARRIVE_STILL_SEC or at.distance_to(_departed_from) < ARRIVE_MOVED_M:
		return
	_departed_msec = 0
	_burst = Node3D.new()
	_burst.top_level = true
	_burst.add_to_group(&"rf_gate_arrival")
	add_child(_burst)
	_burst.global_position = at
	_burst_parts = [WorldFx.ground(_radius * 1.7, false), WorldFx.air(false, 70)]
	for mi: MeshInstance3D in _burst_parts:
		mi.set_instance_shader_parameter("tint", _departed_tint)
		_burst.add_child(mi)
	_arrive = 1.0
	_step_burst(0.0)

func _step_burst(delta: float) -> void:
	_arrive -= delta / ARRIVE_SEC
	if _arrive <= 0.0:
		_burst.queue_free()
		_burst = null
		_burst_parts.clear()
		return
	for mi: MeshInstance3D in _burst_parts:
		mi.set_instance_shader_parameter("state", Vector4(0.0, 0.0, _arrive, 1.0))

func _apply() -> void:
	var s: Vector4 = Vector4(smoothstep(0.0, 1.0, _near), _travel, 0.0, 0.0)
	for mi: MeshInstance3D in _parts:
		mi.set_instance_shader_parameter("state", s)

static func _linear(c: Color) -> Vector3:
	var l: Color = c.srgb_to_linear()
	return Vector3(l.r, l.g, l.b)
