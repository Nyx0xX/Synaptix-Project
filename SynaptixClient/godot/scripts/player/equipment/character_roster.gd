extends Node
## People in the world: other players in their real armour, and the own character's worn gear.
## Child of LiveActorDirector. Other players keep using CombatDirector's actor table (targeting, radar, HUD);
## this only gives their actor a body and moves it. Data: `ClientSession.players` (CONTRACT_F1_F2.md section 6)
## and `ClientSession.equipment_items`. Until the core sends player data, the stand-in of the core stays.

const Builder: GDScript = preload("res://scripts/player/equipment/character_builder.gd")
const Items: GDScript = preload("res://scripts/ui/items/item_library.gd")
## The upgrade word of an item without talics.
const NO_UPGRADE: int = 0x0FFFFFFF
const PRESETS: Array[String] = ["BM", "BF", "CM", "CF", "AA"]
const FACTIONS: Array[String] = ["bellato", "cora", "accretia"]
const NOTHING: int = 65535
const BUILDS_PER_FRAME: int = 1
const CHECK_SEC: float = 0.4
const RUN_SPEED: float = 4.0
const SNAP_M: float = 6.0
## Full bodies at once, by graphics preset; presets not listed have no limit and no distance savings.
const BUDGET: Dictionary = {"LOW": 24, "MEDIUM": 40, "HIGH": 64}
const FAR_SHADOW_M: float = 30.0
const FAR_STILL_M: float = 60.0

var _combat: Node = null
var _known: Dictionary = {} # serial -> entry
var _own: Node = null
var _own_has_gear: bool = false
var _check_left: float = 0.0


func setup(combat: Node) -> void:
	_combat = combat
	# The race bodies are needed by the first stranger: load them beside the game.
	for race_sex: int in range(PRESETS.size()):
		var path: String = Builder.call("body_path", race_sex)
		if ResourceLoader.exists(path):
			ResourceLoader.load_threaded_request(path)
	for pair: Array in [["player_seen", _on_player], ["player_changed", _on_player], ["player_gone", _on_gone]]:
		if ClientSession.has_signal(str(pair[0])):
			ClientSession.connect(str(pair[0]), pair[1] as Callable)
	ClientSession.remote_actor_moved.connect(_on_moved)
	ClientSession.equipment_changed.connect(func(_items: Array) -> void:
		_own_has_gear = true
		_dress_own()
	)
	if ClientSession.has_signal("actor_died"):
		ClientSession.connect("actor_died", _on_died)
	ClientSession.entered_field.connect(func(_w: int, _m: int, _p: Vector3) -> void: clear())
	ClientSession.left_field.connect(func() -> void:
		clear()
		_own_has_gear = false
	)


func clear() -> void:
	_known.clear() # The actors and their bodies are freed by CombatDirector.


## How many people have a full body now.
func dressed_count() -> int:
	var total: int = 0
	for entry: Dictionary in _known.values():
		if is_instance_valid(entry.get("body")) and (entry["body"] as Node3D).visible:
			total += 1
	return total


func _entry(serial: int) -> Dictionary:
	if not _known.has(serial):
		_known[serial] = {"info": {}, "body": null, "builder": null, "dirty": false, "goal": null,
			"speed": RUN_SPEED, "last_ms": 0, "last_pos": Vector3.ZERO, "dead": false}
	return _known[serial]


func _on_player(player: Dictionary) -> void:
	var serial: int = int(player.get("serial", 0))
	if serial == 0:
		return
	var entry: Dictionary = _entry(serial)
	entry["info"] = player.duplicate(true)
	entry["dirty"] = true
	_check_left = 0.0


func _on_gone(serial: int, _reason: int) -> void:
	if not _known.has(serial):
		return
	_known.erase(serial)
	_combat.remove_live_actor(serial)
	_leave_crowd(serial)


## CombatDirector draws people beyond its node limit as a simple crowd; a full body replaces that.
func _leave_crowd(serial: int) -> void:
	var path: Variant = _combat.get("crowd_manager_path")
	var crowd: Node = _combat.get_node_or_null(path as NodePath) if path is NodePath else null
	if crowd != null and crowd.has_method("remove_live_overflow_actor"):
		crowd.call("remove_live_overflow_actor", serial)


func _on_died(serial: int) -> void:
	if _known.has(serial):
		_known[serial]["dead"] = true
		_known[serial]["goal"] = null
		_play(_known[serial], &"Death")


func _on_moved(serial: int, _net: int, pos: Vector3, has_target: bool, target_xz: Vector2, is_monster: bool) -> void:
	if is_monster or not _known.has(serial):
		return
	var entry: Dictionary = _known[serial]
	var now: int = Time.get_ticks_msec()
	var seconds: float = float(now - int(entry["last_ms"])) / 1000.0
	var travelled: float = (entry["last_pos"] as Vector3).distance_to(pos)
	if seconds > 0.05 and seconds < 1.5 and travelled > 0.05:
		entry["speed"] = clampf(travelled / seconds, 1.0, 12.0)
	entry["last_ms"] = now
	entry["last_pos"] = pos
	entry["goal"] = Vector3(target_xz.x, pos.y, target_xz.y) if has_target else null
	entry["dead"] = false
	# CombatDirector has just put the actor on `pos`: the body keeps its place and glides after it.
	var body: Node3D = entry.get("body") as Node3D if is_instance_valid(entry.get("body")) else null
	var root: Node3D = _combat.get_actor_node(serial)
	if body == null or root == null or not entry.has("shown_at"):
		return
	var offset: Vector3 = (entry["shown_at"] as Vector3) - root.global_position
	offset.y = 0.0
	body.position = offset if offset.length() < SNAP_M else Vector3.ZERO


func _process(delta: float) -> void:
	_check_left -= delta
	if _check_left <= 0.0:
		_check_left = CHECK_SEC
		_dress_own()
		_apply_budget()
	var built: int = 0
	for serial: int in _known:
		var entry: Dictionary = _known[serial]
		if not is_instance_valid(entry.get("body")):
			if built >= BUILDS_PER_FRAME or not bool(entry.get("wanted", true)):
				continue
			if not _build(serial, entry):
				continue
			built += 1
		if bool(entry["dirty"]):
			_wear(serial, entry)
		_walk(serial, entry, delta)


func _build(serial: int, entry: Dictionary) -> bool:
	var info: Dictionary = entry["info"]
	var race_sex: int = int(info.get("race_code", -1))
	if race_sex < 0 or race_sex >= PRESETS.size():
		return false
	var root: Node3D = _combat.get_actor_node(serial)
	if root == null:
		# No actor yet (seen but not moved, or past the core's node limit): make it the way the core does.
		var pos: Vector3 = entry["last_pos"] if int(entry["last_ms"]) > 0 else info.get("pos", Vector3.ZERO)
		_combat.call("_create_or_update_actor", serial, int(info.get("net_index", 0)), "COLONIST #%d" % serial, 65,
			false, false, 40000, pos, 4, ThemeManager.get_color("accent_secondary"))
		root = _combat.get_actor_node(serial)
		if root == null:
			return false
	_leave_crowd(serial)
	var body: Node3D = Builder.call("_scene", Builder.call("body_path", race_sex)) as Node3D
	if body == null:
		return false
	body.name = "PlayerBody"
	root.add_child(body)
	var builder: Node = Builder.new()
	body.add_child(builder)
	if not bool(builder.call("bind", body)):
		body.queue_free()
		return false
	for child: Node in root.get_children():
		if child is MeshInstance3D and (child as MeshInstance3D).mesh is CapsuleMesh:
			(child as MeshInstance3D).visible = false
	entry["body"] = body
	entry["builder"] = builder
	entry["race_sex"] = race_sex
	entry["player"] = _animations(body)
	entry["dirty"] = true
	entry["shown_at"] = root.global_position
	var player: AnimationPlayer = entry["player"]
	for clip: StringName in [&"Idle", &"Walk", &"Run"]:
		if player != null and player.has_animation(clip):
			player.get_animation(clip).loop_mode = Animation.LOOP_LINEAR
	_play(entry, &"Idle")
	return true


func _wear(serial: int, entry: Dictionary) -> void:
	entry["dirty"] = false
	var info: Dictionary = entry["info"]
	if int(info.get("race_code", entry["race_sex"])) != int(entry["race_sex"]):
		(entry["body"] as Node3D).queue_free()
		entry["body"] = null
		entry.erase("watch")
		entry.erase("seen")
		return
	var gear: Dictionary = {}
	var parts: Array = info.get("parts", [])
	for table: int in range(parts.size()):
		var row: int = int((parts[table] as Dictionary).get("part_index", NOTHING))
		if row != NOTHING and row >= 0:
			gear[table] = row
	var levels: Dictionary = {}
	for table: int in gear:
		levels[table] = int((parts[table] as Dictionary).get("level", 0))
	(entry["builder"] as Node).call("wear", {
		"race_sex": entry["race_sex"],
		"looks": Builder.call("looks_from_wire", int(info.get("face", 0)), int(info.get("hair", 0))),
		"gear": gear,
		"levels": levels,
		"mount": int(info.get("mount", -1)),
	})
	_name_actor(serial, info)


## The name plate: the theme's world text composes it from these facts.
func _name_actor(serial: int, info: Dictionary) -> void:
	# A core that knows player names writes them itself; ask it, so that it also does for an actor made here.
	if _combat.has_method("_on_player_changed"):
		_combat.call("_on_player_changed", info)
		return
	var shown: String = str(info.get("name", ""))
	var root: Node3D = _combat.get_actor_node(serial)
	if shown == "" or root == null:
		return
	var race: int = int(info.get("race_code", 0)) >> 1
	var enemy: bool = FACTIONS[clampi(race, 0, 2)] != str(ThemeManager.active_race_id)
	var tag: Label3D = root.get_node_or_null("Nameplate3D") as Label3D
	if tag != null:
		tag.text = shown
		tag.modulate = ThemeManager.get_color("faction_" + FACTIONS[clampi(race, 0, 2)])
		tag.set_meta("rf_actor", {"serial": serial, "kind": "player", "name": shown, "enemy": enemy})
	var actors: Dictionary = _combat.get("_actors")
	if actors.has(serial):
		actors[serial]["name"] = shown
		actors[serial]["kind"] = "player"


func _walk(serial: int, entry: Dictionary, delta: float) -> void:
	var body: Node3D = entry["body"] as Node3D
	var root: Node3D = _combat.get_actor_node(serial)
	if root == null or body == null or bool(entry["dead"]):
		return
	var moving: bool = false
	var heading: Vector3 = Vector3.ZERO
	if entry["goal"] != null:
		var diff: Vector3 = (entry["goal"] as Vector3) - root.global_position
		diff.y = 0.0
		if diff.length() > 0.15:
			moving = true
			heading = diff
			root.global_position += diff.normalized() * minf(diff.length(), float(entry["speed"]) * delta)
			MonsterMotor.snap_to_ground(root, _combat.get_world_3d(), delta, 10.0, false)
	if body.position.length() > 0.05:
		moving = true
		if heading == Vector3.ZERO:
			heading = -body.position
		body.position = body.position.move_toward(Vector3.ZERO, maxf(float(entry["speed"]), body.position.length() * 4.0) * delta)
	if heading.length() > 0.05:
		body.rotation.y = lerp_angle(body.rotation.y, atan2(-heading.x, -heading.z), clampf(delta * 10.0, 0.0, 1.0))
	entry["shown_at"] = body.global_position
	_play(entry, (&"Run" if float(entry["speed"]) > 2.5 else &"Walk") if moving else &"Idle")


static func _animations(body: Node3D) -> AnimationPlayer:
	var found: Array[Node] = body.find_children("*", "AnimationPlayer", true, false)
	return null if found.is_empty() else found[0] as AnimationPlayer


func _play(entry: Dictionary, clip: StringName) -> void:
	if not is_instance_valid(entry.get("body")):
		return
	var player: AnimationPlayer = entry.get("player")
	if player != null and player.has_animation(clip) and player.assigned_animation != clip:
		player.play(clip, 0.16)


## Below ULTRA only the nearest get a full body, and far ones lose shadows, then motion.
## ULTRA, EXTREME and custom settings keep everything.
func _apply_budget() -> void:
	if _known.is_empty():
		return
	var preset: String = str(GraphicsSettings.get_active_preset_id()).to_upper()
	var limit: int = int(BUDGET.get(preset, 0))
	var here: Vector3 = ClientSession.local_godot_pos
	var order: Array = _known.keys()
	var distance: Dictionary = {}
	for serial: int in order:
		var root: Node3D = _combat.get_actor_node(serial)
		distance[serial] = here.distance_to(root.global_position) if root != null else 1.0e9
	order.sort_custom(func(a: int, b: int) -> bool: return distance[a] < distance[b])
	for i: int in range(order.size()):
		var entry: Dictionary = _known[order[i]]
		var full: bool = limit == 0 or i < limit
		entry["wanted"] = full
		if not is_instance_valid(entry.get("body")):
			continue
		var body: Node3D = entry["body"] as Node3D
		body.visible = full
		var root: Node3D = _combat.get_actor_node(order[i])
		if root != null:
			for child: Node in root.get_children():
				if child is MeshInstance3D and (child as MeshInstance3D).mesh is CapsuleMesh:
					(child as MeshInstance3D).visible = not full
		(entry["builder"] as Node).call("set_shadows", limit == 0 or float(distance[order[i]]) < FAR_SHADOW_M)
		var player: AnimationPlayer = entry.get("player")
		if player != null:
			entry["moves"] = full and (limit == 0 or float(distance[order[i]]) < FAR_STILL_M)
			player.active = bool(entry["moves"]) and bool(entry.get("seen", true))
			if not entry.has("watch"):
				_watch(entry, body)


## A body nobody sees is not animated. The box is wider than the body, so that its shadow is counted too.
func _watch(entry: Dictionary, body: Node3D) -> void:
	var watch: VisibleOnScreenNotifier3D = VisibleOnScreenNotifier3D.new()
	watch.aabb = AABB(Vector3(-2.0, -0.5, -2.0), Vector3(4.0, 3.5, 4.0))
	var seen: Callable = func(on: bool) -> void:
		entry["seen"] = on
		var player: AnimationPlayer = entry.get("player")
		if is_instance_valid(player):
			player.active = on and bool(entry.get("moves", true))
	watch.screen_entered.connect(seen.bind(true))
	watch.screen_exited.connect(seen.bind(false))
	body.add_child(watch)
	entry["watch"] = watch


## The own character wears what the server says it wears.
func _dress_own() -> void:
	if not _own_has_gear or ClientSession.active_phase != "in_world_active":
		return
	var scene: Node = get_tree().current_scene
	var player: Node = scene.get_node_or_null("LocalPlayer") if scene != null else null
	var body: Node3D = player.find_child("RiggedCharacter", true, false) as Node3D if player != null else null
	var race_sex: int = PRESETS.find(ClientSession.local_preset_code)
	if body == null or race_sex < 0 or body.is_queued_for_deletion():
		return
	if not is_instance_valid(_own) or _own.call("bound_to") != body:
		_own = Builder.new()
		body.add_child(_own)
		if not bool(_own.call("bind", body)):
			return
	var gear: Dictionary = {}
	var levels: Dictionary = {}
	var upgrades: Dictionary = {}
	for item: Dictionary in ClientSession.equipment_items:
		var part: int = int(item.get("part", -1))
		if part >= 0 and part <= 7:
			gear[part] = int(item.get("item_index", -1))
			upgrades[part] = int(item.get("upgrade", NO_UPGRADE))
			levels[part] = (Items.call("talics", upgrades[part]) as PackedInt32Array).size()
	var shape: int = 0
	for entry: Variant in ClientSession.cached_characters:
		if entry is Dictionary and str((entry as Dictionary).get("name", "")) == ClientSession.local_char_name:
			shape = int((entry as Dictionary).get("base_shape", 0))
	_own.call("wear", {"race_sex": race_sex, "looks": Builder.call("looks_from_shape", shape), "gear": gear,
		"levels": levels, "upgrades": upgrades})
	# The weapon in the hand is now the worn one, not the preview weapon of the core.
	for weapon: Node in player.find_children("AuthenticRFWeapon*", "Node3D", true, false):
		(weapon as Node3D).visible = false
