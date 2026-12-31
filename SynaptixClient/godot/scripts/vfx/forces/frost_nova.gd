extends "res://scripts/vfx/forces/element_wave.gd"

func _init() -> void:
	_ice = true
	_program = preload("res://shaders/vfx/forces/frost_nova.gdshader")

func _attack_mesh() -> void:
	_prisms(9 if _crowd else 18 + 9 * _tier + 6 * maxi(0, _tier - 2))
	if not _crowd:
		_strip(BILLOW, 6 + 2 * _tier + 2 * maxi(0, _tier - 2))
		_strip(RIBBON, 2 + _tier, 48)

func _quakes(rank: int, start: float, end: float) -> void:
	if rank == 2:
		if start < 0.2 and end >= 0.2:
			shake.emit(2.5, 0.25)
		if start < 0.4 and end >= 0.4:
			shake.emit(3.0, 0.3)
		if start < 0.6 and end >= 0.6:
			shake.emit(4.0, 0.35)
		if start < 0.8 and end >= 0.8:
			shake.emit(3.0, 0.3)
		if start < 1.0 and end >= 1.0:
			shake.emit(2.5, 0.25)
	else:
		if start < 0.4 and end >= 0.4:
			shake.emit(0.5, 0.5)
		if rank == 1 and start < 0.8 and end >= 0.8:
			shake.emit(0.5, 0.5)
