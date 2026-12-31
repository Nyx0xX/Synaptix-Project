extends "res://scripts/vfx/forces/single_strike.gd"

func _init() -> void:
	_element = 0
	_program = preload("res://shaders/vfx/forces/blaze_pearl.gdshader")

func _quakes(rank: int, start: float, end: float) -> void:
	if rank==2:
		if start<1.2 and end>=1.2: shake.emit(10.0,0.9)
		if start<1.6 and end>=1.6: shake.emit(3.0,0.9)
		if start<1.8 and end>=1.8: shake.emit(3.0,0.9)
		if start<1.9 and end>=1.9: shake.emit(3.0,0.9)
		if start<2.2 and end>=2.2: shake.emit(3.0,0.9)
	elif rank==1:
		if start<1.1 and end>=1.1: shake.emit(1.5,1.3)
	elif start<1.5 and end>=1.5:
		shake.emit(1.2,1.0)
