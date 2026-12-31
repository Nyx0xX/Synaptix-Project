class_name StairStepper
extends RefCounted
## Smooth Two-Phase Stair Stepper (`scripts/player/locomotion/`):
## - Phase 1 (Step-Up <= 0.50 m): elevated `test_move` clearance probes lift grounded characters cleanly
##   onto risers without horizontal snagging, while rejecting sheer walls and `RFLeafWalls` barriers.
## - Phase 2 (Step-Down <= 0.52 m): catches both built-in `floor_snap_length` snaps on `is_on_floor()`
##   and deeper tread drops via downward `test_move`, applying smooth exponential `visual_step_offset_y`
##   damping at render rate (`140–240 Hz`).

var max_step_up: float = 0.50
var max_step_down: float = 0.52
var visual_step_offset_y: float = 0.0

var steps_climbed: int = 0
var steps_descended: int = 0

func reset_visual_offset() -> void:
	visual_step_offset_y = 0.0

func damp_visual_offset(delta: float) -> float:
	visual_step_offset_y = lerpf(visual_step_offset_y, 0.0, 1.0 - exp(-22.0 * delta))
	if absf(visual_step_offset_y) < 0.0005:
		visual_step_offset_y = 0.0
	return visual_step_offset_y

func move_with_stair_stepping(body: CharacterBody3D, delta: float, was_on_floor_before: bool) -> void:
	var start_pos: Vector3 = body.global_position
	var saved_vel: Vector3 = body.velocity
	var horiz_vel: Vector3 = Vector3(saved_vel.x, 0.0, saved_vel.z)
	var horiz_step: Vector3 = horiz_vel * delta
	var want_len: float = horiz_step.length()

	body.move_and_slide()

	# Phase 1: Stair Step-Up (`<= 0.50 m` riser blocking grounded planar motion)
	if was_on_floor_before and saved_vel.y <= 0.35 and want_len > 0.0015:
		var actual_horiz: Vector3 = Vector3(body.global_position.x - start_pos.x, 0.0, body.global_position.z - start_pos.z)
		if body.is_on_wall() or actual_horiz.length() < want_len * 0.72:
			if _attempt_stair_step_up(body, start_pos, horiz_step, saved_vel, actual_horiz.length()):
				return

	# Phase 2: Stair Step-Down (`<= 0.52 m` tread descent without jumping)
	if was_on_floor_before and saved_vel.y <= 0.10:
		if body.is_on_floor():
			var snapped_drop: float = start_pos.y - body.global_position.y
			var actual_horiz_dn: float = Vector2(
				body.global_position.x - start_pos.x,
				body.global_position.z - start_pos.z
			).length()
			if snapped_drop >= 0.04 and snapped_drop <= max_step_down + 0.04 and snapped_drop > actual_horiz_dn * 0.30:
				visual_step_offset_y = clampf(visual_step_offset_y + snapped_drop, -0.52, 0.52)
				steps_descended += 1
		else:
			var col_dn: KinematicCollision3D = KinematicCollision3D.new()
			var down_probe: Vector3 = Vector3(0.0, -max_step_down, 0.0)
			if body.test_move(Transform3D(Basis.IDENTITY, body.global_position), down_probe, col_dn):
				var nrm: Vector3 = col_dn.get_normal(0)
				var drop_y: float = -col_dn.get_travel().y
				if nrm.angle_to(Vector3.UP) <= body.floor_max_angle and drop_y >= 0.005 and drop_y <= max_step_down:
					body.global_position += col_dn.get_travel()
					body.velocity.y = -0.1
					body.apply_floor_snap()
					visual_step_offset_y = clampf(visual_step_offset_y + drop_y, -0.52, 0.52)
					if drop_y >= 0.04:
						steps_descended += 1

func _attempt_stair_step_up(
	body: CharacterBody3D,
	start_pos: Vector3,
	horiz_step: Vector3,
	saved_vel: Vector3,
	blocked_adv: float
) -> bool:
	var col_up: KinematicCollision3D = KinematicCollision3D.new()
	var up_vec: Vector3 = Vector3(0.0, max_step_up, 0.0)
	var hit_ceil: bool = body.test_move(Transform3D(Basis.IDENTITY, start_pos), up_vec, col_up)
	var clear_up: float = maxf(0.0, col_up.get_travel().y - 0.01) if hit_ceil else max_step_up
	if clear_up < 0.04:
		return false

	var high_pos: Vector3 = start_pos + Vector3(0.0, clear_up, 0.0)
	var fwd_dir: Vector3 = horiz_step.normalized()
	var probe_dist: float = maxf(horiz_step.length(), 0.15)

	var col_fwd: KinematicCollision3D = KinematicCollision3D.new()
	var hit_fwd: bool = body.test_move(Transform3D(Basis.IDENTITY, high_pos), fwd_dir * probe_dist, col_fwd)
	if hit_fwd:
		var fwd_col_obj: Object = col_fwd.get_collider(0)
		if fwd_col_obj is Node and (fwd_col_obj as Node).name == "RFLeafWalls":
			return false
	var adv_vec: Vector3 = col_fwd.get_travel() if hit_fwd else (fwd_dir * probe_dist)
	var adv_xz_len: float = Vector2(adv_vec.x, adv_vec.z).length()
	if adv_xz_len <= maxf(blocked_adv + 0.012, 0.035):
		return false

	var over_pos: Vector3 = high_pos + adv_vec
	var col_dn: KinematicCollision3D = KinematicCollision3D.new()
	var down_vec: Vector3 = Vector3(0.0, -(clear_up + 0.05), 0.0)
	if not body.test_move(Transform3D(Basis.IDENTITY, over_pos), down_vec, col_dn):
		return false

	# Never step up onto an RFLeafWalls barrier
	var dn_col_obj: Object = col_dn.get_collider(0)
	if dn_col_obj is Node and (dn_col_obj as Node).name == "RFLeafWalls":
		return false

	var surf_n: Vector3 = col_dn.get_normal(0)
	if surf_n.angle_to(Vector3.UP) > body.floor_max_angle:
		return false

	# Confirm actual tread flatness (`tread_n.y >= 0.85`) via a downward ray nudged `6 cm` onto the tread
	if surf_n.y < 0.85:
		var space: PhysicsDirectSpaceState3D = body.get_world_3d().direct_space_state if body.get_world_3d() != null else null
		if space == null:
			return false
		var lip_pos: Vector3 = col_dn.get_position(0)
		var tread_probe_top: Vector3 = Vector3(lip_pos.x + fwd_dir.x * 0.06, over_pos.y + 0.05, lip_pos.z + fwd_dir.z * 0.06)
		var tread_probe_bot: Vector3 = Vector3(tread_probe_top.x, start_pos.y - 0.05, tread_probe_top.z)
		var rq: PhysicsRayQueryParameters3D = PhysicsRayQueryParameters3D.create(tread_probe_top, tread_probe_bot)
		rq.collision_mask = body.collision_mask
		rq.exclude = [body.get_rid()]
		var rhit: Dictionary = space.intersect_ray(rq)
		if rhit.is_empty():
			return false
		var rcol: Object = rhit.get("collider", null)
		if rcol is Node and (rcol as Node).name == "RFLeafWalls":
			return false
		var tread_n: Vector3 = rhit["normal"] as Vector3
		if tread_n.y < 0.85:
			return false

	var landed_pos: Vector3 = over_pos + col_dn.get_travel()
	var step_rise: float = landed_pos.y - start_pos.y
	if step_rise < 0.06 or step_rise > max_step_up + 0.02:
		return false

	body.global_position = landed_pos
	body.velocity = Vector3(saved_vel.x, -0.1, saved_vel.z)
	body.apply_floor_snap()
	visual_step_offset_y = clampf(visual_step_offset_y - step_rise, -0.52, 0.52)
	steps_climbed += 1
	return true
