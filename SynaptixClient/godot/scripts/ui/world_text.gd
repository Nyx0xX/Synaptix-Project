extends CanvasLayer
## Every `Label3D` of the game world (names, portals, damage numbers) is drawn here as flat text, one font pixel
## on one screen pixel. In 3D the same text shrinks to a few pixels and is smeared by the anti-aliasing and the
## render scale. The 3D label stays the source: its text, colour, place, visibility and view range are followed.
## This file is the one shared look of world text; nothing has to change where the labels are made.
##
## Name plates of actors are composed here: T7-4 puts `rf_actor` (kind, role, name, level, aggro, party, enemy, gm)
## on the label; colour and mark come from `name_style.gd`. Without it a "[LV n] name" text is read as a monster.

const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")
const Style: GDScript = preload("res://scripts/ui/name_style.gd")
const OUTLINE: int = 5
const HOVER_EVERY: float = 0.05
const HOVER_RAY: float = 200.0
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
## Serial of the actor under the mouse, 0 for none.
var _hovered: int = 0
var _hover_at: float = 0.0
## Rectangles of the open windows in this frame.
var _covered: Array[Rect2] = []

func _ready() -> void:
	layer = -1 # Over the world, under the HUD and every window.
	add_to_group(&"world_text")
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
	if _clock - _hover_at >= HOVER_EVERY:
		_hover_at = _clock
		_look_under_mouse()
	_canvas.queue_redraw()

## The actor under the mouse gets a brighter name and the pointing hand. Windows in front take the mouse.
func _look_under_mouse() -> void:
	var serial: int = 0
	var view: Viewport = get_viewport()
	var cam: Camera3D = view.get_camera_3d()
	if cam != null and view.gui_get_hovered_control() == null and Input.mouse_mode == Input.MOUSE_MODE_VISIBLE:
		var mouse: Vector2 = view.get_mouse_position()
		var from: Vector3 = cam.project_ray_origin(mouse)
		var query: PhysicsRayQueryParameters3D = PhysicsRayQueryParameters3D.create(from, from + cam.project_ray_normal(mouse) * HOVER_RAY, 4)
		query.collide_with_areas = true
		query.collide_with_bodies = false
		var hit: Dictionary = cam.get_world_3d().direct_space_state.intersect_ray(query)
		if not hit.is_empty():
			serial = int((hit["collider"] as Node).get_meta("target_serial", 0))
	if serial != _hovered:
		_hovered = serial
		Input.set_default_cursor_shape(Input.CURSOR_ARROW if serial == 0 else Input.CURSOR_POINTING_HAND)

## The other player the pointer is on, as `{serial, name}`, for the player menu; `{}` when it is something else.
func player_under_mouse() -> Dictionary:
	if _hovered == 0:
		return {}
	for label: Label3D in _labels:
		if is_instance_valid(label) and label.name == &"Nameplate3D" and _serial_of(label) == _hovered:
			var actor: Dictionary = label.get_meta("rf_actor", {})
			if str(actor.get("kind", "")) == "player":
				return {"serial": _hovered, "name": str(actor.get("name", ""))}
	return {}

## The serial of the actor a label belongs to: the click area next to the label carries it.
func _serial_of(label: Label3D) -> int:
	var owner_node: Node = label.get_parent()
	if owner_node == null:
		return 0
	for child: Node in owner_node.get_children():
		if child is Area3D and child.has_meta("target_serial"):
			return int(child.get_meta("target_serial"))
	return 0

## Pieces of one name plate as `[text, colour]`, and the mark. Empty when the label is no actor's name.
func _actor_line(label: Label3D) -> Dictionary:
	if label.name != &"Nameplate3D":
		return {}
	var actor: Dictionary = label.get_meta("rf_actor", {})
	if actor.is_empty():
		var text: String = label.text
		if not text.begins_with("[LV "):
			return {}
		actor = {"kind": "monster", "level": text.substr(4).to_int(), "name": text.substr(text.find("] ") + 2)}
	if str(actor.get("kind", "")) == "player" and not actor.has("party"):
		var serial: int = _serial_of(label)
		actor = actor.merged({"party": ClientSession.party_members.any(func(m: Dictionary) -> bool: return int(m.get("serial", 0)) == serial)})
	var kind: String = Style.kind_of(actor)
	if kind.is_empty():
		return {}
	var parts: Array = []
	var shown: String = str(actor.get("name", ""))
	if kind == "npc":
		# Over the head only what the NPC does; the own name is in the target block.
		shown = str(actor.get("role", "")) if not str(actor.get("role", "")).is_empty() else shown
	var level: int = int(actor.get("level", 0))
	if (kind == "neutral" or kind == "aggro") and level > 0:
		parts.append(["Lv %d  " % level, Style.level_colour(level, ClientSession.local_level)])
	parts.append([shown, Style.colour(kind)])
	return {"parts": parts, "mark": str(Style.MARKS.get(kind, ""))}

func _paint() -> void:
	var cam: Camera3D = get_viewport().get_camera_3d()
	if cam == null:
		return
	var alive: Array[Label3D] = []
	var screen: Rect2 = _canvas.get_viewport_rect().grow(120.0)
	_covered.clear()
	for node: Node in get_tree().get_nodes_in_group(&"rf_window"):
		var window: Control = node as Control
		if window.is_visible_in_tree():
			_covered.append(window.get_global_transform_with_canvas() * Rect2(Vector2.ZERO, window.size))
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
		# Windows are glass: a name behind one would shine through it.
		if not _covered.is_empty() and _under_window(point, label):
			continue
		_write(point, label)
	_labels = alive

func _under_window(point: Vector2, label: Label3D) -> bool:
	var px: float = clampf(label.font_size * SIZE_SHARE * label.scale.y, SIZE_MIN, SIZE_MAX)
	var half: float = label.text.length() * px * 0.3
	var text_box: Rect2 = Rect2(point.x - half, point.y - px, half * 2.0, px * 2.0)
	return _covered.any(func(r: Rect2) -> bool: return r.intersects(text_box))

func _write(point: Vector2, label: Label3D) -> void:
	var px: int = clampi(roundi(label.font_size * SIZE_SHARE * label.scale.y), SIZE_MIN, SIZE_MAX)
	var edge: Color = label.outline_modulate
	edge.a *= label.modulate.a
	var actor: Dictionary = _actor_line(label)
	if not actor.is_empty():
		_write_actor(point, label, actor, px, edge)
		return
	var lines: PackedStringArray = label.text.split("\n")
	var step: float = px + 3.0
	var y: float = point.y - step * (lines.size() - 1) * 0.5 + floorf(px * 0.35)
	for line: String in lines:
		var wide: float = _font.get_string_size(line, HORIZONTAL_ALIGNMENT_LEFT, -1.0, px).x
		var from: Vector2 = Vector2(roundf(point.x - wide * 0.5), roundf(y))
		_canvas.draw_string_outline(_font, from, line, HORIZONTAL_ALIGNMENT_LEFT, -1.0, px, OUTLINE, edge)
		_canvas.draw_string(_font, from, line, HORIZONTAL_ALIGNMENT_LEFT, -1.0, px, label.modulate)
		y += step

func _write_actor(point: Vector2, label: Label3D, actor: Dictionary, px: int, edge: Color) -> void:
	var serial: int = _serial_of(label)
	var over: bool = serial != 0 and serial == _hovered
	var parts: Array = actor["parts"]
	var mark: String = actor["mark"]
	var room: float = px * 1.1 if not mark.is_empty() else 0.0
	var wide: float = room
	for part: Array in parts:
		wide += _font.get_string_size(part[0], HORIZONTAL_ALIGNMENT_LEFT, -1.0, px).x
	var x: float = roundf(point.x - wide * 0.5)
	var y: float = roundf(point.y + floorf(px * 0.35))
	var name_colour: Color = parts[-1][1]
	if not mark.is_empty():
		Style.draw_mark(_canvas, mark, Vector2(x + px * 0.4, y - px * 0.35), px * 0.8, Color(name_colour, label.modulate.a))
		x += room
	for part: Array in parts:
		var tint: Color = part[1]
		if over:
			# Same colour, brighter, with a thin light rim around the dark outline.
			tint = tint.lightened(0.35)
			_canvas.draw_string_outline(_font, Vector2(x, y), part[0], HORIZONTAL_ALIGNMENT_LEFT, -1.0, px, OUTLINE + 3, Color(1.0, 1.0, 1.0, 0.85 * label.modulate.a))
		tint.a = label.modulate.a
		_canvas.draw_string_outline(_font, Vector2(x, y), part[0], HORIZONTAL_ALIGNMENT_LEFT, -1.0, px, OUTLINE, edge)
		_canvas.draw_string(_font, Vector2(x, y), part[0], HORIZONTAL_ALIGNMENT_LEFT, -1.0, px, tint)
		x += _font.get_string_size(part[0], HORIZONTAL_ALIGNMENT_LEFT, -1.0, px).x
	if serial != 0 and serial == int(ClientSession.active_target.get("serial", 0)):
		Style.draw_mark(_canvas, "chevron", Vector2(point.x, y - px - 7.0), px * 0.9, Color(1.0, 0.86, 0.35, label.modulate.a))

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
