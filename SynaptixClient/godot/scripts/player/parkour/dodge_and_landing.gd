class_name DodgeAndLandingController
extends RefCounted
## Tactical Dodge Roll, 3-Tier Articulated Landing Recovery, Hard-Stop Skid, Banking & Sit/Rest
## (`scripts/player/parkour/`):
## - Drives `landing_state` (`SoftLand`, `LandCrouch`, `LandRoll`, `HeroLand`) and normalized
##   `landing_progress` (`0.0 -> 1.0`) directly into `ProceduralPoseModifier` with ZERO root-sinking
##   so character boots remain planted at `Y = 0`.
## - Tactical Dodge Roll (`Shift` / Double-Tap WASD) performs a 360° `FlipPivot` forward somersault
##   with ZERO weapon blade trail activation (`Upgrade 2`).
## - Hard-Stop Skid detects abrupt halts from full sprint (`> 6.2 m/s` for `>= 0.28 s`), triggering
##   counter-lean posture + surface-matched dust/water splash VFX.

const DOUBLE_FLIP_DURATION_SEC: float = 0.46
const DODGE_DURATION_SEC: float = 0.36
const DODGE_COOLDOWN_SEC: float = 1.45
const DODGE_SPEED_MPS: float = 11.6

const SOFT_LAND_DUR: float = 0.20
const HEAVY_SQUAT_DUR: float = 0.34
const HEAVY_SQUAT_LOCK_DUR: float = 0.18
const LAND_ROLL_DUR: float = 0.36
const HERO_LAND_DUR: float = 0.50
const SKID_DUR: float = 0.22

var flip_timer: float = 0.0
var flip_duration: float = DOUBLE_FLIP_DURATION_SEC

var dodge_timer: float = 0.0
var dodge_cd_timer: float = 0.0
var dodge_dir: Vector3 = Vector3.FORWARD

var landing_state: StringName = &""
var landing_timer: float = 0.0
var landing_duration: float = SOFT_LAND_DUR
var landing_progress: float = 0.0
var landing_move_lock_sec: float = 0.0
var last_landing_fall_distance_m: float = 0.0

var sprint_hold_sec: float = 0.0
var skid_timer: float = 0.0
var skid_intensity: float = 0.0
var last_sprint_dir: Vector3 = Vector3.FORWARD

var bank_roll_rad: float = 0.0
var sprint_pitch_rad: float = 0.0
var auto_run_active: bool = false
var is_sitting: bool = false
var sit_regen_accum: float = 0.0

var last_tap_keycode: int = 0
var last_tap_time_sec: float = -10.0

var total_dodge_rolls: int = 0

func cancel_all() -> void:
	flip_timer = 0.0
	dodge_timer = 0.0
	landing_state = &""
	landing_timer = 0.0
	landing_progress = 0.0
	landing_move_lock_sec = 0.0
	sprint_hold_sec = 0.0
	skid_timer = 0.0
	skid_intensity = 0.0
	auto_run_active = false
	is_sitting = false

func is_move_locked() -> bool:
	return landing_move_lock_sec > 0.0

func is_dodging() -> bool:
	return dodge_timer > 0.0

func is_flipping() -> bool:
	return flip_timer > 0.0

func start_front_flip(duration: float) -> void:
	flip_duration = maxf(0.18, duration)
	flip_timer = flip_duration

func clear_landing_pose() -> void:
	landing_state = &""
	landing_timer = 0.0
	landing_progress = 0.0

func tick_physics(delta: float) -> Dictionary:
	var dodge_ended: bool = false
	if dodge_cd_timer > 0.0:
		dodge_cd_timer = maxf(0.0, dodge_cd_timer - delta)
	if dodge_timer > 0.0:
		dodge_timer = maxf(0.0, dodge_timer - delta)
		if dodge_timer <= 0.0:
			dodge_ended = true
	if landing_move_lock_sec > 0.0:
		landing_move_lock_sec = maxf(0.0, landing_move_lock_sec - delta)
	if landing_timer > 0.0:
		landing_timer = maxf(0.0, landing_timer - delta)
		landing_progress = clampf(1.0 - (landing_timer / maxf(0.01, landing_duration)), 0.0, 1.0)
		if landing_timer <= 0.0:
			landing_state = &""
			landing_progress = 0.0
	if skid_timer > 0.0:
		skid_timer = maxf(0.0, skid_timer - delta)
		skid_intensity = clampf(skid_timer / SKID_DUR, 0.0, 1.0)
	else:
		skid_intensity = 0.0

	if is_sitting:
		sit_regen_accum += delta
		if sit_regen_accum >= 1.0:
			sit_regen_accum = 0.0
			if ClientSession.active_phase != "in_world_active":
				ClientSession.adjust_local_vitals(420, 260, 220, 0)

	return {"dodge_ended": dodge_ended}

func update_sprint_and_skid(delta: float, grounded: bool, moving_now: bool, is_running: bool, planar_speed: float, wish_dir: Vector3) -> bool:
	if grounded and moving_now and is_running and planar_speed > 6.2 and dodge_timer <= 0.0:
		sprint_hold_sec += delta
		last_sprint_dir = wish_dir
		return false

	var triggered_skid: bool = false
	if grounded and (not moving_now) and sprint_hold_sec >= 0.28 and dodge_timer <= 0.0 and landing_timer <= 0.0:
		skid_timer = SKID_DUR
		skid_intensity = 1.0
		triggered_skid = true
	sprint_hold_sec = 0.0
	return triggered_skid

func start_dodge_roll(body: CharacterBody3D, explicit_dir: Vector3) -> bool:
	if dodge_cd_timer > 0.0 or dodge_timer > 0.0:
		return false
	is_sitting = false
	clear_landing_pose()

	var dir := Vector3(explicit_dir.x, 0.0, explicit_dir.z)
	if dir.length_squared() < 0.01:
		dir = Vector3(body.velocity.x, 0.0, body.velocity.z)
	if dir.length_squared() < 0.01:
		dir = Vector3(-sin(body.rotation.y), 0.0, -cos(body.rotation.y))
	dodge_dir = dir.normalized()
	body.rotation.y = atan2(-dodge_dir.x, -dodge_dir.z)
	dodge_timer = DODGE_DURATION_SEC
	dodge_cd_timer = DODGE_COOLDOWN_SEC
	total_dodge_rolls += 1
	start_front_flip(DODGE_DURATION_SEC)
	return true

func handle_landing_impact(
	body: CharacterBody3D,
	fall_m: float,
	moving_now: bool,
	wish_dir: Vector3,
	shift_held: bool,
	was_gliding: bool
) -> Dictionary:
	last_landing_fall_distance_m = fall_m
	sprint_hold_sec = 0.0

	# Tier 1: Soft Articulated Knee Flex (`1.0 .. 3.0 m` or glided landing `>= 1.2 m`)
	if was_gliding or fall_m < 3.0:
		if fall_m >= 1.0:
			landing_state = &"SoftLand"
			landing_duration = SOFT_LAND_DUR
			landing_timer = SOFT_LAND_DUR * 0.86
			landing_progress = 0.14
			landing_move_lock_sec = 0.0
			return {"state": &"SoftLand", "vfx": "soft_land", "camera_trauma": 0.06, "stop_wire": false}
		return {"state": &"", "vfx": "", "camera_trauma": 0.0, "stop_wire": false}

	# Tier 2: Medium Drop (`3.0 .. 6.5 m`) — Combat Forward Roll (moving/Shift) vs Deep Squat (stationary)
	if fall_m <= 6.5:
		if moving_now or shift_held:
			var roll_dir: Vector3 = wish_dir if wish_dir.length_squared() > 0.01 else Vector3(-sin(body.rotation.y), 0.0, -cos(body.rotation.y)).normalized()
			dodge_dir = roll_dir
			dodge_timer = LAND_ROLL_DUR
			landing_state = &"LandRoll"
			landing_duration = LAND_ROLL_DUR
			landing_timer = LAND_ROLL_DUR
			landing_progress = 0.0
			landing_move_lock_sec = 0.0
			start_front_flip(LAND_ROLL_DUR)
			return {"state": &"LandRoll", "vfx": "land_roll", "camera_trauma": 0.20, "stop_wire": false}

		landing_state = &"LandCrouch"
		landing_duration = HEAVY_SQUAT_DUR
		landing_timer = HEAVY_SQUAT_DUR * 0.84
		landing_progress = 0.16
		landing_move_lock_sec = HEAVY_SQUAT_LOCK_DUR
		body.velocity.x *= 0.25
		body.velocity.z *= 0.25
		return {"state": &"LandCrouch", "vfx": "heavy_land", "camera_trauma": 0.24, "stop_wire": false}

	# Tier 3: Extreme Drop (`> 6.5 m` unglided) — 3-Point Superhero Knee-Plant Impact!
	flip_timer = 0.0
	dodge_timer = 0.0
	landing_state = &"HeroLand"
	landing_duration = HERO_LAND_DUR
	landing_timer = HERO_LAND_DUR * 0.84
	landing_progress = 0.16
	landing_move_lock_sec = HERO_LAND_DUR
	body.velocity.x = 0.0
	body.velocity.z = 0.0
	return {"state": &"HeroLand", "vfx": "hero_land", "camera_trauma": 0.48, "stop_wire": true}

func step_visual_flip(flip_pivot: Node3D, delta: float) -> void:
	if flip_pivot == null:
		return
	if flip_timer > 0.0:
		flip_timer = maxf(0.0, flip_timer - delta)
		var p: float = 1.0 - (flip_timer / maxf(0.01, flip_duration))
		var ease_p: float = 1.0 - pow(1.0 - p, 1.85)
		# Negative X rotation pitches head (+Y) forward toward (-Z) for a true 360° Front-Flip
		flip_pivot.rotation.x = -TAU * ease_p
		if flip_timer <= 0.0:
			flip_pivot.rotation.x = 0.0
	else:
		flip_pivot.rotation.x = 0.0
