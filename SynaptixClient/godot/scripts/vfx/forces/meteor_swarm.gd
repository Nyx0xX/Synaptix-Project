extends "res://scripts/vfx/forces/force_burst.gd"

const SECONDARY: Array[float] = [0.6, 0.7, 0.78, 0.86, 0.92, 1.0, 1.08]

func _init() -> void:
	_fire = true
	_program = preload("res://shaders/vfx/forces/meteor_swarm.gdshader")

func _attack_mesh() -> void:
	var stones: int = 3 if _crowd else 8
	if _tier >= 1:
		_discs(CORONA, stones, 0.98)
	_strip(WAKE, stones)
	if _tier >= 1:
		for i: int in range(stones):
			_basalt(i, 14 + _tier * 5 if i == 0 else 7 + _tier * 2)
	else:
		_strip(ROCK, stones)
	if _crowd:
		return
	_discs(CLOUD, 4 + _tier * 3, 0.92)
	_discs(ASH, 2 * _tier, 0.92)
	_discs(IMPACT, stones, 0.92)
	_strip(JET, 7 + _tier * 4)
	_strip(SHARD, _tier * 7)
	var extra: int = maxi(0, _tier - 2)
	_strip(SPLINTER, extra * 24)
	_discs(SMOKE, 2 + _tier + extra * 5, 0.88)
	_discs(BLAST, 4 + _tier + extra * 5, 0.91)
	_strip(PRESSURE, 1 + extra, 64)
	_strip(EJECTA, 9 + 5 * _tier + extra * 18)

# Inscribed twelve-sided fans skip fully transparent corners without a fragment discard.
func _discs(kind: int, count: int, radius: float) -> void:
	const SIDES: int = 12
	for i: int in range(count):
		var first: int = _points.size()
		for j: int in range(SIDES+1):
			var angle: float = j * TAU / SIDES
			var point: Vector2 = Vector2.ZERO if j == SIDES else Vector2.from_angle(angle)*radius
			_points.append(Vector3(point.x,point.y,0.0))
			_coords.append(Vector2.ONE * 0.5 + point * 0.5)
			_meta.append(Vector2(kind,i))
			if j < SIDES:
				_indices.append_array(PackedInt32Array([first+SIDES,first+j,first+(j+1)%SIDES]))

# A closed, irregular spinning volume. The longitude seam shares the same displacement.
func _basalt(index: int, rings: int) -> void:
	var segments: int = 2 * rings
	var first: int = _points.size()
	for j: int in range(rings + 1):
		var v: float = float(j) / rings
		var latitude: float = PI * (v - 0.5)
		for i: int in range(segments + 1):
			var u: float = float(i) / segments
			var point: Vector3 = Vector3(cos(latitude) * cos(TAU*u), sin(latitude), cos(latitude) * sin(TAU*u))
			var relief: float = sin(point.x*4.7+index)*sin(point.z*5.1-point.y*3.2)
			relief += 0.7*cos(point.y*9.0+index)*cos(point.x*8.1+point.z*5.8)
			relief += 0.43*sin(point.dot(Vector3(15,9,-16))+index)
			_points.append(point * (0.77 + 0.066*relief))
			_coords.append(Vector2(u,v))
			_meta.append(Vector2(ROCK,index))
			if j < rings and i < segments:
				var k: int = first+j*(segments+1)+i
				var m: int = k+segments+1
				_indices.append_array(PackedInt32Array([k,m,k+1,k+1,m,m+1]))

func _quakes(rank: int, start: float, end: float) -> void:
	if rank < 2:
		if start < 0.2 and end >= 0.2:
			shake.emit(1.5 if rank == 0 else 1.8, 0.8 if rank == 0 else 1.2)
		return
	if start < 0.4 and end >= 0.4:
		shake.emit(10.0, 0.9)
	for t: float in SECONDARY:
		if start < t and end >= t:
			shake.emit(3.0, 0.9)
