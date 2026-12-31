extends StyleBox
## Panel background: glass, chamfer, border and the ornaments of the active episode. Everything is drawn behind the text
## and only when the panel itself is redrawn. Panels of window size are nearly solid, smaller HUD panels are glass.

const CHAMFER: float = 10.0
const WINDOW_SIZE: Vector2 = Vector2(300.0, 300.0)
const GLASS_UV: Vector2 = Vector2(-10.0, -10.0)
## The strips repeat sideways only, so stay off the first and last row.
const EDGE: float = 0.04
const DRIFT: float = 10.0
const HEAT: float = 20.0

var glass: Color
var top: Color
var bottom: Color
var blur: bool = false
var fx: String = "none"
var tex: Dictionary = {}
var material: RID
## "" = decided by the size, "window" = nearly solid, "hud" = glass.
var kind: String = ""
var line: StyleBoxFlat = StyleBoxFlat.new()

func _init() -> void:
	line.draw_center = false
	line.set_border_width_all(1)
	line.set_corner_radius_all(2)
	line.corner_radius_top_left = int(CHAMFER)
	line.corner_radius_bottom_right = int(CHAMFER)
	line.corner_detail = 1
	content_margin_left = 12.0
	content_margin_right = 12.0
	content_margin_top = 10.0
	content_margin_bottom = 10.0

## Windows and HUD blocks of the UI kit. They bring their own inner margins.
func set_kind(value: String) -> void:
	kind = value
	set_content_margin_all(0.0)

func _get_draw_rect(rect: Rect2) -> Rect2:
	return rect.grow(30.0)

func _draw(ci: RID, rect: Rect2) -> void:
	RenderingServer.canvas_item_set_material(ci, material)
	if minf(rect.size.x, rect.size.y) < 44.0: # a button or a thin strip: colour and border only
		if minf(rect.size.x, rect.size.y) > CHAMFER * 2.0:
			_body(ci, rect, glass, glass, Vector2.ZERO)
		line.draw(ci, rect)
		return
	RenderingServer.canvas_item_set_default_texture_repeat(ci, RenderingServer.CANVAS_ITEM_TEXTURE_REPEAT_ENABLED)
	RenderingServer.canvas_item_set_default_texture_filter(ci, RenderingServer.CANVAS_ITEM_TEXTURE_FILTER_LINEAR_WITH_MIPMAPS)
	var window: bool = kind == "window" or (kind.is_empty() and rect.size.x >= WINDOW_SIZE.x and rect.size.y >= WINDOW_SIZE.y)
	if blur and not window:
		_body(ci, rect, Color.WHITE, Color.WHITE, GLASS_UV)
	if window:
		_body(ci, rect, top, bottom, Vector2.ZERO)
	else:
		_body(ci, rect, glass, glass, Vector2.ZERO)
	if fx != "none":
		_corners(ci, rect, window)
		if window:
			_header(ci, rect)
	line.draw(ci, rect)
	if fx != "none":
		_edges(ci, rect, window)

func _body(ci: RID, r: Rect2, a: Color, b: Color, uv: Vector2) -> void:
	var c: float = CHAMFER
	var e: Vector2 = r.end
	var pts: PackedVector2Array = [Vector2(r.position.x + c, r.position.y), Vector2(e.x, r.position.y), Vector2(e.x, e.y - c), Vector2(e.x - c, e.y), Vector2(r.position.x, e.y), Vector2(r.position.x, r.position.y + c)]
	var cols: PackedColorArray = []
	var uvs: PackedVector2Array = []
	for p: Vector2 in pts:
		cols.append(a.lerp(b, (p.y - r.position.y) / r.size.y))
		uvs.append(uv)
	RenderingServer.canvas_item_add_triangle_array(ci, [0, 1, 2, 0, 2, 3, 0, 3, 4, 0, 4, 5], pts, cols, uvs)

## Quads that share one texture go out in one call. Each quad: rect, uv rect, left alpha, right alpha.
func _quads(ci: RID, texture: Texture2D, quads: Array[Array], flag: float = 0.0) -> void:
	if texture == null:
		return
	var idx: PackedInt32Array = []
	var pts: PackedVector2Array = []
	var cols: PackedColorArray = []
	var uvs: PackedVector2Array = []
	for q: Array in quads:
		var r: Rect2 = q[0]
		var u: Rect2 = q[1]
		var n: int = pts.size()
		pts.append_array([r.position, Vector2(r.end.x, r.position.y), r.end, Vector2(r.position.x, r.end.y)])
		uvs.append_array([Vector2(u.position.x, u.position.y + flag), Vector2(u.end.x, u.position.y + flag), Vector2(u.end.x, u.end.y + flag), Vector2(u.position.x, u.end.y + flag)])
		var left: Color = Color(1.0, 1.0, 1.0, float(q[2]))
		var right: Color = Color(1.0, 1.0, 1.0, float(q[3]))
		cols.append_array([left, right, right, left])
		idx.append_array([n, n + 1, n + 2, n, n + 2, n + 3])
	RenderingServer.canvas_item_add_triangle_array(ci, idx, pts, cols, uvs, PackedInt32Array(), PackedFloat32Array(), texture.get_rid())

## A seamless strip with soft ends. `offset` makes panels differ from each other.
func _strip(ci: RID, texture: Texture2D, r: Rect2, tile: float, offset: float, ends: float, alpha: float, flag: float = 0.0) -> void:
	var at: float = offset / tile
	var a: float = ends / tile
	var all: float = r.size.x / tile
	_quads(ci, texture, [
		[Rect2(r.position, Vector2(ends, r.size.y)), Rect2(at, EDGE, a, 1.0 - EDGE * 2.0), 0.0, alpha],
		[Rect2(r.position + Vector2(ends, 0.0), Vector2(r.size.x - ends * 2.0, r.size.y)), Rect2(at + a, EDGE, all - a * 2.0, 1.0 - EDGE * 2.0), alpha, alpha],
		[Rect2(Vector2(r.end.x - ends, r.position.y), Vector2(ends, r.size.y)), Rect2(at + all - a, EDGE, a, 1.0 - EDGE * 2.0), alpha, 0.0],
	], flag)

## Strong on the rim, faint behind the text.
func _corners(ci: RID, r: Rect2, window: bool) -> void:
	var s: float = minf(150.0 if window else 96.0, minf(r.size.x, r.size.y) - 12.0)
	var faint: float = 0.11 if window else 0.05
	var rim: float = 0.8 if window else 0.5
	var quads: Array[Array] = []
	for right: bool in [true, false]:
		var box: Rect2 = Rect2(r.end.x - s - 1.0, r.position.y + 1.0, s, s) if right else Rect2(r.position.x + 1.0, r.end.y - s - 1.0, s, s)
		var bands: Array[Rect2] = [Rect2(0.0, 0.0, 1.0, 1.0)]
		var power: PackedFloat32Array = [faint]
		for step: Array in [[0.0, 3.0, rim], [3.0, 6.0, rim * 0.5], [6.0, 10.0, rim * 0.2]]:
			var a: float = float(step[0]) / s
			var b: float = float(step[1]) / s
			bands.append(Rect2(0.0, a, 1.0, b - a))
			bands.append(Rect2(a, b, b - a, 1.0 - b))
			power.append_array([float(step[2]), float(step[2])])
		for i: int in range(bands.size()):
			# the picture has its corner at the top left; mirror it into place
			var q: Rect2 = bands[i]
			var x: float = 1.0 - q.end.x if right else q.position.x
			var y: float = q.position.y if right else 1.0 - q.end.y
			var uv: Rect2 = Rect2(q.end.x, q.position.y, -q.size.x, q.size.y) if right else Rect2(q.position.x, q.end.y, q.size.x, -q.size.y)
			quads.append([Rect2(box.position + Vector2(x, y) * s, q.size * s), uv, power[i], power[i]])
	_quads(ci, tex.get("corner") as Texture2D, quads)

func _header(ci: RID, r: Rect2) -> void:
	var h: float = 40.0
	var at: float = _offset(ci)
	if fx == "ether":
		_strip_part(ci, "header", Rect2(r.position + Vector2(CHAMFER, 1.0), Vector2(r.size.x - CHAMFER - 1.0, h)), 700.0, at, Vector2(0.38, 0.98), 0.4)
	else:
		_strip_part(ci, "header", Rect2(r.position + Vector2(CHAMFER, 1.0), Vector2(r.size.x - CHAMFER - 1.0, h)), 800.0, at, Vector2(0.08, 0.92), 0.36)

func _strip_part(ci: RID, key: String, r: Rect2, tile: float, offset: float, v: Vector2, alpha: float) -> void:
	_quads(ci, tex.get(key) as Texture2D, [[r, Rect2(offset / tile, v.x, r.size.x / tile, v.y - v.x), alpha, alpha]], DRIFT)

func _edges(ci: RID, r: Rect2, window: bool) -> void:
	var at: float = _offset(ci)
	var h: float = 24.0 if window else 20.0
	_strip(ci, tex.get("cap") as Texture2D, Rect2(r.position.x + 5.0, r.position.y - h * 0.63, r.size.x - 4.0, h), h * 25.0, at, 9.0, 1.0)
	if fx == "ash":
		_strip(ci, tex.get("low") as Texture2D, Rect2(r.position.x + 1.0, r.end.y - 6.0, r.size.x - 9.0, 15.0), 600.0, at, 9.0, 1.0, HEAT)
	elif window:
		_strip(ci, tex.get("low") as Texture2D, Rect2(r.position.x + 1.0, r.end.y - 1.0, r.size.x - 11.0, 28.0), 600.0, at, 6.0, 1.0)

static func _offset(ci: RID) -> float:
	return float(ci.get_id() * 137 % 600)
