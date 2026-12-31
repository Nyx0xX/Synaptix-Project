extends Node
## Draws a recorded scene again without interface, input, combat rules or network.
## Start options, after "--": --replay-scene=<file> --replay-speed=0.5 --replay-camera=recorded|orbit
##   --replay-orbit=<distance>,<height>,<degrees per second>  --replay-mark=<file that receives the start frame>

const TapeDir: String = "user://scene_tapes"
const WARM_FRAMES: int = 150      # shaders, streamed textures, sky and anti-aliasing settle before the scene starts
const JUMP_M: float = 6.0         # a longer step than this between two frames is a teleport

var client: Node3D = null

var _head: Dictionary = {}
var _frames: Array = []
var _events: Array = []
var _models: Dictionary = {}      # recorded id -> {root, parts}
var _defs: Dictionary = {}
var _handles: Dictionary = {}
var _args: Dictionary = {}
var _player: CharacterBody3D = null
var _skel: Skeleton3D = null
var _camera: Camera3D = null
var _director: Node3D = null
var _atmosphere: Node = null
var _stage: Node3D = null
var _i: int = 0
var _next_event: int = 0
var _t: float = 0.0
var _wait: int = 0
var _playing: bool = false
var _failed: bool = false

func _fail(text: String) -> void:
	_failed = true
	push_error("SceneReplay: " + text)
	print("SCENE_REPLAY_FAILED ", text)
	get_tree().quit.call_deferred(1)

func prepare(path: String) -> void:
	process_priority = -1000      # everything that follows the player must see this frame's position
	for a: String in OS.get_cmdline_args() + OS.get_cmdline_user_args():
		if a.begins_with("--replay-") and "=" in a:
			_args[a.get_slice("=", 0).trim_prefix("--replay-")] = a.substr(a.find("=") + 1)
	if path == "latest":
		var names: PackedStringArray = DirAccess.get_files_at(TapeDir)
		names.sort()
		path = TapeDir.path_join(names[names.size() - 1]) if not names.is_empty() else ""
	var f: FileAccess = FileAccess.open(path, FileAccess.READ)
	if f == null:
		_fail("cannot open '%s'" % path)
		return
	while f.get_position() + 4 < f.get_length():
		var size: int = f.get_32()
		if f.get_position() + size > f.get_length():
			break      # the game was closed while recording: use everything before that
		f.seek(f.get_position() - 4)
		var rec: Variant = f.get_var()
		if typeof(rec) != TYPE_ARRAY or (rec as Array).is_empty():
			break
		var r: Array = rec
		match str(r[0]):
			"head": _head = r[1]
			"frame": _frames.append(r)
			"model": _defs[r[1]] = r[2]
			"event": _events.append(r)
	f.close()
	if int(_head.get("version", 0)) != 1 or _frames.size() < 2:
		_fail("'%s' is empty or from another version" % path)
		return
	ClientSession.active_map_name = str(_head["map"])
	ClientSession.local_preset_code = str(_head["preset"])
	ClientSession.active_weapon_id = str(_head["weapon"][0])
	ClientSession.active_weapon_name = str(_head["weapon"][1])
	ClientSession.active_weapon_glb = str(_head["weapon"][2])
	ClientSession.armor_slot_tiers = (_head["armor"] as Dictionary).duplicate()
	ClientSession.set_talic_tier_index(int(_head["talic"]))

func start() -> void:
	if _failed:
		return
	_player = client.get_node("LocalPlayer") as CharacterBody3D
	_director = client.get("_combat_director") as Node3D
	_atmosphere = client.get("_atmosphere") as Node
	_camera = client.get("_camera") as Camera3D
	var rig: Node = client.get_node("RfCameraRig")
	for n: Node in [_player, _director, rig]:
		n.set_process(false)
		n.set_physics_process(false)
		n.set_process_input(false)
		n.set_process_unhandled_input(false)
		n.set_process_unhandled_key_input(false)
	_player.physics_interpolation_mode = Node.PHYSICS_INTERPOLATION_MODE_OFF
	var ap: AnimationPlayer = _player.get("_anim_player") as AnimationPlayer
	if ap != null:
		ap.active = false
	var pose_mod: SkeletonModifier3D = _player.call("get_pose_modifier") as SkeletonModifier3D
	if pose_mod != null:
		pose_mod.active = false
	_skel = client.call("_find_skeleton_recursive", _player.call("get_visual_mount_root")) as Skeleton3D
	for key: StringName in (_head["extras"] as Dictionary):
		_add_extra(key, _head["extras"][key])
	_stage = Node3D.new()
	_stage.name = "SceneReplayModels"
	_stage.physics_interpolation_mode = Node.PHYSICS_INTERPOLATION_MODE_OFF
	client.add_child(_stage)
	for id: int in _defs:
		_build(id, _defs[id])
	get_tree().node_added.connect(_strip_ui)
	for n: Node in get_tree().root.find_children("*", "", true, false):
		_strip_ui(n)
	Input.mouse_mode = Input.MOUSE_MODE_HIDDEN
	_restore_sky()

func _add_extra(key: StringName, saved: Array) -> void:
	var parents: Dictionary = {
		&"_shield_instance_node": client.get("_offhand_mount_node"), &"_booster_instance_node": client.get("_back_mount_node"),
		&"_mount_instance_node": _player, &"_corpus_armor_node": client.get("_mounted_char_node"),
	}
	var scene: Node3D = MapLoader.load_glb_scene_static(str(saved[0]), ProjectSettings.globalize_path(str(saved[0])))
	if scene != null and parents[key] != null:
		(parents[key] as Node3D).add_child(scene)
		scene.transform = saved[1]

func _strip_ui(n: Node) -> void:
	if n is CanvasLayer:
		(n as CanvasLayer).visible = false
		if not (n as CanvasLayer).visibility_changed.is_connected(_keep_hidden.bind(n)):
			(n as CanvasLayer).visibility_changed.connect(_keep_hidden.bind(n))
	elif n is Label3D:
		(n as Label3D).layers = 0
	elif n is Control and n.get_parent() == get_tree().root:
		(n as Control).visible = false

func _keep_hidden(layer: CanvasLayer) -> void:
	if layer.visible:
		layer.set_deferred("visible", false)

func _build(id: int, saved: Array) -> void:
	var root: Node3D = Node3D.new()
	root.visible = false
	_stage.add_child(root)
	var parts: Array[Dictionary] = []
	for s: Array in saved:
		var scene: Node3D = MapLoader.load_glb_scene_static(str(s[0]), ProjectSettings.globalize_path(str(s[0])))
		if scene == null:
			push_warning("SceneReplay: model is missing: %s" % s[0])
			parts.append({})
			continue
		root.add_child(scene)
		scene.transform = s[1]
		var ap: AnimationPlayer = client.call("_find_animation_player_recursive", scene) as AnimationPlayer
		if ap != null:
			ap.callback_mode_process = AnimationMixer.ANIMATION_CALLBACK_MODE_PROCESS_MANUAL
		parts.append({"ap": ap, "skel": client.call("_find_skeleton_recursive", scene)})
	_models[id] = {"root": root, "parts": parts}

func _restore_sky() -> void:
	var a: Node = _atmosphere
	if bool(a.call("is_procedural_active")) != bool(_head["sky"]):
		a.call("set_procedural", bool(_head["sky"]))
	var sky: Node = client.get("_sky_controller") as Node
	if not bool(_head["sky"]):
		for k: int in range(int(sky.call("get_variant_count"))):
			if int(sky.get("active_sky_index")) == int(_head["classic_sky"]):
				break
			sky.call("cycle_sky_dome_variant")
	var war: Array = _head["war"]
	if int(war[0]) > 0:
		a.call("preview_chip_war", int(war[0]), int(war[1]))
		a.set("_war_age", war[2])
		a.set("_war_pull", war[3])
	_set_weather(_head["weather"])
	a.set("_wind_uv", _head["wind_uv"])
	a.set("_wet", _head["wet"])
	a.set("_snow_cover", _head["snow"])
	_set_day(float(_head["day"]))
	a.call("set_clock_speed", float(_head["clock_speed"]))

func _set_day(day: float) -> void:
	if float(_atmosphere.get("_war_pull")) <= 0.0:
		_atmosphere.call("set_world_time", day, float(_head["day_length"]), false)

func _set_weather(w: Array) -> void:
	var a: Node = _atmosphere
	a.set("_weather_mode", 1)      # pinned: the schedule may not change it
	a.set("_state_id", StringName(str(w[0])))
	a.set("_pinned_id", StringName(str(w[0])))
	var keys: Array[StringName] = [&"_w_from", &"_w_to", &"_w_base", &"_w_time", &"_w_span"]
	for k: int in range(keys.size()):
		a.set(keys[k], w[k + 1])
	if float(w[5]) <= 2.0:
		a.set("_snap_ground", true)      # a quick change also wets or dries the ground at once

func _process(delta: float) -> void:
	if _failed:
		return
	if not _playing:
		_warm_up()
		return
	_t += delta
	var last: float = float(_frames[_frames.size() - 1][1])
	if _t > last:
		_playing = false
		_failed = true
		print("SCENE_END frame ", Engine.get_frames_drawn())
		get_tree().quit()
		return
	while _i + 2 < _frames.size() and float(_frames[_i + 1][1]) < _t:
		_i += 1
	_show(_t)
	while _next_event < _events.size() and float(_events[_next_event][1]) <= _t:
		_run(str(_events[_next_event][2]), _events[_next_event][3])
		_next_event += 1

func _warm_up() -> void:
	_wait += 1
	for c: Node in _director.get_children():
		if c is Node3D and not c.name in [&"CombatVfxPool", &"TraversalVfxPool"]:
			(c as Node3D).visible = false
	_t = float(_frames[0][1])
	_show(_t)
	if _wait == 30:
		_restore_sky()      # the map's own start may have changed it
	if _wait < WARM_FRAMES:
		return
	_restore_sky()
	Engine.time_scale = clampf(float(_args.get("speed", "1.0")), 0.05, 4.0)
	_playing = true
	var frame: int = Engine.get_frames_drawn()
	print("SCENE_START frame ", frame, " seconds ", float(_frames[_frames.size() - 1][1]) - _t, " recorded frames ", _frames.size(), " models ", _models.size(), " events ", _events.size())
	if _args.has("mark"):
		var m: FileAccess = FileAccess.open(str(_args["mark"]), FileAccess.WRITE)
		if m != null:
			m.store_string(str(frame))

static func _mix(a: Transform3D, b: Transform3D, w: float) -> Transform3D:
	return b if a.origin.distance_to(b.origin) > JUMP_M else a.interpolate_with(b, w)

func _show(t: float) -> void:
	var a: Array = _frames[_i]
	var b: Array = _frames[mini(_i + 1, _frames.size() - 1)]
	var span: float = float(b[1]) - float(a[1])
	var w: float = clampf((t - float(a[1])) / span, 0.0, 1.0) if span > 0.0001 else 0.0
	_player.global_transform = _mix(a[4], b[4], w)
	(_player.get_node("VisualRoot") as Node3D).transform = _mix(a[5], b[5], w)
	(_player.get_node("VisualRoot/FlipPivot") as Node3D).transform = _mix(a[6], b[6], w)
	_player.velocity = a[7]
	ClientSession.local_godot_pos = _player.global_position
	_apply_pose(_skel, a[10], b[10], w)
	var trail: Node3D = _player.get("_weapon_trail") as Node3D
	if trail != null and is_instance_valid(trail):
		trail.set("emitting", bool(a[8]))
	if str(_args.get("camera", "recorded")) == "orbit":
		_orbit(t)
	else:
		_camera.global_transform = _mix(a[2], b[2], w)
		_camera.fov = lerpf((a[3] as Vector2).x, (b[3] as Vector2).x, w)
		_camera.far = maxf(_camera.far, (a[3] as Vector2).y)
	if _playing and absf(wrapf(float(a[9]) - float(_atmosphere.call("current_day_fraction")), -0.5, 0.5)) > 0.004:
		_set_day(float(a[9]))
	var later: Dictionary = {}
	for m: Array in b[11]:
		later[m[0]] = m
	var shown: Dictionary = {}
	for m: Array in a[11]:
		if not _models.has(m[0]):
			continue
		shown[m[0]] = true
		var info: Dictionary = _models[m[0]]
		var root: Node3D = info["root"]
		var n: Array = later.get(m[0], m)
		root.visible = bool(m[2])
		root.global_transform = _mix(m[1], n[1], w)
		for k: int in range(mini((m[3] as Array).size(), (info["parts"] as Array).size())):
			var part: Dictionary = info["parts"][k]
			if part.is_empty():
				continue
			_apply_clip(part["ap"] as AnimationPlayer, m[3][k], n[3][k], w)
			_apply_pose(part["skel"] as Skeleton3D, m[3][k][2], n[3][k][2], w)
	for id: int in _models:
		if not shown.has(id):
			(_models[id]["root"] as Node3D).visible = false

func _apply_clip(ap: AnimationPlayer, a: Array, b: Array, w: float) -> void:
	var clip: StringName = StringName(str(a[0]))
	if ap == null or clip.is_empty() or not ap.has_animation(clip):
		return
	var at: float = float(a[1])
	if str(b[0]) == str(a[0]) and float(b[1]) >= at:
		at = lerpf(at, float(b[1]), w)
	if ap.current_animation != clip:
		ap.play(clip, 0.0)
	ap.seek(at, true)

func _apply_pose(skel: Skeleton3D, a: PackedFloat32Array, b: PackedFloat32Array, w: float) -> void:
	if skel == null or a.is_empty() or a.size() != skel.get_bone_count() * 10:
		return
	var to: PackedFloat32Array = b if b.size() == a.size() else a
	var k: int = 0
	for i: int in range(skel.get_bone_count()):
		skel.set_bone_pose_position(i, Vector3(a[k], a[k + 1], a[k + 2]).lerp(Vector3(to[k], to[k + 1], to[k + 2]), w))
		skel.set_bone_pose_rotation(i, Quaternion(a[k + 3], a[k + 4], a[k + 5], a[k + 6]).normalized().slerp(Quaternion(to[k + 3], to[k + 4], to[k + 5], to[k + 6]).normalized(), w))
		skel.set_bone_pose_scale(i, Vector3(a[k + 7], a[k + 8], a[k + 9]).lerp(Vector3(to[k + 7], to[k + 8], to[k + 9]), w))
		k += 10

## Circles around the player. Keeps in front of walls and ground.
func _orbit(t: float) -> void:
	var o: PackedStringArray = str(_args.get("orbit", "9,2.5,20")).split(",")
	var ang: float = deg_to_rad(float(o[2]) * t)
	var look: Vector3 = _player.global_position + Vector3(0.0, 1.4, 0.0)
	var eye: Vector3 = _player.global_position + Vector3(sin(ang) * float(o[0]), float(o[1]), cos(ang) * float(o[0]))
	var q: PhysicsRayQueryParameters3D = PhysicsRayQueryParameters3D.create(look, eye, 2)
	var hit: Dictionary = _player.get_world_3d().direct_space_state.intersect_ray(q)
	if not hit.is_empty():
		eye = look.lerp(hit["position"], 0.92)
	_camera.fov = 50.0
	_camera.look_at_from_position(eye, look)

func _run(kind: String, args: Array) -> void:
	match kind:
		"combat": (_director.call("get_combat_vfx_pool") as Node).callv(args[0], args[1])
		"move": (_director.call("get_traversal_vfx_pool") as Node).callv(args[0], args[1])
		"sound": AudioDirector.call("_play_3d_rel", args[0], args[1], args[2], args[3])
		"weapon": ClientSession.equip_corpus_weapon(args[0], args[1], args[2])
		"talic": ClientSession.set_talic_tier_index(args[0])
		"armor": ClientSession.set_armor_slot_tier(args[0], args[1])
		"weather": _set_weather(args)
		"war": _atmosphere.call("preview_chip_war", args[0], args[1])
		"sky": _atmosphere.call("set_procedural", args[0])
		"effect": _run_effect(args)

func _anchor(key: String) -> Node3D:
	if key == "player":
		return _player
	return _models[int(key)]["root"] as Node3D if key.is_valid_int() and _models.has(int(key)) else null

func _run_effect(args: Array) -> void:
	var fx: Node3D = client.get("_rf_effects") as Node3D
	var method: String = str(args[0])
	if method == "play":
		_handles[args[1]] = fx.call("play", args[2], _anchor(str(args[3])), args[4])
	elif method == "stop_all_on":
		var who: Node3D = _anchor(str(args[2]))
		if who != null:
			fx.call("stop_all_on", who)
	elif _handles.has(args[1]):
		fx.callv(method, [_handles[args[1]]] + args.slice(2))
