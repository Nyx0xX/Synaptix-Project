extends CanvasLayer
## The full screen picture between two maps: fades in, keeps moving while the map is built in small steps, shows how
## far the load really is, and fades out when the character stands on the new ground.
## One picture per destination can be named in `res://data/loading_pictures.json`; without one it draws its own.

signal finished()

const PICTURES_PATH: String = "res://data/loading_pictures.json"
const FADE_IN_SEC: float = 0.25
const FADE_OUT_SEC: float = 0.45

var _root: Control = null
var _art: Control = null
var _picture: TextureRect = null
var _title: Label = null
var _percent: Label = null
var _running: bool = false
var _leaving: bool = false
var _alpha: float = 0.0
var _target: float = 0.0
var _shown: float = 0.0
var _clock: float = 0.0

func _init() -> void:
	name = "MapTransition"
	layer = 90
	process_mode = Node.PROCESS_MODE_ALWAYS
	visible = false

func _ready() -> void:
	add_to_group(&"rf_map_transition")
	_root = Control.new()
	_root.set_anchors_preset(Control.PRESET_FULL_RECT)
	_root.mouse_filter = Control.MOUSE_FILTER_STOP
	add_child(_root)

	_art = Control.new()
	_art.set_anchors_preset(Control.PRESET_FULL_RECT)
	_art.mouse_filter = Control.MOUSE_FILTER_IGNORE
	_art.draw.connect(_draw_art)
	_root.add_child(_art)

	_picture = TextureRect.new()
	_picture.set_anchors_preset(Control.PRESET_FULL_RECT)
	_picture.expand_mode = TextureRect.EXPAND_IGNORE_SIZE
	_picture.stretch_mode = TextureRect.STRETCH_KEEP_ASPECT_COVERED
	_picture.mouse_filter = Control.MOUSE_FILTER_IGNORE
	_picture.visible = false
	_root.add_child(_picture)

	_title = _label(24, "accent_gold_high")
	_percent = _label(14, "accent_gold_high")
	_warm_up_pipelines()

func _warm_up_pipelines() -> void:
	_root.mouse_filter = Control.MOUSE_FILTER_IGNORE
	_root.modulate.a = 0.001
	_title.text = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789%"
	_percent.text = "0123456789%"
	visible = true
	_art.queue_redraw()
	await get_tree().process_frame
	await get_tree().process_frame
	if not _running:
		visible = false
		_root.modulate.a = 0.0
		_title.text = ""
		_percent.text = ""

func _label(size: int, color_key: String) -> Label:
	var label: Label = Label.new()
	label.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	label.add_theme_font_size_override("font_size", size)
	label.add_theme_color_override("font_color", ThemeManager.get_color(color_key))
	label.mouse_filter = Control.MOUSE_FILTER_IGNORE
	_root.add_child(label)
	return label

func is_running() -> bool:
	return _running

## True once the picture hides the world completely.
func is_covering() -> bool:
	return _running and not _leaving and _alpha >= 1.0

func begin(map_id: String, title: String) -> void:
	if not _running or _leaving:
		_target = 0.0
		_shown = 0.0
	_running = true
	_leaving = false
	visible = true
	_root.mouse_filter = Control.MOUSE_FILTER_STOP
	_title.text = title
	_set_picture(map_id)

## 0 to 1. The bar never goes back.
func set_progress(fraction: float) -> void:
	_target = maxf(_target, clampf(fraction, 0.0, 1.0))

func finish() -> void:
	if not _running or _leaving:
		return
	_target = 1.0
	_leaving = true
	_root.mouse_filter = Control.MOUSE_FILTER_IGNORE

func cancel() -> void:
	_running = false
	_leaving = false
	_alpha = 0.0
	_target = 0.0
	_shown = 0.0
	visible = false
	if _root != null:
		_root.modulate.a = 0.0
		_root.mouse_filter = Control.MOUSE_FILTER_IGNORE

func _set_picture(map_id: String) -> void:
	_picture.visible = false
	_picture.texture = null
	if not FileAccess.file_exists(PICTURES_PATH):
		return
	var parsed: Variant = JSON.parse_string(FileAccess.get_file_as_string(PICTURES_PATH))
	if not parsed is Dictionary:
		return
	var list: Dictionary = parsed as Dictionary
	var by_map: Dictionary = list.get("maps", {}) as Dictionary
	var path: String = str(by_map.get(map_id, list.get("default", "")))
	if path.is_empty() or not ResourceLoader.exists(path):
		return
	_picture.texture = load(path) as Texture2D
	_picture.visible = _picture.texture != null

func _process(delta: float) -> void:
	if not _running:
		return
	var step: float = minf(delta, 0.1)
	_clock += step
	if _leaving:
		_alpha = move_toward(_alpha, 0.0, step / FADE_OUT_SEC)
	else:
		_alpha = move_toward(_alpha, 1.0, step / FADE_IN_SEC)
	_shown = move_toward(_shown, _target, step * 1.5)
	_root.modulate.a = _alpha
	var view: Vector2 = _root.size
	_picture.pivot_offset = view * 0.5
	_picture.scale = Vector2.ONE * (1.04 + 0.02 * sin(_clock * 0.25))
	_title.size = Vector2(view.x, 32.0)
	_title.position = Vector2(0.0, view.y * 0.74)
	_percent.size = Vector2(view.x, 20.0)
	_percent.position = Vector2(0.0, view.y * 0.74 + 64.0)
	_percent.text = "%d%%" % floori(_shown * 100.0)
	_art.queue_redraw()
	if _leaving and _alpha <= 0.0:
		_running = false
		_leaving = false
		visible = false
		finished.emit()

## The neutral picture, the moving emblem and the bar. Over a map picture only the bar is drawn.
func _draw_art() -> void:
	var view: Vector2 = _art.size
	var gold: Color = ThemeManager.get_color("accent_gold_high")
	_art.draw_rect(Rect2(Vector2.ZERO, view), Color(0.015, 0.022, 0.04, 1.0))
	if not _picture.visible:
		var centre: Vector2 = Vector2(view.x * 0.5, view.y * 0.44)
		var unit: float = view.y * 0.11
		for ring: int in range(9, 0, -1):
			_art.draw_circle(centre, unit * (0.6 + ring * 0.32), Color(0.10, 0.16, 0.30, 0.028))
		for i: int in range(70):
			var seed_a: float = fposmod(sin(i * 12.9898) * 43758.5453, 1.0)
			var seed_b: float = fposmod(sin(i * 78.233) * 24634.6345, 1.0)
			var at: Vector2 = Vector2(seed_a * view.x, fposmod(seed_b - _clock * (0.012 + 0.025 * seed_a), 1.0) * view.y)
			var glow: float = 0.12 + 0.30 * (0.5 + 0.5 * sin(_clock * (1.0 + seed_b) + i))
			_art.draw_circle(at, 1.0 + 1.6 * seed_b, Color(gold.r, gold.g, gold.b, glow * 0.55))
		for i: int in range(3):
			_diamond(centre, unit * (1.0 + i * 0.34), _clock * (0.35 - i * 0.22), Color(gold.r, gold.g, gold.b, 0.75 - i * 0.22))
		var pulse: float = 0.5 + 0.5 * sin(_clock * 2.2)
		_art.draw_colored_polygon(_corners(centre, unit * (0.34 + 0.05 * pulse), 0.0), Color(gold.r, gold.g, gold.b, 0.55 + 0.35 * pulse))
	var width: float = minf(520.0, view.x * 0.5)
	var bar: Rect2 = Rect2((view.x - width) * 0.5, view.y * 0.74 + 48.0, width, 4.0)
	_art.draw_rect(bar, Color(gold.r, gold.g, gold.b, 0.16))
	_art.draw_rect(Rect2(bar.position, Vector2(width * _shown, 4.0)), gold)
	# A light that keeps running along the bar, also while one large piece is being loaded.
	var run: float = fposmod(_clock * 0.55, 1.0)
	_art.draw_rect(Rect2(bar.position.x + (width - 46.0) * run, bar.position.y - 1.0, 46.0, 6.0), Color(1.0, 0.95, 0.8, 0.28))

func _corners(centre: Vector2, radius: float, turn: float) -> PackedVector2Array:
	var points: PackedVector2Array = PackedVector2Array()
	for i: int in range(4):
		points.append(centre + Vector2.from_angle(turn + TAU * i / 4.0 - PI * 0.5) * radius)
	return points

func _diamond(centre: Vector2, radius: float, turn: float, color: Color) -> void:
	var points: PackedVector2Array = _corners(centre, radius, turn)
	points.append(points[0])
	_art.draw_polyline(points, color, 2.0, true)
