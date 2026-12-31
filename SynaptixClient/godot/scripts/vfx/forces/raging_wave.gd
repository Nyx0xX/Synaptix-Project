extends "res://scripts/vfx/forces/single_strike.gd"

func _init() -> void:
	_element = 1
	_program = preload("res://shaders/vfx/forces/raging_wave.gdshader")

func _impact(rank: int) -> void:
	if rank==2:
		shake.emit(3.0,0.5)
