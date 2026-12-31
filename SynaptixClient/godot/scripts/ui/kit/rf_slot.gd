extends Button
## One square slot: item, skill, macro or menu cell. Everything is drawn here, from the active theme.
## An empty slot stays visible, so the grid keeps its shape.

const FONT_KEY: int = 12

var art: Texture2D = null: set = set_art
## Line icons take the text colour and sit smaller in the slot.
var line_art: bool = false
## Border colour of a graded item. Transparent = normal border.
var grade: Color = Color.TRANSPARENT
var key_text: String = ""
var count_text: String = ""
var plus_text: String = ""
## Text in the middle of a slot without a picture.
var word: String = ""
var dim: bool = false
var cooldown: float = 0.0
var cooldown_full: float = 0.0
var selected: bool = false

func _init() -> void:
	theme_type_variation = &"RfSlot"
	focus_mode = Control.FOCUS_NONE
	mouse_entered.connect(queue_redraw)
	mouse_exited.connect(queue_redraw)

func set_art(value: Texture2D) -> void:
	art = value
	queue_redraw()

## Called while a skill recovers. Redraws only when the picture changes.
func set_cooldown(left: float) -> void:
	if left <= 0.05:
		if cooldown > 0.0:
			cooldown = 0.0
			cooldown_full = 0.0
			queue_redraw()
		return
	if left > cooldown + 0.05:
		cooldown_full = left
	cooldown = left
	queue_redraw()

func _draw() -> void:
	var box: Rect2 = Rect2(Vector2.ZERO, size)
	var hot: bool = is_hovered() and not disabled
	draw_rect(box, ThemeManager.get_color("abyss"))
	var ink: Color = ThemeManager.get_color("text_secondary")
	if art != null:
		var pad: float = roundf(size.x * (0.27 if line_art else 0.06)) if line_art else 2.0
		var tone: Color = ink if line_art else Color.WHITE
		if dim or disabled:
			tone.a = 0.32
		draw_texture_rect(art, box.grow(-pad), false, tone)
	elif not word.is_empty():
		_text(word, HORIZONTAL_ALIGNMENT_CENTER, size.y * 0.5 + 5.0, 12, ThemeManager.get_color("text_muted"), false)
	if cooldown > 0.0:
		_draw_cooldown(box)
	var edge: Color = ThemeManager.get_color("border_strong" if art != null else "border_hairline")
	if grade.a > 0.0:
		edge = grade
	if selected or hot:
		edge = ThemeManager.get_color("accent_active_high" if selected else "accent_active")
	draw_rect(Rect2(0.5, 0.5, size.x - 1.0, size.y - 1.0), edge, false, 1.0)
	if selected:
		draw_rect(Rect2(1.0, size.y - 3.0, size.x - 2.0, 2.0), edge)
	if not key_text.is_empty():
		var font: Font = get_theme_font(&"font", &"RfNum")
		var w: float = font.get_string_size(key_text, HORIZONTAL_ALIGNMENT_LEFT, -1.0, FONT_KEY).x
		draw_rect(Rect2(1.0, 1.0, w + 6.0, 15.0), Color(ThemeManager.get_color("abyss"), 0.78))
		draw_string(font, Vector2(4.0, 13.0), key_text, HORIZONTAL_ALIGNMENT_LEFT, -1.0, FONT_KEY, ThemeManager.get_color("text_primary"))
	if not plus_text.is_empty():
		_text(plus_text, HORIZONTAL_ALIGNMENT_LEFT, 13.0, 12, ThemeManager.get_color("accent_active_high"), true)
	if not count_text.is_empty():
		_text(count_text, HORIZONTAL_ALIGNMENT_RIGHT, size.y - 4.0, 12, Color.WHITE, true)

func _text(text: String, align: HorizontalAlignment, y: float, px: int, tone: Color, shadow: bool) -> void:
	var font: Font = get_theme_font(&"font", &"RfNum")
	if shadow:
		draw_string_outline(font, Vector2(3.0, y), text, align, size.x - 6.0, px, 4, Color(0.0, 0.0, 0.0, 0.85))
	draw_string(font, Vector2(3.0, y), text, align, size.x - 6.0, px, tone)

func _draw_cooldown(box: Rect2) -> void:
	var c: Vector2 = box.size * 0.5
	var share: float = clampf(cooldown / maxf(cooldown_full, 0.01), 0.0, 1.0)
	var pts: PackedVector2Array = [c]
	var from: float = TAU * (1.0 - share)
	var stops: PackedFloat32Array = [from]
	for corner: float in [PI * 0.25, PI * 0.75, PI * 1.25, PI * 1.75]:
		if corner > from + 0.01:
			stops.append(corner)
	stops.append(TAU)
	for a: float in stops:
		var d: Vector2 = Vector2(sin(a), -cos(a))
		pts.append(c + d * (c.x / maxf(maxf(absf(d.x), absf(d.y)), 0.001)))
	if share > 0.01:
		draw_colored_polygon(pts, Color(ThemeManager.get_color("abyss"), 0.74))
	_text(("%.1f" if cooldown < 10.0 else "%.0f") % cooldown, HORIZONTAL_ALIGNMENT_CENTER, size.y * 0.5 + 6.0, 15, Color.WHITE, true)
