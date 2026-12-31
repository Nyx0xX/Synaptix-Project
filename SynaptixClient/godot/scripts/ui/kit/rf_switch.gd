extends Button
## On/off switch, 34 x 18.

func _init() -> void:
	toggle_mode = true
	theme_type_variation = &"RfSlot"
	focus_mode = Control.FOCUS_NONE
	custom_minimum_size = Vector2(34.0, 18.0)
	size_flags_vertical = Control.SIZE_SHRINK_CENTER
	mouse_entered.connect(queue_redraw)
	mouse_exited.connect(queue_redraw)

func _draw() -> void:
	var accent: Color = ThemeManager.get_color("accent_active")
	var edge: Color = accent if button_pressed or is_hovered() else ThemeManager.get_color("border_strong")
	draw_rect(Rect2(Vector2.ZERO, size), Color(accent, 0.24) if button_pressed else ThemeManager.get_color("abyss"))
	draw_rect(Rect2(0.5, 0.5, size.x - 1.0, size.y - 1.0), edge, false, 1.0)
	var knob: Color = accent if button_pressed else ThemeManager.get_color("text_muted")
	draw_rect(Rect2(size.x - 15.0 if button_pressed else 3.0, 3.0, 12.0, 12.0), Color(knob, 0.4 if disabled else 1.0))
