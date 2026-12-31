extends Node3D
## The remastered forces inside RfEffectPlayer: their original effect ids, their pool of slots, ground and shake.
## One entry of the player is one cast. Its cast, attack and hit share one slot. Nothing is created during a cast.

signal shake(trauma: float)

const Budget: GDScript = preload("res://scripts/vfx/vfx_budget.gd")
const Lightning: GDScript = preload("res://scripts/vfx/forces/chain_lightning.gd")
const Swarm: GDScript = preload("res://scripts/vfx/forces/meteor_swarm.gd")
const Frost: GDScript = preload("res://scripts/vfx/forces/frost_nova.gd")
const Sand: GDScript = preload("res://scripts/vfx/forces/sand_storm.gd")
const Pearl: GDScript = preload("res://scripts/vfx/forces/blaze_pearl.gd")
const Wave: GDScript = preload("res://scripts/vfx/forces/raging_wave.gd")
const Venom: GDScript = preload("res://scripts/vfx/forces/venom.gd")
const Wind: GDScript = preload("res://scripts/vfx/forces/wind_blast.gd")
const LOOKS: Dictionary = {"9509": Lightning, "920B": Swarm, "9309": Frost, "9409": Sand, "9208": Pearl, "9308": Wave, "9408": Venom, "9508": Wind}

## `index` is the row in Force.dat and SkillForce.edf. The ids are level 1, add level - 1.
## `also`: a second original id for the same step. It shows the same picture.
## `contact`: seconds from the attack to each impact, for skill level 1-6 and for level 7.
## `around_caster`: the attack is around the caster, not at the target. Frost Nova has no original hit id: its hit is
## played with the attack id and the option "step".
## `flight`: metres per second to the target, for level 1-6 and for level 7. The impact then depends on the distance.
## `hit_from`: the first level that has an original hit id.
## `single`: one target. The picture follows it while it moves and takes its size.
const FORCES: Dictionary = {
	"9509": {"name": "Chain Lightning", "index": 81, "cast": 0x4F450900, "attack": 0x4FF50907, "hit": 0x4F25090E, "contact": [[0.2], [0.2]]},
	"920B": {"name": "Meteor Swarm", "index": 35, "cast": 0x4F420B00, "attack": 0x4FF20B07, "hit": 0x4F220B0E, "contact": [[0.2], [0.4]]},
	"9309": {"name": "Frost Nova", "index": 49, "cast": 0x4F430900, "attack": 0x4F430907, "also": {"cast": 0x4FF30900}, "contact": [[0.5], [0.3, 0.6, 0.8]], "around_caster": true},
	"9409": {"name": "Sand Storm", "index": 65, "cast": 0x4F440900, "attack": 0x4FF40907, "hit": 0x4F24090E, "also": {"cast": 0x4FF40900, "hit": 0x4F34090E}, "contact": [[0.25], [0.25]]},
	"9208": {"name": "Blaze Pearl", "index": 32, "cast": 0x4F420800, "attack": 0x4FF20807, "also": {"cast": 0x4FF20800}, "contact": [[1.0], [1.08]], "single": true},
	"9308": {"name": "Raging Wave", "index": 48, "cast": 0x4F430800, "attack": 0x4FF30807, "hit": 0x4F23080E, "hit_from": 7, "flight": [20.0, 15.0], "single": true},
	"9408": {"name": "Venom", "index": 64, "cast": 0x4F440800, "attack": 0x4FF40807, "hit": 0x4F24080E, "also": {"cast": 0x4FF40800}, "flight": [20.0, 20.0], "single": true},
	"9508": {"name": "Wind Blast", "index": 80, "cast": 0x4F450800, "attack": 0x4FF50807, "also": {"cast": 0x4FF50800}, "contact": [[0.2], [0.2]], "single": true},
}
const STEPS: Array[String] = ["cast", "attack", "hit"]
const LEVELS: int = 7
const FULL_EACH: int = 4          # full slots per force. More casts than this at once use the crowd version
const CROWD_EACH: int = 8
const SETUP_PER_FRAME: int = 2
const GROUND_MASK: int = 2
const PLANE_M: float = 2.2        # distance of the rays that find the slope
const GRID: int = 9               # ground heights per side, as in burst.gdshaderinc
const CELL_M: Dictionary = {"cast": 0.6, "attack": 1.75}
const BUMP_M: float = 1.3         # walls and holes do not pull the circle further than this
const AIR_M: float = 1.6          # a target higher than this above the ground is hit in the air
const BODY: Vector2 = Vector2(1.8, 0.36)     # height and radius of a person
const SHAKE_CAP: float = 0.35     # the camera rig goes to 1.0, a hard landing gives 0.24 to 0.48
const SHAKE_FADE: float = 2.4     # as in the camera rig
const SHAKE_RANGE_M: float = 40.0

var _lim: Dictionary = {}
var _slots: Array[Dictionary] = []     # {node, code, crowd, look, entry}
var _shaken: float = 0.0
var _bumps_frame: int = -1
var nodes_made: int = 0

static func find(effect_id: int) -> Dictionary:
	for code: String in FORCES:
		for step: String in STEPS:
			for ids: Dictionary in [FORCES[code], FORCES[code].get("also", {})]:
				var k: int = effect_id - int(ids.get(step, 0))
				if ids.has(step) and k >= (_hit_from(code) - 1 if step == "hit" else 0) and k < LEVELS:
					return {"code": code, "step": step, "level": k + 1}
	return {}

static func _hit_from(code: String) -> int:
	return int((FORCES[code] as Dictionary).get("hit_from", 1))

## 0 when the original has no effect for this step.
static func id_of(code: String, step: String, level: int) -> int:
	if not (FORCES[code] as Dictionary).has(step) or (step == "hit" and level < _hit_from(code)):
		return 0
	return int(FORCES[code][step]) + clampi(level, 1, LEVELS) - 1

## "" when this force has no remastered look yet.
static func code_of(force_index: int) -> String:
	for code: String in FORCES:
		if int(FORCES[code]["index"]) == force_index:
			return code
	return ""

## `distance`: metres from the caster to the target, for a force that flies.
static func contacts(code: String, level: int, distance: float) -> Array:
	var top: int = 1 if level >= LEVELS else 0
	if (FORCES[code] as Dictionary).has("flight"):
		return [distance / float(FORCES[code]["flight"][top])]
	return (FORCES[code]["contact"] as Array)[top]

static func is_single(code: String) -> bool:
	return bool((FORCES[code] as Dictionary).get("single", false))

## Height and radius of a target, from the box that also selects it. A person when it has none.
static func body_of(target: Node3D) -> Vector2:
	for area: Node in target.get_children():
		if area is Area3D:
			for c: Node in area.get_children():
				if c is CollisionShape3D and (c as CollisionShape3D).shape is BoxShape3D:
					var size: Vector3 = ((c as CollisionShape3D).shape as BoxShape3D).size
					var height: float = maxf(0.4, (c as CollisionShape3D).position.y + size.y * 0.5)
					# Wings, tails and weapons make the box wide: the body is taken as the narrow side.
					return Vector2(height, clampf(minf(size.x, size.z) * 0.4, 0.15, height * 0.6)) * target.global_basis.get_scale().y
	return BODY

static func around_caster(code: String) -> bool:
	return bool((FORCES[code] as Dictionary).get("around_caster", false))

# ---- slots ----

func apply(lim: Dictionary) -> void:
	_lim = lim
	for code: String in FORCES:
		_fill(code, false, mini(int(lim["full"]), FULL_EACH))
		_fill(code, true, CROWD_EACH)

func _fill(code: String, crowd: bool, want: int) -> void:
	var have: int = 0
	for s: Dictionary in _slots:
		have += 1 if s["code"] == code and s["crowd"] == crowd else 0
	for k: int in range(have, want):
		var n: Node3D = (LOOKS[code] as GDScript).new() as Node3D
		add_child(n)
		n.set_process(false)
		var s: Dictionary = {"node": n, "code": code, "crowd": crowd, "look": "", "entry": {}, "first": k == 0}
		n.connect(&"shake", _on_shake.bind(s))
		_slots.append(s)
		nodes_made += 4

func _look(s: Dictionary) -> String:
	return "crowd" if bool(s["crowd"]) else "%d/%d/%s" % [_lim["tier"], _lim["sparks"], _lim["war"]]

func _setup(s: Dictionary) -> void:
	s["look"] = _look(s)
	(s["node"] as Node3D).call("setup", {
		"vfx_tier": _lim["tier"], "sparks": _lim["sparks"], "war": _lim["war"], "crowd": s["crowd"], "warm": s["first"],
	})

func _process(delta: float) -> void:
	_shaken = maxf(0.0, _shaken - delta * SHAKE_FADE)
	var left: int = SETUP_PER_FRAME
	for s: Dictionary in _slots:
		if left > 0 and (s["entry"] as Dictionary).is_empty() and str(s["look"]) != _look(s):
			_setup(s)
			left -= 1

## Every slot has the meshes of the present quality level.
func is_ready() -> bool:
	for s: Dictionary in _slots:
		if str(s["look"]) != _look(s):
			return false
	return not _slots.is_empty()

func _free_slot(code: String, crowd: bool) -> Dictionary:
	var stale: Dictionary = {}
	for s: Dictionary in _slots:
		if s["code"] == code and s["crowd"] == crowd and (s["entry"] as Dictionary).is_empty():
			if str(s["look"]) == _look(s):
				return s
			stale = s
	if not stale.is_empty():
		_setup(stale)
	return stale

## Gives a new cast its slot. The mode stays the same until the cast is over.
func begin(e: Dictionary, calm: bool) -> bool:
	var mode: int = int(e["mode"])
	if mode == Budget.Mode.NONE:
		return false
	var s: Dictionary = _free_slot(str(e["code"]), false) if mode == Budget.Mode.FULL else {}
	if s.is_empty():
		mode = Budget.Mode.CROWD
		s = _free_slot(str(e["code"]), true)
	if s.is_empty():
		# An attack is never left out: the oldest one, which is nearly over, makes room.
		for x: Dictionary in _slots:
			if x["code"] == e["code"] and bool(x["crowd"]) and (s.is_empty() or float(x["entry"]["age"]) > float(s["entry"]["age"])):
				s = x
		(s["entry"] as Dictionary)["dying"] = true
		end(s["entry"])
	e["mode"] = mode
	e["locked"] = mode
	e["slot"] = s
	e["pending"] = []
	e["age"] = 0.0
	s["entry"] = e
	(s["node"] as Node3D).call("set_look", float(Budget.call("brightness", int(e["relation"]), bool(_lim["war"]), false)), calm)
	return true

func add_step(e: Dictionary, step: String, level: int, o: Dictionary) -> void:
	var p: Dictionary = {"left": float(o.get("delay", 0.0)), "step": step, "level": level, "o": o}
	if float(p["left"]) <= 0.0:
		_start(e, p)
	else:
		(e["pending"] as Array).append(p)

func _start(e: Dictionary, p: Dictionary) -> void:
	var o: Dictionary = p["o"]
	var targets: Array[Vector3] = []
	for t: Vector3 in o.get("targets", PackedVector3Array()):
		targets.append(t)
	var n: Node3D = e["slot"]["node"]
	var at: Vector3 = o["position"]
	if is_single(str(e["code"])):
		if p["step"] == "hit" and e.has("moved"):
			at = (e["xf"] as Transform3D).origin
			targets = [at]
		if p["step"] == "attack" or not e.has("sized"):
			var body: Vector2 = o.get("size", BODY)
			n.call("set_target_size", body.x, body.y)
			e["sized"] = true
	n.call("set_surface", o["normal"], o["airborne"])
	n.call("set_bumps", StringName(str(p["step"])), o["bumps"])
	n.call("play", StringName(str(p["step"])), int(p["level"]), o["source"], at, targets, int(o.get("seed", 0)))

## The target of a single target force has moved.
func move(e: Dictionary, at: Vector3) -> void:
	var s: Dictionary = e.get("slot", {})
	if is_single(str(e["code"])) and not s.is_empty() and is_same(s["entry"], e):
		e["moved"] = true
		(s["node"] as Node3D).call("update_target", at)

## Moves one cast forward. False when it is over.
func step(e: Dictionary, delta: float) -> bool:
	if bool(e["dying"]):
		return false
	e["age"] = float(e["age"]) + delta
	var waiting: Array = e["pending"]
	for i: int in range(waiting.size() - 1, -1, -1):
		waiting[i]["left"] = float(waiting[i]["left"]) - delta
		if float(waiting[i]["left"]) <= 0.0:
			_start(e, waiting[i])
			waiting.remove_at(i)
	return not waiting.is_empty() or bool((e["slot"]["node"] as Node3D).get("_active"))

func end(e: Dictionary) -> void:
	var s: Dictionary = e.get("slot", {})
	if not s.is_empty() and is_same(s["entry"], e):
		s["entry"] = {}
		(s["node"] as Node3D).call("stop")

# ---- ground ----

## Fills in what a step needs: its point on the ground, the slope and bumps there, and whether it is in the air.
## Everything is in the options, so the scene recorder repeats exactly this.
func complete(step_name: String, options: Dictionary) -> Dictionary:
	var o: Dictionary = options.duplicate()
	if not o.has("position"):
		o["position"] = Vector3.ZERO
	if not o.has("source"):
		o["source"] = o["position"]
	if o.has("normal"):
		return o
	var key: String = "source" if step_name == "cast" else "position"
	var at: Vector3 = o[key]
	var mid: float = _ground_y(at, AIR_M + 0.4)
	o["airborne"] = is_nan(mid)
	o["normal"] = Vector3.UP
	var bumps: PackedFloat32Array = PackedFloat32Array()
	bumps.resize(GRID * GRID)
	o["bumps"] = bumps
	if is_nan(mid):
		return o
	at.y = mid
	o[key] = at
	var tilt: Vector2 = Vector2(_tilt(at, Vector3.RIGHT), _tilt(at, Vector3.BACK))
	o["normal"] = Vector3(-tilt.x, 1.0, -tilt.y).normalized()
	if step_name != "hit" and _may_measure(int(o.get("relation", Budget.Relation.OTHER))):
		for i: int in range(GRID * GRID):
			var d: Vector3 = Vector3(i % GRID - GRID / 2, 0, i / GRID - GRID / 2) * float(CELL_M[step_name])
			var plane: float = at.y + d.x * tilt.x + d.z * tilt.y
			var y: float = _ground_y(Vector3(at.x + d.x, plane, at.z + d.z), PLANE_M)
			bumps[i] = clampf(y - plane, -BUMP_M, BUMP_M) if not is_nan(y) else 0.0
		o["bumps"] = bumps
	return o

## 81 rays. Always for the own force, but only once per frame for all others together, and not in war: they get the plain slope.
func _may_measure(relation: int) -> bool:
	if relation == Budget.Relation.SELF:
		return true
	var frame: int = Engine.get_process_frames()
	if bool(_lim["war"]) or frame == _bumps_frame:
		return false
	_bumps_frame = frame
	return true

## Rise per metre along one direction, from both sides. A wall, step or hole on one side does not count.
func _tilt(at: Vector3, dir: Vector3) -> float:
	var sum: float = 0.0
	var n: int = 0
	for side: float in [-1.0, 1.0]:
		var y: float = _ground_y(at + dir * side * PLANE_M, PLANE_M)
		if not is_nan(y):
			sum += (y - at.y) * side / PLANE_M
			n += 1
	return sum / float(n) if n > 0 else 0.0

func _ground_y(p: Vector3, down: float) -> float:
	var space: PhysicsDirectSpaceState3D = get_world_3d().direct_space_state
	if space == null:
		return NAN
	var q: PhysicsRayQueryParameters3D = PhysicsRayQueryParameters3D.create(p + Vector3.UP * PLANE_M, p + Vector3.DOWN * down, GROUND_MASK)
	var hit: Dictionary = space.intersect_ray(q)
	return (hit["position"] as Vector3).y if not hit.is_empty() else NAN

# ---- shake ----

## The original strengths (1.5 to 10) are far too strong for this camera, so they are pressed together and capped.
func _on_shake(strength: float, _seconds: float, s: Dictionary) -> void:
	var e: Dictionary = s["entry"]
	if e.is_empty():
		return
	var own: bool = int(e["relation"]) == Budget.Relation.SELF
	if bool(_lim["war"]) and not own:
		return
	var near: float = clampf(1.0 - float(e["distance"]) / SHAKE_RANGE_M, 0.0, 1.0)
	var add: float = minf(0.11 * sqrt(strength) * near * (1.0 if own else 0.6), SHAKE_CAP - _shaken)
	if add > 0.005:
		_shaken += add
		shake.emit(add)
