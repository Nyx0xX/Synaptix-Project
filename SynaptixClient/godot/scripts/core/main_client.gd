extends Node3D
## Root 4K PBR Stage Coordinator for `ReforgedFaithOnline.exe` (Track 7 — Milestone 4).
## Feature-Sliced Domain Architecture:
## - `MapLoader` (`world/map/map_loader.gd`): Streaming `.glb` maps (`custom_4k/` > `generated/`),
##   clamped mosaic terrain shader (`rf_map_lightmap_detail_clamp.gdshader`), trimesh collision & occluders.
## - `SkyController` (`world/map/sky_controller.gd`): Reverse-Z far-plane `Sky2` / `Sky` domes & cloud scroll.
## - `EntitySpawner` (`world/map/entity_spawner.gd`): `.ebp` MultiMesh foliage/props & animated `.r3e` wildlife.
## - `PortalManager` (`world/map/portal_manager.gd`): 3D portal pads, `[8, 1..2]` wire sync & `[F11]` Travel Matrix.
## - `ModularArmorRig` (`player/equipment/modular_armor_rig.gd`): 5-slot hot-swappable armor meshes on `Skeleton3D`.
## - `AudioDirector` (Autoload): Spatial 3D SFX & dual-deck `1.5 s` zone BGM crossfader.

const LoginLobbyScript: GDScript = preload("res://scripts/ui/login_lobby_overlay.gd")
const GameplayWindowsScript: GDScript = preload("res://scripts/ui/gameplay_windows.gd")
const LootDirectorScript: GDScript = preload("res://scripts/world/loot_director.gd")
const GraphicsSettingsPanelScript: GDScript = preload("res://scripts/ui/graphics_settings_panel.gd")
const CombatDirectorScript: GDScript = preload("res://scripts/world/combat_director.gd")
const ChipWarCrowdScript: GDScript = preload("res://scripts/world/chip_war_crowd_manager.gd")
const RfEffectPlayerScript: GDScript = preload("res://scripts/vfx/rf_effect_player.gd")
const RfVfxDemoScript: GDScript = preload("res://scripts/vfx/rf_vfx_demo.gd")
const ProceduralPoseModifierScript: GDScript = preload("res://scripts/player/animation/procedural_pose_modifier.gd")
const CombatVfxPoolScript: GDScript = preload("res://scripts/vfx/combat_vfx_pool.gd")
const SceneTapeScript: GDScript = preload("res://scripts/world/scene_tape/scene_tape.gd")
const AtmosphereDirectorScript: GDScript = preload("res://scripts/world/atmosphere/atmosphere_director.gd")
const AtmosphereCommands: GDScript = preload("res://scripts/world/atmosphere/atmosphere_commands.gd")
const AtmosphereDrawerScript: GDScript = preload("res://scripts/ui/atmosphere_drawer.gd")
const TalicShader: Shader = preload("res://shaders/talic_resonance_pbr.gdshader")
const TalicGlowShader: Shader = preload("res://shaders/rf_talic_glow_overlay.gdshader")

const ServerMapTable: GDScript = preload("res://scripts/world/map/server_map_table.gd")
const PRESET_FILENAMES: Dictionary = {
	"BM": "belmale_default.glb",
	"BF": "belfemale_default.glb",
	"CM": "cormale_default.glb",
	"CF": "corfemale_default.glb",
	"AA": "accretia_default.glb",
}

# Diagnostic & QA Telemetry Properties (1:1 synced from feature-sliced controllers)
var makima_upgraded_track_count: int = 0
var slerp_rotation_track_count: int = 0
var active_weapon_loaded_from_glb: bool = false
var map_small_prop_count: int = 0
var map_occluder_count: int = 0
var map_collision_sector_count: int = 0
var map_sky_dome_loaded: bool = false
var map_lightmap_bound_surfaces: int = 0
var map_clamped_terrain_surfaces: int = 0
var map_entity_multimesh_count: int = 0
var map_entity_instance_count: int = 0
var map_sky_scroll_material_count: int = 0
var map_sky_far_plane_shader_count: int = 0
var map_animated_model_count: int = 0
var map_animated_entity_count: int = 0
var map_foliage_wind_surface_count: int = 0

var _world_env: WorldEnvironment
var _sun: DirectionalLight3D
var _camera: Camera3D
var _map_loader: MapLoader = null
var _sky_controller: SkyController = null
var _entity_spawner: EntitySpawner = null
var _weather_controller: WeatherController = null
var _portal_manager: PortalManager = null
var _atmosphere: Node = null
var _atmosphere_drawer: CanvasLayer = null
var _armor_rig: ModularArmorRig = null

var _mounted_char_node: Node3D = null
var _loaded_preset_code: String = ""
var _login_overlay: CanvasLayer = null
var _gameplay_windows: CanvasLayer = null
var _graphics_panel: CanvasLayer = null
var _combat_director: Node3D = null
var _crowd_manager: Node3D = null
var _rf_effects: Node3D = null
var _scene_tape: Node = null
var _weapon_mount_node: Node3D = null
var _offhand_mount_node: Node3D = null
var _back_mount_node: Node3D = null
var _weapon_instance_node: Node3D = null
var _offhand_instance_node: Node3D = null
var _shield_instance_node: Node3D = null
var _booster_instance_node: Node3D = null
var _mount_instance_node: Node3D = null
var _corpus_armor_node: Node3D = null
var _weapon_shader_mats: Array[ShaderMaterial] = []
var _weapon_glow_meshes: Array[MeshInstance3D] = []
var _blade_trail_mat: ShaderMaterial = null
var _map_env_data: Dictionary = {}
# Where the server put the character, until it stands there
var _server_spawn_pos: Vector3 = Vector3.ZERO
var _server_spawn_pending: bool = false
var _server_wants_ready: bool = false
var _server_target_map: String = ""
const MapTransitionScript: GDScript = preload("res://scripts/ui/map_transition.gd")
var _transition: CanvasLayer = null
var _server_spawn_seq: int = 0

func _ready() -> void:
	_world_env = $WorldEnvironment as WorldEnvironment
	_sun = $DirectionalLight3D as DirectionalLight3D
	_camera = get_node_or_null("RfCameraRig/Camera3D") as Camera3D
	_sync_environment_with_theme()
	_scene_tape = SceneTapeScript.new() as Node
	_scene_tape.name = "SceneTape"
	_scene_tape.set("client", self)
	add_child(_scene_tape)
	_scene_tape.call("prepare")

	# 1. Mount Feature-Sliced World & Equipment Controllers
	_map_loader = MapLoader.new()
	_map_loader.name = "MapLoader"
	$WorldStage.add_child(_map_loader)
	_map_loader.map_loaded.connect(_on_map_loaded)
	_transition = MapTransitionScript.new() as CanvasLayer
	add_child(_transition)
	_transition.connect("finished", _on_transition_finished)
	_map_loader.transition = _transition

	_sky_controller = SkyController.new()
	_sky_controller.name = "SkyController"
	$WorldStage.add_child(_sky_controller)

	_entity_spawner = EntitySpawner.new()
	_entity_spawner.name = "EntitySpawner"
	$WorldStage.add_child(_entity_spawner)

	_weather_controller = WeatherController.new()
	_weather_controller.name = "WeatherController"
	$WorldStage.add_child(_weather_controller)

	_atmosphere = AtmosphereDirectorScript.new() as Node
	_atmosphere.name = "AtmosphereDirector"
	add_child(_atmosphere)
	_atmosphere.call("setup", _world_env, _sun, _camera, _sky_controller, _sync_environment_with_theme)
	_atmosphere.call("bind_weather", _weather_controller, _entity_spawner)

	_portal_manager = PortalManager.new()
	_portal_manager.name = "PortalManager"
	$WorldStage.add_child(_portal_manager)
	_portal_manager.portal_travel_requested.connect(_on_portal_travel_requested)

	_armor_rig = ModularArmorRig.new()
	_armor_rig.name = "ModularArmorRig"
	add_child(_armor_rig)

	# 2. Mount Combat, Crowd & Dual-Theme UI Layers
	_crowd_manager = Node3D.new()
	_crowd_manager.name = "ChipWarCrowdManager"
	_crowd_manager.set_script(ChipWarCrowdScript)
	add_child(_crowd_manager)

	_combat_director = Node3D.new()
	_combat_director.name = "CombatDirector"
	_combat_director.set_script(CombatDirectorScript)
	add_child(_combat_director)

	_rf_effects = RfEffectPlayerScript.new() as Node3D
	_rf_effects.name = "RfEffectPlayer"
	_rf_effects.set("reduced_flashes", Callable(_atmosphere, "_reduced_flashes"))
	add_child(_rf_effects)
	_rf_effects.connect(&"shake", Callable(get_node("RfCameraRig"), "add_camera_trauma"))
	var vfx_demo: Node = RfVfxDemoScript.new() as Node
	vfx_demo.name = "RfVfxDemo"
	vfx_demo.set("effects", _rf_effects)
	vfx_demo.set("player", get_node_or_null("LocalPlayer"))
	vfx_demo.set("crowd", _crowd_manager)
	add_child(vfx_demo)

	_gameplay_windows = CanvasLayer.new()
	_gameplay_windows.name = "GameplayWindows"
	_gameplay_windows.set_script(GameplayWindowsScript)
	add_child(_gameplay_windows)

	_login_overlay = CanvasLayer.new()
	_login_overlay.name = "LoginLobbyOverlay"
	_login_overlay.set_script(LoginLobbyScript)
	add_child(_login_overlay)

	_graphics_panel = CanvasLayer.new()
	_graphics_panel.name = "GraphicsSettingsPanel"
	_graphics_panel.set_script(GraphicsSettingsPanelScript)
	add_child(_graphics_panel)

	_atmosphere_drawer = AtmosphereDrawerScript.new() as CanvasLayer
	_atmosphere_drawer.name = "AtmosphereDrawer"
	_atmosphere_drawer.call("setup", _atmosphere)
	add_child(_atmosphere_drawer)
	ClientSession.atmosphere_command_requested.connect(_on_atmosphere_command)

	var loot: Node3D = LootDirectorScript.new() as Node3D
	loot.name = "LootDirector"
	add_child(loot)

	ThemeManager.theme_changed.connect(func(_id: String, _tok: Dictionary) -> void: _sync_environment_with_theme())
	ClientSession.identity_changed.connect(_on_identity_changed)
	ClientSession.entered_field.connect(_on_server_entered_field)
	ClientSession.map_portal_moved.connect(_on_server_portal_moved)
	ClientSession.revived_on_map.connect(_on_server_revived)
	var weather_bridge: AtmosphereSyncBridge = AtmosphereSyncBridge.new()
	weather_bridge.name = "AtmosphereSyncBridge"
	add_child(weather_bridge)
	ClientSession.phase_changed.connect(_on_session_phase_changed)
	ClientSession.talic_resonance_changed.connect(_on_talic_resonance_changed)
	ClientSession.weapon_changed.connect(_on_weapon_changed)
	ClientSession.armor_slot_changed.connect(_on_armor_slot_changed)
	ClientSession.corpus_equip_requested.connect(_on_corpus_equip_requested)
	GraphicsSettings.settings_changed.connect(func(eff: Dictionary, _saved: Dictionary, smart_active: bool) -> void:
		_apply_effective_graphics(eff, smart_active)
	)

	# 3. Initial Synchronous Mount of Default Map (`NeutralBS1`) & Rigged Character
	var init_res: Dictionary = _map_loader.load_map_sync(ClientSession.active_map_name)
	_try_mount_player_character(ClientSession.local_preset_code)
	_apply_effective_graphics(GraphicsSettings.get_effective_config(), GraphicsSettings.smart_war_override_active)

	if not bool(init_res.get("ok", false)) and ClientSession.active_phase != "in_world_active":
		_spawn_offline_sentinels.call_deferred(Vector3.ZERO)
	_scene_tape.call("start")

func get_map_loader() -> MapLoader:
	return _map_loader

func get_portal_manager() -> PortalManager:
	return _portal_manager

func get_modular_armor_rig() -> ModularArmorRig:
	return _armor_rig

func switch_to_map(map_name: String, sync_immediate: bool = false, from_map: String = "", arrival_dm: String = "") -> bool:
	if _map_loader == null or map_name.is_empty():
		return false
	if sync_immediate:
		var res: Dictionary = _map_loader.load_map_sync(map_name, from_map, arrival_dm)
		return bool(res.get("ok", false))
	var accepted: bool = _map_loader.request_map_load_async(map_name, from_map, arrival_dm)
	if accepted and not _map_loader.loading_map.is_empty():
		_hold_player(true)
		_set_player_input(false)
		if _portal_manager != null:
			_portal_manager.clear_portals()
	return accepted

func _set_player_input(on: bool) -> void:
	var player: Node = get_node_or_null("LocalPlayer")
	if player != null:
		player.set_process_unhandled_input(on)

func _on_transition_finished() -> void:
	# Still unplaced means there is no floor for it yet: it stays held
	if not _server_spawn_pending:
		_hold_player(false)
	_set_player_input(true)

func _on_portal_travel_requested(target_map: String, _portal_index: int, from_map: String = "", arrival_dm: String = "") -> void:
	ClientSession.push_system_chat("Warping to sector -> %s..." % target_map, "SYSTEM")
	var ok: bool = switch_to_map(target_map, false, from_map, arrival_dm)
	if not ok:
		ClientSession.push_system_chat(
			"Sector '%s' asset not exported yet (run --convert-war-maps); staying in %s." % [target_map, ClientSession.active_map_name],
			"SYSTEM"
		)

func _on_server_entered_field(_world_serial: int, map_index: int, spawn_pos: Vector3) -> void:
	_server_wants_ready = true
	_go_to_server_map(map_index, spawn_pos)

func _on_server_revived(map_index: int, spawn_pos: Vector3, map_changed: bool) -> void:
	_server_wants_ready = map_changed
	_go_to_server_map(map_index, spawn_pos)

func _on_server_portal_moved(res: Dictionary) -> void:
	var err: int = int(res.get("err_code", 0))
	if err != 0:
		ClientSession.push_system_chat("The server refused the passage (code %d)." % err, "SYSTEM")
		return
	var p: Array = res.get("target_pos", [0.0, 0.0, 0.0])
	_server_wants_ready = true
	_go_to_server_map(int(res.get("map_index", -1)), ClientSession.rf_to_godot_pos(float(p[0]), float(p[1]), float(p[2])))

func _on_session_phase_changed(phase: String, _detail: String) -> void:
	if phase == "disconnected" or phase == "error":
		if _server_spawn_pending:
			_server_spawn_seq += 1
			_server_spawn_pending = false
		if _transition != null and bool(_transition.call("is_running")):
			_transition.call("cancel")
		if get_viewport() != null:
			get_viewport().disable_3d = false
		_hold_player(false)
		_set_player_input(true)

## Loads the map the server named and puts the character where the server has it.
func _go_to_server_map(map_index: int, spawn_pos: Vector3) -> void:
	var target: String = ServerMapTable.map_id_for(map_index)
	_server_spawn_seq += 1
	_server_spawn_pos = spawn_pos
	_server_spawn_pending = true
	# Held still until the floor is there, so no move goes to the server from the wrong place
	_hold_player(true)
	if target.is_empty():
		ClientSession.push_system_chat("The server sent map %d, which this client does not know." % map_index, "SYSTEM")
		return
	var canon: String = MapCatalog.get_canonical_id(target)
	if not canon.is_empty():
		target = canon
	_server_target_map = target
	if _map_loader.loading_map.to_lower() == target.to_lower():
		# Already on the way: the placement follows the load, with the newest position.
		return
	if _map_loader.loading_map.is_empty() and _map_loader.active_map_name.to_lower() == target.to_lower():
		_place_at_server_position.call_deferred(_server_spawn_seq)
	elif not switch_to_map(target):
		ClientSession.push_system_chat("Map '%s' is not exported yet; the character stays held." % target, "SYSTEM")

func _hold_player(held: bool) -> void:
	var player: CharacterBody3D = get_node_or_null("LocalPlayer") as CharacterBody3D
	if player == null:
		return
	player.velocity = Vector3.ZERO
	player.set_physics_process(not held)

## Height of the walkable floor closest to `pos`, from 2 m above it to 8 m below. NAN when there is none.
func _floor_nearest(player: CharacterBody3D, pos: Vector3) -> float:
	var space: PhysicsDirectSpaceState3D = player.get_world_3d().direct_space_state
	var from: Vector3 = pos + Vector3(0.0, 2.0, 0.0)
	var best: float = NAN
	for _i: int in range(6):
		var q: PhysicsRayQueryParameters3D = PhysicsRayQueryParameters3D.create(from, pos - Vector3(0.0, 8.0, 0.0))
		q.collision_mask = 2
		q.exclude = [player.get_rid()]
		var hit: Dictionary = space.intersect_ray(q)
		if hit.is_empty():
			break
		var at: Vector3 = hit["position"] as Vector3
		if (hit["normal"] as Vector3).y >= 0.6 and (is_nan(best) or absf(at.y - pos.y) < absf(best - pos.y)):
			best = at.y
		from = at - Vector3(0.0, 0.05, 0.0)
	return best

func _place_at_server_position(seq: int) -> void:
	var player: CharacterBody3D = get_node_or_null("LocalPlayer") as CharacterBody3D
	if player == null:
		return
	var pos: Vector3 = _server_spawn_pos
	var target_pos: Vector3 = pos
	for _i: int in range(30):
		if not is_inside_tree():
			return
		await get_tree().physics_frame
		if seq != _server_spawn_seq:
			return
		var floor_y: float = _floor_nearest(player, pos)
		if not is_nan(floor_y):
			target_pos = Vector3(pos.x, floor_y + 0.18, pos.z)
			break
	player.global_position = target_pos
	player.reset_physics_interpolation()
	ClientSession.local_godot_pos = target_pos
	_server_spawn_pending = false
	if _transition == null or not bool(_transition.call("is_running")):
		_hold_player(false)
	# The server shows the surroundings only now
	if _server_wants_ready:
		_server_wants_ready = false
		ClientSession.map_ready()
		# Time, weather and server settings ([251, 10])
		(get_node("AtmosphereSyncBridge") as AtmosphereSyncBridge).request_server_sync()
	if _combat_director != null and _combat_director.has_method("clear_dummy_sentinels"):
		_combat_director.call("clear_dummy_sentinels")
	if _portal_manager != null:
		_portal_manager.spawn_portals_for_map(_map_loader.active_map_name, _map_env_data, target_pos)

func _on_map_loaded(map_name: String, info: Dictionary) -> void:
	ClientSession.active_map_name = map_name
	ClientSession.clear_active_target() # Nothing of the map left behind stays selected.
	if _rf_effects != null:
		_rf_effects.call("stop_forces")
	_map_env_data = info.get("env_data", {}) as Dictionary
	var dir_res: String = str(info.get("dir_res", ""))
	var dir_abs: String = str(info.get("dir_abs", ""))
	var spawn_hint: Vector3 = info.get("spawn_hint", Vector3(4.64, 118.0, -97.94)) as Vector3
	var spawn_yaw_deg: float = float(info.get("spawn_yaw_deg", 0.0))
	var map_aabb: AABB = info.get("map_aabb", AABB()) as AABB

	var stepped: bool = _map_loader.stepping
	var seq: int = _map_loader.current_load()
	_sync_environment_with_theme()
	if stepped:
		# Sky first read in the background, so that building the domes costs no loading time.
		var sky_files: PackedStringArray = _sky_controller.files_of(dir_res, dir_abs, _map_env_data)
		var held: Array[Resource] = await _map_loader.load_in_background(sky_files, 0.47, 0.55, seq, 2)
		if _map_loader.superseded(seq):
			return
	_sky_controller.load_sky_domes(dir_res, dir_abs, _map_env_data, _camera)
	if stepped:
		await _map_loader.next_frame()
		if _map_loader.superseded(seq):
			return
	if _atmosphere != null:
		_atmosphere.call("on_map_loaded", map_name, _map_env_data)
		_atmosphere.call("set_water_zones", _map_loader.fluid_zones)
	if stepped:
		await _map_loader.next_frame()
		if _map_loader.superseded(seq):
			return
		await _entity_spawner.load_entities_stepped(dir_res, dir_abs, map_name, _map_loader, _transition, seq)
		if _map_loader.superseded(seq):
			return
	else:
		_entity_spawner.load_entities(dir_res, dir_abs, map_name)
	if _weather_controller != null:
		_weather_controller.apply_map_weather(map_name, _map_env_data, _entity_spawner.last_entities_meta, dir_res, dir_abs)

	var fallback_floor: StaticBody3D = get_node_or_null("WorldStage/StagingFloor") as StaticBody3D
	if fallback_floor != null:
		fallback_floor.collision_layer = 3
		fallback_floor.visible = false
		fallback_floor.process_mode = Node.PROCESS_MODE_DISABLED

	_sync_map_telemetry_counters()
	var p_motor: Node = get_node_or_null("LocalPlayer")
	if p_motor != null and p_motor.has_method("get_surface_detector") and _map_loader != null:
		var sdet: SurfaceDetector = p_motor.call("get_surface_detector") as SurfaceDetector
		if sdet != null:
			sdet.set_fluid_zones(_map_loader.fluid_zones)
	if p_motor != null and p_motor.has_method("set_world_bounds"):
		p_motor.call("set_world_bounds", map_aabb)
	_apply_effective_graphics(GraphicsSettings.get_effective_config(), GraphicsSettings.smart_war_override_active)

	if AudioDirector != null:
		AudioDirector.crossfade_zone_bgm(map_name)

	if stepped:
		await _reveal_in_steps(seq)
		if _map_loader.superseded(seq):
			return
	if not stepped:
		if _server_spawn_pending:
			_place_at_server_position.call_deferred(_server_spawn_seq)
		else:
			# Always ground-snap player onto the newly loaded sector after physics colliders register
			_place_player_on_plaza.call_deferred(spawn_hint, map_name, map_aabb, spawn_yaw_deg)
		return
	if _server_spawn_pending:
		await _place_at_server_position(_server_spawn_seq)
	else:
		await _place_player_on_plaza(spawn_hint, map_name, map_aabb, spawn_yaw_deg)
	# A newer server position for this map can arrive while the one above is being placed
	while _server_spawn_pending and _server_target_map.to_lower() == map_name.to_lower() and not _map_loader.superseded(seq) and get_node_or_null("LocalPlayer") != null:
		await _place_at_server_position(_server_spawn_seq)
	if not _map_loader.superseded(seq):
		_map_loader.finish_loading(seq)
		_transition.call("set_progress", 1.0)
		# A few frames of the new place behind the picture, then it goes.
		for _i: int in range(4):
			await get_tree().process_frame
		if not _map_loader.superseded(seq):
			_transition.call("finish")

func _pipeline_key(mat: Material) -> String:
	if mat is ShaderMaterial:
		var sh: Shader = (mat as ShaderMaterial).shader
		return "S:" + str(sh.get_instance_id()) if sh != null else "S:null"
	if mat is BaseMaterial3D:
		var bm: BaseMaterial3D = mat as BaseMaterial3D
		return "B:%d:%d:%d" % [bm.transparency, bm.cull_mode, bm.shading_mode]
	return "C:" + mat.get_class()

## Turns the 3D picture on again behind the transition and lets the map appear in stages:
## 1) Re-enable 3D on an empty frame so Forward+ targets/sky/shadows warm up alone.
## 2) Reveal 1 representative per unique shader/pipeline key (~5-12 nodes, 1-2/frame) so pipelines compile smoothly.
## 3) Reveal remaining map pieces in fast adaptive batches (64..256/frame) and entities (64..256/frame).
func _reveal_in_steps(seq: int) -> void:
	var seen_pipes: Dictionary = {}
	var map_first: Array[Node3D] = []
	var map_rest: Array[Node3D] = []
	for node: Node in _map_loader.mounted_pieces():
		var part: Node3D = node as Node3D
		if part == null or not part.visible:
			continue
		part.visible = false
		var is_new_pipe: bool = false
		if part is MeshInstance3D:
			var mi: MeshInstance3D = part as MeshInstance3D
			if mi.material_override != null:
				var pk: String = _pipeline_key(mi.material_override)
				if not seen_pipes.has(pk):
					seen_pipes[pk] = true
					is_new_pipe = true
			elif mi.mesh != null:
				for s_i: int in range(mi.mesh.get_surface_count()):
					var mat: Material = mi.get_active_material(s_i)
					if mat != null:
						var pk2: String = _pipeline_key(mat)
						if not seen_pipes.has(pk2):
							seen_pipes[pk2] = true
							is_new_pipe = true
		elif part is MultiMeshInstance3D:
			var mmi: MultiMeshInstance3D = part as MultiMeshInstance3D
			if mmi.material_override != null:
				var pk3: String = _pipeline_key(mmi.material_override)
				if not seen_pipes.has(pk3):
					seen_pipes[pk3] = true
					is_new_pipe = true
		if is_new_pipe:
			map_first.append(part)
		else:
			map_rest.append(part)

	var ent_hidden: Array[Node3D] = []
	for node: Node in _entity_spawner.drawn_nodes():
		var part: Node3D = node as Node3D
		if part != null and part.visible:
			part.visible = false
			ent_hidden.append(part)

	var sky_hidden: Array[Node3D] = []
	if _sky_controller != null:
		for node: Node in _sky_controller.find_children("SkyDome_*", "Node3D", true, false):
			var sd: Node3D = node as Node3D
			if sd != null and sd.visible:
				sd.visible = false
				sky_hidden.append(sd)

	# A change of visibility makes the occlusion culling build its whole scene again, every frame. Off until all is shown.
	var occlusion: bool = get_viewport().use_occlusion_culling
	get_viewport().use_occlusion_culling = false
	get_viewport().disable_3d = false
	# Let Forward+ framebuffers, shadow maps and environment warm up alone on frame 0.
	await get_tree().process_frame
	if _map_loader.superseded(seq):
		get_viewport().use_occlusion_culling = occlusion
		return

	# Reveal sky domes on their own frame.
	if not sky_hidden.is_empty():
		for sd: Node3D in sky_hidden:
			if is_instance_valid(sd):
				sd.visible = true
		await get_tree().process_frame
		if _map_loader.superseded(seq):
			get_viewport().use_occlusion_culling = occlusion
			return

	# Stage 1: One representative per unique shader/pipeline key (~5-12 nodes, 1-2/frame).
	var last: int = Time.get_ticks_usec()
	var first_at: int = 0
	var first_per_frame: int = 1
	while first_at < map_first.size():
		if _map_loader.superseded(seq):
			get_viewport().use_occlusion_culling = occlusion
			return
		for _i: int in range(first_per_frame):
			if first_at < map_first.size() and is_instance_valid(map_first[first_at]):
				map_first[first_at].visible = true
			first_at += 1
		await get_tree().process_frame
		var took_f: int = Time.get_ticks_usec() - last
		last = Time.get_ticks_usec()
		first_per_frame = 2 if took_f < 22000 else 1
		if not _map_loader.superseded(seq):
			_transition.call("set_progress", lerpf(0.93, 0.955, minf(1.0, float(first_at) / maxi(1, map_first.size()))))

	# Stage 2 & 3: Pipelines are compiled — flip remaining map pieces & entities visible with 3D off so we don't
	# burn 70+ full 3D frames behind the opaque transition just toggling visibility.
	get_viewport().disable_3d = true
	var rest_at: int = 0
	while rest_at < map_rest.size():
		if _map_loader.superseded(seq):
			get_viewport().use_occlusion_culling = occlusion
			get_viewport().disable_3d = false
			return
		var rest_end: int = mini(rest_at + 1024, map_rest.size())
		for i: int in range(rest_at, rest_end):
			if is_instance_valid(map_rest[i]):
				map_rest[i].visible = true
		rest_at = rest_end
		if not _map_loader.superseded(seq):
			_transition.call("set_progress", lerpf(0.955, 0.975, minf(1.0, float(rest_at) / maxi(1, map_rest.size()))))
		await get_tree().process_frame

	var ent_at: int = 0
	while ent_at < ent_hidden.size():
		if _map_loader.superseded(seq):
			get_viewport().use_occlusion_culling = occlusion
			get_viewport().disable_3d = false
			return
		var ent_end: int = mini(ent_at + 1024, ent_hidden.size())
		for i: int in range(ent_at, ent_end):
			if is_instance_valid(ent_hidden[i]):
				ent_hidden[i].visible = true
		ent_at = ent_end
		if not _map_loader.superseded(seq):
			_transition.call("set_progress", lerpf(0.975, 0.99, minf(1.0, float(ent_at) / maxi(1, ent_hidden.size()))))
		await get_tree().process_frame

	get_viewport().use_occlusion_culling = occlusion
	get_viewport().disable_3d = false
	await get_tree().process_frame


func _sync_map_telemetry_counters() -> void:
	if _map_loader != null:
		map_small_prop_count = _map_loader.small_prop_count
		map_occluder_count = _map_loader.occluder_count
		map_collision_sector_count = _map_loader.collision_sector_count
		map_lightmap_bound_surfaces = _map_loader.lightmap_bound_surfaces
		map_clamped_terrain_surfaces = _map_loader.clamped_terrain_surfaces
	if _sky_controller != null:
		map_sky_dome_loaded = _sky_controller.sky_dome_loaded
		map_sky_scroll_material_count = _sky_controller.sky_scroll_material_count
		map_sky_far_plane_shader_count = _sky_controller.sky_far_plane_shader_count
	if _entity_spawner != null:
		map_entity_multimesh_count = _entity_spawner.entity_multimesh_count
		map_entity_instance_count = _entity_spawner.entity_instance_count
		map_animated_model_count = _entity_spawner.animated_model_count
		map_animated_entity_count = _entity_spawner.animated_entity_count
		map_foliage_wind_surface_count = _entity_spawner.foliage_wind_surface_count

func _unhandled_input(event: InputEvent) -> void:
	if event is InputEventKey:
		var ke: InputEventKey = event as InputEventKey
		if not ke.pressed or ke.echo:
			return
		var focus_owner: Control = get_viewport().gui_get_focus_owner()
		var typing: bool = (focus_owner is LineEdit) or (focus_owner is TextEdit)
		if not ke.ctrl_pressed and not ke.alt_pressed and not ke.shift_pressed and ke.keycode == KEY_F8:
			_cycle_sky_dome_variant()
			get_viewport().set_input_as_handled()
		elif KeybindManager.matches_action(ke, "KEYBOARD_MOVE_METHOD", typing):
			KeybindManager.toggle_control_mode()
			ClientSession.push_system_chat("Control Mode -> %s ([H / Ctrl+H])" % KeybindManager.get_mode_full_label(), "SYSTEM")
			get_viewport().set_input_as_handled()
		elif KeybindManager.matches_action(ke, "SKY_CAMERA_MODE", typing):
			var rig: Node = get_node_or_null("RfCameraRig")
			if rig != null and rig.has_method("toggle_sky_camera_mode"):
				var sky_on: bool = bool(rig.call("toggle_sky_camera_mode"))
				ClientSession.push_system_chat("Sky Camera -> %s ([Ctrl+K])" % ["TACTICAL WIDE" if sky_on else "STANDARD ORBIT"], "SYSTEM")
			get_viewport().set_input_as_handled()

func _on_atmosphere_command(command: String, arg: String) -> void:
	if command == "sky" and arg == "next":
		_cycle_sky_dome_variant()
	elif command == "sky" and arg == "panel":
		_atmosphere_drawer.call("toggle")
	else:
		ClientSession.push_system_chat(str(AtmosphereCommands.call("run", _atmosphere, command, arg)), "SYSTEM")

func _cycle_sky_dome_variant() -> void:
	if _sky_controller == null:
		return
	# F8 order: Procedural, each Classic dome, then Procedural again.
	if _atmosphere != null and bool(_atmosphere.call("can_toggle")):
		if bool(_atmosphere.call("is_procedural_active")):
			_atmosphere.call("set_procedural", false)
			ClientSession.push_system_chat("Sky -> CLASSIC RF 4.15 ([F8])", "SYSTEM")
			return
		if _sky_controller.active_sky_index >= _sky_controller.get_variant_count() - 1:
			_sky_controller.cycle_sky_dome_variant()
			_atmosphere.call("set_procedural", true)
			ClientSession.push_system_chat("Sky -> PROCEDURAL ([F8])", "SYSTEM")
			return
	var active_name: String = _sky_controller.cycle_sky_dome_variant()
	if not active_name.is_empty():
		ClientSession.push_system_chat("Sky Dome switched -> %s ([F8])" % active_name, "SYSTEM")

func _process(delta: float) -> void:
	if _sky_controller != null:
		_sky_controller.update_sky(delta, _camera)
	if _atmosphere != null:
		if _crowd_manager != null:
			_atmosphere.call("update_war_rehearsal", bool(_crowd_manager.get("simulation_active")), delta)
		_atmosphere.call("update", delta)
	var rain_int: float = 0.0
	if _weather_controller != null:
		_weather_controller.update_weather(delta, _camera)
		rain_int = _weather_controller.rain_intensity
	if _map_loader != null:
		var player_node: CharacterBody3D = get_node_or_null("LocalPlayer") as CharacterBody3D
		if player_node != null:
			var h_speed: float = Vector2(player_node.velocity.x, player_node.velocity.z).length()
			_map_loader.update_water_uniforms(rain_int, player_node.global_position, h_speed)
		else:
			_map_loader.update_water_uniforms(rain_int, Vector3(0.0, -9999.0, 0.0), 0.0)

	var crowd_cnt: int = 0
	var p95_ms: float = 0.0
	if _crowd_manager != null and _crowd_manager.has_method("get_active_crowd_count"):
		crowd_cnt = int(_crowd_manager.call("get_active_crowd_count"))
		var m: Dictionary = _crowd_manager.get("latest_metrics") as Dictionary
		p95_ms = float(m.get("p95_ms", 0.0))
	var tier0_cnt: int = 0
	if _combat_director != null and _combat_director.has_method("get_vfx_pool_stats"):
		var ps: Dictionary = _combat_director.call("get_vfx_pool_stats")
		tier0_cnt = int(ps.get("tier0_actor_count", 0))
	GraphicsSettings.evaluate_chip_war_smart_mode(crowd_cnt + tier0_cnt, int(Engine.get_frames_per_second()), p95_ms, delta)

func _apply_effective_graphics(eff: Dictionary, _smart_active: bool) -> void:
	if _rf_effects != null:
		_rf_effects.call("apply_graphics", eff)
	var vp: Viewport = get_viewport()
	if vp != null:
		var aa_flags: Dictionary = GraphicsSettings.resolve_single_aa_flags(str(eff.get("aa_mode", "TAA")))
		vp.msaa_3d = int(aa_flags["msaa_3d"]) as Viewport.MSAA
		vp.screen_space_aa = int(aa_flags["screen_space_aa"]) as Viewport.ScreenSpaceAA
		vp.use_taa = bool(aa_flags["use_taa"])
		vp.scaling_3d_scale = clampf(float(eff.get("render_scale", 1.0)), 0.5, 1.0)
		vp.use_occlusion_culling = bool(eff.get("occlusion_culling", true)) and (map_occluder_count > 0)

	if _world_env != null and _world_env.environment != null:
		var env: Environment = _world_env.environment
		env.ssao_enabled = bool(eff.get("ssao_enabled", true))
		env.ssil_enabled = bool(eff.get("ssil_enabled", false))
		env.ssr_enabled = bool(eff.get("ssr_enabled", false))
		env.sdfgi_enabled = bool(eff.get("sdfgi_enabled", false))
		env.glow_enabled = bool(eff.get("glow_enabled", true))

	if _sun != null:
		_sun.shadow_enabled = bool(eff.get("shadows_enabled", true))
		_sun.directional_shadow_mode = GraphicsSettings.shadow_splits_to_godot_mode(int(eff.get("shadow_splits", 2)))
		_sun.directional_shadow_max_distance = float(eff.get("shadow_distance", 100.0))

	if _camera != null:
		_camera.far = float(eff.get("camera_far", 1400.0))
	if _atmosphere != null:
		_atmosphere.call("apply_graphics", eff, _smart_active)

	var prop_shadows: bool = bool(eff.get("small_prop_shadows", false)) and bool(eff.get("shadows_enabled", true))
	var prop_cull: float = float(eff.get("prop_cull_distance", 280.0))
	var prop_shadow_mode: GeometryInstance3D.ShadowCastingSetting = GeometryInstance3D.SHADOW_CASTING_SETTING_ON if prop_shadows else GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	var occ_on: bool = bool(eff.get("occlusion_culling", true))

	if _map_loader != null:
		_map_loader.apply_graphics_policy(prop_cull, prop_shadow_mode, occ_on)
	if _entity_spawner != null:
		_entity_spawner.apply_graphics_cull(prop_cull, prop_shadow_mode)
	if _weather_controller != null:
		_weather_controller.apply_graphics_scale(clampf(float(eff.get("render_scale", 1.0)), 0.4, 1.0))

func _sync_environment_with_theme() -> void:
	if _world_env == null or _world_env.environment == null:
		return
	if _atmosphere != null and bool(_atmosphere.call("is_procedural_active")):
		return
	var env: Environment = _world_env.environment
	var is_ash: bool = ThemeManager.active_theme_id == "cauldron-of-ash"

	if not _map_env_data.is_empty():
		var fog_hex: String = str(_map_env_data.get("fog_color_hex", "#9cb2c7"))
		var base_fog: Color = Color(fog_hex)
		var sky_top: Color = Color("#3b6ea8")
		var sky_horizon: Color = base_fog
		var ground_horizon: Color = Color("#7e96ad")
		var ground_bottom: Color = Color("#394858")
		var ambient_col: Color = Color("#b8cce0")
		var sun_col: Color = Color("#fff7ea")
		if is_ash:
			sky_top = sky_top.lerp(Color("#544348"), 0.16)
			sky_horizon = sky_horizon.lerp(Color("#bfa396"), 0.14)
			ambient_col = ambient_col.lerp(Color("#d4bfb4"), 0.14)
			sun_col = Color("#ffe8d0")

		env.background_mode = Environment.BG_SKY
		if env.sky != null and env.sky.sky_material is ProceduralSkyMaterial:
			var psm: ProceduralSkyMaterial = env.sky.sky_material as ProceduralSkyMaterial
			psm.sky_top_color = sky_top
			psm.sky_horizon_color = sky_horizon
			psm.ground_horizon_color = ground_horizon
			psm.ground_bottom_color = ground_bottom
		env.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
		env.ambient_light_color = ambient_col
		env.ambient_light_sky_contribution = 0.72
		env.ambient_light_energy = 1.0
		env.tonemap_exposure = 1.05
		env.fog_enabled = bool(_map_env_data.get("fog_enabled", true))
		env.fog_light_color = base_fog
		env.fog_mode = Environment.FOG_MODE_DEPTH
		env.fog_depth_begin = maxf(0.0, float(_map_env_data.get("fog_start_m", 0.0)))
		env.fog_depth_end = maxf(env.fog_depth_begin + 0.01, float(_map_env_data.get("fog_end_m", 1000.0)))
		env.fog_depth_curve = 1.0
		env.fog_density = 1.0
		env.fog_sky_affect = 0.18
		if _sun != null:
			_sun.light_color = sun_col
			_sun.light_energy = 1.32
			var sun_arr: Variant = _map_env_data.get("sun_pos_godot", [140.0, 80.0, 180.0])
			if typeof(sun_arr) == TYPE_ARRAY and (sun_arr as Array).size() == 3:
				var sa: Array = sun_arr as Array
				var sun_pos: Vector3 = Vector3(float(sa[0]), float(sa[1]), float(sa[2]))
				if sun_pos.length_squared() > 1.0:
					var sun_up: Vector3 = Vector3.RIGHT if absf(sun_pos.normalized().y) > 0.9999 else Vector3.UP
					_sun.look_at_from_position(sun_pos, Vector3.ZERO, sun_up)
		return

	env.background_color = ThemeManager.get_color("abyss")
	env.ambient_light_color = ThemeManager.get_color("env_ambient")
	env.fog_light_color = ThemeManager.get_color("env_fog")
	if _sun != null:
		_sun.light_color = ThemeManager.get_color("sun_tint")

func _on_identity_changed(_char_name: String, _level: int, _faction: String, preset_code: String) -> void:
	if preset_code != _loaded_preset_code:
		_try_mount_player_character(preset_code)

func _on_talic_resonance_changed(talic_level: int, _talic_name: String, talic_color: Color) -> void:
	for smat: ShaderMaterial in _weapon_shader_mats:
		if is_instance_valid(smat):
			smat.set_shader_parameter("talic_level", talic_level)
			smat.set_shader_parameter("talic_color", talic_color)
	_refresh_talic_glow()
	if _blade_trail_mat != null and is_instance_valid(_blade_trail_mat):
		var bright_col: Color = talic_color.lightened(0.18)
		_blade_trail_mat.set_shader_parameter("trail_color", Color(bright_col.r, bright_col.g, bright_col.b, 0.84))

func _on_weapon_changed(_weapon_id: String, _weapon_name: String, _glb_file: String) -> void:
	var player: CharacterBody3D = get_node_or_null("LocalPlayer") as CharacterBody3D
	if player != null and _mounted_char_node != null:
		_refresh_equipped_weapon_mesh(player)

func _on_armor_slot_changed(slot_name: String, tier_id: String) -> void:
	if _armor_rig != null:
		_armor_rig.swap_slot(slot_name, tier_id)

func _place_player_on_plaza(hint_pos: Vector3, map_name: String, map_aabb: AABB = AABB(), spawn_yaw_deg: float = 0.0) -> void:
	var player: CharacterBody3D = get_node_or_null("LocalPlayer") as CharacterBody3D
	if player == null:
		return
	var server_seq: int = _server_spawn_seq
	# Wait 2 physics frames so newly mounted `SectorStaticCol` trimesh bodies register in PhysicsServer3D
	if is_inside_tree():
		await get_tree().physics_frame
		await get_tree().physics_frame
	if not is_inside_tree() or not is_instance_valid(player):
		return

	# Anti-Dome / Anti-Roof 3-Pass Ground Snap:
	# Pass 1: Tight arrival band (+2.8 m .. -6.0 m) directly at hint_pos so roofs/domes/arches are never hit.
	# Pass 2: Radial tight band (1.5 m, 3.0 m, 5.0 m) selecting the walkable hit (normal.y >= 0.65) closest in Y.
	# Pass 3: Wide fallback (+12.0 m .. -24.0 m), with full map AABB only as absolute last resort.
	var target_pos: Vector3 = hint_pos + Vector3(0.0, 0.25, 0.0)
	var snapped: bool = false
	var tight_top: float = hint_pos.y + 2.8
	var tight_bot: float = hint_pos.y - 6.0
	var wide_top: float = hint_pos.y + 12.0
	var wide_bot: float = hint_pos.y - 24.0
	var aabb_top: float = maxf(hint_pos.y + 120.0, map_aabb.end.y + 60.0) if map_aabb.size.length_squared() > 1.0 else (hint_pos.y + 120.0)
	var aabb_bot: float = minf(hint_pos.y - 180.0, map_aabb.position.y - 60.0) if map_aabb.size.length_squared() > 1.0 else (hint_pos.y - 180.0)
	var radial_offsets: Array[Vector2] = [
		Vector2(1.5, 0.0), Vector2(-1.5, 0.0), Vector2(0.0, 1.5), Vector2(0.0, -1.5),
		Vector2(3.0, 0.0), Vector2(-3.0, 0.0), Vector2(0.0, 3.0), Vector2(0.0, -3.0),
		Vector2(5.0, 0.0), Vector2(-5.0, 0.0), Vector2(0.0, 5.0), Vector2(0.0, -5.0),
	]
	var wide_offsets: Array[Vector2] = [
		Vector2(0.0, 0.0),
		Vector2(4.0, 0.0), Vector2(-4.0, 0.0), Vector2(0.0, 4.0), Vector2(0.0, -4.0),
		Vector2(10.0, 10.0), Vector2(-10.0, 10.0), Vector2(10.0, -10.0), Vector2(-10.0, -10.0),
	]
	for attempt: int in range(3):
		var space: PhysicsDirectSpaceState3D = get_world_3d().direct_space_state if get_world_3d() != null else null
		if space != null:
			# Pass 1: Direct tight arrival band
			var q1: PhysicsRayQueryParameters3D = PhysicsRayQueryParameters3D.create(
				Vector3(hint_pos.x, tight_top, hint_pos.z), Vector3(hint_pos.x, tight_bot, hint_pos.z)
			)
			q1.collision_mask = 2
			q1.exclude = [player.get_rid()]
			var hit1: Dictionary = space.intersect_ray(q1)
			if not hit1.is_empty():
				var n1: Vector3 = hit1.get("normal", Vector3.UP) as Vector3
				if n1.y >= 0.65:
					var hp1: Vector3 = hit1["position"] as Vector3
					target_pos = hp1 + Vector3(0.0, 0.18, 0.0)
					snapped = true
			# Pass 2: Radial tight band, pick walkable hit closest in Y to hint_pos.y
			if not snapped:
				var best_dy: float = INF
				var best_pos: Vector3 = target_pos
				for off: Vector2 in radial_offsets:
					var px: float = hint_pos.x + off.x
					var pz: float = hint_pos.z + off.y
					var q2: PhysicsRayQueryParameters3D = PhysicsRayQueryParameters3D.create(
						Vector3(px, tight_top, pz), Vector3(px, tight_bot, pz)
					)
					q2.collision_mask = 2
					q2.exclude = [player.get_rid()]
					var hit2: Dictionary = space.intersect_ray(q2)
					if not hit2.is_empty():
						var n2: Vector3 = hit2.get("normal", Vector3.UP) as Vector3
						if n2.y >= 0.65:
							var hp2: Vector3 = hit2["position"] as Vector3
							var dy: float = absf(hp2.y - hint_pos.y)
							if dy < best_dy:
								best_dy = dy
								best_pos = hp2 + Vector3(0.0, 0.18, 0.0)
								snapped = true
				if snapped:
					target_pos = best_pos
			# Pass 3: Wide fallback (+12..-24m), then full AABB only as last resort
			if not snapped:
				for band_idx: int in range(2):
					var b_top: float = wide_top if band_idx == 0 else aabb_top
					var b_bot: float = wide_bot if band_idx == 0 else aabb_bot
					for off: Vector2 in wide_offsets:
						var px3: float = hint_pos.x + off.x
						var pz3: float = hint_pos.z + off.y
						var q3: PhysicsRayQueryParameters3D = PhysicsRayQueryParameters3D.create(
							Vector3(px3, b_top, pz3), Vector3(px3, b_bot, pz3)
						)
						q3.collision_mask = 2
						q3.exclude = [player.get_rid()]
						var hit3: Dictionary = space.intersect_ray(q3)
						if not hit3.is_empty():
							var hp3: Vector3 = hit3["position"] as Vector3
							target_pos = hp3 + Vector3(0.0, 0.18, 0.0)
							snapped = true
							break
					if snapped:
						break
			# Capsule clearance / upward depenetration check
			if snapped:
				var cap: CapsuleShape3D = CapsuleShape3D.new()
				cap.radius = 0.35
				cap.height = 1.60
				var sq: PhysicsShapeQueryParameters3D = PhysicsShapeQueryParameters3D.new()
				sq.shape = cap
				sq.collision_mask = 2
				sq.exclude = [player.get_rid()]
				for depen_i: int in range(4):
					sq.transform = Transform3D(Basis.IDENTITY, target_pos + Vector3(0.0, 0.90, 0.0))
					var overlaps: Array[Dictionary] = space.intersect_shape(sq, 4)
					if overlaps.is_empty():
						break
					target_pos.y += 0.35
		if snapped:
			break
		if is_inside_tree():
			await get_tree().physics_frame

	# The server placed the character while this was searching: its position wins
	if server_seq != _server_spawn_seq:
		return
	player.global_position = target_pos
	player.rotation_degrees.y = spawn_yaw_deg
	player.velocity = Vector3.ZERO
	player.reset_physics_interpolation()
	ClientSession.local_godot_pos = target_pos

	if _combat_director != null and _combat_director.has_method("clear_dummy_sentinels"):
		_combat_director.call("clear_dummy_sentinels")
	if ClientSession.active_phase != "in_world_active":
		_spawn_offline_sentinels(target_pos)
	if _portal_manager != null:
		_portal_manager.spawn_portals_for_map(map_name, _map_env_data, target_pos)

func _spawn_offline_sentinels(origin_pos: Vector3) -> void:
	if _combat_director != null and _combat_director.has_method("spawn_plaza_training_sentinels"):
		_combat_director.call("spawn_plaza_training_sentinels", origin_pos)

func _try_mount_player_character(preset_code: String) -> void:
	var player: CharacterBody3D = get_node_or_null("LocalPlayer") as CharacterBody3D
	if player == null:
		return

	var fname: String = str(PRESET_FILENAMES.get(preset_code, "belmale_default.glb"))
	var paths: Dictionary = MapLoader.resolve_asset_glb_paths("characters", fname)
	var char_node: Node3D = MapLoader.load_glb_scene_static(str(paths["res"]), str(paths["abs"]))
	if char_node == null and fname != "belmale_default.glb":
		var fb: Dictionary = MapLoader.resolve_asset_glb_paths("characters", "belmale_default.glb")
		char_node = MapLoader.load_glb_scene_static(str(fb["res"]), str(fb["abs"]))
	if char_node == null:
		return

	if _mounted_char_node != null:
		_mounted_char_node.queue_free()
		_mounted_char_node = null
	_weapon_mount_node = null
	_offhand_mount_node = null
	_back_mount_node = null
	_weapon_instance_node = null
	_offhand_instance_node = null
	_shield_instance_node = null
	_booster_instance_node = null
	_corpus_armor_node = null
	_weapon_shader_mats.clear()
	_weapon_glow_meshes.clear()

	char_node.name = "RiggedCharacter"
	var mount_target: Node3D = player
	if player.has_method("get_visual_mount_root"):
		var vroot: Variant = player.call("get_visual_mount_root")
		if vroot is Node3D:
			mount_target = vroot as Node3D
	mount_target.add_child(char_node)
	_mounted_char_node = char_node
	_loaded_preset_code = preset_code

	var fallback_capsule: MeshInstance3D = player.find_child("AvatarMesh", true, false) as MeshInstance3D
	if fallback_capsule != null:
		fallback_capsule.visible = false

	_attach_talic_weapon_and_trail3d(player, char_node)

	if _armor_rig != null:
		_armor_rig.bind_character(char_node, preset_code)
		if ModularArmorRig.has_any_race_armor(preset_code):
			for slot_name: String in ModularArmorRig.ARMOR_SLOTS:
				var tier_id: String = str(ClientSession.armor_slot_tiers.get(slot_name, "t0_recruit"))
				if tier_id != "t0_recruit":
					_armor_rig.swap_slot(slot_name, tier_id)

	var skel_for_pose: Skeleton3D = _find_skeleton_recursive(char_node)
	if skel_for_pose != null:
		var pose_mod: ProceduralPoseModifierScript = ProceduralPoseModifierScript.new()
		pose_mod.name = "ProceduralPoseModifier"
		pose_mod.set_character_reference(player)
		skel_for_pose.add_child(pose_mod)
		if player.has_method("bind_pose_modifier"):
			player.call("bind_pose_modifier", pose_mod)

	var anim_player: AnimationPlayer = _find_animation_player_recursive(char_node)
	if anim_player != null:
		makima_upgraded_track_count = _upgrade_animations_for_godot48(anim_player, skel_for_pose)
		if player.has_method("bind_animation_player"):
			player.call("bind_animation_player", anim_player)

func _attach_talic_weapon_and_trail3d(player: CharacterBody3D, char_root: Node3D) -> void:
	var skel: Skeleton3D = _find_skeleton_recursive(char_root)
	var mount_parent: Node3D = player.get_node_or_null("WeaponPivot") as Node3D
	var offhand_parent: Node3D = mount_parent
	var back_parent: Node3D = char_root

	if skel != null:
		var bone_idx: int = skel.find_bone("Bip01 R Finger0")
		if bone_idx < 0:
			bone_idx = skel.find_bone("Bip01 R Hand")
		if bone_idx < 0:
			bone_idx = skel.find_bone("Bip01 R Forearm")
		if bone_idx >= 0:
			var ba: BoneAttachment3D = BoneAttachment3D.new()
			ba.name = "RightHandAttachment"
			ba.bone_idx = bone_idx
			skel.add_child(ba)
			mount_parent = ba

		var l_idx: int = skel.find_bone("Bip01 L Hand")
		if l_idx < 0:
			l_idx = skel.find_bone("Bip01 L Forearm")
		if l_idx >= 0:
			var lba: BoneAttachment3D = BoneAttachment3D.new()
			lba.name = "LeftHandAttachment"
			lba.bone_idx = l_idx
			skel.add_child(lba)
			offhand_parent = lba

		var b_idx: int = skel.find_bone("Bip01 Spine2")
		if b_idx < 0:
			b_idx = skel.find_bone("Bip01 Spine1")
		if b_idx >= 0:
			var bba: BoneAttachment3D = BoneAttachment3D.new()
			bba.name = "BackBoosterAttachment"
			bba.bone_idx = b_idx
			skel.add_child(bba)
			back_parent = bba

	_weapon_mount_node = mount_parent
	_offhand_mount_node = offhand_parent
	_back_mount_node = back_parent
	_refresh_equipped_weapon_mesh(player)

func _refresh_equipped_weapon_mesh(player: CharacterBody3D) -> void:
	if _weapon_instance_node != null and is_instance_valid(_weapon_instance_node):
		_weapon_instance_node.queue_free()
	_weapon_instance_node = null
	if _offhand_instance_node != null and is_instance_valid(_offhand_instance_node):
		_offhand_instance_node.queue_free()
	_offhand_instance_node = null
	_weapon_shader_mats.clear()
	_weapon_glow_meshes.clear()
	_blade_trail_mat = null
	active_weapon_loaded_from_glb = false

	if player.has_method("set_weapon_trail_node"):
		player.call("set_weapon_trail_node", null)

	if _weapon_mount_node == null or ClientSession.active_weapon_id == "UNARMED" or ClientSession.active_weapon_glb.is_empty():
		return

	var wpn_fname: String = ClientSession.active_weapon_glb
	var wpn_scene: Node3D = null
	if wpn_fname.begins_with("res://"):
		wpn_scene = MapLoader.load_glb_scene_static(wpn_fname, ProjectSettings.globalize_path(wpn_fname))
	else:
		var paths: Dictionary = MapLoader.resolve_asset_glb_paths("weapons", wpn_fname)
		wpn_scene = MapLoader.load_glb_scene_static(str(paths["res"]), str(paths["abs"]))

	var trail_anchor: Node3D = null
	var trail_pos: Vector3 = Vector3(0.0, -12.5, 0.0)

	if wpn_scene != null:
		active_weapon_loaded_from_glb = true
		wpn_scene.name = "AuthenticRFWeapon"
		_weapon_mount_node.add_child(wpn_scene)
		_weapon_instance_node = wpn_scene
		# Dual-wield offhand support (`offhand_glb_rel` from CorpusCatalog)
		var wrec: Dictionary = CorpusCatalog.get_weapon(ClientSession.active_weapon_id)
		var off_rel: String = str(wrec.get("offhand_glb_rel", "")).strip_edges()
		if not off_rel.is_empty() and _offhand_mount_node != null:
			var off_res: String = CorpusCatalog.GENERATED_ROOT.path_join(off_rel)
			var off_scene: Node3D = MapLoader.load_glb_scene_static(off_res, ProjectSettings.globalize_path(off_res))
			if off_scene != null:
				off_scene.name = "AuthenticRFWeaponOffhand"
				_offhand_mount_node.add_child(off_scene)
				_offhand_instance_node = off_scene

		var mesh_nodes: Array[MeshInstance3D] = []
		_collect_mesh_instances_recursive(wpn_scene, mesh_nodes)
		for mi: MeshInstance3D in mesh_nodes:
			mi.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
			_weapon_glow_meshes.append(mi)
			if trail_anchor == null:
				trail_anchor = mi

		if _offhand_instance_node != null:
			_collect_mesh_instances_recursive(_offhand_instance_node, _weapon_glow_meshes)
		_refresh_talic_glow()

		var eff1: Node3D = wpn_scene.find_child("effect1", true, false) as Node3D
		var eff2: Node3D = wpn_scene.find_child("effect2", true, false) as Node3D
		if eff1 != null and eff2 != null and eff1.get_parent() == trail_anchor:
			trail_pos = (eff1.position + eff2.position) * 0.5
		elif eff1 != null and eff1.get_parent() == trail_anchor:
			trail_pos = eff1.position * 0.65
	else:
		var fallback_mi: MeshInstance3D = MeshInstance3D.new()
		fallback_mi.name = "TalicBladeMesh"
		var prism: PrismMesh = PrismMesh.new()
		var scale_comp: float = 10.0 if (_weapon_mount_node is BoneAttachment3D) else 1.0
		prism.size = Vector3(0.035 * scale_comp, 1.35 * scale_comp, 0.14 * scale_comp)
		fallback_mi.mesh = prism
		fallback_mi.rotation_degrees = Vector3(-90.0, 0.0, 0.0)
		fallback_mi.position = Vector3(0.0, -0.68 * scale_comp, 0.0)
		fallback_mi.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		var smat: ShaderMaterial = _make_talic_weapon_shader_material()
		fallback_mi.material_override = smat
		_weapon_shader_mats.append(smat)
		_weapon_mount_node.add_child(fallback_mi)
		_weapon_instance_node = fallback_mi
		trail_anchor = fallback_mi
		trail_pos = Vector3(0.0, 0.35 * scale_comp, 0.0)

	if trail_anchor != null and ClassDB.class_exists(&"Trail3D"):
		var inst: Object = ClassDB.instantiate(&"Trail3D")
		if inst is Node3D:
			var trail: Node3D = inst as Node3D
			trail.name = "BladeTrail3D"
			trail.position = trail_pos
			_blade_trail_mat = CombatVfxPoolScript.configure_tapered_blade_trail(trail, ClientSession.active_talic_color)
			trail_anchor.add_child(trail)
			if player.has_method("set_weapon_trail_node"):
				player.call("set_weapon_trail_node", trail)

## Weapons always keep their own RF materials. From +4 a thin glow is drawn on top.
func _refresh_talic_glow() -> void:
	var level: int = ClientSession.active_talic_level
	for mi: MeshInstance3D in _weapon_glow_meshes:
		if not is_instance_valid(mi):
			continue
		if level < 4:
			mi.material_overlay = null
			continue
		var glow: ShaderMaterial = mi.material_overlay as ShaderMaterial
		if glow == null:
			glow = _make_talic_glow_material(mi)
			mi.material_overlay = glow
		glow.set_shader_parameter("talic_level", level)
		glow.set_shader_parameter("talic_color", ClientSession.active_talic_color)

func _make_talic_glow_material(mi: MeshInstance3D) -> ShaderMaterial:
	var glow: ShaderMaterial = ShaderMaterial.new()
	glow.shader = TalicGlowShader
	if mi.mesh != null and mi.mesh.get_surface_count() > 0:
		var base: BaseMaterial3D = mi.get_active_material(0) as BaseMaterial3D
		if base != null and base.transparency != BaseMaterial3D.TRANSPARENCY_DISABLED and base.albedo_texture != null:
			glow.set_shader_parameter("albedo_tex", base.albedo_texture)
			glow.set_shader_parameter("cutoff", maxf(0.05, base.alpha_scissor_threshold))
	return glow

## Only for the plain stand-in blade that is shown when a weapon file is missing.
func _make_talic_weapon_shader_material() -> ShaderMaterial:
	var smat: ShaderMaterial = ShaderMaterial.new()
	smat.shader = TalicShader
	smat.set_shader_parameter("albedo_tint", Color(0.76, 0.82, 0.90, 1.0))
	smat.set_shader_parameter("metallic_base", 0.62)
	smat.set_shader_parameter("roughness_base", 0.28)
	smat.set_shader_parameter("talic_level", ClientSession.active_talic_level)
	smat.set_shader_parameter("talic_color", ClientSession.active_talic_color)
	smat.set_shader_parameter("pulse_speed", 2.0)
	return smat

func _collect_mesh_instances_recursive(node: Node, out_list: Array[MeshInstance3D]) -> void:
	if node is MeshInstance3D:
		out_list.append(node as MeshInstance3D)
	for c: Node in node.get_children():
		_collect_mesh_instances_recursive(c, out_list)

func _on_corpus_equip_requested(domain: String, code: String) -> void:
	var dkey: String = domain.strip_edges().to_lower()
	var clean_code: String = code.strip_edges().to_lower()
	var player: CharacterBody3D = get_node_or_null("LocalPlayer") as CharacterBody3D
	if player == null:
		return
	if dkey == "weapons":
		if clean_code in ["off", "none", "unarmed", "clear"]:
			ClientSession.equip_corpus_weapon("UNARMED", "Unarmed (No Weapon)", "")
			return
		var item: Dictionary = CorpusCatalog.find_first_match("weapons", clean_code)
		var res_p: String = CorpusCatalog.resolve_asset_with_fallback("weapons", clean_code, "")
		if res_p.is_empty():
			ClientSession.push_system_chat("Weapon not found in CorpusCatalog: %s" % clean_code, "SYSTEM")
			return
		var wid: String = str(item.get("id", clean_code))
		ClientSession.equip_corpus_weapon(wid, wid.to_upper(), res_p)
		return
	if dkey == "shields":
		if _shield_instance_node != null and is_instance_valid(_shield_instance_node):
			_shield_instance_node.queue_free()
		_shield_instance_node = null
		if clean_code in ["off", "none", "clear"]:
			ClientSession.push_system_chat("Unequipped shield.", "SYSTEM")
			return
		var s_res: String = CorpusCatalog.resolve_asset_with_fallback("shields", clean_code, "")
		if s_res.is_empty() or _offhand_mount_node == null:
			ClientSession.push_system_chat("Shield not found in CorpusCatalog: %s" % clean_code, "SYSTEM")
			return
		var s_scene: Node3D = MapLoader.load_glb_scene_static(s_res, ProjectSettings.globalize_path(s_res))
		if s_scene != null:
			s_scene.name = "AuthenticRFShield"
			_offhand_mount_node.add_child(s_scene)
			_shield_instance_node = s_scene
			ClientSession.push_system_chat("Equipped shield -> %s" % clean_code.to_upper(), "SYSTEM")
		return
	if dkey == "boosters":
		if _booster_instance_node != null and is_instance_valid(_booster_instance_node):
			_booster_instance_node.queue_free()
		_booster_instance_node = null
		if clean_code in ["off", "none", "clear"]:
			ClientSession.push_system_chat("Unequipped booster.", "SYSTEM")
			return
		var b_res: String = CorpusCatalog.resolve_asset_with_fallback("boosters", clean_code, "")
		if b_res.is_empty() or _back_mount_node == null:
			ClientSession.push_system_chat("Booster not found in CorpusCatalog: %s" % clean_code, "SYSTEM")
			return
		var b_scene: Node3D = MapLoader.load_glb_scene_static(b_res, ProjectSettings.globalize_path(b_res))
		if b_scene != null:
			b_scene.name = "AuthenticRFBooster"
			_back_mount_node.add_child(b_scene)
			_booster_instance_node = b_scene
			ClientSession.push_system_chat("Equipped booster -> %s" % clean_code.to_upper(), "SYSTEM")
		return
	if dkey == "mounts":
		if _mount_instance_node != null and is_instance_valid(_mount_instance_node):
			_mount_instance_node.queue_free()
		_mount_instance_node = null
		if clean_code in ["off", "none", "clear"]:
			ClientSession.push_system_chat("Dismounted.", "SYSTEM")
			return
		var m_res: String = CorpusCatalog.resolve_asset_with_fallback("mounts", clean_code, "")
		if m_res.is_empty():
			ClientSession.push_system_chat("Mount not found in CorpusCatalog: %s" % clean_code, "SYSTEM")
			return
		var m_scene: Node3D = MapLoader.load_glb_scene_static(m_res, ProjectSettings.globalize_path(m_res))
		if m_scene != null:
			m_scene.name = "AuthenticRFMount"
			player.add_child(m_scene)
			_mount_instance_node = m_scene
			ClientSession.push_system_chat("Mounted -> %s" % clean_code.to_upper(), "SYSTEM")
		return
	if dkey == "armor" or dkey == "player_parts":
		if _corpus_armor_node != null and is_instance_valid(_corpus_armor_node):
			_corpus_armor_node.queue_free()
		_corpus_armor_node = null
		if clean_code in ["off", "none", "clear"]:
			ClientSession.push_system_chat("Cleared corpus %s preview." % dkey, "SYSTEM")
			return
		var a_res: String = CorpusCatalog.resolve_asset_with_fallback(dkey, clean_code, "")
		if a_res.is_empty() or _mounted_char_node == null:
			ClientSession.push_system_chat("Asset not found in %s: %s" % [dkey, clean_code], "SYSTEM")
			return
		var a_scene: Node3D = MapLoader.load_glb_scene_static(a_res, ProjectSettings.globalize_path(a_res))
		if a_scene != null:
			a_scene.name = "CorpusArmorOverlay"
			_mounted_char_node.add_child(a_scene)
			_corpus_armor_node = a_scene
			ClientSession.push_system_chat("Equipped %s -> %s" % [dkey, clean_code.to_upper()], "SYSTEM")

func _find_skeleton_recursive(node: Node) -> Skeleton3D:
	if node is Skeleton3D:
		return node as Skeleton3D
	for child: Node in node.get_children():
		var found: Skeleton3D = _find_skeleton_recursive(child)
		if found != null:
			return found
	return null

func _find_animation_player_recursive(node: Node) -> AnimationPlayer:
	if node is AnimationPlayer:
		return node as AnimationPlayer
	for child: Node in node.get_children():
		var found: AnimationPlayer = _find_animation_player_recursive(child)
		if found != null:
			return found
	return null

func _track_has_uniform_spacing_for_makima(anim: Animation, t_idx: int) -> bool:
	var k_cnt: int = anim.track_get_key_count(t_idx)
	if k_cnt < 4:
		return false
	var min_dt: float = 1e9
	var max_dt: float = 0.0
	for k: int in range(1, k_cnt):
		var dt: float = anim.track_get_key_time(t_idx, k) - anim.track_get_key_time(t_idx, k - 1)
		if dt > 1e-5:
			min_dt = minf(min_dt, dt)
			max_dt = maxf(max_dt, dt)
	if min_dt >= 1e8 or min_dt <= 0.0:
		return false
	return (max_dt / min_dt) <= 3.5

func _ensure_cross_clip_bone_track_parity(anim_player: AnimationPlayer, skel: Skeleton3D) -> int:
	if anim_player == null or skel == null:
		return 0
	var all_tracks: Dictionary = {}
	var clip_names: PackedStringArray = anim_player.get_animation_list()
	for anim_name_s: String in clip_names:
		if anim_name_s == "RESET":
			continue
		var anim: Animation = anim_player.get_animation(StringName(anim_name_s))
		if anim == null:
			continue
		for t_idx: int in range(anim.get_track_count()):
			var t_type: int = int(anim.track_get_type(t_idx))
			if t_type != Animation.TYPE_ROTATION_3D and t_type != Animation.TYPE_POSITION_3D and t_type != Animation.TYPE_SCALE_3D:
				continue
			var t_path: NodePath = anim.track_get_path(t_idx)
			var sub_name: String = String(t_path.get_concatenated_subnames())
			if sub_name.is_empty():
				continue
			var key_str: String = "%d|%s" % [t_type, String(t_path)]
			if not all_tracks.has(key_str):
				all_tracks[key_str] = {"path": t_path, "type": t_type, "bone": sub_name}
	if all_tracks.is_empty():
		return 0

	var motion_sc: float = maxf(skel.motion_scale, 1e-6)
	var padded_count: int = 0
	for anim_name_s: String in clip_names:
		if anim_name_s == "RESET":
			continue
		var anim: Animation = anim_player.get_animation(StringName(anim_name_s))
		if anim == null:
			continue
		var present: Dictionary = {}
		for t_idx: int in range(anim.get_track_count()):
			var t_type: int = int(anim.track_get_type(t_idx))
			var t_path: NodePath = anim.track_get_path(t_idx)
			present["%d|%s" % [t_type, String(t_path)]] = true
		var clip_end: float = maxf(anim.length, 0.032)
		for key_var: Variant in all_tracks.keys():
			var key_str: String = str(key_var)
			if present.has(key_str):
				continue
			var spec: Dictionary = all_tracks[key_str] as Dictionary
			var bone_name: String = str(spec["bone"])
			var bone_idx: int = skel.find_bone(bone_name)
			if bone_idx < 0:
				continue
			var t_path: NodePath = spec["path"] as NodePath
			var t_type: int = int(spec["type"])
			var rest: Transform3D = skel.get_bone_rest(bone_idx)
			var new_idx: int = anim.add_track(t_type as Animation.TrackType)
			anim.track_set_path(new_idx, t_path)
			anim.track_set_interpolation_type(new_idx, Animation.INTERPOLATION_LINEAR)
			if t_type == Animation.TYPE_ROTATION_3D:
				var q_rest: Quaternion = rest.basis.get_rotation_quaternion().normalized()
				anim.rotation_track_insert_key(new_idx, 0.0, q_rest)
				anim.rotation_track_insert_key(new_idx, clip_end, q_rest)
			elif t_type == Animation.TYPE_POSITION_3D:
				var p_rest: Vector3 = rest.origin / motion_sc
				anim.position_track_insert_key(new_idx, 0.0, p_rest)
				anim.position_track_insert_key(new_idx, clip_end, p_rest)
			elif t_type == Animation.TYPE_SCALE_3D:
				var s_rest: Vector3 = rest.basis.get_scale()
				anim.scale_track_insert_key(new_idx, 0.0, s_rest)
				anim.scale_track_insert_key(new_idx, clip_end, s_rest)
			padded_count += 1
	return padded_count

func _upgrade_animations_for_godot48(anim_player: AnimationPlayer, skel: Skeleton3D = null) -> int:
	var has_makima: bool = ClassDB.class_has_integer_constant(&"Animation", &"INTERPOLATION_MAKIMA")
	var makima_mode: int = ClassDB.class_get_integer_constant(&"Animation", &"INTERPOLATION_MAKIMA") if has_makima else int(Animation.INTERPOLATION_LINEAR)
	var upgraded_count: int = 0
	slerp_rotation_track_count = 0
	if skel != null:
		_ensure_cross_clip_bone_track_parity(anim_player, skel)

	for anim_name: StringName in anim_player.get_animation_list():
		var anim: Animation = anim_player.get_animation(anim_name)
		if anim == null:
			continue
		var sname: String = String(anim_name)
		if sname in ["Idle", "Walk", "Run"]:
			anim.loop_mode = Animation.LOOP_LINEAR
		elif sname in ["Attack", "AttackTop", "AttackBottom", "Jump", "Hit", "Death", "Create"]:
			anim.loop_mode = Animation.LOOP_NONE

		for t_idx: int in range(anim.get_track_count()):
			var t_type: int = int(anim.track_get_type(t_idx))
			if t_type == Animation.TYPE_ROTATION_3D:
				anim.track_set_interpolation_type(t_idx, Animation.INTERPOLATION_LINEAR)
				slerp_rotation_track_count += 1
			elif has_makima and t_type in [Animation.TYPE_POSITION_3D, Animation.TYPE_SCALE_3D, Animation.TYPE_VALUE]:
				if _track_has_uniform_spacing_for_makima(anim, t_idx):
					anim.track_set_interpolation_type(t_idx, makima_mode as Animation.InterpolationType)
					upgraded_count += 1
				else:
					anim.track_set_interpolation_type(t_idx, Animation.INTERPOLATION_LINEAR)
	return upgraded_count
