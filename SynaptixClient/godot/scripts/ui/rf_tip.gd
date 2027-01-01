extends CanvasLayer
## Hover texts of the whole interface. The engine draws its own tooltip into a small separate picture and then
## stretches that picture to the window, which makes the letters soft. This one is an ordinary part of the
## interface. It draws its letters at whole screen pixels, so they are sharp at every window size.
## The engine's own one is switched off by `gui/timers/tooltip_delay_sec` in project.godot.

const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")
const DELAY: float = 0.45
const WIDEST: float = 420.0
const FONT: float = 14.0
## Small windows shrink the interface, but letters under 12 pixels cannot be read.
const MIN_PX: int = 12
const PAD: Vector2 = Vector2(11.0, 8.0)

var _root: Control = null
var _panel: Control = null
## Screen pixels for one unit of the interface.
var _zoom: float = 1.0
var _owner_item: Control = null
var _text: String = ""
var _rest: float = 0.0
var _pointer: Vector2 = Vector2.ZERO
## A card instead of a text (`rich_tip()` of the hovered control, an item).
var _card: Control = null

func _ready() -> void:
	layer = 60
	_root = Kit.root(self, "TipRoot")
	_panel = Control.new()
	_panel.mouse_filter = Control.MOUSE_FILTER_IGNORE
	_panel.visible = false
	_panel.draw.connect(_draw_panel)
	_root.add_child(_panel)

func _input(event: InputEvent) -> void:
	var motion: InputEventMouseMotion = event as InputEventMouseMotion
	if motion != null:
		_pointer = motion.position
	elif event is InputEventMouseButton or event is InputEventKey:
		_hide()

func _hide() -> void:
	_panel.visible = false
	_rest = 0.0
	if _card != null:
		_card.queue_free()
		_card = null

func _process(delta: float) -> void:
	var view: Viewport = get_viewport()
	var found: Control = null
	var text: String = ""
	if Input.mouse_mode == Input.MOUSE_MODE_VISIBLE and not view.gui_is_dragging():
		found = view.gui_get_hovered_control()
	while found != null: # The same order as the engine: the control itself, then the ones behind it.
		text = " " if found.has_method(&"rich_tip") else found.get_tooltip(found.get_local_mouse_position())
		if not text.is_empty() or found.mouse_filter == Control.MOUSE_FILTER_STOP or found.top_level:
			break
		found = found.get_parent_control()
	if text.is_empty():
		_owner_item = null
		_hide()
		return
	if found != _owner_item:
		_owner_item = found
		_hide()
	_rest += delta
	if found.has_method(&"rich_tip"):
		_show_card(found)
		return
	if _panel.visible:
		if text != _text:
			_fill(text)
	elif _rest >= DELAY:
		_fill(text)
		_place(_panel)

func _to_screen() -> Transform2D:
	return _root.get_viewport().get_final_transform() * _root.get_global_transform_with_canvas()

func _px(units: float) -> float:
	return maxf(1.0, roundf(units * _zoom))

func _fill(text: String) -> void:
	_text = text
	_zoom = _to_screen().get_scale().x
	var font: Font = _panel.get_theme_font(&"font", &"TooltipLabel")
	var px: int = maxi(MIN_PX, int(_px(FONT)))
	var free: Vector2 = font.get_multiline_string_size(text, HORIZONTAL_ALIGNMENT_LEFT, -1.0, px)
	if free.x > _px(WIDEST):
		free = font.get_multiline_string_size(text, HORIZONTAL_ALIGNMENT_LEFT, _px(WIDEST), px)
	_panel.size = (free.ceil() + Vector2(_px(PAD.x), _px(PAD.y)) * 2.0) / _zoom
	_panel.visible = true
	_panel.queue_redraw()

## Everything in here is in screen pixels.
func _draw_panel() -> void:
	_panel.draw_set_transform(Vector2.ZERO, 0.0, Vector2.ONE / _zoom)
	var box: Rect2 = Rect2(Vector2.ZERO, (_panel.size * _zoom).round())
	_panel.draw_style_box(_panel.get_theme_stylebox(&"panel", &"TooltipPanel"), box)
	var font: Font = _panel.get_theme_font(&"font", &"TooltipLabel")
	var px: int = maxi(MIN_PX, int(_px(FONT)))
	var at: Vector2 = Vector2(_px(PAD.x), _px(PAD.y) + roundf(font.get_ascent(px)))
	_panel.draw_multiline_string(font, at, _text, HORIZONTAL_ALIGNMENT_LEFT, box.size.x - _px(PAD.x) * 2.0 + 1.0, px, -1, _panel.get_theme_color(&"font_color", &"TooltipLabel"), TextServer.BREAK_MANDATORY | TextServer.BREAK_WORD_BOUND, TextServer.JUSTIFICATION_KASHIDA | TextServer.JUSTIFICATION_WORD_BOUND, TextServer.DIRECTION_AUTO, TextServer.ORIENTATION_HORIZONTAL, 1.0)

## The card follows the pointer; its height is known one frame after it is built.
func _show_card(from: Control) -> void:
	if _card == null:
		if _rest < DELAY:
			return
		_card = from.call(&"rich_tip") as Control
		if _card == null:
			return
		_root.add_child(_card)
		for node: Node in [_card] + _card.find_children("*", "Control", true, false):
			(node as Control).mouse_filter = Control.MOUSE_FILTER_IGNORE
		_card.modulate.a = 0.0
	else:
		_card.modulate.a = 1.0
	_card.reset_size()
	_place(_card)

## Beside the pointer, inside the window, and on whole screen pixels.
func _place(box: Control) -> void:
	var pointer: Vector2 = _root.get_global_transform_with_canvas().affine_inverse() * _pointer
	var at: Vector2 = pointer + Vector2(12.0, 18.0)
	var room: Vector2 = _root.size - box.size - Vector2(4.0, 4.0)
	if at.y > room.y:
		at.y = pointer.y - box.size.y - 8.0
	if at.x > room.x:
		at.x = pointer.x - box.size.x - 12.0
	at = Vector2(clampf(at.x, 4.0, maxf(4.0, room.x)), clampf(at.y, 4.0, maxf(4.0, room.y)))
	var screen: Transform2D = _to_screen()
	box.position = screen.affine_inverse() * (screen * at).round()
