extends Node
## Records what happens in the world as data, so it can be drawn again later as a perfect video.
## Ctrl+Shift+R starts and stops. Files go to user://scene_tapes/. The interface is never part of it.
## The same node hands over to scene_replay.gd when the game was started with --replay-scene=<file>.
##
## File: one Variant after another. ["head", {...}], then ["frame", ...], ["model", ...], ["event", ...], ["end", seconds].

const ReplayScript: GDScript = preload("res://scripts/world/scene_tape/scene_replay.gd")
const DIR: String = "user://scene_tapes"
const VERSION: int = 1
const MAX_SEC: float = 600.0
const MAX_BYTES: int = 2000000000
const POSE_RANGE_M: float = 80.0
const MAX_POSED: int = 32
const EXTRAS: Array[StringName] = [&"_shield_instance_node", &"_booster_instance_node", &"_mount_instance_node", &"_corpus_armor_node"]
const SKIP: Array[StringName] = [&"CombatVfxPool", &"TraversalVfxPool"]

var client: Node3D = null
var replay: Node = null
var recording: bool = false

var _file: FileAccess = null
var _path: String = ""
var _t: float = 0.0
var _frame: Array = []
var _pose: PackedFloat32Array = PackedFloat32Array()
var _player: CharacterBody3D = null
var _player_skel: Skeleton3D = null
var _director: Node3D = null
var _effects: Node3D = null
var _atmosphere: Node = null
var _known: Dictionary = {}          # instance id -> {root, models, ids}
var _live_effects: Dictionary = {}   # handle -> [id, anchor, options]
var _weather_dirty: bool = false
var _note: Label = null
var _note_layer: CanvasLayer = null

static func requested_file() -> String:
	for a: String in OS.get_cmdline_args() + OS.get_cmdline_user_args():
		if a.begins_with("--replay-scene="):
			return a.trim_prefix("--replay-scene=")
	return ""

## Runs before the first map is loaded.
func prepare() -> void:
	var wanted: String = requested_file()
	if wanted.is_empty():
		return
	replay = ReplayScript.new() as Node
	replay.name = "SceneReplay"
	replay.set("client", client)
	add_child(replay)
	replay.call("prepare", wanted)

## Runs when all parts of the client exist.
func start() -> void:
	_player = client.get_node("LocalPlayer") as CharacterBody3D
	_director = client.get("_combat_director") as Node3D
	_effects = client.get("_rf_effects") as Node3D
	_atmosphere = client.get("_atmosphere") as Node
	if replay != null:
		replay.call("start")
		set_process(false)
		set_process_input(false)
		return
	process_priority = 1000      # after everything else has moved
	_effects.connect(&"taped", _on_effect)
	(_director.call("get_combat_vfx_pool") as Node).connect(&"taped", _on_pool.bind("combat"))
	(_director.call("get_traversal_vfx_pool") as Node).connect(&"taped", _on_pool.bind("move"))
	AudioDirector.sfx_3d_played.connect(func(rel: String, pos: Vector3, pitch: float, gain: float) -> void: _event("sound", [rel, pos, pitch, gain]))
	ClientSession.weapon_changed.connect(func(id: String, title: String, glb: String) -> void: _event("weapon", [id, title, glb]))
	ClientSession.talic_resonance_changed.connect(func(_l: int, _n: String, _c: Color) -> void: _event("talic", [ClientSession.active_talic_tier_idx]))
	ClientSession.armor_slot_changed.connect(func(slot: String, tier: String) -> void: _event("armor", [slot, tier]))
	ClientSession.identity_changed.connect(func(_n: String, _l: int, _f: String, preset: String) -> void:
		if recording and preset != str(client.get("_loaded_preset_code")):
			stop_recording("the character changed")
	)
	_atmosphere.connect(&"weather_changed", func(_id: StringName) -> void: _weather_dirty = true)
	_atmosphere.connect(&"war_phase_changed", func(phase: int) -> void: _event("war", [phase, int(_atmosphere.get("_war_winner"))]))
	_atmosphere.connect(&"sky_mode_changed", func(on: bool) -> void: _event("sky", [on]))
	var loader: Node = client.get("_map_loader") as Node
	loader.connect(&"map_loaded", func(_m: String, _i: Dictionary) -> void:
		if recording:
			stop_recording("the map changed")
	)

func _exit_tree() -> void:
	if recording:
		stop_recording("")

func _input(event: InputEvent) -> void:
	var ke: InputEventKey = event as InputEventKey
	if ke == null or not ke.pressed or ke.echo or ke.keycode != KEY_R or not ke.ctrl_pressed or not ke.shift_pressed or ke.alt_pressed:
		return
	get_viewport().set_input_as_handled()
	if recording:
		stop_recording("")
	else:
		start_recording()

func start_recording() -> bool:
	var loader: MapLoader = client.get("_map_loader") as MapLoader
	if recording or loader == null or loader.active_map_name.is_empty() or loader.is_async_loading():
		return false
	DirAccess.make_dir_recursive_absolute(ProjectSettings.globalize_path(DIR))
	var stamp: String = Time.get_datetime_string_from_system().replace("-", "").replace(":", "").replace("T", "_")
	_path = DIR.path_join("%s_%s.rftape" % [stamp, loader.active_map_name])
	_file = FileAccess.open(_path, FileAccess.WRITE)
	if _file == null:
		ClientSession.push_system_chat("Scene recording could not start: no file at %s." % DIR, "SYSTEM")
		return false
	_t = 0.0
	_frame = []
	_known.clear()
	_weather_dirty = false
	_find_player_skeleton()
	_file.store_var(["head", _header(loader.active_map_name)])
	recording = true
	for handle: int in _live_effects.keys():
		var e: Array = _live_effects[handle]
		if is_instance_valid(e[1]) or e[1] == null:
			_event("effect", ["play", handle, e[0], e[1], e[2]])
	_show_note()
	var crowd: Node = client.get("_crowd_manager") as Node
	if crowd != null and bool(crowd.get("simulation_active")):
		ClientSession.push_system_chat("Scene recording: the F5 crowd is not recorded yet.", "SYSTEM")
	return true

func stop_recording(why: String) -> String:
	if not recording:
		return ""
	_commit()
	recording = false
	_file.store_var(["end", _t])
	_file.close()
	_file = null
	if _player_skel != null and is_instance_valid(_player_skel) and _player_skel.skeleton_updated.is_connected(_on_player_pose):
		_player_skel.skeleton_updated.disconnect(_on_player_pose)
	if _note_layer != null:
		_note_layer.visible = false
	var tail: String = "" if why.is_empty() else " It stopped because %s." % why
	ClientSession.push_system_chat("Scene saved: %.1f s, %s.%s" % [_t, _path.get_file(), tail], "SYSTEM")
	return _path

func _find_player_skeleton() -> void:
	_player_skel = client.call("_find_skeleton_recursive", _player.call("get_visual_mount_root")) as Skeleton3D
	_pose = pose_of(_player_skel)
	if _player_skel != null and not _player_skel.skeleton_updated.is_connected(_on_player_pose):
		_player_skel.skeleton_updated.connect(_on_player_pose)

## The jump, fall and climb poses only exist during this signal; afterwards Godot puts the plain clip back.
func _on_player_pose() -> void:
	if recording:
		_pose = pose_of(_player_skel)

static func pose_of(skel: Skeleton3D) -> PackedFloat32Array:
	var out: PackedFloat32Array = PackedFloat32Array()
	if skel == null:
		return out
	var n: int = skel.get_bone_count()
	out.resize(n * 10)
	var k: int = 0
	for i: int in range(n):
		var p: Vector3 = skel.get_bone_pose_position(i)
		var q: Quaternion = skel.get_bone_pose_rotation(i)
		var s: Vector3 = skel.get_bone_pose_scale(i)
		out[k] = p.x; out[k + 1] = p.y; out[k + 2] = p.z
		out[k + 3] = q.x; out[k + 4] = q.y; out[k + 5] = q.z; out[k + 6] = q.w
		out[k + 7] = s.x; out[k + 8] = s.y; out[k + 9] = s.z
		k += 10
	return out

func _header(map_name: String) -> Dictionary:
	var extras: Dictionary = {}
	for key: StringName in EXTRAS:
		var n: Node3D = client.get(key) as Node3D
		if n != null and is_instance_valid(n) and not n.scene_file_path.is_empty():
			extras[key] = [n.scene_file_path, n.transform]
	var a: Node = _atmosphere
	return {
		"version": VERSION, "map": map_name, "preset": ClientSession.local_preset_code,
		"weapon": [ClientSession.active_weapon_id, ClientSession.active_weapon_name, ClientSession.active_weapon_glb],
		"talic": ClientSession.active_talic_tier_idx, "armor": ClientSession.armor_slot_tiers.duplicate(), "extras": extras,
		"sky": bool(a.call("is_procedural_active")), "classic_sky": int((client.get("_sky_controller") as Node).get("active_sky_index")),
		"day": float(a.call("current_day_fraction")), "day_length": float(a.get("_day_length")), "clock_mode": int(a.call("get_clock_mode")), "clock_speed": float(a.call("get_clock_speed")),
		"weather": _weather_now(), "wind_uv": a.get("_wind_uv"), "wet": a.get("_wet"), "snow": a.get("_snow_cover"),
		"war": [int(a.call("get_chip_war_phase")), int(a.get("_war_winner")), float(a.get("_war_age")), float(a.get("_war_pull"))],
	}

func _weather_now() -> Array:
	var a: Node = _atmosphere
	return [str(a.get("_state_id")), a.get("_w_from"), a.get("_w_to"), a.get("_w_base"), a.get("_w_time"), a.get("_w_span")]

func _process(delta: float) -> void:
	if not recording:
		return
	_commit()
	_t += delta
	if _weather_dirty:
		_weather_dirty = false
		_event("weather", _weather_now())
	var cam: Camera3D = get_viewport().get_camera_3d()
	var eye: Vector3 = cam.global_position
	var trail: Node3D = _player.get("_weapon_trail") as Node3D
	_frame = [
		"frame", _t, cam.global_transform, Vector2(cam.fov, cam.far),
		_player.get_global_transform_interpolated(), (_player.get_node("VisualRoot") as Node3D).transform, (_player.get_node("VisualRoot/FlipPivot") as Node3D).transform,
		_player.velocity, trail != null and is_instance_valid(trail) and bool(trail.get("emitting")),
		float(_atmosphere.call("current_day_fraction")), PackedFloat32Array(), _models(eye),
	]
	_note.text = "REC  %02d:%02d   Ctrl+Shift+R to stop" % [int(_t) / 60, int(_t) % 60]
	if _t >= MAX_SEC or _file.get_position() > MAX_BYTES:
		stop_recording("the tape was full")

## The pose of this frame is ready only after _process, so a frame is written at the start of the next one.
func _commit() -> void:
	if _frame.is_empty():
		return
	_frame[10] = _pose
	_file.store_var(_frame)
	_frame = []

## Monsters, animus, MAU, towers and NPCs: every child of the combat director that holds converted models.
func _models(eye: Vector3) -> Array:
	var out: Array = []
	var posed: int = 0
	var seen: Dictionary = {}
	for c: Node in _director.get_children():
		var root: Node3D = c as Node3D
		if root == null or root.name in SKIP or root.is_queued_for_deletion() or root is ChefVfxPlayer:
			continue
		var id: int = root.get_instance_id()
		seen[id] = true
		if not _known.has(id):
			_learn(root)
		var info: Dictionary = _known[id]
		var parts: Array = info["parts"]
		if parts.is_empty():
			continue
		var xf: Transform3D = root.get_global_transform_interpolated() if root.is_physics_interpolated_and_enabled() else root.global_transform
		var near: bool = posed < MAX_POSED and xf.origin.distance_to(eye) < POSE_RANGE_M
		if near:
			posed += 1
		var states: Array = []
		for p: Dictionary in parts:
			var ap: AnimationPlayer = p["ap"] as AnimationPlayer
			var on: bool = ap != null and is_instance_valid(ap) and not ap.current_animation.is_empty()
			var skel: Skeleton3D = p["skel"] as Skeleton3D
			states.append([ap.current_animation if on else "", ap.current_animation_position if on else 0.0, pose_of(skel) if near and is_instance_valid(skel) else PackedFloat32Array()])
		out.append([id, xf, root.is_visible_in_tree(), states])
	for id: int in _known.keys():
		if not seen.has(id):
			_known.erase(id)
	return out

func _learn(root: Node3D) -> void:
	var parts: Array = []
	var saved: Array = []
	var queue: Array[Node] = root.get_children()
	while not queue.is_empty():
		var n: Node = queue.pop_front()
		if n is Node3D and not n.scene_file_path.is_empty():
			var skel: Skeleton3D = client.call("_find_skeleton_recursive", n) as Skeleton3D
			parts.append({"ap": client.call("_find_animation_player_recursive", n), "skel": skel})
			saved.append([n.scene_file_path, root.global_transform.affine_inverse() * (n as Node3D).global_transform])
		else:
			queue.append_array(n.get_children())
	_known[root.get_instance_id()] = {"parts": parts}
	if not saved.is_empty():
		_file.store_var(["model", root.get_instance_id(), saved])

func _event(kind: String, args: Array) -> void:
	if not recording:
		return
	var plain: Array = []
	for a: Variant in args:
		plain.append(_anchor_key(a) if a is Object or a == null else a)
	_file.store_var(["event", _t, kind, plain])

func _anchor_key(a: Variant) -> String:
	if a == null or not is_instance_valid(a):
		return ""
	return "player" if a == _player or _player.is_ancestor_of(a as Node) else str((a as Object).get_instance_id())

func _on_pool(method: StringName, args: Array, pool: String) -> void:
	_event(pool, [method, args])

func _on_effect(method: StringName, handle: int, args: Array) -> void:
	if method == &"play":
		if handle == 0:
			return
		_live_effects[handle] = args
	elif method == &"stop":
		_live_effects.erase(handle)
	elif method == &"stop_all_on":
		for h: int in _live_effects.keys():
			if (_live_effects[h] as Array)[1] == args[0]:
				_live_effects.erase(h)
	_event("effect", [str(method), handle] + args)

func _show_note() -> void:
	if _note_layer == null:
		_note_layer = CanvasLayer.new()
		_note_layer.layer = 120
		add_child(_note_layer)
		_note = Label.new()
		_note.set_anchors_and_offsets_preset(Control.PRESET_CENTER_TOP)
		_note.grow_horizontal = Control.GROW_DIRECTION_BOTH
		_note.offset_top = 96.0
		_note.add_theme_font_size_override("font_size", 16)
		_note.add_theme_color_override("font_color", Color(1.0, 0.32, 0.28))
		_note.add_theme_color_override("font_outline_color", Color(0.0, 0.0, 0.0, 0.8))
		_note.add_theme_constant_override("outline_size", 5)
		_note.mouse_filter = Control.MOUSE_FILTER_IGNORE
		_note_layer.add_child(_note)
	_note_layer.visible = true
