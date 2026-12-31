extends "res://scripts/vfx/forces/single_strike.gd"

func _init() -> void:
	_element = 3
	_program = preload("res://shaders/vfx/forces/wind_blast.gdshader")

func _quakes(rank: int, start: float, end: float) -> void:
	if rank==2 and start<0.1 and end>=0.1:
		shake.emit(1.5,2.0)
	if start<0.2 and end>=0.2:
		shake.emit(1.0 if rank==2 else (0.8 if rank==1 else 0.7),1.0 if rank==2 else (0.6 if rank==1 else 0.5))
