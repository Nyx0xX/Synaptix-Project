extends Node
## Finds roofs with rays from above. Everything below the first surface a ray meets is dry.
## Keeps a 24 x 24 height map around the camera, a few cells per physics tick.

const CELLS: int = 24
const CELL_M: float = 2.0
## Higher than any map. With 140 m the ceiling of a tall hall was missed, and it rained inside.
const RAY_UP: float = 2400.0
const RAY_DOWN: float = 60.0
const TERRAIN_MASK: int = 2
const OPEN: float = -100000.0

## Fewer rays make a slower scan, not a coarser one: 12 finish in 0.8 s, 6 in 1.6 s.
var rays_per_tick: int = 12
## 1 = open sky above the camera, 0 = fully covered.
var exposure: float = 1.0
var texture: ImageTexture = null
## Lowest corner x, z, 1 / grid size in metres, 1 when the grid is valid.
var rect: Vector4 = Vector4.ZERO

var _camera: Camera3D = null
var _active: bool = false
var _heights: PackedFloat32Array = PackedFloat32Array()
var _shown: PackedFloat32Array = PackedFloat32Array()
var _origin: Vector2i = Vector2i.ZERO
var _cursor: int = 0
var _target: float = 1.0
var _image: Image = null
## Flat water surfaces: AABB and surface height. Rain stops at the water, not at the sea bed.
var _water: Array[Vector4] = []
var _water_y: PackedFloat32Array = PackedFloat32Array()
var _near_water: PackedInt32Array = PackedInt32Array()
var _query: PhysicsRayQueryParameters3D = PhysicsRayQueryParameters3D.new()

func setup(camera: Camera3D) -> void:
	_camera = camera
	_heights.resize(CELLS * CELLS)
	_heights.fill(OPEN)
	_shown = _heights.duplicate()
	_image = Image.create_from_data(CELLS, CELLS, false, Image.FORMAT_RF, _shown.to_byte_array())
	texture = ImageTexture.create_from_image(_image)
	_query.collision_mask = TERRAIN_MASK
	set_physics_process(false)

func set_water_zones(zones: Array) -> void:
	_water.clear()
	_water_y.clear()
	_near_water.clear()
	for item: Variant in zones:
		var zone: Dictionary = item as Dictionary
		var box: AABB = zone.get("aabb", AABB()) as AABB
		# Waterfalls and slopes are no level surface, so they never count as cover.
		if box.size.y - float(zone.get("depth", 0.0)) > 1.4:
			continue
		_water.append(Vector4(box.position.x, box.position.z, box.end.x, box.end.z))
		_water_y.append(float(zone.get("surface_y", OPEN)))

func _find_near_water(cam: Vector3) -> void:
	_near_water.clear()
	var reach: float = float(CELLS) * CELL_M
	for i: int in range(_water.size()):
		var w: Vector4 = _water[i]
		if cam.x > w.x - reach and cam.x < w.z + reach and cam.z > w.y - reach and cam.z < w.w + reach:
			_near_water.append(i)

func set_active(enabled: bool) -> void:
	if enabled == _active:
		return
	_active = enabled
	set_physics_process(enabled)
	restart()

## Forget the old map at once.
func restart() -> void:
	_cursor = 0
	rect = Vector4.ZERO
	exposure = 1.0
	_target = 1.0

func _physics_process(delta: float) -> void:
	if _camera == null or not _camera.is_inside_tree():
		return
	var space: PhysicsDirectSpaceState3D = _camera.get_world_3d().direct_space_state
	var cam: Vector3 = _camera.global_position
	_scan_grid(space, cam)
	exposure = move_toward(exposure, _target, delta * 1.6)

func _scan_grid(space: PhysicsDirectSpaceState3D, cam: Vector3) -> void:
	if _cursor == 0:
		_find_near_water(cam)
		_origin = Vector2i(floori(cam.x / CELL_M) - CELLS / 2, floori(cam.z / CELL_M) - CELLS / 2)
	for i: int in range(rays_per_tick):
		var cx: int = _cursor % CELLS
		@warning_ignore("integer_division")
		var cz: int = _cursor / CELLS
		_heights[_cursor] = _height(space, (float(_origin.x + cx) + 0.5) * CELL_M, (float(_origin.y + cz) + 0.5) * CELL_M, cam.y)
		_cursor += 1
		if _cursor >= CELLS * CELLS:
			_cursor = 0
			_publish(cam)
			return

func _publish(cam: Vector3) -> void:
	_shown = _heights.duplicate()
	_image.set_data(CELLS, CELLS, false, Image.FORMAT_RF, _shown.to_byte_array())
	texture.update(_image)
	rect = Vector4(float(_origin.x) * CELL_M, float(_origin.y) * CELL_M, 1.0 / (float(CELLS) * CELL_M), 1.0)
	# Average over the cells around the camera, so doorways fade instead of switching.
	var open: float = 0.0
	var mx: int = floori(cam.x / CELL_M) - _origin.x
	var mz: int = floori(cam.z / CELL_M) - _origin.y
	for dz: int in range(-1, 2):
		for dx: int in range(-1, 2):
			var at: int = clampi(mz + dz, 0, CELLS - 1) * CELLS + clampi(mx + dx, 0, CELLS - 1)
			open += 1.0 if _shown[at] < cam.y else 0.0
	_target = smoothstep(0.1, 0.9, open / 9.0)

func _height(space: PhysicsDirectSpaceState3D, x: float, z: float, y: float) -> float:
	_query.from = Vector3(x, y + RAY_UP, z)
	_query.to = Vector3(x, y - RAY_DOWN, z)
	var hit: Dictionary = space.intersect_ray(_query)
	var top: float = OPEN if hit.is_empty() else (hit["position"] as Vector3).y
	for i: int in _near_water:
		var w: Vector4 = _water[i]
		if x >= w.x and x <= w.z and z >= w.y and z <= w.w:
			top = maxf(top, _water_y[i])
	return top
