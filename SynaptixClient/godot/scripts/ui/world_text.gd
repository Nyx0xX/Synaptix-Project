extends CanvasLayer
## Every `Label3D` of the game world (names, portals, damage numbers) is drawn here as flat text, one font pixel
## on one screen pixel. In 3D the same text shrinks to a few pixels and is smeared by the anti-aliasing and the
## render scale. The 3D label stays the source: its text, colour, place, visibility and view range are followed.
## This file is the one shared look of world text; nothing has to change where the labels are made.

const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")
const OUTLINE: int = 5
## Screen size from the 3D `font_size`: 22 gives 15 px, a damage number of 34 gives 21 px.
const SIZE_SHARE: float = 0.62
const SIZE_MIN: int = 14
const SIZE_MAX: int = 30
## Seconds between two "is a wall in front of it" looks of one label.
const WALL_EVERY: float = 0.2

var _canvas: Control = null
var _font: Font = null
var _labels: Array[Label3D] = []
var _layers: Dictionary = {}
var _walled: Dictionary = {}
var _clock: float = 0.0

func _ready() -> void:
	layer = -1 # Over the world, under the HUD and every window.
	process_priority = 1000 # After everything that moves a label or the camera.
	_font = Kit._weight(Kit.SANS, 600)
	_canvas = Control.new()
	_canvas.mouse_filter = Control.MOUSE_FILTER_IGNORE
	_canvas.set_anchors_preset(Control.PRESET_FULL_RECT)
	_canvas.draw.connect(_paint)
	add_child(_canvas)
	get_tree().node_added.connect(_take)
	for n: Node in get_tree().root.find_children("*", "Label3D", true, false):
		_take(n)

func _exit_tree() -> void:
	get_tree().node_added.disconnect(_take)
	for label: Label3D in _labels:
		if is_instance_valid(label):
			label.layers = int(_layers.get(label.get_instance_id(), 1))

func _take(node: Node) -> void:
	# Only labels of the game world: previews draw in their own small viewport.
	if node is Label3D and node.get_viewport() == get_viewport():
		var label: Label3D = node as Label3D
		if not _labels.has(label):
			_labels.append(label)
			_layers[label.get_instance_id()] = label.layers
			label.layers = 0

func _process(delta: float) -> void:
	_clock += delta
	_canvas.queue_redraw()

func _paint() -> void:
	var cam: Camera3D = get_viewport().get_camera_3d()
	if cam == null:
		return
	var alive: Array[Label3D] = []
	var screen: Rect2 = _canvas.get_viewport_rect().grow(120.0)
	for label: Label3D in _labels:
		if not is_instance_valid(label):
			continue
		alive.append(label)
		if label.text.is_empty() or not label.is_inside_tree() or not label.is_visible_in_tree():
			continue
		var at: Vector3 = label.global_position
		var far: float = cam.global_position.distance_to(at)
		if cam.is_position_behind(at) or (label.visibility_range_end > 0.0 and far > label.visibility_range_end):
			continue
		var point: Vector2 = cam.unproject_position(at).round()
		if not screen.has_point(point) or label.modulate.a < 0.02 or (not label.no_depth_test and _behind_wall(cam, label, at)):
			continue
		_write(point, label)
	_labels = alive

func _write(point: Vector2, label: Label3D) -> void:
	var px: int = clampi(roundi(label.font_size * SIZE_SHARE * label.scale.y), SIZE_MIN, SIZE_MAX)
	var edge: Color = label.outline_modulate
	edge.a *= label.modulate.a
	var lines: PackedStringArray = label.text.split("\n")
	var step: float = px + 3.0
	var y: float = point.y - step * (lines.size() - 1) * 0.5 + floorf(px * 0.35)
	for line: String in lines:
		var wide: float = _font.get_string_size(line, HORIZONTAL_ALIGNMENT_LEFT, -1.0, px).x
		var from: Vector2 = Vector2(roundf(point.x - wide * 0.5), roundf(y))
		_canvas.draw_string_outline(_font, from, line, HORIZONTAL_ALIGNMENT_LEFT, -1.0, px, OUTLINE, edge)
		_canvas.draw_string(_font, from, line, HORIZONTAL_ALIGNMENT_LEFT, -1.0, px, label.modulate)
		y += step

## The 3D label was hidden by walls through the depth test. A ray a few times a second keeps that.
func _behind_wall(cam: Camera3D, label: Label3D, at: Vector3) -> bool:
	var id: int = label.get_instance_id()
	var last: Array = _walled.get(id, [-WALL_EVERY, false])
	if _clock - float(last[0]) < WALL_EVERY:
		return bool(last[1])
	var world: World3D = cam.get_world_3d()
	var query: PhysicsRayQueryParameters3D = PhysicsRayQueryParameters3D.create(cam.global_position, at)
	var hit: Dictionary = world.direct_space_state.intersect_ray(query)
	var hidden: bool = false
	if not hit.is_empty():
		var body: Node = hit["collider"] as Node
		# Its own body and characters do not count, only the scenery.
		hidden = not (body is CharacterBody3D) and (hit["position"] as Vector3).distance_to(at) > 1.5
	_walled[id] = [_clock, hidden]
	return hidden
