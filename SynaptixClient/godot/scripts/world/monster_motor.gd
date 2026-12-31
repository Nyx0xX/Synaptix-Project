class_name MonsterMotor
extends RefCounted
## Lightweight Grounded Locomotion & Obstacle-Avoidance Motor for Monsters & Cora Animus.
## - Tracks real terrain, stairs, and ramps via downward raycast (`collision_mask = 2`) with smooth Y damping.
## - Sweeps ahead at ankle & chest height to prevent clipping through walls, pillars, and solid map props.
## - Preserves authentic RF Online 4.15 `-Z` forward facing (`atan2(-dir.x, -dir.z)`).

const TERRAIN_MASK: int = 2
const MAX_STEP_UP_M: float = 1.45
const MAX_DROP_DOWN_M: float = 8.0
const PROBE_HEIGHT_LOW_M: float = 0.48
const PROBE_HEIGHT_HIGH_M: float = 1.18


## Samples the highest solid terrain/stair point near `pos` within `[pos.y - down_pad, pos.y + up_pad]`.
static func sample_ground(world: World3D, pos: Vector3, up_pad: float = 2.4, down_pad: float = MAX_DROP_DOWN_M) -> Dictionary:
	if world == null:
		return {"hit": false, "y": pos.y}
	var space: PhysicsDirectSpaceState3D = world.direct_space_state
	if space == null:
		return {"hit": false, "y": pos.y}
	var ray_top: Vector3 = Vector3(pos.x, pos.y + up_pad, pos.z)
	var ray_bot: Vector3 = Vector3(pos.x, pos.y - down_pad, pos.z)
	var q: PhysicsRayQueryParameters3D = PhysicsRayQueryParameters3D.create(ray_top, ray_bot)
	q.collision_mask = TERRAIN_MASK
	var hit: Dictionary = space.intersect_ray(q)
	if hit.is_empty():
		return {"hit": false, "y": pos.y}
	var hp: Vector3 = hit["position"] as Vector3
	return {"hit": true, "y": hp.y, "normal": hit.get("normal", Vector3.UP) as Vector3}


## Smoothly snaps a stationary or combat-engaged actor onto real terrain/stairs without teleport jitter.
static func snap_to_ground(node: Node3D, world: World3D, delta: float, y_damp: float = 12.0, immediate: bool = false) -> bool:
	if node == null or not is_instance_valid(node) or world == null:
		return false
	var sample: Dictionary = sample_ground(world, node.global_position, 2.5, MAX_DROP_DOWN_M)
	if not bool(sample.get("hit", false)):
		return false
	var target_y: float = float(sample["y"])
	var cur_pos: Vector3 = node.global_position
	if immediate:
		cur_pos.y = target_y
	else:
		cur_pos.y = lerpf(cur_pos.y, target_y, clampf(delta * y_damp, 0.0, 1.0))
	node.global_position = cur_pos
	return true


## Checks whether a horizontal step along `dir_xz` is obstructed by a solid wall or steep cliff.
static func _is_horizontal_blocked(space: PhysicsDirectSpaceState3D, origin: Vector3, dir_xz: Vector3, probe_dist: float) -> bool:
	if space == null or dir_xz.length_squared() < 0.0001:
		return false
	var d_norm: Vector3 = dir_xz.normalized()
	for h_off: float in [PROBE_HEIGHT_LOW_M, PROBE_HEIGHT_HIGH_M]:
		var p_from: Vector3 = origin + Vector3(0.0, h_off, 0.0)
		var p_to: Vector3 = p_from + d_norm * probe_dist
		var q: PhysicsRayQueryParameters3D = PhysicsRayQueryParameters3D.create(p_from, p_to)
		q.collision_mask = TERRAIN_MASK
		var hit: Dictionary = space.intersect_ray(q)
		if not hit.is_empty():
			var nrm: Vector3 = hit.get("normal", Vector3.UP) as Vector3
			# Allow walking up gentle ramps/stairs (`normal.y >= 0.58`), block steep walls/props
			if nrm.y < 0.58:
				return true
	return false


## Advances `node` along `dir_xz` with horizontal obstacle steering + grounded stair/terrain tracking.
## Returns `{ "moved": bool, "blocked": bool, "grounded": bool }`.
static func step_grounded_move(
	node: Node3D,
	world: World3D,
	dir_xz: Vector3,
	speed: float,
	max_step_dist: float,
	delta: float,
	turn_speed: float = 5.5,
	obstacle_radius: float = 0.65,
	y_damp: float = 12.0
) -> Dictionary:
	if node == null or not is_instance_valid(node):
		return {"moved": false, "blocked": true, "grounded": false}
	var flat_dir: Vector3 = Vector3(dir_xz.x, 0.0, dir_xz.z)
	if flat_dir.length_squared() < 0.0001 or max_step_dist <= 0.0 or speed <= 0.0 or delta <= 0.0:
		var g_idle: bool = snap_to_ground(node, world, delta, y_damp, false)
		return {"moved": false, "blocked": false, "grounded": g_idle}

	var base_dir: Vector3 = flat_dir.normalized()
	var step_len: float = minf(speed * delta, max_step_dist)
	var space: PhysicsDirectSpaceState3D = world.direct_space_state if world != null else null
	var probe_dist: float = maxf(obstacle_radius, step_len + 0.35)

	var chosen_dir: Vector3 = base_dir
	var blocked: bool = false
	if space != null and _is_horizontal_blocked(space, node.global_position, base_dir, probe_dist):
		blocked = true
		var steer_angles: Array[float] = [0.65, -0.65, 1.25, -1.25]
		for ang: float in steer_angles:
			var cand: Vector3 = base_dir.rotated(Vector3.UP, ang)
			if not _is_horizontal_blocked(space, node.global_position, cand, probe_dist):
				chosen_dir = cand
				blocked = false
				break

	if blocked:
		var g_blk: bool = snap_to_ground(node, world, delta, y_damp, false)
		return {"moved": false, "blocked": true, "grounded": g_blk}

	var next_pos: Vector3 = node.global_position + chosen_dir * step_len
	var grounded: bool = false
	if world != null:
		var g_sample: Dictionary = sample_ground(world, next_pos, MAX_STEP_UP_M + 0.55, MAX_DROP_DOWN_M)
		if bool(g_sample.get("hit", false)):
			var hit_y: float = float(g_sample["y"])
			var dy: float = hit_y - node.global_position.y
			# Prevent snapping onto overhead ceilings or stepping up sheer ledges > MAX_STEP_UP_M
			if dy > MAX_STEP_UP_M:
				return {"moved": false, "blocked": true, "grounded": true}
			next_pos.y = lerpf(node.global_position.y, hit_y, clampf(delta * y_damp, 0.0, 1.0))
			grounded = true

	node.global_position = next_pos
	var move_yaw: float = atan2(-chosen_dir.x, -chosen_dir.z)
	node.rotation.y = lerp_angle(node.rotation.y, move_yaw, clampf(delta * turn_speed, 0.0, 1.0))
	return {"moved": true, "blocked": false, "grounded": grounded}
