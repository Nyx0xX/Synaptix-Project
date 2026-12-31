class_name AirPhysics
extends RefCounted
## Realistic Airborne Momentum, Low Air-Control & Freefall Panic Gating (`scripts/player/locomotion/`):
## - Preserves takeoff horizontal velocity rather than snapping instantaneously to ground `run_speed`.
## - Applies reduced air-steering authority (`4.8 m/s²` controlled jump, `8.2 m/s²` Ether Glide,
##   and `1.0 m/s²` + mild aerodynamic drag in `FreefallPanic`).
## - Gates mid-air Double-Jump strictly to controlled jump heights (`fall_distance_m <= 2.4 m` and
##   `velocity.y >= -8.8 m/s`), blocking magic double-jumps out of deep cliff falls while keeping
##   Hold-`V` `EtherGlide` and wall ledge grabs responsive.
## - Implements Coyote Time (`0.12 s`) guarded by `grounded_steady` (`velocity.y <= 0.2`) and
##   Jump Input Buffering (`0.12 s`).

const COYOTE_TIME_SEC: float = 0.12
const JUMP_BUFFER_SEC: float = 0.12
const PANIC_FALL_DIST_M: float = 2.4
const PANIC_VY_THRESHOLD: float = -8.8

const AIR_ACCEL_CONTROLLED: float = 4.8
const AIR_ACCEL_GLIDE: float = 8.2
const AIR_ACCEL_PANIC: float = 1.0
const PANIC_AIR_DRAG: float = 0.35
const CONTROLLED_AIR_DRAG: float = 1.2

const GLIDE_MIN_FALL_DIST: float = 2.0
const GLIDE_MAX_FALL_SPEED: float = -3.4

var coyote_timer: float = 0.0
var jump_buffer_timer: float = 0.0
var air_jumps_used: int = 0
var peak_air_y: float = 0.0
var fall_distance_m: float = 0.0
var was_on_floor: bool = true
var last_safe_floor_pos: Vector3 = Vector3.ZERO
var has_safe_floor_pos: bool = false

func reset_grounded(pos: Vector3) -> void:
	coyote_timer = COYOTE_TIME_SEC
	jump_buffer_timer = 0.0
	air_jumps_used = 0
	peak_air_y = pos.y
	fall_distance_m = 0.0
	was_on_floor = true
	last_safe_floor_pos = pos
	has_safe_floor_pos = true

func reset_airborne(pos: Vector3) -> void:
	coyote_timer = 0.0
	peak_air_y = pos.y
	fall_distance_m = 0.0
	was_on_floor = false

func queue_jump_buffer() -> void:
	jump_buffer_timer = JUMP_BUFFER_SEC

func consume_jump_buffer() -> bool:
	if jump_buffer_timer > 0.0:
		jump_buffer_timer = 0.0
		return true
	return false

func tick_timers(delta: float, body: CharacterBody3D) -> bool:
	if jump_buffer_timer > 0.0:
		jump_buffer_timer = maxf(0.0, jump_buffer_timer - delta)

	var on_floor_now: bool = body.is_on_floor()
	var grounded_steady: bool = on_floor_now and body.velocity.y <= 0.2
	if grounded_steady:
		coyote_timer = COYOTE_TIME_SEC
		air_jumps_used = 0
		last_safe_floor_pos = body.global_position
		has_safe_floor_pos = true
	else:
		coyote_timer = maxf(0.0, coyote_timer - delta)
		peak_air_y = maxf(peak_air_y, body.global_position.y)
		fall_distance_m = maxf(0.0, peak_air_y - body.global_position.y)
	return grounded_steady

func can_grounded_jump(body: CharacterBody3D) -> bool:
	if body.velocity.y > 0.2:
		return false
	return body.is_on_floor() or coyote_timer > 0.0

func is_in_panic_fall(vy: float) -> bool:
	return (fall_distance_m > PANIC_FALL_DIST_M) or (vy < PANIC_VY_THRESHOLD)

func can_double_jump(vy: float, cur_state: StringName) -> bool:
	if air_jumps_used >= 1:
		return false
	if cur_state == &"FreefallPanic":
		return false
	if fall_distance_m > PANIC_FALL_DIST_M or vy < PANIC_VY_THRESHOLD:
		return false
	return true

func apply_airborne_planar_steering(
	body: CharacterBody3D,
	wish_dir: Vector3,
	max_air_speed: float,
	delta: float,
	is_gliding: bool,
	is_panic: bool
) -> void:
	var cur_xz := Vector2(body.velocity.x, body.velocity.z)
	var has_wish: bool = wish_dir.length_squared() > 0.001
	var wish_xz := Vector2(wish_dir.x, wish_dir.z)

	if is_panic:
		# Mild aerodynamic drag + minimal panic air-control (`<= 1.0 m/s²`)
		var drag_step: float = cur_xz.length() * PANIC_AIR_DRAG * delta
		cur_xz = cur_xz.move_toward(Vector2.ZERO, drag_step)
		if has_wish:
			var target_xz: Vector2 = wish_xz * max_air_speed
			cur_xz = cur_xz.move_toward(target_xz, AIR_ACCEL_PANIC * delta)
	elif is_gliding:
		var glide_target: Vector2 = wish_xz * (max_air_speed * 0.92) if has_wish else Vector2.ZERO
		cur_xz = cur_xz.move_toward(glide_target, AIR_ACCEL_GLIDE * delta)
	else:
		if has_wish:
			var target_xz: Vector2 = wish_xz * max_air_speed
			cur_xz = cur_xz.move_toward(target_xz, AIR_ACCEL_CONTROLLED * delta)
		else:
			cur_xz = cur_xz.move_toward(Vector2.ZERO, CONTROLLED_AIR_DRAG * delta)

	body.velocity.x = cur_xz.x
	body.velocity.z = cur_xz.y

func step_airborne_vertical(
	body: CharacterBody3D,
	gravity_accel: float,
	delta: float,
	jump_held: bool,
	flip_active: bool
) -> Dictionary:
	var gliding: bool = jump_held and body.velocity.y < -0.5 and fall_distance_m > GLIDE_MIN_FALL_DIST and not flip_active
	if gliding:
		body.velocity.y = maxf(body.velocity.y - gravity_accel * 0.32 * delta, GLIDE_MAX_FALL_SPEED)
		return {
			"state": &"EtherGlide",
			"gliding": true,
			"panic": false,
			"pitch": -0.14,
			"fov_offset": 3.5,
		}

	body.velocity.y -= gravity_accel * delta
	var panic: bool = (not flip_active) and is_in_panic_fall(body.velocity.y)
	if panic:
		var fov_off: float = clampf((fall_distance_m - PANIC_FALL_DIST_M) * 1.15, 2.5, 8.8)
		return {
			"state": &"FreefallPanic",
			"gliding": false,
			"panic": true,
			"pitch": -0.10,
			"fov_offset": fov_off,
		}

	if (not flip_active) and body.velocity.y < -1.2:
		return {
			"state": &"Fall",
			"gliding": false,
			"panic": false,
			"pitch": 0.0,
			"fov_offset": 0.0,
		}

	return {
		"state": &"",
		"gliding": false,
		"panic": false,
		"pitch": 0.0,
		"fov_offset": 0.0,
	}
