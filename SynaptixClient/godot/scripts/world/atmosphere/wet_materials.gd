extends Node
## Rain on characters, monsters and props. Their imported materials get darker and shinier
## with the ground, and go back to the exact stock values when they dry.
## Walks the scene in small steps, so new monsters are found without a frame spike.

const NODES_PER_FRAME: int = 160
const WRITES_PER_FRAME: int = 48
const RESCAN_SEC: float = 2.0
const WET_ROUGHNESS: float = 0.34
const WET_DARKEN: float = 0.24

var _root: Node = null
var _stack: Array[Node] = []
var _wait: float = 0.0
var _found: Dictionary[int, bool] = {}
var _mats: Array[BaseMaterial3D] = []
## Stock roughness and colour, then the values written last.
var _base_rough: PackedFloat32Array = PackedFloat32Array()
var _base_color: PackedColorArray = PackedColorArray()
var _put_rough: PackedFloat32Array = PackedFloat32Array()
var _put_color: PackedColorArray = PackedColorArray()
var _shown: PackedFloat32Array = PackedFloat32Array()
var _cursor: int = 0

func setup(root: Node) -> void:
	_root = root

func material_count() -> int:
	return _mats.size()

func update(wet: float, delta: float) -> void:
	if _root == null or (wet <= 0.0 and _mats.is_empty()):
		return
	if wet > 0.0:
		_scan(delta)
	var goal: float = snappedf(wet, 0.02)
	var dry: bool = goal <= 0.0
	for i: int in range(mini(WRITES_PER_FRAME, _mats.size())):
		_cursor = (_cursor + 1) % _mats.size()
		if _shown[_cursor] != goal:
			_write(_cursor, goal)
	if dry and _shown.count(0.0) == _shown.size():
		_forget()

## Stock look at once: Classic sky, sealed map or a new map.
func restore() -> void:
	for i: int in range(_mats.size()):
		if _shown[i] != 0.0:
			_write(i, 0.0)
	_forget()

func _forget() -> void:
	_stack.clear()
	_found.clear()
	_mats.clear()
	_base_rough.clear()
	_base_color.clear()
	_put_rough.clear()
	_put_color.clear()
	_shown.clear()
	_cursor = 0
	_wait = 0.0

func _write(i: int, wet: float) -> void:
	var mat: BaseMaterial3D = _mats[i]
	# Someone else changed the material meanwhile: their value is the new base.
	if not is_equal_approx(mat.roughness, _put_rough[i]):
		_base_rough[i] = mat.roughness
	if not mat.albedo_color.is_equal_approx(_put_color[i]):
		_base_color[i] = mat.albedo_color
	var rough: float = _base_rough[i]
	var color: Color = _base_color[i]
	mat.roughness = rough if wet <= 0.0 else lerpf(rough, minf(rough, WET_ROUGHNESS), wet)
	var dark: float = 1.0 - WET_DARKEN * wet
	mat.albedo_color = color if wet <= 0.0 else Color(color.r * dark, color.g * dark, color.b * dark, color.a)
	_put_rough[i] = mat.roughness
	_put_color[i] = mat.albedo_color
	_shown[i] = wet

func _scan(delta: float) -> void:
	if _stack.is_empty():
		_wait -= delta
		if _wait > 0.0:
			return
		_wait = RESCAN_SEC
		_stack.append(_root)
	for n: int in range(NODES_PER_FRAME):
		if _stack.is_empty():
			return
		# Untyped on purpose: a monster may have been freed since the last frame.
		var item: Variant = _stack.pop_back()
		if not is_instance_valid(item):
			continue
		var node: Node = item as Node
		if node is CanvasItem or node is CanvasLayer or node is Viewport:
			continue
		if node is MeshInstance3D:
			_take_mesh(node as MeshInstance3D)
		elif node is MultiMeshInstance3D:
			var batch: MultiMeshInstance3D = node as MultiMeshInstance3D
			if batch.material_override == null and batch.multimesh != null and batch.multimesh.mesh != null:
				for s: int in range(batch.multimesh.mesh.get_surface_count()):
					_take(batch.multimesh.mesh.surface_get_material(s))
		_stack.append_array(node.get_children())

func _take_mesh(mi: MeshInstance3D) -> void:
	if mi.mesh == null:
		return
	for s: int in range(mi.mesh.get_surface_count()):
		_take(mi.get_active_material(s))

func _take(mat: Material) -> void:
	if not mat is BaseMaterial3D or _found.has(mat.get_instance_id()):
		return
	var bm: BaseMaterial3D = mat as BaseMaterial3D
	_found[bm.get_instance_id()] = true
	if bm.shading_mode == BaseMaterial3D.SHADING_MODE_UNSHADED or bm.transparency == BaseMaterial3D.TRANSPARENCY_ALPHA:
		return
	_mats.append(bm)
	_base_rough.append(bm.roughness)
	_base_color.append(bm.albedo_color)
	_put_rough.append(bm.roughness)
	_put_color.append(bm.albedo_color)
	_shown.append(0.0)
