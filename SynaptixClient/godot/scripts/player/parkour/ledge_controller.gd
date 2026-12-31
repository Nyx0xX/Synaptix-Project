class_name LedgeController
extends RefCounted
## Parkour Vault, High Ledge Grab/Hang, Shimmy, Mantle, Cliff Safety Catch & Grip Stamina Slip
## (`scripts/player/parkour/`):
## - Quick Vault (`0.52..1.28 m` waist-high obstacles) & High Ledge Grab (`1.15..2.55 m`).
## - Near-Fall Cliff Safety Catch when stepping off a `> 2.45 m` drop without holding `Ctrl`.
## - Grip Fatigue & Progressive Wall Slip (`Upgrade 3`): `grip_stamina` drains over `~6.5 s` while
##   hanging (`1.5x` faster while shimmying). Below `0.45`, enters `&"LedgeSlip"`, sliding gradually
##   down the wall with dust puffs until player climbs (`W`/`V`) or stamina reaches `0.0` (auto-drop).

const VAULT_MIN_HEIGHT: float = 0.52
const VAULT_MAX_HEIGHT: float = 1.28
const LEDGE_MIN_HEIGHT: float = 1.15
const LEDGE_MAX_HEIGHT: float = 2.55
const SAFETY_CATCH_DROP_MIN: float = 2.45

const GRIP_DRAIN_PER_SEC: float = 0.154
const GRIP_SHIMMY_MULT: float = 1.50
const SLIP_STAMINA_THRESHOLD: float = 0.45
const SLIP_DUST_INTERVAL_SEC: float = 0.20
const MAX_SLIP_DROP_M: float = 0.95

var ledge_hanging: bool = false
var ledge_slipping: bool = false
var ledge_wall_out: Vector3 = Vector3.BACK
var ledge_top_pos: Vector3 = Vector3.ZERO
var ledge_release_cd: float = 0.0
var wall_press_accum: float = 0.0

var grip_stamina: float = 1.0
var total_slip_distance_m: float = 0.0
var current_shimmy_input: float = 0.0

var arc_active: bool = false
var arc_state_name: StringName = &""
var arc_start_pos: Vector3 = Vector3.ZERO
var arc_end_pos: Vector3 = Vector3.ZERO
var arc_elapsed: float = 0.0
var arc_duration: float = 0.36
var arc_apex_boost: float = 0.32
var climb_progress: float = 0.0

var total_vaults: int = 0
var total_ledge_grabs: int = 0
var total_ledge_slips: int = 0
var total_grip_failures: int = 0
var total_safety_catches: int = 0

var _slip_dust_accum: float = 0.0
var _slip_alerted: bool = false

func is_locked() -> bool:
	return ledge_hanging or arc_active

func cancel_all() -> void:
	ledge_hanging = false
	ledge_slipping = false
	arc_active = false
	arc_state_name = &""
	climb_progress = 0.0
	current_shimmy_input = 0.0
	grip_stamina = 1.0
	total_slip_distance_m = 0.0
	_slip_dust_accum = 0.0
	_slip_alerted = false
	wall_press_accum = 0.0

func tick_cooldowns(delta: float, is_grounded: bool) -> void:
	if ledge_release_cd > 0.0:
		ledge_release_cd = maxf(0.0, ledge_release_cd - delta)
	if is_grounded and not ledge_hanging and not arc_active:
		grip_stamina = 1.0
		total_slip_distance_m = 0.0
		ledge_slipping = false
		_slip_alerted = false

func probe_ledge_in_direction(
	body: CharacterBody3D,
	origin_feet: Vector3,
	dir_xz: Vector3,
	min_h: float,
	max_h: float
) -> Dictionary:
	var world := body.get_world_3d()
	if world == null or world.direct_space_state == null or dir_xz.length_squared() < 0.01:
		return {"valid": false}
	var space := world.direct_space_state
	var fwd := Vector3(dir_xz.x, 0.0, dir_xz.z).normalized()
	var excl: Array[RID] = [body.get_rid()]

	var wall_hit: Dictionary = {}
	var probe_heights: Array[float] = [0.68, 1.08, 1.48, 1.88]
	for h: float in probe_heights:
		if h > max_h + 0.15:
			continue
		var p_from: Vector3 = origin_feet + Vector3(0.0, h, 0.0)
		var p_to: Vector3 = p_from + fwd * 0.92
		var q := PhysicsRayQueryParameters3D.create(p_from, p_to)
		q.collision_mask = 2
		q.collide_with_areas = false
		q.exclude = excl
		var res: Dictionary = space.intersect_ray(q)
		if not res.is_empty():
			var wn: Vector3 = res["normal"]
			if absf(wn.y) < 0.48:
				wall_hit = res
				break

	if wall_hit.is_empty():
		return {"valid": false}

	var wall_pt: Vector3 = wall_hit["position"]
	var wall_n_raw: Vector3 = wall_hit["normal"]
	var wall_out := Vector3(wall_n_raw.x, 0.0, wall_n_raw.z)
	if wall_out.length_squared() < 0.01:
		return {"valid": false}
	wall_out = wall_out.normalized()

	if _is_leaf_wall(wall_hit):
		return {"valid": false}

	var top_probe_xz := Vector3(wall_pt.x, 0.0, wall_pt.z) - wall_out * 0.40
	var top_from := Vector3(top_probe_xz.x, origin_feet.y + max_h + 0.35, top_probe_xz.z)
	var top_to := Vector3(top_probe_xz.x, origin_feet.y + min_h - 0.08, top_probe_xz.z)
	var tq := PhysicsRayQueryParameters3D.create(top_from, top_to)
	tq.collision_mask = 2
	tq.collide_with_areas = false
	tq.exclude = excl
	var top_hit: Dictionary = space.intersect_ray(tq)
	if top_hit.is_empty():
		return {"valid": false}

	var top_pt: Vector3 = top_hit["position"]
	var top_n: Vector3 = top_hit["normal"]
	var ledge_h: float = top_pt.y - origin_feet.y
	if ledge_h < min_h or ledge_h > max_h or top_n.angle_to(Vector3.UP) > body.floor_max_angle:
		return {"valid": false}

	# Verify 1.80 m standing capsule headroom on top of ledge & unobstructed mantle path
	var stand_pos: Vector3 = top_pt + Vector3(0.0, 0.05, 0.0)
	var hq := PhysicsRayQueryParameters3D.create(stand_pos + Vector3(0.0, 0.25, 0.0), stand_pos + Vector3(0.0, 1.82, 0.0))
	hq.collision_mask = 2
	hq.collide_with_areas = false
	hq.exclude = excl
	if not space.intersect_ray(hq).is_empty():
		return {"valid": false}

	var los_from: Vector3 = origin_feet + Vector3(0.0, ledge_h + 0.35, 0.0)
	var los_to: Vector3 = stand_pos + Vector3(0.0, 0.35, 0.0)
	var lq := PhysicsRayQueryParameters3D.create(los_from, los_to)
	lq.collision_mask = 2
	lq.collide_with_areas = false
	lq.exclude = excl
	if not space.intersect_ray(lq).is_empty():
		return {"valid": false}

	if _leaf_wall_between(space, origin_feet, stand_pos, excl):
		return {"valid": false}

	return {
		"valid": true,
		"ledge_h": ledge_h,
		"wall_pt": wall_pt,
		"wall_out": wall_out,
		"top_pos": stand_pos,
	}

## The invisible walls of the map hold everybody, also in a vault or a climb. The server pulls back whoever crosses one.
static func _is_leaf_wall(hit: Dictionary) -> bool:
	var node: Node = hit.get("collider", null) as Node
	return node != null and node.is_in_group(&"rf_leaf_walls")

static func _leaf_wall_between(space: PhysicsDirectSpaceState3D, from: Vector3, to: Vector3, excl: Array[RID]) -> bool:
	for h: float in [0.15, 0.9]:
		var y: float = maxf(from.y, to.y) + h
		var q: PhysicsRayQueryParameters3D = PhysicsRayQueryParameters3D.create(Vector3(from.x, y, from.z), Vector3(to.x, y, to.z))
		q.collision_mask = 2
		q.exclude = excl
		if _is_leaf_wall(space.intersect_ray(q)):
			return true
	return false

func enter_ledge_hang(body: CharacterBody3D, probe: Dictionary, is_safety_catch: bool) -> void:
	var wall_pt: Vector3 = probe["wall_pt"] as Vector3
	var wall_out: Vector3 = probe["wall_out"] as Vector3
	var top_pos: Vector3 = probe["top_pos"] as Vector3

	ledge_hanging = true
	ledge_slipping = false
	arc_active = false
	ledge_wall_out = wall_out
	ledge_top_pos = top_pos
	grip_stamina = 1.0
	total_slip_distance_m = 0.0
	current_shimmy_input = 0.0
	_slip_dust_accum = 0.0
	_slip_alerted = false

	body.velocity = Vector3.ZERO
	var hang_pos := Vector3(wall_pt.x, top_pos.y - 1.50, wall_pt.z) + wall_out * 0.45
	body.global_position = hang_pos
	body.rotation.y = atan2(wall_out.x, wall_out.z) # Face into `-wall_out`

	total_ledge_grabs += 1
	if is_safety_catch:
		total_safety_catches += 1
		ClientSession.push_system_chat("Edge Safety Catch! [W / V] Climb Up · [A / D] Shimmy · [S / Ctrl] Drop", "SYSTEM")
	ClientSession.send_stop(body.global_position)

func begin_climb_up(body: CharacterBody3D) -> bool:
	if not ledge_hanging:
		return false
	ledge_hanging = false
	ledge_slipping = false
	current_shimmy_input = 0.0
	grip_stamina = 1.0
	total_slip_distance_m = 0.0
	start_traversal_arc(body, &"LedgeClimb", ledge_top_pos, 0.42, 0.24)
	return true

func release_hang(body: CharacterBody3D, due_to_fatigue: bool) -> void:
	if not ledge_hanging:
		return
	ledge_hanging = false
	ledge_slipping = false
	current_shimmy_input = 0.0
	ledge_release_cd = 0.55 if due_to_fatigue else 0.42
	if due_to_fatigue:
		total_grip_failures += 1
		body.velocity = ledge_wall_out * 0.9 + Vector3(0.0, -2.4, 0.0)
	else:
		body.velocity = ledge_wall_out * 0.6 + Vector3(0.0, -1.2, 0.0)

func start_traversal_arc(
	body: CharacterBody3D,
	state_name: StringName,
	dest_pos: Vector3,
	duration: float,
	apex_boost: float
) -> void:
	arc_active = true
	arc_state_name = state_name
	arc_start_pos = body.global_position
	arc_end_pos = dest_pos
	arc_elapsed = 0.0
	arc_duration = maxf(0.16, duration)
	arc_apex_boost = apex_boost
	climb_progress = 0.0
	body.velocity = Vector3.ZERO
	ClientSession.send_move(1, arc_start_pos, arc_end_pos, 1, 0.0)

func step_ledge_hang(body: CharacterBody3D, delta: float, typing_in_ui: bool) -> Dictionary:
	body.velocity = Vector3.ZERO
	var move_in: Vector2 = KeybindManager.get_planar_move_input(typing_in_ui)
	current_shimmy_input = move_in.x if absf(move_in.x) > 0.15 else 0.0

	if move_in.y > 0.45:
		begin_climb_up(body)
		return {"action": "climbed", "emit_slip_dust": false, "entered_slip": false}

	if move_in.y < -0.45 or (not typing_in_ui and Input.is_key_pressed(KEY_CTRL)):
		release_hang(body, false)
		return {"action": "released", "emit_slip_dust": false, "entered_slip": false}

	# Horizontal Ledge Shimmy (`A` / `D`)
	var shimmying: bool = absf(move_in.x) > 0.15
	if shimmying:
		var wall_right := Vector3.UP.cross(ledge_wall_out).normalized()
		var cand_feet: Vector3 = body.global_position + wall_right * (move_in.x * 2.25 * delta)
		var check_probe: Dictionary = probe_ledge_in_direction(body, cand_feet, -ledge_wall_out, 0.85, 2.55)
		if bool(check_probe.get("valid", false)):
			var w_pt: Vector3 = check_probe["wall_pt"] as Vector3
			var w_out: Vector3 = check_probe["wall_out"] as Vector3
			var t_pos: Vector3 = check_probe["top_pos"] as Vector3
			ledge_wall_out = w_out
			ledge_top_pos = t_pos
			body.global_position = Vector3(w_pt.x, t_pos.y - 1.50 - total_slip_distance_m, w_pt.z) + w_out * 0.45
			body.rotation.y = lerp_angle(body.rotation.y, atan2(w_out.x, w_out.z), 1.0 - exp(-14.0 * delta))

	# Grip Stamina Drain & Progressive Wall Slip (`Upgrade 3`)
	var drain_rate: float = GRIP_DRAIN_PER_SEC * (GRIP_SHIMMY_MULT if shimmying else 1.0)
	grip_stamina = maxf(0.0, grip_stamina - drain_rate * delta)

	var emit_dust: bool = false
	var entered_slip: bool = false
	var dust_pos := Vector3(body.global_position.x, ledge_top_pos.y - 0.12 - total_slip_distance_m * 0.5, body.global_position.z)

	if grip_stamina <= 0.0 or total_slip_distance_m >= MAX_SLIP_DROP_M:
		release_hang(body, true)
		return {
			"action": "grip_failed",
			"emit_slip_dust": true,
			"dust_pos": dust_pos,
			"wall_out": ledge_wall_out,
			"entered_slip": false,
		}

	if grip_stamina < SLIP_STAMINA_THRESHOLD:
		if not ledge_slipping:
			ledge_slipping = true
			total_ledge_slips += 1
			entered_slip = true
			_slip_dust_accum = SLIP_DUST_INTERVAL_SEC # Immediate scrape puff on slip onset
			if not _slip_alerted:
				_slip_alerted = true
				ClientSession.push_system_chat("Grip slipping! Press [W / V] quickly to climb up!", "SYSTEM")

		var slip_t: float = clampf((SLIP_STAMINA_THRESHOLD - grip_stamina) / SLIP_STAMINA_THRESHOLD, 0.0, 1.0)
		var slip_speed: float = lerpf(0.12, 0.85, slip_t * slip_t)
		var dy: float = slip_speed * delta
		total_slip_distance_m += dy
		body.global_position.y -= dy

		_slip_dust_accum += delta
		if _slip_dust_accum >= SLIP_DUST_INTERVAL_SEC:
			_slip_dust_accum = 0.0
			emit_dust = true
			dust_pos = Vector3(body.global_position.x, ledge_top_pos.y - 0.12 - total_slip_distance_m * 0.5, body.global_position.z)

		return {
			"action": "slipping",
			"emit_slip_dust": emit_dust,
			"dust_pos": dust_pos,
			"wall_out": ledge_wall_out,
			"entered_slip": entered_slip,
		}

	return {
		"action": "hanging",
		"emit_slip_dust": false,
		"dust_pos": dust_pos,
		"wall_out": ledge_wall_out,
		"entered_slip": false,
	}

func step_traversal_arc(body: CharacterBody3D, delta: float) -> bool:
	arc_elapsed += delta
	var t: float = clampf(arc_elapsed / arc_duration, 0.0, 1.0)
	climb_progress = t
	var smooth_t: float = t * t * (3.0 - 2.0 * t)
	var pos: Vector3 = arc_start_pos.lerp(arc_end_pos, smooth_t)
	pos.y += sin(t * PI) * arc_apex_boost
	body.global_position = pos
	body.velocity = Vector3.ZERO
	if t >= 1.0:
		arc_active = false
		arc_state_name = &""
		body.global_position = arc_end_pos
		grip_stamina = 1.0
		total_slip_distance_m = 0.0
		ClientSession.send_real_move(body.global_position)
		return true
	return false

func try_near_fall_safety_catch(body: CharacterBody3D, prev_safe_pos: Vector3) -> bool:
	if ledge_release_cd > 0.0:
		return false
	var world := body.get_world_3d()
	if world == null or world.direct_space_state == null:
		return false
	var space := world.direct_space_state
	var excl: Array[RID] = [body.get_rid()]

	# Ensure genuinely steep > 2.45 m drop below feet (ignore stairs and slopes)
	var dq := PhysicsRayQueryParameters3D.create(
		body.global_position + Vector3(0.0, 0.20, 0.0),
		body.global_position - Vector3(0.0, SAFETY_CATCH_DROP_MIN, 0.0)
	)
	dq.collision_mask = 2
	dq.collide_with_areas = false
	dq.exclude = excl
	if not space.intersect_ray(dq).is_empty():
		return false

	var back_xz := Vector3(prev_safe_pos.x - body.global_position.x, 0.0, prev_safe_pos.z - body.global_position.z)
	if back_xz.length_squared() < 0.001:
		back_xz = Vector3(sin(body.rotation.y), 0.0, cos(body.rotation.y))
	var toward_cliff: Vector3 = back_xz.normalized()

	var wall_ray_y: float = prev_safe_pos.y - 0.55
	var wq := PhysicsRayQueryParameters3D.create(
		Vector3(body.global_position.x, wall_ray_y, body.global_position.z) - toward_cliff * 0.25,
		Vector3(prev_safe_pos.x, wall_ray_y, prev_safe_pos.z) + toward_cliff * 0.45
	)
	wq.collision_mask = 2
	wq.collide_with_areas = false
	wq.exclude = excl
	var whit: Dictionary = space.intersect_ray(wq)
	if whit.is_empty() or _is_leaf_wall(whit):
		return false
	var wn: Vector3 = whit["normal"]
	if absf(wn.y) >= 0.52:
		return false
	var wall_out := Vector3(wn.x, 0.0, wn.z).normalized()
	var probe := {
		"valid": true,
		"ledge_h": 1.50,
		"wall_pt": whit["position"],
		"wall_out": wall_out,
		"top_pos": prev_safe_pos + Vector3(0.0, 0.05, 0.0),
	}
	enter_ledge_hang(body, probe, true)
	return true
