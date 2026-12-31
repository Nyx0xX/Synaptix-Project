extends "res://scripts/vfx/forces/single_strike.gd"

func _init() -> void:
	_element = 2
	_program = preload("res://shaders/vfx/forces/venom.gdshader")

func advance(delta: float) -> void:
	var age: float = _age[HIT]
	if age>=0.0 and not _quiet and not _crowd:
		var band: int = int(_state[HIT].y)
		if age<0.1 and age+delta>=0.1:
			shake.emit(0.7 if band==0 else 1.2, 2.0 if band==2 else (1.0 if band==1 else 0.5))
		if band==2 and age<0.2 and age+delta>=0.2:
			shake.emit(1.0,1.0)
	super.advance(delta)
