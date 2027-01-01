extends CharacterBody3D
## RF Online AoP 4.15 AAA Feature-Sliced Player Motor Coordinator (`scripts/world/player_motor.gd`):
## Orchestrates five cohesive domain submodules under `scripts/player/`:
## - `StairStepper` (`locomotion/stair_stepper.gd`): Two-phase step-up `<= 0.50 m` & step-down `<= 0.52 m`.
## - `AirPhysics` (`locomotion/air_physics.gd`): Air momentum, reduced air steering, coyote/jump buffer, & `FreefallPanic` double-jump lock.
## - `LedgeController` (`parkour/ledge_controller.gd`): Quick Vault, High Ledge Grab/Hang, Shimmy, Mantle, Cliff Safety Catch & Grip Fatigue `LedgeSlip`.
## - `DodgeAndLandingController` (`parkour/dodge_and_landing.gd`): Tactical Dodge Roll, 3-Tier Articulated Landing, Hard-Stop Skid, Banking, Auto-Run & Sit.
## - `SurfaceDetector` (`surface/surface_detector.gd`) + `ProceduralPoseModifier` (`animation/procedural_pose_modifier.gd`).

signal locomotion_state_changed(new_state: StringName, detail: String)

@export var camera_rig_path: NodePath
@export var run_speed: float = 7.5
@export var walk_speed: float = 3.6
@export var jump_velocity: float = 7.6
@export var gravity_accel: float = 21.0

const MOVE_SEND_THROTTLE_SEC: float = 0.20
const REAL_MOVE_HEARTBEAT_SEC: float = 0.52
const ARRIVAL_EPSILON: float = 0.18
const ANIM_CROSSFADE_SEC: float = 0.20
const DEFAULT_ATTACK_LOCK_SEC: float = 0.58

# Composed Domain Submodules
var _stair_stepper: StairStepper = StairStepper.new()
var _air_physics: AirPhysics = AirPhysics.new()
var _ledge_ctrl: LedgeController = LedgeController.new()
var _dodge_land: DodgeAndLandingController = DodgeAndLandingController.new()
var _surface_detector: SurfaceDetector = SurfaceDetector.new()

var is_running: bool = true
var combat_stance: bool = true
var auto_attack_enabled: bool = false

var has_waypoint: bool = false
var waypoint: Vector3 = Vector3.ZERO
var active_cast_allows_move: bool = false
var locomotion_state: StringName = &"Idle"

# Delegated public properties & QA counters (always 1:1 synced with submodules)
var auto_run_active: bool:
	get: return _dodge_land.auto_run_active
	set(v): _dodge_land.auto_run_active = v

var is_sitting: bool:
	get: return _dodge_land.is_sitting
	set(v): _dodge_land.is_sitting = v

var ledge_grip_stamina: float:
	get: return _ledge_ctrl.grip_stamina
	set(v): _ledge_ctrl.grip_stamina = clampf(v, 0.0, 1.0)

var current_surface_type: String:
	get: return _surface_detector.current_surface

var total_stair_steps_climbed: int:
	get: return _stair_stepper.steps_climbed
	set(v): _stair_stepper.steps_climbed = v

var total_stair_steps_descended: int:
	get: return _stair_stepper.steps_descended
	set(v): _stair_stepper.steps_descended = v

var total_double_jumps: int = 0

var total_vaults_performed: int:
	get: return _ledge_ctrl.total_vaults
	set(v): _ledge_ctrl.total_vaults = v

var total_ledge_grabs: int:
	get: return _ledge_ctrl.total_ledge_grabs
	set(v): _ledge_ctrl.total_ledge_grabs = v

var total_ledge_slips: int:
	get: return _ledge_ctrl.total_ledge_slips
	set(v): _ledge_ctrl.total_ledge_slips = v

var total_grip_failures: int:
	get: return _ledge_ctrl.total_grip_failures
	set(v): _ledge_ctrl.total_grip_failures = v

var total_safety_catches: int:
	get: return _ledge_ctrl.total_safety_catches
	set(v): _ledge_ctrl.total_safety_catches = v

var total_dodge_rolls: int:
	get: return _dodge_land.total_dodge_rolls
	set(v): _dodge_land.total_dodge_rolls = v

var last_landing_fall_distance_m: float:
	get: return _dodge_land.last_landing_fall_distance_m
	set(v): _dodge_land.last_landing_fall_distance_m = v

# Legacy QA compatibility aliases
var _fall_distance_m: float:
	get: return _air_physics.fall_distance_m
	set(v): _air_physics.fall_distance_m = v

var _peak_air_y: float:
	get: return _air_physics.peak_air_y
	set(v): _air_physics.peak_air_y = v

var _was_on_floor: bool:
	get: return _air_physics.was_on_floor
	set(v): _air_physics.was_on_floor = v

var _ledge_release_cd: float:
	get: return _ledge_ctrl.ledge_release_cd
	set(v): _ledge_ctrl.ledge_release_cd = v

var _dodge_timer: float:
	get: return _dodge_land.dodge_timer
	set(v): _dodge_land.dodge_timer = v

var _since_last_move_pkt: float = MOVE_SEND_THROTTLE_SEC
var _since_last_real_pkt: float = 0.0
var _was_moving: bool = false

var _weapon_trail: Node3D = null
var _anim_player: AnimationPlayer = null
var _pose_modifier: ProceduralPoseModifier = null
var _active_clip: StringName = &""
var _attack_anim_lock_sec: float = 0.0
var _jump_anim_lock_sec: float = 0.0

var _visual_root: Node3D = null
var _flip_pivot: Node3D = null
var _flip_carrier: Node3D = null

var _lmb_held: bool = false
const OWN_BODY_HEIGHT_M: float = 1.9
const OWN_BODY_RADIUS_M: float = 0.32
var _lmb_steer_accum: float = 0.0
var _pursue_target_serial: int = 0
# Walking up to a target until an attack reaches it.
const APPROACH_BLOCKED_SEC: float = 1.2
const APPROACH_NO_GAIN_SEC: float = 5.0
var _approach_stop_m: float = 0.0
var _approach_arrived: bool = false
var _approach_from: Vector3 = Vector3.ZERO
var _approach_still_sec: float = 0.0
var _approach_best_m: float = 0.0
var _approach_no_gain_sec: float = 0.0
var lava_hazard_enabled: bool = true
var _lava_burn_accum: float = 0.0
var _world_bounds: AABB = AABB()
var _has_world_bounds: bool = false

func _ready() -> void:
	floor_max_angle = deg_to_rad(52.0)
	floor_snap_length = 0.18
	collision_mask = 3
	safe_margin = 0.04
	_ensure_visual_pivot_hierarchy()
	ClientSession.entered_field.connect(_on_entered_field)
	ClientSession.rubberband_received.connect(_on_rubberband)
	ClientSession.local_died.connect(_on_local_died)
	ClientSession.local_revived.connect(func(_pos: Vector3, _level: int, _map_changed: bool) -> void: _stand_up())
	ClientSession.left_field.connect(func() -> void:
		_stop_all_motion()
		_stand_up()
	)
	# The server stops the character when it refuses an attack.
	ClientSession.attack_failed.connect(func(_code: int) -> void:
		has_waypoint = false
		_pursue_target_serial = 0
	)
	_setup_fallback_weapon_trail()

func _ensure_visual_pivot_hierarchy() -> void:
	if _visual_root != null and is_instance_valid(_visual_root):
		return
	_visual_root = Node3D.new()
	_visual_root.name = "VisualRoot"
	add_child(_visual_root)

	_flip_pivot = Node3D.new()
	_flip_pivot.name = "FlipPivot"
	_flip_pivot.position = Vector3(0.0, 0.92, 0.0)
	_visual_root.add_child(_flip_pivot)

	_flip_carrier = Node3D.new()
	_flip_carrier.name = "FlipCarrier"
	_flip_carrier.position = Vector3(0.0, -0.92, 0.0)
	_flip_pivot.add_child(_flip_carrier)

	var avatar_mesh: Node3D = get_node_or_null("AvatarMesh") as Node3D
	if avatar_mesh != null and avatar_mesh.get_parent() == self:
		avatar_mesh.reparent(_flip_carrier, false)
	var wpn_pivot: Node3D = get_node_or_null("WeaponPivot") as Node3D
	if wpn_pivot != null and wpn_pivot.get_parent() == self:
		wpn_pivot.reparent(_flip_carrier, false)

func get_visual_mount_root() -> Node3D:
	_ensure_visual_pivot_hierarchy()
	return _flip_carrier

func get_surface_detector() -> SurfaceDetector:
	return _surface_detector

func set_world_bounds(aabb: AABB) -> void:
	_world_bounds = aabb
	_has_world_bounds = (aabb.size.length_squared() > 1.0)

func get_pose_modifier() -> ProceduralPoseModifier:
	return _pose_modifier

func bind_pose_modifier(pose_mod: ProceduralPoseModifier) -> void:
	_pose_modifier = pose_mod

func bind_animation_player(anim_player: AnimationPlayer) -> void:
	_anim_player = anim_player
	_active_clip = &""
	_attack_anim_lock_sec = 0.0
	_jump_anim_lock_sec = 0.0
	active_cast_allows_move = false
	if _anim_player == null:
		return
	# Apply the actor clip contract once, even when bound without MainClient's upgrade pass.
	for clip: String in _anim_player.get_animation_list():
		var anim: Animation = _anim_player.get_animation(StringName(clip))
		if anim == null:
			continue
		match clip:
			"Idle", "Walk", "Run":
				anim.loop_mode = Animation.LOOP_LINEAR
			"Attack", "AttackTop", "AttackBottom", "Jump", "Death", "Hit", "Create":
				anim.loop_mode = Animation.LOOP_NONE
	_play_locomotion_clip(&"Idle")

func set_weapon_trail_node(trail_node: Node3D) -> void:
	_weapon_trail = trail_node

func _set_locomotion_state(next_state: StringName, detail: String = "") -> void:
	if locomotion_state == next_state:
		return
	locomotion_state = next_state
	locomotion_state_changed.emit(locomotion_state, detail)

func is_movement_locked_by_attack() -> bool:
	return (_attack_anim_lock_sec > 0.0) and (not active_cast_allows_move)

func is_parkour_locked() -> bool:
	return _ledge_ctrl.is_locked() or _dodge_land.is_move_locked()

func get_attack_lock_remaining_sec() -> float:
	return _attack_anim_lock_sec

func trigger_combat_action_swing(face_target_pos: Variant = null, allow_move_while_casting: bool = false) -> void:
	if _ledge_ctrl.is_locked():
		return
	_dodge_land.is_sitting = false
	_dodge_land.auto_run_active = false
	_dodge_land.clear_landing_pose()

	if face_target_pos is Vector3:
		var tar_v: Vector3 = face_target_pos
		var delta_xz: Vector3 = Vector3(tar_v.x - global_position.x, 0.0, tar_v.z - global_position.z)
		if delta_xz.length_squared() > 0.01:
			rotation.y = atan2(-delta_xz.x, -delta_xz.z)
			ClientSession.local_yaw_rad = rotation.y

	active_cast_allows_move = allow_move_while_casting
	_attack_anim_lock_sec = DEFAULT_ATTACK_LOCK_SEC
	_set_locomotion_state(&"Attack")

	if not allow_move_while_casting:
		has_waypoint = false
		_pursue_target_serial = 0
		velocity.x = 0.0
		velocity.z = 0.0
		if _was_moving:
			_was_moving = false
			_since_last_real_pkt = 0.0
			ClientSession.send_stop(global_position)

	if _anim_player != null:
		var combo_clips: Array[StringName] = [&"Attack", &"AttackTop", &"AttackBottom"]
		var chosen_clip: StringName = &"Attack"
		var avail: Array[StringName] = []
		for c_name: StringName in combo_clips:
			if _anim_player.has_animation(c_name):
				avail.append(c_name)
		if not avail.is_empty():
			var c_idx: int = int(get_meta("_attack_combo_idx", 0))
			chosen_clip = avail[c_idx % avail.size()]
			set_meta("_attack_combo_idx", (c_idx + 1) % avail.size())
			if _anim_player.current_animation == String(chosen_clip) and _anim_player.is_playing():
				_anim_player.seek(0.0, true)
			_anim_player.play(chosen_clip, 0.08)
			_active_clip = chosen_clip
	# Upgrade 2: `BladeTrail3D` emits EXCLUSIVELY on combat weapon swings (never on Double-Jump or Dodge Roll!)
	_pulse_weapon_trail(0.38)

func _stop_all_motion() -> void:
	_cancel_all_parkour_states()
	_dodge_land.auto_run_active = false
	_dodge_land.is_sitting = false
	has_waypoint = false
	_pursue_target_serial = 0
	_lmb_held = false
	_was_moving = false
	_attack_anim_lock_sec = 0.0
	_jump_anim_lock_sec = 0.0
	velocity = Vector3.ZERO

## Plays the body's death clip. A body without one is laid on its back until it is revived.
func _on_local_died() -> void:
	_stop_all_motion()
	_ensure_visual_pivot_hierarchy()
	# A body that dies while running or in the air keeps no lean.
	_dodge_land.sprint_pitch_rad = 0.0
	_dodge_land.bank_roll_rad = 0.0
	_visual_root.rotation = Vector3.ZERO
	if _anim_player != null and _anim_player.has_animation(&"Death"):
		_anim_player.play(&"Death", 0.1)
		_active_clip = &"Death"
		return
	if _anim_player != null:
		_anim_player.pause()
	_visual_root.rotation.x = PI * 0.5
	_visual_root.position.y = 0.25

func _stand_up() -> void:
	if _visual_root != null:
		_visual_root.rotation.x = 0.0
		_visual_root.position.y = 0.0
	if _anim_player != null and _anim_player.has_animation(&"Idle"):
		_anim_player.play(&"Idle", 0.1)
		_active_clip = &"Idle"

func toggle_walk_run_mode() -> bool:
	is_running = not is_running
	ClientSession.push_system_chat(
		"Movement Mode -> %s (%.1f m/s)" % ["RUN" if is_running else "WALK", run_speed if is_running else walk_speed],
		"SYSTEM"
	)
	return is_running

func toggle_combat_stance() -> bool:
	combat_stance = not combat_stance
	ClientSession.push_system_chat("Stance -> %s MODE" % ["COMBAT" if combat_stance else "PEACE"], "COMBAT")
	return combat_stance

func toggle_auto_run() -> bool:
	if is_movement_locked_by_attack() or is_parkour_locked():
		return false
	_dodge_land.is_sitting = false
	_dodge_land.auto_run_active = not _dodge_land.auto_run_active
	ClientSession.push_system_chat("Auto-Run -> %s" % ["ENGAGED" if _dodge_land.auto_run_active else "OFF"], "SYSTEM")
	return _dodge_land.auto_run_active

func toggle_sit_rest() -> bool:
	if not is_on_floor() or is_movement_locked_by_attack() or is_parkour_locked():
		return false
	_dodge_land.is_sitting = not _dodge_land.is_sitting
	_dodge_land.auto_run_active = false
	_dodge_land.clear_landing_pose()
	has_waypoint = false
	_pursue_target_serial = 0
	_set_locomotion_state(&"Sit" if _dodge_land.is_sitting else &"Idle")
	ClientSession.push_system_chat(
		"Rest Posture -> %s" % ["SITTING (+HP/FP/SP Regen)" if _dodge_land.is_sitting else "STANDING"],
		"SYSTEM"
	)
	return _dodge_land.is_sitting

func request_jump_or_double_jump() -> bool:
	if is_movement_locked_by_attack() or _ledge_ctrl.arc_active or _dodge_land.is_move_locked():
		return false
	_dodge_land.is_sitting = false
	_dodge_land.clear_landing_pose()

	# 1. If hanging or slipping on a ledge, `V` immediately climbs/mantles onto the ledge top
	if _ledge_ctrl.ledge_hanging:
		_ledge_ctrl.begin_climb_up(self)
		_set_locomotion_state(&"LedgeClimb")
		_emit_traversal_vfx("vault", _ledge_ctrl.ledge_top_pos, 0.85, -_ledge_ctrl.ledge_wall_out)
		return true

	var fwd_face: Vector3 = Vector3(-sin(rotation.y), 0.0, -cos(rotation.y)).normalized()

	# 2. Grounded or within Coyote Time (`0.12 s`): Quick Vault first, else Jump Takeoff
	if _air_physics.can_grounded_jump(self):
		var vault_probe: Dictionary = _ledge_ctrl.probe_ledge_in_direction(
			self, global_position, fwd_face, LedgeController.VAULT_MIN_HEIGHT, LedgeController.VAULT_MAX_HEIGHT
		)
		if bool(vault_probe.get("valid", false)):
			var v_top: Vector3 = vault_probe["top_pos"] as Vector3
			_ledge_ctrl.start_traversal_arc(self, &"Vault", v_top, 0.34, 0.30)
			_ledge_ctrl.total_vaults += 1
			_dodge_land.sprint_pitch_rad = -0.32
			_air_physics.air_jumps_used = 0
			has_waypoint = false
			_set_locomotion_state(&"Vault")
			_emit_traversal_vfx("vault", global_position, 0.90, fwd_face)
			return true

		_air_physics.reset_airborne(global_position)
		_air_physics.air_jumps_used = 0
		velocity.y = jump_velocity
		_set_locomotion_state(&"Jump")
		if _anim_player != null and _anim_player.has_animation(&"Jump") and _attack_anim_lock_sec <= 0.0:
			if _anim_player.current_animation == "Jump" and _anim_player.is_playing():
				_anim_player.seek(0.0, true)
			_anim_player.play(&"Jump", 0.10)
			_active_clip = &"Jump"
			_jump_anim_lock_sec = 0.50
		_emit_traversal_vfx("jump_takeoff", global_position, 1.0, fwd_face)
		return true

	# 3. Mid-Air: High Ledge Grab (`1.15..2.55 m`) always allowed if close to a wall
	var high_probe: Dictionary = _ledge_ctrl.probe_ledge_in_direction(
		self, global_position, fwd_face, LedgeController.LEDGE_MIN_HEIGHT, LedgeController.LEDGE_MAX_HEIGHT
	)
	if bool(high_probe.get("valid", false)) and _ledge_ctrl.ledge_release_cd <= 0.0:
		_enter_ledge_hang_state(high_probe, false)
		return true

	# 4. Mid-Air Controlled Double-Jump (`Upgrade 1`: strictly blocked during `FreefallPanic`!)
	if _air_physics.can_double_jump(velocity.y, locomotion_state):
		_air_physics.air_jumps_used += 1
		total_double_jumps += 1
		velocity.y = jump_velocity * 1.06
		var boost_dir: Vector3 = Vector3(velocity.x, 0.0, velocity.z)
		if boost_dir.length_squared() > 0.04:
			boost_dir = boost_dir.normalized()
		else:
			boost_dir = fwd_face
		var horiz_spd: float = maxf(run_speed * 1.04, Vector2(velocity.x, velocity.z).length())
		velocity.x = boost_dir.x * horiz_spd
		velocity.z = boost_dir.z * horiz_spd
		_air_physics.peak_air_y = maxf(_air_physics.peak_air_y, global_position.y + 1.2)
		_dodge_land.start_front_flip(DodgeAndLandingController.DOUBLE_FLIP_DURATION_SEC)
		_set_locomotion_state(&"DoubleJumpRoll", "360 Front-Flip")
		# Upgrade 2 & 6: ZERO `_pulse_weapon_trail()`; pure white mid-air wind pressure burst!
		_emit_traversal_vfx("double_jump", global_position, 1.0, boost_dir)
		return true

	# Buffer jump input for `0.12 s` on normal short falls (never buffer panic-mashed `V` during deep FreefallPanic)
	if not _air_physics.is_in_panic_fall(velocity.y) and locomotion_state != &"FreefallPanic":
		_air_physics.queue_jump_buffer()
	return false

func request_dodge_roll(explicit_dir: Vector3 = Vector3.ZERO) -> bool:
	if is_movement_locked_by_attack() or is_parkour_locked():
		return false
	if not _dodge_land.start_dodge_roll(self, explicit_dir):
		return false
	has_waypoint = false
	_pursue_target_serial = 0
	_set_locomotion_state(&"DodgeRoll")
	# Upgrade 2: ZERO `_pulse_weapon_trail()` on Dodge Roll!
	_emit_traversal_vfx("dodge_roll", global_position, 1.0, _dodge_land.dodge_dir)
	_set_camera_fov_offset(4.2)
	if _since_last_move_pkt >= 0.10:
		_since_last_move_pkt = 0.0
		ClientSession.send_move(1, global_position, global_position + _dodge_land.dodge_dir * 4.0, 1, 0.0)
	return true

func _enter_ledge_hang_state(probe: Dictionary, is_safety_catch: bool) -> void:
	_dodge_land.cancel_all()
	has_waypoint = false
	_pursue_target_serial = 0
	_air_physics.air_jumps_used = 0
	_ledge_ctrl.enter_ledge_hang(self, probe, is_safety_catch)
	_air_physics.peak_air_y = global_position.y
	_air_physics.fall_distance_m = 0.0
	_was_moving = false
	_set_locomotion_state(&"LedgeHang", "SafetyCatch" if is_safety_catch else "LedgeGrab")
	if AudioDirector != null:
		AudioDirector.play_traversal_3d("ledge_grab", _surface_detector.current_surface, global_position)

func _cancel_all_parkour_states() -> void:
	_ledge_ctrl.cancel_all()
	_dodge_land.cancel_all()
	_stair_stepper.reset_visual_offset()
	_air_physics.jump_buffer_timer = 0.0
	_air_physics.fall_distance_m = 0.0
	_air_physics.peak_air_y = global_position.y

func _is_one_shot_attack_clip(clip_name: StringName) -> bool:
	return clip_name == &"Attack" or clip_name == &"AttackTop" or clip_name == &"AttackBottom"

func _play_locomotion_clip(desired: StringName) -> void:
	if _anim_player == null or _attack_anim_lock_sec > 0.0 or _jump_anim_lock_sec > 0.0:
		return
	if desired == &"Idle" and _is_one_shot_attack_clip(_active_clip) and _anim_player.is_playing():
		return
	if _active_clip == desired and _anim_player.is_playing():
		return
	if _anim_player.has_animation(desired):
		_anim_player.play(desired, ANIM_CROSSFADE_SEC)
		_active_clip = desired

func _setup_fallback_weapon_trail() -> void:
	_ensure_visual_pivot_hierarchy()
	var pivot: Node3D = _flip_carrier.get_node_or_null("WeaponPivot") as Node3D
	if pivot == null:
		pivot = get_node_or_null("WeaponPivot") as Node3D
	if pivot == null or not ClassDB.class_exists(&"Trail3D"):
		return
	var inst: Object = ClassDB.instantiate(&"Trail3D")
	if inst is Node3D:
		_weapon_trail = inst as Node3D
		_weapon_trail.name = "WeaponTrail3D"
		_weapon_trail.position = Vector3(0.55, 1.15, -0.35)
		CombatVfxPool.configure_tapered_blade_trail(_weapon_trail, ClientSession.active_talic_color)
		pivot.add_child(_weapon_trail)

func _pulse_weapon_trail(duration_sec: float) -> void:
	if _weapon_trail != null and "emitting" in _weapon_trail:
		_weapon_trail.set("emitting", true)
		var tw: Tween = create_tween()
		var pivot: Node3D = _weapon_trail.get_parent() as Node3D
		if pivot != null and pivot.name == "WeaponPivot":
			tw.tween_property(pivot, "rotation:y", pivot.rotation.y + PI * 1.25, duration_sec * 0.7).set_trans(Tween.TRANS_CUBIC).set_ease(Tween.EASE_OUT)
		else:
			tw.tween_interval(duration_sec)
		tw.tween_callback(func() -> void:
			if is_instance_valid(_weapon_trail) and "emitting" in _weapon_trail:
				_weapon_trail.set("emitting", false)
		)

func _emit_traversal_vfx(kind: String, world_pos: Vector3, scale_mult: float = 1.0, extra_dir: Vector3 = Vector3.FORWARD) -> void:
	var emit_pos: Vector3 = world_pos
	var surf: String = _surface_detector.current_surface
	if (surf == SurfaceDetector.SURFACE_WATER or surf == SurfaceDetector.SURFACE_LAVA) and _surface_detector.is_in_fluid():
		emit_pos.y = _surface_detector.current_fluid_y
	var director: Node = get_node_or_null("../CombatDirector")
	if director != null and director.has_method("spawn_traversal_vfx"):
		director.call("spawn_traversal_vfx", kind, emit_pos, rotation.y, surf, scale_mult, extra_dir)
	if AudioDirector != null:
		if kind == "footstep":
			AudioDirector.play_footstep_3d(_surface_detector.current_surface, is_running, world_pos)
		else:
			AudioDirector.play_traversal_3d(kind, _surface_detector.current_surface, world_pos)

func _add_camera_shake(trauma: float) -> void:
	var rig: Node = get_node_or_null(camera_rig_path)
	if rig != null and rig.has_method("add_camera_trauma"):
		rig.call("add_camera_trauma", trauma)

func _set_camera_fov_offset(offset_deg: float) -> void:
	var rig: Node = get_node_or_null(camera_rig_path)
	if rig != null and rig.has_method("set_dynamic_fov_offset"):
		rig.call("set_dynamic_fov_offset", offset_deg)

func _on_entered_field(_world_serial: int, _map_index: int, spawn_pos: Vector3) -> void:
	_cancel_all_parkour_states()
	global_position = spawn_pos
	reset_physics_interpolation()
	ClientSession.local_godot_pos = spawn_pos
	has_waypoint = false
	_pursue_target_serial = 0
	velocity = Vector3.ZERO
	_air_physics.reset_grounded(spawn_pos)

func _on_rubberband(_err_code: int, server_pos: Vector3) -> void:
	_cancel_all_parkour_states()
	global_position = server_pos
	reset_physics_interpolation()
	ClientSession.local_godot_pos = server_pos
	has_waypoint = false
	_pursue_target_serial = 0
	velocity = Vector3.ZERO
	_air_physics.reset_grounded(server_pos)

func _unhandled_input(event: InputEvent) -> void:
	if ClientSession.is_dead:
		return
	var focus_owner: Control = get_viewport().gui_get_focus_owner()
	var typing_in_ui: bool = (focus_owner is LineEdit) or (focus_owner is TextEdit)

	if event is InputEventMouseButton:
		var mb: InputEventMouseButton = event as InputEventMouseButton
		if mb.button_index == MOUSE_BUTTON_LEFT:
			_lmb_held = mb.pressed
			if mb.pressed and not typing_in_ui:
				_try_pick_ground_or_target(mb.position, true)
		return

	if not (event is InputEventKey):
		return
	var ke: InputEventKey = event as InputEventKey
	if not ke.pressed or ke.echo:
		return

	if KeybindManager.matches_action(ke, "MOVE_JUMP", typing_in_ui):
		request_jump_or_double_jump()
		get_viewport().set_input_as_handled()
		return
	if KeybindManager.matches_action(ke, "MOVE_MODE", typing_in_ui):
		toggle_walk_run_mode()
		get_viewport().set_input_as_handled()
		return
	if KeybindManager.matches_action(ke, "COMBAT_MODE", typing_in_ui):
		toggle_combat_stance()
		get_viewport().set_input_as_handled()
		return
	if KeybindManager.matches_action(ke, "AUTO_ATTACK_MODE", typing_in_ui):
		auto_attack_enabled = not auto_attack_enabled
		ClientSession.push_system_chat("Auto-Attack -> %s" % ["ON" if auto_attack_enabled else "OFF"], "COMBAT")
		get_viewport().set_input_as_handled()
		return
	if KeybindManager.matches_action(ke, "ATTACK", typing_in_ui):
		if _ledge_ctrl.ledge_hanging:
			_ledge_ctrl.begin_climb_up(self)
			_set_locomotion_state(&"LedgeClimb")
			_emit_traversal_vfx("vault", _ledge_ctrl.ledge_top_pos, 0.85, -_ledge_ctrl.ledge_wall_out)
			get_viewport().set_input_as_handled()
			return
		if _attack_anim_lock_sec > 0.05 or _ledge_ctrl.arc_active:
			get_viewport().set_input_as_handled()
			return
		var engaged: bool = false
		var director: Node = get_node_or_null("../CombatDirector")
		if director != null and director.has_method("trigger_hotbar_slot"):
			var prev_lock: float = _attack_anim_lock_sec
			director.call("trigger_hotbar_slot", 1)
			engaged = _attack_anim_lock_sec > prev_lock
		if not engaged:
			trigger_combat_action_swing(null, false)
			if director != null and director.has_method("spawn_melee_slash_vfx"):
				director.call("spawn_melee_slash_vfx", global_position, rotation.y, 1.0)
		get_viewport().set_input_as_handled()
		return

	if typing_in_ui:
		return

	if (ke.keycode == KEY_SHIFT or ke.physical_keycode == KEY_SHIFT) and not ke.ctrl_pressed and not ke.alt_pressed:
		var rig: Node = get_node_or_null(camera_rig_path)
		var move_in: Vector2 = KeybindManager.get_planar_move_input(false)
		var d_dir: Vector3 = Vector3.ZERO
		if rig != null and rig.has_method("get_planar_forward") and move_in.length_squared() > 0.01:
			var fwd: Vector3 = rig.call("get_planar_forward") as Vector3
			var right: Vector3 = rig.call("get_planar_right") as Vector3
			d_dir = (fwd * move_in.y + right * move_in.x).normalized()
		request_dodge_roll(d_dir)
		get_viewport().set_input_as_handled()
		return

	if KeybindManager.is_keyboard_mode() and not ke.ctrl_pressed and not ke.alt_pressed:
		var pk: int = int(ke.physical_keycode) if int(ke.physical_keycode) != KEY_NONE else int(ke.keycode)
		if pk in [KEY_W, KEY_A, KEY_S, KEY_D]:
			if _dodge_land.auto_run_active:
				_dodge_land.auto_run_active = false
			var now_s: float = float(Time.get_ticks_msec()) * 0.001
			if pk == _dodge_land.last_tap_keycode and (now_s - _dodge_land.last_tap_time_sec) <= 0.24 and not _ledge_ctrl.ledge_hanging:
				_dodge_land.last_tap_keycode = 0
				var rig: Node = get_node_or_null(camera_rig_path)
				if rig != null and rig.has_method("get_planar_forward"):
					var fwd: Vector3 = rig.call("get_planar_forward") as Vector3
					var right: Vector3 = rig.call("get_planar_right") as Vector3
					var tap_dir: Vector3 = Vector3.ZERO
					if pk == KEY_W:
						tap_dir = fwd
					elif pk == KEY_S:
						tap_dir = -fwd
					elif pk == KEY_D:
						tap_dir = right
					elif pk == KEY_A:
						tap_dir = -right
					request_dodge_roll(tap_dir)
					get_viewport().set_input_as_handled()
					return
			_dodge_land.last_tap_keycode = pk
			_dodge_land.last_tap_time_sec = now_s

	if ke.keycode == KEY_NUMLOCK or (ke.keycode == KEY_QUOTELEFT and not ke.shift_pressed and not ke.ctrl_pressed):
		toggle_auto_run()
		get_viewport().set_input_as_handled()
		return
	if ke.keycode == KEY_INSERT and not ke.ctrl_pressed and not ke.alt_pressed:
		toggle_sit_rest()
		get_viewport().set_input_as_handled()
		return

func _try_pick_ground_or_target(screen_pos: Vector2, allow_target_click: bool) -> void:
	var rig: Node = get_node_or_null(camera_rig_path)
	if rig == null or not rig.has_method("get_camera"):
		return
	var cam: Camera3D = rig.call("get_camera") as Camera3D
	if cam == null:
		return
	var origin: Vector3 = cam.project_ray_origin(screen_pos)
	var dir: Vector3 = cam.project_ray_normal(screen_pos)
	var space: PhysicsDirectSpaceState3D = get_world_3d().direct_space_state
	var own_m: float = _own_body_distance(origin, dir) if allow_target_click else INF
	if space != null:
		var query: PhysicsRayQueryParameters3D = PhysicsRayQueryParameters3D.create(origin, origin + dir * 1366.0)
		query.collision_mask = 6 if allow_target_click else 2
		query.collide_with_areas = allow_target_click
		query.collide_with_bodies = true
		query.exclude = [get_rid()]
		var hit: Dictionary = space.intersect_ray(query)
		if own_m < (origin.distance_to(hit["position"]) if not hit.is_empty() else INF):
			_lmb_held = false # Otherwise the held button would walk to the ground behind the character.
			_pursue_target_serial = 0
			get_tree().call_group(&"combat_director", &"select_self")
			return
		if not hit.is_empty():
			var collider: Object = hit.get("collider", null)
			if allow_target_click and collider != null and collider.has_meta("target_serial"):
				var ser: int = int(collider.get_meta("target_serial"))
				var director: Node = get_parent().get_node_or_null("CombatDirector")
				if director != null and director.has_method("select_target_by_serial"):
					var was_selected: bool = int(ClientSession.active_target.get("serial", 0)) == ser
					director.call("select_target_by_serial", ser)
					if (KeybindManager.is_mouse_mode() or was_selected) and director.has_method("request_attack"):
						_lmb_held = false # Otherwise the held button would walk to the ground behind the target.
						director.call("request_attack", ser)
					return
			_pursue_target_serial = 0
			var hit_pos: Vector3 = hit["position"]
			_set_move_target(hit_pos)
			return
	if absf(dir.y) > 0.001:
		var t: float = (global_position.y - origin.y) / dir.y
		if t > 0.0 and t < 500.0:
			_pursue_target_serial = 0
			_set_move_target(origin + dir * t)

## How far along a click the own body is, or INF when the click misses it.
func _own_body_distance(origin: Vector3, dir: Vector3) -> float:
	var feet: Vector3 = global_position + Vector3(0.0, 0.25, 0.0)
	var near: PackedVector3Array = Geometry3D.get_closest_points_between_segments(origin, origin + dir * 60.0, feet, feet + Vector3(0.0, OWN_BODY_HEIGHT_M - 0.5, 0.0))
	return origin.distance_to(near[0]) if near[0].distance_to(near[1]) <= OWN_BODY_RADIUS_M else INF

func _set_move_target(target_world: Vector3) -> void:
	if is_movement_locked_by_attack() or is_parkour_locked():
		return
	_dodge_land.is_sitting = false
	_dodge_land.auto_run_active = false
	_pursue_target_serial = 0 # walking somewhere else ends an approach
	waypoint = target_world
	has_waypoint = true
	if _since_last_move_pkt >= MOVE_SEND_THROTTLE_SEC:
		_since_last_move_pkt = 0.0
		ClientSession.send_move(1 if is_running else 0, global_position, waypoint, 1, 0.0)

## Walk toward an actor until it is `stop_m` away. False when the body cannot walk right now.
func start_approach(serial: int, stop_m: float) -> bool:
	if ClientSession.is_dead or is_parkour_locked():
		return false
	_dodge_land.is_sitting = false
	_dodge_land.auto_run_active = false
	has_waypoint = false
	_pursue_target_serial = serial
	_approach_stop_m = stop_m
	_approach_arrived = false
	_approach_from = global_position
	_approach_still_sec = 0.0
	_approach_best_m = INF
	_approach_no_gain_sec = 0.0
	return true

func cancel_approach() -> void:
	_pursue_target_serial = 0

## 1 walking there, 2 arrived, 0 none or given up (moved by hand, target gone, way blocked).
func approach_state() -> int:
	if _pursue_target_serial != 0:
		return 1
	return 2 if _approach_arrived else 0

func halt_walk() -> void:
	has_waypoint = false

func is_walking_by_hand() -> bool:
	var focus_owner: Control = get_viewport().gui_get_focus_owner()
	var typing: bool = (focus_owner is LineEdit) or (focus_owner is TextEdit)
	return has_waypoint or _dodge_land.auto_run_active or KeybindManager.get_planar_move_input(typing).length_squared() > 0.01

func _step_mouse_target_pursuit() -> Vector3:
	if int(ClientSession.active_target.get("serial", 0)) != _pursue_target_serial:
		_pursue_target_serial = 0
		return Vector3.ZERO
	var director: Node = get_node_or_null("../CombatDirector")
	if director == null or not director.has_method("get_actor_world_position"):
		_pursue_target_serial = 0
		return Vector3.ZERO
	var tar_pos_var: Variant = director.call("get_actor_world_position", _pursue_target_serial)
	if not (tar_pos_var is Vector3):
		_pursue_target_serial = 0
		return Vector3.ZERO
	var tar_pos: Vector3 = tar_pos_var
	var to_tar: Vector3 = Vector3(tar_pos.x - global_position.x, 0.0, tar_pos.z - global_position.z)
	var gap: float = global_position.distance_to(tar_pos)
	if gap <= _approach_stop_m:
		_pursue_target_serial = 0
		_approach_arrived = true
		_was_moving = false
		# Before the attack goes out, so the server judges the range from here.
		ClientSession.send_stop(global_position)
		return Vector3.ZERO
	var step_sec: float = get_physics_process_delta_time()
	_approach_still_sec += step_sec
	if global_position.distance_to(_approach_from) >= 0.3:
		_approach_from = global_position
		_approach_still_sec = 0.0
	_approach_no_gain_sec += step_sec
	if gap < _approach_best_m - 0.25:
		_approach_best_m = gap
		_approach_no_gain_sec = 0.0
	if _approach_still_sec > APPROACH_BLOCKED_SEC or _approach_no_gain_sec > APPROACH_NO_GAIN_SEC:
		_pursue_target_serial = 0
		ClientSession.push_system_chat("Cannot reach the target.", "COMBAT")
		return Vector3.ZERO
	if _since_last_move_pkt >= MOVE_SEND_THROTTLE_SEC:
		_since_last_move_pkt = 0.0
		ClientSession.send_move(1 if is_running else 0, global_position, tar_pos, 1, 0.0)
	return to_tar.normalized()

func _physics_process(delta: float) -> void:
	if ClientSession.is_dead:
		velocity = Vector3.ZERO
		return
	_since_last_move_pkt += delta
	var cur_surf: String = _surface_detector.sample_surface(self, delta)
	_ledge_ctrl.tick_cooldowns(delta, is_on_floor())
	var dl_info: Dictionary = _dodge_land.tick_physics(delta)
	if bool(dl_info.get("dodge_ended", false)):
		_set_camera_fov_offset(0.0)

	if _attack_anim_lock_sec > 0.0:
		_attack_anim_lock_sec = maxf(0.0, _attack_anim_lock_sec - delta)
		if _attack_anim_lock_sec <= 0.0:
			active_cast_allows_move = false
	if _jump_anim_lock_sec > 0.0:
		_jump_anim_lock_sec = maxf(0.0, _jump_anim_lock_sec - delta)
		if is_on_floor() and velocity.y <= 0.0 and _jump_anim_lock_sec < 0.26:
			_jump_anim_lock_sec = 0.0

	var focus_owner: Control = get_viewport().gui_get_focus_owner()
	var typing_in_ui: bool = (focus_owner is LineEdit) or (focus_owner is TextEdit)

	# 1. Active Traversal Arc (`Vault` / `LedgeClimb`)
	if _ledge_ctrl.arc_active:
		var finished: bool = _ledge_ctrl.step_traversal_arc(self, delta)
		_air_physics.peak_air_y = global_position.y
		if finished:
			_air_physics.reset_grounded(global_position)
			_set_locomotion_state(&"Idle")
		ClientSession.local_godot_pos = global_position
		ClientSession.local_yaw_rad = rotation.y
		return

	# 2. Active Ledge Hang / Progressive Wall Slip (`LedgeHang` -> `LedgeSlip` -> Auto-Drop)
	if _ledge_ctrl.ledge_hanging:
		var hang_res: Dictionary = _ledge_ctrl.step_ledge_hang(self, delta, typing_in_ui)
		var action_s: String = str(hang_res.get("action", "hanging"))
		if bool(hang_res.get("emit_slip_dust", false)):
			var d_pos: Vector3 = hang_res.get("dust_pos", global_position) as Vector3
			var w_out: Vector3 = hang_res.get("wall_out", Vector3.BACK) as Vector3
			_emit_traversal_vfx("ledge_slip", d_pos, 1.0, w_out)
		match action_s:
			"climbed":
				_set_locomotion_state(&"LedgeClimb")
				_emit_traversal_vfx("vault", _ledge_ctrl.ledge_top_pos, 0.85, -_ledge_ctrl.ledge_wall_out)
			"released":
				_air_physics.reset_airborne(global_position)
				_set_locomotion_state(&"Fall")
			"grip_failed":
				_air_physics.reset_airborne(global_position)
				_set_locomotion_state(&"FreefallPanic", "Grip Exhausted")
			"slipping":
				_set_locomotion_state(&"LedgeSlip", "Grip Slipping")
			_:
				_set_locomotion_state(&"LedgeHang")
		_play_locomotion_clip(&"Idle")
		ClientSession.local_godot_pos = global_position
		ClientSession.local_yaw_rad = rotation.y
		return

	# 3. Continuous LMB hold steering in Mouse Mode
	if _lmb_held and KeybindManager.is_mouse_mode() and not typing_in_ui and _pursue_target_serial == 0:
		_lmb_steer_accum += delta
		if _lmb_steer_accum >= 0.12:
			_lmb_steer_accum = 0.0
			_try_pick_ground_or_target(get_viewport().get_mouse_position(), false)
	else:
		_lmb_steer_accum = 0.0

	var was_on_floor_before: bool = is_on_floor()
	var grounded_steady: bool = _air_physics.tick_timers(delta, self)

	# Execute buffered jump immediately on landing
	if grounded_steady and _air_physics.consume_jump_buffer():
		if request_jump_or_double_jump():
			grounded_steady = false

	var in_water: bool = (cur_surf == SurfaceDetector.SURFACE_WATER)
	var in_lava: bool = (cur_surf == SurfaceDetector.SURFACE_LAVA)
	var sub_depth: float = _surface_detector.submersion_depth
	var base_spd: float = run_speed if is_running else walk_speed
	var spd: float = base_spd * ClientSession.speed_buff_multiplier
	if (in_water or in_lava) and sub_depth > 0.12:
		spd *= 0.72
	if in_lava and lava_hazard_enabled:
		_lava_burn_accum += delta
		if _lava_burn_accum >= 1.20:
			_lava_burn_accum = 0.0
			var lava_pos: Vector3 = Vector3(global_position.x, maxf(global_position.y, _surface_detector.current_fluid_y), global_position.z)
			_emit_traversal_vfx("footstep", lava_pos, 1.15, Vector3.FORWARD)
			var max_hp_v: int = maxi(100, ClientSession.local_max_hp)
			var min_safe_hp: int = maxi(1, int(roundf(float(max_hp_v) * 0.10)))
			if ClientSession.local_hp > min_safe_hp:
				var burn_dmg: int = maxi(1, mini(ClientSession.local_hp - min_safe_hp, int(roundf(float(max_hp_v) * 0.015))))
				ClientSession.adjust_local_vitals(-burn_dmg, 0, 0, 0)
	else:
		_lava_burn_accum = 0.0
	var wish_dir: Vector3 = Vector3.ZERO
	var prev_yaw: float = rotation.y

	if _dodge_land.is_dodging():
		wish_dir = _dodge_land.dodge_dir
		spd = DodgeAndLandingController.DODGE_SPEED_MPS
	elif is_movement_locked_by_attack() or _dodge_land.is_move_locked():
		has_waypoint = false
		wish_dir = Vector3.ZERO
	else:
		var rig: Node = get_node_or_null(camera_rig_path)
		var fwd: Vector3 = Vector3.FORWARD
		var right: Vector3 = Vector3.RIGHT
		if rig != null and rig.has_method("get_planar_forward"):
			fwd = rig.call("get_planar_forward") as Vector3
			right = rig.call("get_planar_right") as Vector3

		var kb: Vector2 = KeybindManager.get_planar_move_input(typing_in_ui)
		if kb.length_squared() > 0.01:
			_dodge_land.is_sitting = false
			wish_dir = (fwd * kb.y + right * kb.x).normalized()
			has_waypoint = false
			_pursue_target_serial = 0
			if _since_last_move_pkt >= MOVE_SEND_THROTTLE_SEC:
				_since_last_move_pkt = 0.0
				ClientSession.send_move(1 if is_running else 0, global_position, global_position + wish_dir * 6.0, 1, 0.0)
		elif _dodge_land.auto_run_active:
			wish_dir = fwd
			has_waypoint = false
			if _since_last_move_pkt >= MOVE_SEND_THROTTLE_SEC:
				_since_last_move_pkt = 0.0
				ClientSession.send_move(1, global_position, global_position + wish_dir * 6.0, 1, 0.0)
		elif _pursue_target_serial != 0:
			wish_dir = _step_mouse_target_pursuit()
		elif has_waypoint:
			var to_wp: Vector3 = Vector3(waypoint.x - global_position.x, 0.0, waypoint.z - global_position.z)
			if to_wp.length() <= ARRIVAL_EPSILON:
				has_waypoint = false
			else:
				wish_dir = to_wp.normalized()

	var moving_now: bool = wish_dir.length_squared() > 0.001
	var target_sprint_pitch: float = 0.0

	# 4. Grounded Locomotion vs Realistic Airborne Momentum & Freefall Panic (`Upgrade 1`)
	if grounded_steady:
		if velocity.y <= 0.1:
			velocity.y = -0.1
		if moving_now:
			velocity.x = wish_dir.x * spd
			velocity.z = wish_dir.z * spd
			rotation.y = lerp_angle(rotation.y, atan2(-wish_dir.x, -wish_dir.z), 1.0 - exp(-15.0 * delta))
			if not _dodge_land.is_dodging():
				_play_locomotion_clip(&"Run" if is_running else &"Walk")
				if _dodge_land.landing_timer <= 0.0:
					_set_locomotion_state(&"Run" if is_running else &"Walk")
				target_sprint_pitch = -0.055 if is_running else -0.02
			_since_last_real_pkt += delta
			if _since_last_real_pkt >= REAL_MOVE_HEARTBEAT_SEC:
				_since_last_real_pkt = 0.0
				ClientSession.send_real_move(global_position)
		else:
			velocity.x = 0.0
			velocity.z = 0.0
			if not _dodge_land.is_dodging() and not _dodge_land.is_move_locked():
				_play_locomotion_clip(&"Idle")
				if not _dodge_land.is_sitting and _attack_anim_lock_sec <= 0.0 and _dodge_land.landing_timer <= 0.0:
					_set_locomotion_state(&"Idle")
			_since_last_real_pkt = 0.0
			if _was_moving:
				ClientSession.send_stop(global_position)

		var planar_spd: float = Vector2(velocity.x, velocity.z).length()
		var vfx_pos: Vector3 = global_position
		if (in_water or in_lava) and _surface_detector.current_fluid_y > -9000.0:
			vfx_pos.y = maxf(global_position.y, _surface_detector.current_fluid_y)
		if _dodge_land.update_sprint_and_skid(delta, true, moving_now, is_running, planar_spd, wish_dir):
			_emit_traversal_vfx("skid", vfx_pos, 0.85, _dodge_land.last_sprint_dir)
		if _surface_detector.step_footstep_cadence(delta, true, planar_spd, is_running):
			_emit_traversal_vfx("footstep", vfx_pos, 1.0 if is_running else 0.72, wish_dir)
		if not _dodge_land.is_dodging():
			_set_camera_fov_offset(1.6 if (moving_now and is_running) else 0.0)
	else:
		# Deep-water swimming buoyancy so player swims inside deep pools instead of sinking forever
		if (in_water or in_lava) and sub_depth > 1.15:
			var jump_swim: bool = KeybindManager.is_jump_held(typing_in_ui)
			velocity.y = 2.6 if jump_swim else clampf((_surface_detector.current_fluid_y - 1.15 - global_position.y) * 4.5, -1.5, 2.2)
			var swim_planar: float = Vector2(velocity.x, velocity.z).length()
			if _surface_detector.step_footstep_cadence(delta, true, maxf(swim_planar, 1.2), false):
				var surf_p: Vector3 = Vector3(global_position.x, _surface_detector.current_fluid_y, global_position.z)
				_emit_traversal_vfx("footstep", surf_p, 0.92, wish_dir)
		# Strictly Airborne: NEVER play `Run`/`Walk`, preserve takeoff momentum, apply reduced air control!
		_dodge_land.update_sprint_and_skid(delta, false, false, false, 0.0, Vector3.ZERO)
		var jump_held: bool = KeybindManager.is_jump_held(typing_in_ui)
		var air_res: Dictionary = _air_physics.step_airborne_vertical(
			self, gravity_accel, delta, jump_held, _dodge_land.is_flipping()
		)
		var air_state: StringName = air_res["state"] as StringName
		var is_gliding: bool = bool(air_res["gliding"])
		var is_panic: bool = bool(air_res["panic"])
		target_sprint_pitch = float(air_res["pitch"])
		var fov_off: float = float(air_res["fov_offset"])
		if fov_off > 0.01 or not _dodge_land.is_dodging():
			_set_camera_fov_offset(fov_off)
		if air_state != &"":
			_set_locomotion_state(air_state)
		if _active_clip == &"Run" or _active_clip == &"Walk":
			_play_locomotion_clip(&"Idle")

		if _dodge_land.is_dodging():
			velocity.x = _dodge_land.dodge_dir.x * DodgeAndLandingController.DODGE_SPEED_MPS
			velocity.z = _dodge_land.dodge_dir.z * DodgeAndLandingController.DODGE_SPEED_MPS
		else:
			_air_physics.apply_airborne_planar_steering(self, wish_dir, spd, delta, is_gliding, is_panic)
			if moving_now and not is_panic:
				var turn_rate: float = 7.5 if is_gliding else 4.0
				rotation.y = lerp_angle(rotation.y, atan2(-wish_dir.x, -wish_dir.z), 1.0 - exp(-turn_rate * delta))

		# Mid-air auto ledge grab when pressing into a climbable wall
		if moving_now and velocity.y <= 2.2 and _ledge_ctrl.ledge_release_cd <= 0.0 and _dodge_land.flip_timer <= 0.15:
			var air_probe: Dictionary = _ledge_ctrl.probe_ledge_in_direction(
				self, global_position, wish_dir, LedgeController.LEDGE_MIN_HEIGHT, LedgeController.LEDGE_MAX_HEIGHT
			)
			if bool(air_probe.get("valid", false)):
				_enter_ledge_hang_state(air_probe, false)
				return

	# Auto-Attack tick when idle in range of an active target
	if auto_attack_enabled and not moving_now and _attack_anim_lock_sec <= 0.0 and int(ClientSession.active_target.get("serial", 0)) != 0 and not bool(ClientSession.active_target.get("is_self", false)):
		var director: Node = get_node_or_null("../CombatDirector")
		if director != null and director.has_method("trigger_hotbar_slot"):
			director.call("trigger_hotbar_slot", 1)

	# Turn-rate banking roll
	var yaw_rate: float = wrapf(rotation.y - prev_yaw, -PI, PI) / maxf(0.001, delta)
	var desired_bank: float = clampf(yaw_rate * 0.045, -0.17, 0.17) if (grounded_steady and moving_now and is_running) else 0.0
	_dodge_land.bank_roll_rad = lerpf(_dodge_land.bank_roll_rad, desired_bank, 1.0 - exp(-12.0 * delta))
	_dodge_land.sprint_pitch_rad = lerpf(_dodge_land.sprint_pitch_rad, target_sprint_pitch, 1.0 - exp(-12.0 * delta))

	_was_moving = moving_now
	var prev_safe: Vector3 = _air_physics.last_safe_floor_pos
	var had_safe: bool = _air_physics.has_safe_floor_pos

	# 5. Execute Two-Phase Stair Stepping Physics Move with anti-tunneling sub-stepping
	var step_dist: float = velocity.length() * delta
	if step_dist > 0.30:
		var sub_n: int = clampi(int(ceilf(step_dist / 0.25)), 2, 4)
		var sub_dt: float = delta / float(sub_n)
		for s_i: int in range(sub_n):
			_stair_stepper.move_with_stair_stepping(self, sub_dt, was_on_floor_before if s_i == 0 else is_on_floor())
	else:
		_stair_stepper.move_with_stair_stepping(self, delta, was_on_floor_before)
	if _has_world_bounds:
		var pad_xz: float = 24.0
		var min_x: float = _world_bounds.position.x - pad_xz
		var max_x: float = _world_bounds.end.x + pad_xz
		var min_z: float = _world_bounds.position.z - pad_xz
		var max_z: float = _world_bounds.end.z + pad_xz
		var clamped_x: float = clampf(global_position.x, min_x, max_x)
		var clamped_z: float = clampf(global_position.z, min_z, max_z)
		if clamped_x != global_position.x or clamped_z != global_position.z:
			global_position.x = clamped_x
			global_position.z = clamped_z
			velocity.x = 0.0
			velocity.z = 0.0
		if global_position.y < _world_bounds.position.y - 40.0 and had_safe:
			global_position = prev_safe + Vector3(0.0, 0.5, 0.0)
			velocity = Vector3.ZERO
			reset_physics_interpolation()
	var now_on_floor: bool = is_on_floor()

	# Running into a waist-high obstacle (`0.52..1.12 m`) -> automatic Parkour Quick Vault
	if now_on_floor and moving_now and is_on_wall() and is_running and not _dodge_land.is_dodging():
		_ledge_ctrl.wall_press_accum += delta
		if _ledge_ctrl.wall_press_accum >= 0.09:
			_ledge_ctrl.wall_press_accum = 0.0
			var auto_v: Dictionary = _ledge_ctrl.probe_ledge_in_direction(
				self, global_position, wish_dir, LedgeController.VAULT_MIN_HEIGHT, 1.12
			)
			if bool(auto_v.get("valid", false)):
				var v_dest: Vector3 = auto_v["top_pos"] as Vector3
				_ledge_ctrl.start_traversal_arc(self, &"Vault", v_dest, 0.32, 0.28)
				_ledge_ctrl.total_vaults += 1
				_dodge_land.sprint_pitch_rad = -0.32
				_air_physics.air_jumps_used = 0
				has_waypoint = false
				_set_locomotion_state(&"Vault")
				_emit_traversal_vfx("vault", global_position, 0.90, wish_dir)
				return
	else:
		_ledge_ctrl.wall_press_accum = 0.0

	# Near-Fall Cliff Safety Catch (walked off `> 2.45 m` drop without jumping or holding `Ctrl`)
	if was_on_floor_before and not now_on_floor and velocity.y <= 0.2 and not _dodge_land.is_dodging():
		_air_physics.peak_air_y = global_position.y
		_air_physics.fall_distance_m = 0.0
		var intentional_drop: bool = (not typing_in_ui) and Input.is_key_pressed(KEY_CTRL)
		if had_safe and not intentional_drop:
			if _ledge_ctrl.try_near_fall_safety_catch(self, prev_safe):
				_dodge_land.cancel_all()
				has_waypoint = false
				_pursue_target_serial = 0
				_air_physics.air_jumps_used = 0
				_was_moving = false
				_set_locomotion_state(&"LedgeHang", "SafetyCatch")
				return

	# 6. 3-Tier Articulated Landing Impact (`Upgrade 5`: ZERO root-sinking!)
	if (not was_on_floor_before) and now_on_floor:
		_surface_detector.sample_surface(self, 0.0, true)
		var was_gliding: bool = (locomotion_state == &"EtherGlide")
		var shift_held: bool = (not typing_in_ui) and Input.is_key_pressed(KEY_SHIFT)
		var impact: Dictionary = _dodge_land.handle_landing_impact(
			self, _air_physics.fall_distance_m, moving_now, wish_dir, shift_held, was_gliding
		)
		_set_camera_fov_offset(0.0)
		var l_state: StringName = impact["state"] as StringName
		var l_vfx: String = str(impact["vfx"])
		var l_trauma: float = float(impact["camera_trauma"])
		if l_trauma > 0.01:
			_add_camera_shake(l_trauma)
		if not l_vfx.is_empty():
			_emit_traversal_vfx(l_vfx, global_position, 1.0, wish_dir if moving_now else Vector3.FORWARD)
		if bool(impact["stop_wire"]):
			has_waypoint = false
			ClientSession.send_stop(global_position)
		if l_state != &"":
			_set_locomotion_state(l_state, "%.1fm" % _air_physics.fall_distance_m)
		_air_physics.fall_distance_m = 0.0
		_air_physics.peak_air_y = global_position.y

	_air_physics.was_on_floor = now_on_floor
	ClientSession.local_godot_pos = global_position
	ClientSession.local_yaw_rad = rotation.y

func _process(delta: float) -> void:
	# A dead body keeps the pose `_on_local_died` gave it.
	if ClientSession.is_dead:
		return
	_ensure_visual_pivot_hierarchy()
	# Upgrade 5: `VisualRoot.position.y` carries ONLY stair damping (`0.0` on flat ground) — NEVER flat crouch root-sinking!
	_visual_root.position.y = _stair_stepper.damp_visual_offset(delta)
	_visual_root.rotation = Vector3(_dodge_land.sprint_pitch_rad, 0.0, _dodge_land.bank_roll_rad)
	_dodge_land.step_visual_flip(_flip_pivot, delta)

	if _pose_modifier != null and is_instance_valid(_pose_modifier):
		var pose_state: StringName = locomotion_state
		var pose_prog: float = 0.0
		if _ledge_ctrl.arc_active:
			pose_state = _ledge_ctrl.arc_state_name
			pose_prog = _ledge_ctrl.climb_progress
		elif _dodge_land.landing_timer > 0.0 and _dodge_land.landing_state != &"":
			pose_state = _dodge_land.landing_state
			pose_prog = _dodge_land.landing_progress
		_pose_modifier.update_motor_pose_inputs(
			pose_state,
			pose_prog,
			_air_physics.fall_distance_m,
			velocity.y,
			_ledge_ctrl.current_shimmy_input,
			_ledge_ctrl.grip_stamina,
			_dodge_land.skid_intensity
		)
