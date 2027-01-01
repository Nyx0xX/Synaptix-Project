extends RefCounted
## The large map (M): the native picture of the current map, its place names, the ways out and the own place
## and direction. Data: `assets/generated/maps_native/` (`build_maps.py`, `calibrate.py` of the UI drop).

const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")
const DATA: String = "res://assets/generated/maps_native/"
const MAPS: String = "res://assets/generated/maps/"

var panel: PanelContainer = null
var view: Control = null
## Where the pictures are; a test points it elsewhere.
var data_dir: String = DATA
var _title: Label = null
var _where: Label = null
var _index: Dictionary = {}
var _map: String = ""
var _entry: Dictionary = {}
var _art: Texture2D = null
var _ways: Array = []
var _bounds: Rect2 = Rect2()
var _clock: float = 0.0

func build(parent_root: Control) -> void:
	var win: Dictionary = Kit.window(parent_root, "MapPanel", "radar", "Map", 620.0)
	panel = win["panel"]
	panel.visible = false
	var body: VBoxContainer = win["body"]
	var head: HBoxContainer = Kit.row(body, 8)
	_title = Kit.label(head, "", &"RfName")
	Kit.wide(_title)
	_where = Kit.label(head, "", &"RfNum")
	view = Control.new()
	view.name = "MapView"
	view.clip_contents = true
	view.draw.connect(_paint)
	body.add_child(view)
	panel.visibility_changed.connect(func() -> void:
		if panel.visible:
			open()
	)

## Sizes the picture to the screen and reads the map that is loaded now.
func open() -> void:
	var room: Vector2 = (panel.get_parent() as Control).size
	var side: float = floorf(minf(room.y - 150.0, room.x - 80.0))
	view.custom_minimum_size = Vector2(side, side)
	refresh_map()
	panel.reset_size()
	panel.position = ((room - panel.size) * 0.5).round()

func refresh_map() -> void:
	if _index.is_empty():
		var file: FileAccess = FileAccess.open(data_dir + "index.json", FileAccess.READ)
		if file != null:
			_index = JSON.parse_string(file.get_as_text())
	var map: String = str(ClientSession.active_map_name)
	if map != _map:
		_map = map
		_load(map)
	_title.text = str(MapCatalog.get_display_name(map))
	view.queue_redraw()

func _load(map: String) -> void:
	var key: String = map.to_lower()
	_entry = _index.get(key, {})
	_art = null
	_ways = []
	_bounds = Rect2()
	if not _entry.is_empty():
		var image: Image = load(data_dir + key + ".res") as Image
		_art = ImageTexture.create_from_image(image) if image != null else null
	var env: Dictionary = {}
	for name_try: String in [map, key]:
		var file: FileAccess = FileAccess.open(MAPS + name_try + "_environment.json", FileAccess.READ)
		if file != null:
			env = JSON.parse_string(file.get_as_text())
			break
	var seen: Dictionary = {}
	for way: Dictionary in env.get("portals", []):
		var at: Array = way.get("pos_godot", [])
		if at.size() == 3:
			var place: Vector2 = Vector2(float(at[0]), float(at[2]))
			if not seen.has(place.round()):
				seen[place.round()] = true
				_ways.append([place, str(way.get("target_map", ""))])
	var b: Dictionary = env.get("collision", {}).get("bounds_m", {})
	if not b.is_empty():
		_bounds = Rect2(float(b["min_x"]), float(b["min_z"]), float(b["max_x"]) - float(b["min_x"]), float(b["max_z"]) - float(b["min_z"]))

## World (x, z) to the picture. Without a picture: the map's bounds as a square.
func to_view(at: Vector2) -> Vector2:
	var side: float = view.size.x
	if _art != null:
		var k: float = float(_entry["k"])
		return (_turned(at) * k + Vector2(float(_entry["ox"]), float(_entry["oy"]))) * side / float(_entry["size"][0])
	var span: float = maxf(maxf(_bounds.size.x, _bounds.size.y), 1.0)
	return ((at - _bounds.get_center()) / span * 0.9 + Vector2(0.5, 0.5)) * side

## A few pictures are drawn a quarter turn off the world.
func _turned(v: Vector2) -> Vector2:
	return Vector2(v.y, -v.x) if int(_entry.get("turn", 0)) == 1 else v

## True when the own place can be drawn where it really is.
func is_placed() -> bool:
	return _art == null or float(_entry.get("k", 0.0)) > 0.0

func tick(delta: float) -> void:
	if panel == null or not panel.visible:
		return
	_clock += delta
	if _clock >= 0.1:
		_clock = 0.0
		refresh_map()
		var at: Vector3 = ClientSession.local_godot_pos
		_where.text = "X %d   Y %d" % [roundi(at.x), roundi(at.z)]

func _paint() -> void:
	var side: float = view.size.x
	var font: Font = view.get_theme_default_font()
	var px: int = clampi(roundi(side / 60.0), 12, 20)
	view.draw_rect(Rect2(Vector2.ZERO, view.size), Color(0.04, 0.06, 0.1, 0.92))
	if _art != null:
		view.draw_texture_rect(_art, Rect2(Vector2.ZERO, view.size), false)
	else:
		for i: int in range(1, 8):
			var line: float = roundf(side * i / 8.0)
			view.draw_line(Vector2(line, 0), Vector2(line, side), Color(1, 1, 1, 0.08))
			view.draw_line(Vector2(0, line), Vector2(side, line), Color(1, 1, 1, 0.08))
		_text(font, Vector2(side * 0.5, px * 2.0), "No map picture for this area", px, Color("#c9d2e4"))
	if not is_placed():
		_text(font, Vector2(side * 0.5, side - px * 2.0), "Own position is not available on this picture", px, Color("#ffd27a"))
	else:
		for way: Array in _ways:
			var at: Vector2 = to_view(way[0])
			var r: float = px * 0.55
			view.draw_circle(at, r + 2.0, Color(0.02, 0.03, 0.06, 0.9))
			view.draw_circle(at, r, Color("#ffd54a"))
			view.draw_circle(at, r * 0.4, Color(0.02, 0.03, 0.06, 0.9))
		_paint_self(px)
	# Place names come with the picture and are at picture pixels.
	if _art != null:
		var scale: float = side / float(_entry["size"][0])
		for place: Array in _entry.get("places", []):
			_text(font, Vector2(float(place[1]), float(place[2])) * scale, str(place[0]), px, Color.WHITE)

func _paint_self(px: int) -> void:
	var here: Vector3 = ClientSession.local_godot_pos
	var at: Vector2 = to_view(Vector2(here.x, here.z))
	var cam: Camera3D = view.get_viewport().get_camera_3d()
	var way: Vector2 = Vector2.UP
	if cam != null:
		var ahead: Vector3 = -cam.global_basis.z
		way = _turned(Vector2(ahead.x, ahead.z)).normalized()
	var across: Vector2 = way.orthogonal()
	var r: float = px * 0.95
	var arrow: PackedVector2Array = PackedVector2Array([at + way * r, at - way * r * 0.75 + across * r * 0.7, at - way * r * 0.3, at - way * r * 0.75 - across * r * 0.7])
	var edge: PackedVector2Array = arrow.duplicate()
	edge.append(arrow[0])
	view.draw_colored_polygon(arrow, Color("#ff4b3e"))
	view.draw_polyline(edge, Color.WHITE, 2.0, true)

func _text(font: Font, at: Vector2, text: String, px: int, tint: Color) -> void:
	var wide: float = font.get_string_size(text, HORIZONTAL_ALIGNMENT_LEFT, -1.0, px).x
	var from: Vector2 = Vector2(clampf(roundf(at.x - wide * 0.5), 2.0, maxf(2.0, view.size.x - wide - 2.0)), roundf(at.y + px * 0.35))
	view.draw_string_outline(font, from, text, HORIZONTAL_ALIGNMENT_LEFT, -1.0, px, 5, Color(0.02, 0.03, 0.06, 0.95))
	view.draw_string(font, from, text, HORIZONTAL_ALIGNMENT_LEFT, -1.0, px, tint)
