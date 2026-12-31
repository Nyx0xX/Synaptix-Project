extends "res://scripts/vfx/forces/force_burst.gd"

func _init() -> void:
	_program = preload("res://shaders/vfx/forces/chain_lightning.gdshader")

func _attack_mesh() -> void:
	if _crowd:
		_strip(BOLT, 1, 16)
		return
	if _tier >= 3:
		_strip(ANVIL, 4 + 6 * (_tier - 3))
		_strip(STREAMER, 5 + 6 * (_tier - 3), 48)
	_strip(CANOPY, 2 + _tier)
	_strip(CROWN, 1 + _tier, 48)
	_strip(BOLT, 4 + maxi(0, _tier - 2), 48 + 14 * _tier)
	_strip(FORK, 5 + 5 * _tier, 28 + 4 * _tier)
	_strip(ROOT, 6 + 3 * _tier, 36 + 4 * _tier)
	_strip(HELIX, _tier + 1, 36)
	_strip(JET, 4 + 3 * _tier)

func _quakes(rank: int, start: float, end: float) -> void:
	if rank == 2:
		if start < 0.2 and end >= 0.2:
			shake.emit(2.0, 1.4)
		if start < 0.3 and end >= 0.3:
			shake.emit(1.5, 1.0)
