extends "res://scripts/vfx/forces/element_wave.gd"

func _init() -> void:
	_program = preload("res://shaders/vfx/forces/sand_storm.gdshader")

func _attack_mesh() -> void:
	_strip(COURIER, 2 if _crowd else 6)
	_strip(ROLL, 2, 12 if _crowd else 30)
	if not _crowd:
		_strip(BILLOW, 8 + 4 * _tier)
		_strip(RIBBON, 4 + 2 * _tier, 36)

func advance(delta: float) -> void:
	var t: float = _age[HIT]
	if t >= 0.0 and _state[HIT].y == 2.0 and not _quiet and not _crowd:
		if t < 0.2 and t + delta >= 0.2:
			shake.emit(2.0, 2.0)
		if t < 0.3 and t + delta >= 0.3:
			shake.emit(2.0, 2.0)
		if t < 0.45 and t + delta >= 0.45:
			shake.emit(1.0, 2.0)
	super.advance(delta)
