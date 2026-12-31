extends Control
## Gauge bar with the text inside. The colour is a theme role, so F10 needs no extra code.

var role: String = "gauge_hp"
var share: float = 0.0
var left_text: String = ""
var right_text: String = ""
## Thin lines every 10 %, for the target.
var ticks: bool = false
var font_px: int = 12

func _init() -> void:
	mouse_filter = Control.MOUSE_FILTER_IGNORE

func put(value: float, full: float, left: String = "", right: String = "") -> void:
	var now: float = clampf(value / maxf(full, 0.001), 0.0, 1.0)
	if is_equal_approx(now, share) and left == left_text and right == right_text:
		return
	share = now
	left_text = left
	right_text = right
	queue_redraw()

func _draw() -> void:
	var base: Color = ThemeManager.get_color(role)
	draw_rect(Rect2(Vector2.ZERO, size), Color(ThemeManager.get_color("abyss"), 0.86))
	var w: float = roundf(size.x * share)
	if w > 0.0:
		var top: Color = base.lerp(Color.WHITE, 0.24)
		var mid: float = roundf(size.y * 0.46)
		draw_polygon(PackedVector2Array([Vector2.ZERO, Vector2(w, 0.0), Vector2(w, mid), Vector2(0.0, mid)]), PackedColorArray([top, top, base, base]))
		draw_rect(Rect2(0.0, mid, w, size.y - mid), base)
	if ticks:
		for i: int in range(1, 10):
			draw_rect(Rect2(roundf(size.x * i * 0.1), 0.0, 1.0, size.y), Color(0.0, 0.0, 0.0, 0.42))
	if size.y >= 13.0:
		_text(left_text, HORIZONTAL_ALIGNMENT_LEFT)
		_text(right_text, HORIZONTAL_ALIGNMENT_RIGHT)

func _text(text: String, align: HorizontalAlignment) -> void:
	if text.is_empty():
		return
	var font: Font = get_theme_font(&"font", &"RfNum")
	var y: float = roundf((size.y + font.get_ascent(font_px) - font.get_descent(font_px)) * 0.5)
	draw_string_outline(font, Vector2(5.0, y), text, align, size.x - 10.0, font_px, 3, Color(0.0, 0.0, 0.0, 0.7))
	draw_string(font, Vector2(5.0, y), text, align, size.x - 10.0, font_px, Color.WHITE)
