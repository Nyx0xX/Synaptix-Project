extends Node
## Chat command `%vfx aura ...`: shows the remastered auras for judging. DEMO, not live: the server does not
## send archon, council or race skill states yet. Never runs by itself, and only in debug builds.
##
##   %vfx aura archon|vice|atk|def|sup [acc|bel|cora]     on yourself
##   %vfx aura protect|roar|both [acc|bel|cora]           race skills on yourself (with the Support aura)
##   %vfx aura row [acc|bel|cora]                         the five ranks side by side in front of you
##   %vfx aura war                                        27 council members in the 500 player test (F5)
##   %vfx aura off
##
## `%vfx force bolt|meteor|ice|sand|pearl|wave|venom|wind [1-7] [two|other]`: the force 9 m in front of you, without a target. Ice is around you.
##   two = two casts next to each other. other = as another player casts it (dimmer).

const Budget: GDScript = preload("res://scripts/vfx/vfx_budget.gd")
const ForceStage: GDScript = preload("res://scripts/vfx/forces/force_stage.gd")
const Parts: GDScript = preload("res://scripts/vfx/rf_vfx_parts.gd")
const NOTE: String = "DEMO, not live: "
const AURA_ID: Dictionary = {"acc": 0x11F40160, "bel": 0x11F70160, "cor": 0x11F90160}
const PROTECT_ID: Dictionary = {"acc": 0x3F6F1FF0, "bel": 0x3F6F1F70, "cor": 0x3F6F1FB0}
const ROAR_ID: Dictionary = {"acc": 0x3F6F2010, "bel": 0x3F6F1F90, "cor": 0x3F6F1FD0}
const BODIES: Dictionary = {"acc": "accretia_default.glb", "bel": "belmale_default.glb", "cor": "cormale_default.glb"}

var effects: Node3D = null
var player: Node3D = null
var crowd: Node3D = null
var _handles: Array[int] = []
var _bodies: Array[Node3D] = []
var _war: Dictionary = {}              # handle -> crowd index

func run(args: String) -> bool:
	if not OS.is_debug_build() or effects == null or not bool(effects.get("ok")):
		ClientSession.push_system_chat("Aura demo is not available.", "SYSTEM")
		return false
	var a: PackedStringArray = args.to_lower().split(" ", false)
	if a[0] == "force":
		return _force(a)
	var what: String = a[1] if a.size() > 1 else ""
	var race: String = _race(a[2] if a.size() > 2 else "")
	if what == "off":
		clear()
		ClientSession.push_system_chat("Aura demo off.", "SYSTEM")
		return true
	if what in Parts.RANKS:
		clear()
		_aura(player, race, what, Budget.Relation.SELF)
	elif what in ["protect", "roar", "both"]:
		clear()
		_aura(player, race, "sup", Budget.Relation.SELF)
		if what != "roar":
			_play(int(PROTECT_ID[race]), player, Budget.Relation.SELF)
		if what != "protect":
			_play(int(ROAR_ID[race]), player, Budget.Relation.SELF)
	elif what == "row":
		clear()
		_row(race)
	elif what == "war":
		clear()
		_war_start()
	else:
		ClientSession.push_system_chat("Usage: %vfx aura archon|vice|atk|def|sup|protect|roar|both|row [acc|bel|cora], war, off", "SYSTEM")
		return false
	ClientSession.push_system_chat(NOTE + "aura %s" % " ".join(a.slice(1)), "SYSTEM")
	return true

func _force(a: PackedStringArray) -> bool:
	var code: String = {"bolt": "9509", "meteor": "920B", "ice": "9309", "sand": "9409", "pearl": "9208", "wave": "9308", "venom": "9408", "wind": "9508"}.get(a[1] if a.size() > 1 else "", "")
	if code.is_empty():
		ClientSession.push_system_chat("Usage: %vfx force bolt|meteor|ice|sand|pearl|wave|venom|wind [1-7] [two|other]", "SYSTEM")
		return false
	var level: int = clampi(int(a[2]), 1, 7) if a.size() > 2 and a[2].is_valid_int() else 7
	var relation: int = Budget.Relation.OTHER if "other" in a else Budget.Relation.SELF
	var fwd: Vector3 = -player.global_basis.z
	for side: float in ([-1.0, 1.0] if "two" in a else [0.0]):
		var near: bool = ForceStage.around_caster(code)
		var from: Vector3 = player.global_position + (player.global_basis.x * side * 6.0 if near else Vector3.ZERO)
		var p: Vector3 = player.global_position + fwd * (4.5 if near else 9.0) + player.global_basis.x * side * 6.0
		var hit: Dictionary = player.get_world_3d().direct_space_state.intersect_ray(PhysicsRayQueryParameters3D.create(p + Vector3.UP * 6.0, p + Vector3.DOWN * 20.0, 2))
		p = hit.get("position", p)
		var key: int = int(effects.call("cast_force", code, level, from, p, relation))
		effects.call("hit_force", code, level, from, PackedVector3Array([p]), relation, key)
	ClientSession.push_system_chat(NOTE + "%s level %d" % [ForceStage.FORCES[code]["name"], level], "SYSTEM")
	return true

func clear() -> void:
	for h: int in _handles:
		effects.call("stop", h)
	_handles.clear()
	_war.clear()
	for b: Node3D in _bodies:
		if is_instance_valid(b):
			b.queue_free()
	_bodies.clear()

func _race(s: String) -> String:
	if s.is_empty():
		s = str(ClientSession.local_preset_code)
	s = s.to_lower()
	return "acc" if s.begins_with("a") else ("cor" if s.begins_with("c") else "bel")

func _play(id: int, anchor: Node3D, relation: int, council_type: int = 0) -> int:
	var h: int = int(effects.call("play", id, anchor, {"relation": relation, "council_type": council_type}))
	if h != 0 and not h in _handles:
		_handles.append(h)
	return h

func _aura(anchor: Node3D, race: String, rank: String, relation: int) -> int:
	return _play(int(AURA_ID[race]) + (0 if rank == "archon" else 1), anchor, relation, Parts.COUNCIL_RANKS.find(rank))

func _row(race: String) -> void:
	var fwd: Vector3 = -player.global_basis.z
	var right: Vector3 = player.global_basis.x
	var space: PhysicsDirectSpaceState3D = player.get_world_3d().direct_space_state
	var order: Array[String] = ["atk", "def", "archon", "vice", "sup"]
	var paths: Dictionary = MapLoader.resolve_asset_glb_paths("characters", str(BODIES[race]))
	for i: int in range(order.size()):
		var n: Node3D = Node3D.new()
		n.name = "AuraDemo_%s" % order[i]
		effects.add_child(n)
		_bodies.append(n)
		var p: Vector3 = player.global_position + fwd * 9.0 + right * (float(i) - 2.0) * 4.4
		var hit: Dictionary = space.intersect_ray(PhysicsRayQueryParameters3D.create(p + Vector3.UP * 6.0, p + Vector3.DOWN * 20.0, 2))
		n.global_transform = Transform3D(Basis(Vector3.UP, player.global_rotation.y + PI), hit.get("position", p) as Vector3)
		var body: Node3D = MapLoader.load_glb_scene_static(str(paths["res"]), str(paths["abs"]))
		if body != null:
			n.add_child(body)
			for ap: Node in body.find_children("*", "AnimationPlayer", true, false):
				for clip: String in (ap as AnimationPlayer).get_animation_list():
					if "idle" in clip.to_lower() or "stand" in clip.to_lower() or "stop" in clip.to_lower():
						(ap as AnimationPlayer).play(clip)
						break
		_aura(n, race, order[i], Budget.Relation.OTHER)

func _war_start() -> void:
	if not bool(crowd.get("simulation_active")):
		crowd.call("start_500_chip_war_simulation", player.global_position)
	var fac: PackedInt32Array = crowd.get("_sim_factions")
	for i: int in range(mini(27, fac.size())):
		var race: String = ["bel", "cor", "acc"][fac[i]]
		var rank: String = Parts.COUNCIL_RANKS[i / 3]
		_war[_aura(null, race, rank, Budget.Relation.OTHER)] = i
		if rank == "sup":
			_war[_play(int(PROTECT_ID[race]), null, Budget.Relation.OTHER)] = i
	_process(0.0)

func _process(_delta: float) -> void:
	if _war.is_empty():
		return
	if not bool(crowd.get("simulation_active")):
		clear()
		return
	var pos: PackedVector3Array = crowd.get("_sim_pos")
	for h: int in _war:
		effects.call("set_effect_position", h, pos[int(_war[h])])
