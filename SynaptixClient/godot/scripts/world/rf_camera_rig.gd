extends Node3D
## RF Online third-person orbital camera rig (Zero-Jitter Lateral A/D + Anti-Self-Hit + AAA Traversal Feel):
## - Explicitly disables `physics_interpolation_mode` on `RfCameraRig` and `Camera3D` (`top_level = true`)
##   so updating in `_process(delta)` from `target_node.get_global_transform_interpolated().origin`
##   never suffers 60 Hz double-interpolation stutter during lateral `A`/`D` strafing.
## - Locks horizontal `XZ` 1:1 to the interpolated player origin (smoothing ONLY vertical `Y`), eliminating
##   lateral spring phase lag, while absorbing rapid stair risers via higher vertical damping (`20.0`).
## - Supports `KeyMap_NKM.dat` `Q`/`E` continuous yaw orbit, `KeyMap.dat` `PgUp`/`PgDn` zoom,
##   `Ctrl+K` `SKY_CAMERA_MODE`, trauma-squared landing micro-shake, and speed/freefall dynamic FOV boost.

@export var target_path: NodePath
@export var eye_height: float = 1.65
@export var base_fov: float = 55.0
@export var min_distance: float = 2.5
@export var max_distance: float = 28.0
## Development builds zoom out this far. As everywhere, rock, ground and roofs stop the camera.
@export var debug_max_distance: float = 1200.0
@export var min_collision_distance: float = 0.95
@export var orbit_sensitivity: float = 0.0045
@export var key_yaw_speed: float = 2.05
@export var zoom_step: float = 1.35
@export var vertical_follow_damping: float = 20.0

var yaw_rad: float = 0.0
var pitch_rad: float = deg_to_rad(-24.0)
var target_distance: float = 9.5
var sky_camera_mode: bool = false

var _current_distance: float = 9.5
var _occluded_distance: float = 9.5
var _smoothed_anchor_y: float = 0.0
var _anchor_initialized: bool = false
var _rmb_orbiting: bool = false
var _trauma: float = 0.0
var _shake_time: float = 0.0
var _target_fov_offset: float = 0.0
var _current_fov_offset: float = 0.0

var _camera: Camera3D = null
var _cam_sphere: SphereShape3D = null
var _base_far: float = 0.0
var _set_far: float = -1.0
var _shape_query: PhysicsShapeQueryParameters3D = null

func _ready() -> void:
	physics_interpolation_mode = Node.PHYSICS_INTERPOLATION_MODE_OFF
	_current_distance = target_distance
	_occluded_distance = target_distance
	_cam_sphere = SphereShape3D.new()
	_cam_sphere.radius = 0.24

	_shape_query = PhysicsShapeQueryParameters3D.new()
	_shape_query.shape = _cam_sphere
	_shape_query.collision_mask = 2
	_shape_query.collide_with_areas = false
	_shape_query.collide_with_bodies = true

	_camera = get_node_or_null("Camera3D") as Camera3D
	if _camera == null:
		_camera = Camera3D.new()
		_camera.name = "Camera3D"
		_camera.fov = base_fov
		_camera.near = 0.15
		_camera.far = 2500.0
		add_child(_camera)
	_camera.physics_interpolation_mode = Node.PHYSICS_INTERPOLATION_MODE_OFF
	_camera.top_level = true

func _zoom_limit() -> float:
	return maxf(max_distance, debug_max_distance) if OS.is_debug_build() else max_distance

## One notch of the wheel. Far out the steps grow, so the whole range takes few turns.
func _zoom(notches: float) -> void:
	# When something is in the way, a turn of the wheel counts from where the camera is, not from where it would like to be.
	if notches < 0.0 and target_distance > _occluded_distance + zoom_step:
		target_distance = maxf(_occluded_distance, min_distance)
	elif notches > 0.0 and target_distance > max_distance and target_distance > _occluded_distance * 1.5 + 5.0:
		return
	var step: float = maxf(zoom_step, target_distance * 0.12) if target_distance > max_distance else zoom_step
	target_distance = clampf(target_distance + step * notches, min_distance, _zoom_limit())

func get_camera() -> Camera3D:
	return _camera

func get_planar_forward() -> Vector3:
	return Vector3(-sin(yaw_rad), 0.0, -cos(yaw_rad)).normalized()

func get_planar_right() -> Vector3:
	return Vector3(cos(yaw_rad), 0.0, -sin(yaw_rad)).normalized()

func add_camera_trauma(amount: float) -> void:
	_trauma = clampf(_trauma + amount, 0.0, 1.0)

func set_dynamic_fov_offset(offset_deg: float) -> void:
	_target_fov_offset = clampf(offset_deg, -6.0, 14.0)

func toggle_sky_camera_mode() -> bool:
	sky_camera_mode = not sky_camera_mode
	if sky_camera_mode:
		pitch_rad = deg_to_rad(-54.0)
		target_distance = clampf(21.0, min_distance, max_distance)
	else:
		pitch_rad = deg_to_rad(-24.0)
		target_distance = clampf(9.5, min_distance, max_distance)
	return sky_camera_mode

func _unhandled_input(event: InputEvent) -> void:
	if event is InputEventMouseButton:
		var mb := event as InputEventMouseButton
		if mb.button_index == MOUSE_BUTTON_RIGHT:
			_rmb_orbiting = mb.pressed
			Input.mouse_mode = Input.MOUSE_MODE_CAPTURED if _rmb_orbiting else Input.MOUSE_MODE_VISIBLE
		elif mb.pressed and mb.button_index == MOUSE_BUTTON_WHEEL_UP:
			_zoom(-1.0)
		elif mb.pressed and mb.button_index == MOUSE_BUTTON_WHEEL_DOWN:
			_zoom(1.0)
	elif event is InputEventMouseMotion and _rmb_orbiting:
		var mm := event as InputEventMouseMotion
		yaw_rad = wrapf(yaw_rad - mm.relative.x * orbit_sensitivity, -PI, PI)
		pitch_rad = clampf(pitch_rad - mm.relative.y * orbit_sensitivity, deg_to_rad(-75.0), deg_to_rad(-5.0))
	elif event is InputEventKey:
		var ke := event as InputEventKey
		if ke.pressed and not ke.echo:
			var focus_owner := get_viewport().gui_get_focus_owner()
			var typing := (focus_owner is LineEdit) or (focus_owner is TextEdit)
			if KeybindManager.matches_action(ke, "ZOOM_IN", typing):
				_zoom(-1.5)
				get_viewport().set_input_as_handled()
			elif KeybindManager.matches_action(ke, "ZOOM_OUT", typing):
				_zoom(1.5)
				get_viewport().set_input_as_handled()

func _process(delta: float) -> void:
	var focus_owner := get_viewport().gui_get_focus_owner()
	var typing := (focus_owner is LineEdit) or (focus_owner is TextEdit)
	var key_yaw: float = KeybindManager.get_camera_yaw_input(typing)
	if absf(key_yaw) > 0.001:
		yaw_rad = wrapf(yaw_rad + key_yaw * key_yaw_speed * delta, -PI, PI)

	var target_node := get_node_or_null(target_path) as Node3D
	var anchor := global_position
	if target_node != null:
		var target_origin: Vector3 = target_node.get_global_transform_interpolated().origin
		var desired_y: float = target_origin.y + eye_height
		var desired_pos := Vector3(target_origin.x, desired_y, target_origin.z)
		if (not _anchor_initialized) or anchor.distance_to(desired_pos) > 12.0:
			_smoothed_anchor_y = desired_y
			_anchor_initialized = true
		else:
			_smoothed_anchor_y = lerpf(_smoothed_anchor_y, desired_y, 1.0 - exp(-vertical_follow_damping * delta))
		anchor = Vector3(target_origin.x, _smoothed_anchor_y, target_origin.z)
		global_position = anchor

	_current_distance = lerpf(_current_distance, target_distance, 1.0 - exp(-16.0 * delta))
	var rot_basis := Basis.from_euler(Vector3(pitch_rad, yaw_rad, 0.0))
	var safe_dist: float = _current_distance

	var space := get_world_3d().direct_space_state
	if space != null and _shape_query != null:
		_shape_query.exclude = _not_in_the_way(target_node)
		safe_dist = _clear_distance(space, anchor, rot_basis.z, _current_distance)

	if safe_dist < _occluded_distance:
		# Never more than a step behind an obstacle, also when the camera comes in from far away.
		_occluded_distance = minf(lerpf(_occluded_distance, safe_dist, 1.0 - exp(-30.0 * delta)), safe_dist + 1.0)
	else:
		_occluded_distance = lerpf(_occluded_distance, safe_dist, 1.0 - exp(-10.0 * delta))
	_occluded_distance = clampf(_occluded_distance, min_collision_distance, _current_distance)

	# Decaying rotational landing/impact shake (zero horizontal anchor jitter!)
	var final_basis := rot_basis
	if _trauma > 0.001:
		_shake_time += delta * 34.0
		var shake_mag: float = _trauma * _trauma
		var pitch_j: float = sin(_shake_time * 1.7) * 0.026 * shake_mag
		var roll_j: float = cos(_shake_time * 2.3) * 0.018 * shake_mag
		final_basis = rot_basis * Basis.from_euler(Vector3(pitch_j, 0.0, roll_j))
		_trauma = maxf(0.0, _trauma - delta * 2.4)

	_current_fov_offset = lerpf(_current_fov_offset, _target_fov_offset, 1.0 - exp(-9.0 * delta))
	var desired_cam_pos: Vector3 = anchor + rot_basis.z * _occluded_distance
	if _camera != null:
		_camera.fov = clampf(base_fov + _current_fov_offset, 42.0, 78.0)
		_camera.global_transform = Transform3D(final_basis, desired_cam_pos)
		_reach_far()

## The player, and the invisible walls: they hold players, not the view.
func _not_in_the_way(target_node: Node3D) -> Array[RID]:
	var out: Array[RID] = []
	if target_node is CollisionObject3D:
		out.append((target_node as CollisionObject3D).get_rid())
	for node: Node in get_tree().get_nodes_in_group(&"rf_leaf_walls"):
		out.append((node as CollisionObject3D).get_rid())
	return out

## How far back the camera can go before something solid. Far from the player the visible rock stands up to 2.5 m
## in front of its collision (build/cliffs.py), so the camera keeps more room there.
func _clear_distance(space: PhysicsDirectSpaceState3D, anchor: Vector3, back: Vector3, want: float) -> float:
	var from: float = 0.0
	for part: Vector2 in [Vector2(28.5, 0.24), Vector2(60.0, 1.2), Vector2(INF, 2.8)]:
		var to: float = minf(want, part.x)
		_cam_sphere.radius = part.y
		_shape_query.transform = Transform3D(Basis.IDENTITY, anchor + back * from)
		_shape_query.motion = back * (to - from)
		if from > 0.0 and not space.intersect_shape(_shape_query, 1).is_empty():
			return from
		var cast_res: PackedFloat32Array = space.cast_motion(_shape_query)
		if cast_res.size() >= 2 and float(cast_res[0]) < 1.0:
			return maxf(min_collision_distance, from + (to - from) * float(cast_res[0]) - 0.12)
		if want <= part.x:
			return want
		from = part.x
	return want

## Low graphics levels draw 500 m. Zoomed out further than that, the player would vanish.
func _reach_far() -> void:
	if not is_equal_approx(_camera.far, _set_far):
		_base_far = _camera.far
	_set_far = maxf(_base_far, _occluded_distance + 1500.0) if _occluded_distance > max_distance + 0.5 else _base_far
	if not is_equal_approx(_camera.far, _set_far):
		_camera.far = _set_far
