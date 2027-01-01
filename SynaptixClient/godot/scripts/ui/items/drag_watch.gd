extends Node
## Tells when an item drag ends that nothing took, with the pointer over no window: that is a drop on the ground.

signal dropped_outside(data: Dictionary)

var _data: Variant = null
## Esc was pressed while dragging: that is "never mind", not a drop.
var _cancelled: bool = false

func _input(event: InputEvent) -> void:
	if _data != null and (event.is_action_pressed(&"ui_cancel") or (event is InputEventMouseButton and (event as InputEventMouseButton).button_index == MOUSE_BUTTON_RIGHT)):
		_cancelled = true

func _notification(what: int) -> void:
	if what == NOTIFICATION_DRAG_BEGIN:
		_data = get_viewport().gui_get_drag_data()
		_cancelled = false
	elif what == NOTIFICATION_DRAG_END:
		var data: Variant = _data
		_data = null
		if data is Dictionary and str((data as Dictionary).get("t", "")) == "item" and not get_viewport().gui_is_drag_successful() and get_viewport().gui_get_hovered_control() == null and not _cancelled and not Input.is_mouse_button_pressed(MOUSE_BUTTON_LEFT):
			dropped_outside.emit(data)
