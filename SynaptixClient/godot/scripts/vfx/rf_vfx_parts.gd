extends RefCounted
## Looks of the remastered auras and race skills: original effect ids, layers, and the meshes made from them.

## Row of each race in rf_vfx_common.gdshaderinc.
const RACE_INDEX: Dictionary = {"acc": 0, "bel": 1, "cor": 2}
const RACES: Array[String] = ["acc", "bel", "cor"]
const RANKS: Array[String] = ["archon", "vice", "atk", "def", "sup"]
## Council type of the original server (`_candidate_info::ClassType`): 0 archon, then 1..8.
const COUNCIL_RANKS: Array[String] = ["archon", "vice", "atk", "def", "sup", "vice", "atk", "def", "sup"]

## Original effect ids (MagicSptList.spt). The original draws archon and council with the same file.
const EFFECTS: Dictionary = {
	0x11F40160: {"kind": "aura", "race": "acc", "rank": "archon"},
	0x11F40161: {"kind": "aura", "race": "acc", "rank": "council"},
	0x11F70160: {"kind": "aura", "race": "bel", "rank": "archon"},
	0x11F70161: {"kind": "aura", "race": "bel", "rank": "council"},
	0x11F90160: {"kind": "aura", "race": "cor", "rank": "archon"},
	0x11F90161: {"kind": "aura", "race": "cor", "rank": "council"},
	0x3F6F1FF0: {"kind": "skill", "race": "acc", "part": "protect", "on": true},
	0x3F6F1FF1: {"kind": "skill", "race": "acc", "part": "protect", "on": false},
	0x3F6F2010: {"kind": "skill", "race": "acc", "part": "roar", "on": true},
	0x3F6F2011: {"kind": "skill", "race": "acc", "part": "roar", "on": false},
	0x3F6F1F70: {"kind": "skill", "race": "bel", "part": "protect", "on": true},
	0x3F6F1F71: {"kind": "skill", "race": "bel", "part": "protect", "on": false},
	0x3F6F1F90: {"kind": "skill", "race": "bel", "part": "roar", "on": true},
	0x3F6F1F91: {"kind": "skill", "race": "bel", "part": "roar", "on": false},
	0x3F6F1FB0: {"kind": "skill", "race": "cor", "part": "protect", "on": true},
	0x3F6F1FB1: {"kind": "skill", "race": "cor", "part": "protect", "on": false},
	0x3F6F1FD0: {"kind": "skill", "race": "cor", "part": "roar", "on": true},
	0x3F6F1FD1: {"kind": "skill", "race": "cor", "part": "roar", "on": false},
}

## Heights in metres: emblem centre, wings centre, halo.
const HEIGHTS: Dictionary = {"acc": Vector3(4.0, 2.95, 2.42), "bel": Vector3(3.0, 2.5, 1.78), "cor": Vector3(3.2, 2.8, 1.98)}
const BACK_M: float = 0.32      # the wings start behind the back, not in front of the chest
const SKILL_RADIUS_M: float = 6.0
const RIBBON_POINTS: int = 16
const GRID: float = 32.0        # cells per side in rf_vfx_shapes.json

const DIR: String = "res://assets/custom_4k/vfx/"

var shapes: Dictionary = {}
var _meshes: Dictionary = {}

func load_shapes() -> bool:
	var txt: String = FileAccess.get_file_as_string(DIR + "rf_vfx_shapes.json")
	var d: Variant = JSON.parse_string(txt)
	if typeof(d) != TYPE_DICTIONARY:
		return false
	shapes = (d as Dictionary).get("shapes", {}) as Dictionary
	return not shapes.is_empty()

func layer_of(shape: String) -> int:
	return int((shapes[shape] as Dictionary)["layer"])

static func foot_shape(race: String, rank: String) -> String:
	if rank == "archon":
		return race + "_crest"
	return "foot_" + ("sup" if rank == "vice" else rank)

static func foot_radius(rank: String) -> float:
	return 2.3 if rank == "archon" else 1.45

static func foot_turn(rank: String) -> float:
	match rank:
		"atk":
			return 0.35
		"def":
			return 0.0
		"archon":
			return -0.12
	return 0.12

## Layers of one aura. pal 0 = race colour with a light core, 1 = darker pair. z = metres towards the camera.
func aura_layers(race: String, rank: String, lim: Dictionary) -> Array[Dictionary]:
	var h: Vector3 = HEIGHTS[race]
	var out: Array[Dictionary] = []
	var disc: bool = bool(lim["disc"])
	if rank == "archon":
		var y: float = h.x + 0.62
		if disc:
			out.append({"s": race + "_disc", "size": 3.575, "y": y, "z": -0.55, "pal": 1, "e": 0.75, "fill": 0.20, "line": 0.8, "halo": 0.40, "flow": 0.85, "delay": 0.25})
		out.append({"s": race + "_core", "size": 2.275, "y": y, "z": -0.16, "pal": 0, "e": 1.25, "fill": 0.55, "line": 1.0, "halo": 0.62, "flow": 0.5, "delay": 0.35})
		out.append({"s": race + "_crown", "size": 3.75, "y": y, "z": -0.30, "pal": 0, "e": 1.25, "fill": 0.60, "line": 1.0, "halo": 0.55, "flow": 0.4, "delay": 0.60})
		out.append({"s": race + "_wing", "size": 3.58, "y": h.y - 0.06, "z": 0.0, "back": BACK_M, "pal": 0, "e": 1.1, "fill": 0.70, "line": 1.0, "halo": 0.50, "flow": 0.8, "delay": 0.10})
		if bool(lim["extras"]):
			out.append({"s": race + "_wing", "size": 4.2, "y": h.y + 0.04, "z": -0.30, "back": BACK_M, "pal": 1, "e": 0.42, "fill": 0.35, "line": 1.0, "halo": 0.55, "flow": 1.0, "delay": 0.20})
		if disc:
			out.append({"s": "halo", "strip": RACE_INDEX[race], "size": 0.806, "y": h.z, "z": 99.0, "pal": 0, "e": 0.8, "fill": 0.35, "line": 1.0, "halo": 0.18, "flow": 0.5, "delay": 0.45})
		return out
	var y2: float = h.x + 0.05
	if disc:
		out.append({"s": race + "_disc", "size": 2.35, "y": y2, "z": -0.45, "pal": 1, "e": 0.55, "fill": 0.18, "line": 0.7, "halo": 0.22, "flow": 0.7, "delay": 0.25})
	out.append({"s": race + "_core", "size": 1.45, "y": y2, "z": -0.14, "pal": 0, "e": 0.95, "fill": 0.40, "line": 1.0, "halo": 0.35, "flow": 0.5, "delay": 0.35})
	if rank == "vice":
		out.append({"s": race + "_vice", "size": 3.3, "y": y2 + 0.02, "z": -0.05, "pal": 0, "e": 1.15, "fill": 0.60, "line": 1.0, "halo": 0.40, "flow": 0.3, "delay": 0.60})
	else:
		out.append({"s": "sigil_" + rank, "size": 0.80, "y": y2 + 1.36, "z": 0.0, "pal": 0, "e": 1.15, "fill": 0.75, "line": 1.0, "halo": 0.40, "flow": 0.2, "delay": 0.60})
	var own: bool = rank in ["atk", "def"]
	var drop: float = 0.67 if rank == "atk" else (0.60 if rank == "def" else 0.05)
	out.append({"s": race + "_" + (rank if own else "wing"), "size": 3.0 if own else 2.9, "y": h.y - drop, "z": 0.0, "back": BACK_M, "pal": 0, "e": 0.90, "fill": 0.34 if own else 0.55, "line": 1.0, "halo": 0.32, "flow": 0.75, "delay": 0.10})
	return out

func board_mesh(race: String, rank: String, lim: Dictionary) -> ArrayMesh:
	var key: String = "b/%s/%s/%s/%s" % [race, rank, lim["disc"], lim["extras"]]
	if _meshes.has(key):
		return _meshes[key]
	var b: Dictionary = _begin()
	for l: Dictionary in aura_layers(race, rank, lim):
		var shape: Dictionary = shapes[l["s"]]
		var col: Color = Color(float(l["pal"]), float(l["e"]) / 4.0, float(l["fill"]), float(l["halo"]))
		var c0: Color = Color(float(l.get("back", 0.0)), float(l["line"]), float(l["flow"]), float(l["delay"]))
		var uv2: Vector2 = Vector2(float(shape["layer"]), float(l["z"]))
		var size: float = float(l["size"])
		if l.has("strip"):
			var row: float = float(int(l["strip"])) * 0.25
			for i: int in range(32):
				var pts: Array[Vector3] = []
				var uvs: Array[Vector2] = []
				for q: Vector2 in [Vector2(0, 0), Vector2(1, 0), Vector2(1, 1), Vector2(0, 1)]:
					var ang: float = TAU * (float(i) + q.x) / 32.0
					pts.append(Vector3(cos(ang) * size, float(l["y"]) + 0.17 * q.y, sin(ang) * size))
					uvs.append(Vector2((float(i) + q.x) / 8.0, row + 0.25 * (1.0 - q.y)))
				_quad(b, pts, uvs, uv2, col, c0)
			continue
		for c_var: Variant in shape["cells"] as Array:
			var c: Array = c_var
			var x0: float = float(c[0]) / GRID
			var y0: float = float(c[1]) / GRID
			var x1: float = float(c[2]) / GRID
			var y1: float = float(c[3]) / GRID
			var top: float = float(l["y"])
			var p: Array[Vector3] = [
				Vector3((x0 - 0.5) * size, top + (0.5 - y1) * size, 0), Vector3((x1 - 0.5) * size, top + (0.5 - y1) * size, 0),
				Vector3((x1 - 0.5) * size, top + (0.5 - y0) * size, 0), Vector3((x0 - 0.5) * size, top + (0.5 - y0) * size, 0)]
			_quad(b, p, [Vector2(x0, y1), Vector2(x1, y1), Vector2(x1, y0), Vector2(x0, y0)], uv2, col, c0)
	return _finish(key, b)

## Open cylinders. Each: r0 (floor), r1 (top), h, energy, streaks, falloff, base, band, side, rise, delay.
func beam_mesh(key_name: String, tubes: Array[Dictionary]) -> ArrayMesh:
	var key: String = "t/" + key_name
	if _meshes.has(key):
		return _meshes[key]
	var b: Dictionary = _begin()
	const SEG: int = 48
	for t: Dictionary in tubes:
		var col: Color = Color(float(t["e"]) / 4.0, float(t["streaks"]) / 16.0, float(t["falloff"]) / 4.0, float(t["base"]))
		var c0: Color = Color(float(t.get("band", 0.0)), float(t.get("side", 0.0)), float(t.get("rise", 0.25)), float(t.get("delay", 0.0)))
		for i: int in range(SEG):
			var pts: Array[Vector3] = []
			var uvs: Array[Vector2] = []
			for q: Vector2 in [Vector2(0, 0), Vector2(1, 0), Vector2(1, 1), Vector2(0, 1)]:
				var ang: float = TAU * (float(i) + q.x) / float(SEG)
				var r: float = lerpf(float(t["r0"]), float(t["r1"]), q.y)
				pts.append(Vector3(cos(ang) * r, float(t["h"]) * q.y, sin(ang) * r))
				uvs.append(Vector2((float(i) + q.x) / float(SEG), q.y))
			_quad(b, pts, uvs, Vector2.ZERO, col, c0)
	return _finish(key, b)

func aura_beams(rank: String, lim: Dictionary) -> ArrayMesh:
	if rank != "archon":
		return beam_mesh("aura", [{"r0": 1.05, "r1": 1.45, "h": 0.75, "e": 0.55, "streaks": 4.0, "falloff": 1.8, "base": 0.7}])
	var tubes: Array[Dictionary] = [{"r0": 1.235, "r1": 2.535, "h": 1.15, "e": 1.0, "streaks": 4.0, "falloff": 1.6, "base": 0.8, "band": 0.12}]
	if bool(lim["extras"]):
		tubes.append({"r0": 1.365, "r1": 1.365, "h": 11.0, "e": 0.30, "streaks": 2.0, "falloff": 0.7, "base": 0.1, "side": 1.0, "delay": 0.5})
	return beam_mesh("archon%s" % lim["extras"], tubes)

func ribbon_mesh() -> ArrayMesh:
	return beam_mesh("ribbon", [{"r0": 5.68, "r1": 5.82, "h": 0.95, "e": 0.60, "streaks": 6.0, "falloff": 1.4, "base": 0.9, "band": 0.30, "rise": 0.10}])

## Card for the aura pictures, 8 m wide, with a row at the floor line.
func card_mesh() -> ArrayMesh:
	var b: Dictionary = _begin()
	for r: Array in [[0.0, 7.0, 0.5, 0.0], [-1.0, 0.0, 1.0, 0.5]]:
		_quad(b, [Vector3(-4, r[0], 0), Vector3(4, r[0], 0), Vector3(4, r[1], 0), Vector3(-4, r[1], 0)],
			[Vector2(0, r[2]), Vector2(1, r[2]), Vector2(1, r[3]), Vector2(0, r[3])], Vector2.ZERO, Color.WHITE, Color.BLACK)
	return _finish("card", b)

## Flat band for distant race skills. Only the outer part: a whole disc would fill the ground with empty pixels.
func ring_mesh() -> ArrayMesh:
	var b: Dictionary = _begin()
	const SEG: int = 40
	for i: int in range(SEG):
		var pts: Array[Vector3] = []
		var uvs: Array[Vector2] = []
		for q: Vector2 in [Vector2(0, 0.80), Vector2(1, 0.80), Vector2(1, 1.01), Vector2(0, 1.01)]:
			var ang: float = TAU * (float(i) + q.x) / float(SEG)
			pts.append(Vector3(cos(ang) * q.y * SKILL_RADIUS_M, 0.0, sin(ang) * q.y * SKILL_RADIUS_M))
			uvs.append(Vector2(cos(ang), sin(ang)) * q.y * 0.5 + Vector2(0.5, 0.5))
		_quad(b, pts, uvs, Vector2.ZERO, Color.WHITE, Color.BLACK)
	return _finish("ring", b)

func roar_mesh() -> ArrayMesh:
	return beam_mesh("roar", [{"r0": 1.5, "r1": 2.5, "h": 1.25, "e": 0.95, "streaks": 6.0, "falloff": 1.6, "base": 0.3, "rise": 0.9}])

## Sparks plus some thin rays. The shader moves them.
func spark_mesh(sparks: int, rays: int, radius: float, height: float, size: float, out: float) -> ArrayMesh:
	var key: String = "s/%d/%d/%.2f/%.2f/%.2f/%.2f" % [sparks, rays, radius, height, size, out]
	if _meshes.has(key):
		return _meshes[key]
	var rng: RandomNumberGenerator = RandomNumberGenerator.new()
	rng.seed = 415
	var b: Dictionary = _begin()
	for i: int in range(sparks + rays):
		var ray: bool = i >= sparks
		var seeds: Color = Color(rng.randf(), rng.randf(), rng.randf(), rng.randf())
		var c0: Color = Color(radius, 2.6 if ray else height, 0.06 if ray else size, 0.0 if ray else out)
		_quad(b, [Vector3(-0.5, -0.5, 0), Vector3(0.5, -0.5, 0), Vector3(0.5, 0.5, 0), Vector3(-0.5, 0.5, 0)],
			[Vector2(0, 1), Vector2(1, 1), Vector2(1, 0), Vector2(0, 0)], Vector2(1.0 if ray else 0.0, 0.0), seeds, c0)
	return _finish(key, b)

func _begin() -> Dictionary:
	return {"v": PackedVector3Array(), "uv": PackedVector2Array(), "uv2": PackedVector2Array(), "n": PackedVector3Array(), "c": PackedColorArray(), "c0": PackedFloat32Array(), "i": PackedInt32Array()}

func _quad(b: Dictionary, p: Array[Vector3], uv: Array[Vector2], uv2: Vector2, col: Color, c0: Color) -> void:
	# Typed locals share the array in the dictionary; an `as` cast would append to a copy.
	var v: PackedVector3Array = b["v"]
	var uvs: PackedVector2Array = b["uv"]
	var uv2s: PackedVector2Array = b["uv2"]
	var ns: PackedVector3Array = b["n"]
	var cs: PackedColorArray = b["c"]
	var c0s: PackedFloat32Array = b["c0"]
	var idx: PackedInt32Array = b["i"]
	var at: int = v.size()
	var n: Vector3 = Vector3(p[0].x + p[1].x, 0.0, p[0].z + p[1].z).normalized()
	if n.length_squared() < 0.5:
		n = Vector3.BACK
	for k: int in range(4):
		v.append(p[k])
		uvs.append(uv[k])
		uv2s.append(uv2)
		ns.append(n)
		cs.append(col)
		c0s.append_array(PackedFloat32Array([c0.r, c0.g, c0.b, c0.a]))
	for k: int in [0, 1, 2, 0, 2, 3]:
		idx.append(at + k)

func _finish(key: String, b: Dictionary) -> ArrayMesh:
	var m: ArrayMesh = ArrayMesh.new()
	if (b["v"] as PackedVector3Array).is_empty():
		_meshes[key] = m
		return m
	var a: Array = []
	a.resize(Mesh.ARRAY_MAX)
	a[Mesh.ARRAY_VERTEX] = b["v"]
	a[Mesh.ARRAY_NORMAL] = b["n"]
	a[Mesh.ARRAY_TEX_UV] = b["uv"]
	a[Mesh.ARRAY_TEX_UV2] = b["uv2"]
	a[Mesh.ARRAY_COLOR] = b["c"]
	a[Mesh.ARRAY_CUSTOM0] = b["c0"]
	a[Mesh.ARRAY_INDEX] = b["i"]
	m.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, a, [], {}, Mesh.ARRAY_CUSTOM_RGBA_FLOAT << Mesh.ARRAY_FORMAT_CUSTOM0_SHIFT)
	_meshes[key] = m
	return m
