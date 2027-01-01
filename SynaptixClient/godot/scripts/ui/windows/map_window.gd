extends RefCounted
## The large map (M): the native picture of the current map, its place names, the ways out and the own place
## and direction. Data: `assets/generated/maps_native/` (`build_maps.py`, `calibrate.py` of the UI drop).

const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")
const Marks: GDScript = preload("res://scripts/ui/map_marks.gd")
const DATA: String = "res://assets/generated/maps_native/"
const MAPS: String = "res://assets/generated/maps/"

var panel: PanelContainer = null
var view: Control = null
## The same snapshot the radar draws; only actors the client really holds.
var actors: Array = []
var _legend: HFlowContainer = null
## Edge of the square the whole window content fits in: half of what the screen holds.
var _box: float = 0.0
var _fold: Button = null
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
	var win: Dictionary = Kit.window(parent_root, "MapPanel", "radar", "Map", 0.0)
	panel = win["panel"]
	panel.visible = false
	var body: VBoxContainer = win["body"]
	var head: HBoxContainer = Kit.row(body, 8)
	_title = Kit.label(head, "", &"RfName")
	Kit.wide(_title)
	_where = Kit.label(head, "", &"RfNum")
	_fold = Kit.icon_button(head, "minus", "", func() -> void:
		_legend.visible = not _legend.visible
		Kit.set_pref("map_legend", _legend.visible)
		_show_fold()
		_fit()
		_fit.call_deferred()
	, Vector2(22.0, 22.0), 12)
	view = Control.new()
	view.name = "MapView"
	view.clip_contents = true
	view.draw.connect(_paint)
	view.texture_filter = CanvasItem.TEXTURE_FILTER_LINEAR_WITH_MIPMAPS
	view.size_flags_horizontal = Control.SIZE_SHRINK_CENTER
	body.add_child(view)
	_build_legend(body)
	panel.visibility_changed.connect(func() -> void:
		if panel.visible:
			open()
	)

## Sizes the picture to the screen and reads the map that is loaded now.
func open() -> void:
	var room: Vector2 = (panel.get_parent() as Control).size
	# Half of the largest square the screen holds.
	var side: float = floorf(minf(room.y - 150.0, room.x - 80.0) * 0.5)
	_box = side
	_legend.custom_minimum_size.x = side
	view.custom_minimum_size = Vector2(side, side)
	refresh_map()
	# The legend knows how many rows it needs only after it was laid out.
	_fit.call_deferred()

## The window keeps its size: the legend takes its height from the picture and gives it back when folded.
func _fit() -> void:
	var rows: float = _legend.get_combined_minimum_size().y + 10.0 if _legend.visible else 0.0
	var side: float = floorf(_box - rows)
	view.custom_minimum_size = Vector2(side, side)
	(view.get_parent() as Control).custom_minimum_size.x = _box
	_centre()
	_centre.call_deferred()

func _centre() -> void:
	panel.reset_size()
	panel.position = (((panel.get_parent() as Control).size - panel.size) * 0.5).round()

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

## Rows under the picture that fold away; the choice is remembered.
func _build_legend(parent_box: VBoxContainer) -> void:
	_legend = HFlowContainer.new()
	_legend.alignment = FlowContainer.ALIGNMENT_CENTER
	_legend.add_theme_constant_override("h_separation", 14)
	_legend.add_theme_constant_override("v_separation", 3)
	parent_box.add_child(_legend)
	# The first time the rows are counted only after the window was shown.
	_legend.minimum_size_changed.connect(func() -> void:
		if panel.visible:
			_fit.call_deferred()
	)
	for pair: Array in Marks.LEGEND:
		var line: HBoxContainer = Kit.row(_legend, 5)
		var icon: Control = Control.new()
		icon.custom_minimum_size = Vector2(18.0, 18.0)
		icon.texture_filter = CanvasItem.TEXTURE_FILTER_LINEAR_WITH_MIPMAPS
		var id: String = str(pair[0])
		icon.draw.connect(func() -> void: Marks.draw(icon, id, Vector2(9.0, 9.0), 18.0))
		line.add_child(icon)
		Kit.label(line, str(pair[1]))
	_legend.visible = bool(Kit.pref("map_legend", true))
	_show_fold()

func _show_fold() -> void:
	_fold.icon = Kit.line_icon("minus" if _legend.visible else "plus")
	_fold.tooltip_text = "Hide the legend" if _legend.visible else "Show the legend"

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
	# On a small screen the whole interface is scaled down: the words on the map stay at 11 real pixels or more.
	var zoom: float = view.get_viewport().get_screen_transform().get_scale().x
	var px: int = maxi(clampi(roundi(side / 32.0), 14, 18), ceili(11.0 / maxf(zoom, 0.5)))
	var mark: float = clampf(side / 24.0, 16.0, 30.0)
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
			Marks.draw(view, "portal", at, mark)
		# Monsters stay on the radar: at this scale the ones in range are one blot on the own arrow.
		for entry: Dictionary in actors:
			if bool(entry.get("is_monster", false)):
				continue
			var pos: Vector3 = entry.get("pos", Vector3.ZERO)
			Marks.draw(view, Marks.id_of(entry, ClientSession.party_members), to_view(Vector2(pos.x, pos.z)), mark)
		_paint_self(mark)
	# Place names come with the picture and are at picture pixels.
	if _art != null:
		var scale: float = side / float(_entry["size"][0])
		for place: Array in _entry.get("places", []):
			_text(font, Vector2(float(place[1]), float(place[2])) * scale, str(place[0]), px, Color.WHITE)

func _paint_self(mark: float) -> void:
	var here: Vector3 = ClientSession.local_godot_pos
	var at: Vector2 = to_view(Vector2(here.x, here.z))
	var cam: Camera3D = view.get_viewport().get_camera_3d()
	var way: Vector2 = Vector2.UP
	if cam != null:
		var ahead: Vector3 = -cam.global_basis.z
		way = _turned(Vector2(ahead.x, ahead.z)).normalized()
	var across: Vector2 = way.orthogonal()
	var r: float = mark * 0.6
	var arrow: PackedVector2Array = PackedVector2Array([at + way * r, at - way * r * 0.75 + across * r * 0.7, at - way * r * 0.3, at - way * r * 0.75 - across * r * 0.7])
	var edge: PackedVector2Array = arrow.duplicate()
	edge.append(arrow[0])
	view.draw_colored_polygon(arrow, ThemeManager.get_active_accent(ThemeManager.Scope.RACE))
	view.draw_polyline(edge, Color.WHITE, 2.0, true)

func _text(font: Font, at: Vector2, text: String, px: int, tint: Color) -> void:
	var wide: float = font.get_string_size(text, HORIZONTAL_ALIGNMENT_LEFT, -1.0, px).x
	var from: Vector2 = Vector2(clampf(roundf(at.x - wide * 0.5), 2.0, maxf(2.0, view.size.x - wide - 2.0)), roundf(at.y + px * 0.35))
	view.draw_string_outline(font, from, text, HORIZONTAL_ALIGNMENT_LEFT, -1.0, px, 5, Color(0.02, 0.03, 0.06, 0.95))
	view.draw_string(font, from, text, HORIZONTAL_ALIGNMENT_LEFT, -1.0, px, tint)
