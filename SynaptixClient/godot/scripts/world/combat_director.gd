extends Node3D
## Milestone 2, 3, 4 & 5 Combat, Targeting & Actor Director (Feature-Sliced Architecture):
## - Coordinates Tier-0 targetable world actors (offline HQ Training Sentinels + up to `MAX_FULL_NODE_ACTORS`
##   nearest live `ZoneServer` actors) and overflows additional actors (`33..500+`) into `ChipWarCrowdManager`.
## - Enforces `allow_move_while_casting: bool` (`false` default for Basic Attack & standard skills/forces).
## - Legacy boss mappings and synthetic selection/talic visuals are preview-only.
## - Delegates all combat VFX pooling to `CombatVfxPool` (`res://scripts/vfx/combat_vfx_pool.gd`) and
##   all Synaptix traversal/surface/water VFX pooling to `TraversalVfxPool` (`res://scripts/vfx/traversal_vfx_pool.gd`).

signal cooldowns_updated(cooldowns: Dictionary)
signal actors_snapshot_updated(actors_list: Array)
signal hotbar_defs_changed(defs: Array)
signal monster_defeated(monster_name: String, serial: int)

const TalicShader: Shader = preload("res://shaders/talic_resonance_pbr.gdshader")
const CombatVfxPoolScript: GDScript = preload("res://scripts/vfx/combat_vfx_pool.gd")
const TraversalVfxPoolScript: GDScript = preload("res://scripts/vfx/traversal_vfx_pool.gd")
const ChefVfxPlayerScript: GDScript = preload("res://scripts/vfx/chef_vfx_player.gd")
const MonsterAuraFxScript: GDScript = preload("res://scripts/world/monster_aura_fx.gd")

const SkillTargets: GDScript = preload("res://scripts/world/skill_targets.gd")
const RfForces: GDScript = preload("res://scripts/vfx/forces/force_stage.gd")
const VfxBudget: GDScript = preload("res://scripts/vfx/vfx_budget.gd")
const LiveActorDirector: GDScript = preload("res://scripts/world/live_actor_director.gd")
const AttackRange: GDScript = preload("res://scripts/world/attack_range.gd")

const MAX_FULL_NODE_ACTORS: int = 32
## "Selected serial" of the player's own character.
const SELF_SERIAL: int = -1
const ALLY_RANGE_M: float = 22.0
## Own numbers for effects that only this computer knows, apart from the numbers of the server.
const LOCAL_SKILL_EFFECT: int = 10000
const LOCAL_FORCE_EFFECT: int = 20000
## The server does not send the levels of the player's own forces yet.
const LOCAL_FORCE_LEVEL: int = 1
## An answer of the server that comes later than this belongs to another cast.
const OWN_FORCE_SEC: float = 3.0

const SKILL_BAR_DEFS: Array[Dictionary] = [
	{"slot": 1, "key": "1", "name": "Severing Slash", "kind": "gen", "cd": 0.9, "fp": 0, "sp": 18, "mult": 1.0, "range_m": 6.5, "allow_move_while_casting": false},
	{"slot": 2, "key": "2", "name": "Cross-Cleaver", "kind": "skill", "skill_id": 12, "edf_index": 0, "cd": 2.8, "fp": 45, "sp": 35, "mult": 1.85, "range_m": 8.0, "allow_move_while_casting": false},
	{"slot": 3, "key": "3", "name": "Velocity Surge", "kind": "buff_speed", "eff_id": 301, "cd": 12.0, "fp": 80, "sp": 40, "dur": 18, "allow_move_while_casting": true},
	{"slot": 4, "key": "4", "name": "Ether Nova", "kind": "force", "force_id": 7, "edf_index": 0, "cd": 4.2, "fp": 140, "sp": 0, "mult": 2.35, "range_m": 22.0, "allow_move_while_casting": false},
	{"slot": 5, "key": "5", "name": "Aegis Barrier", "kind": "buff_shield", "eff_id": 302, "cd": 15.0, "fp": 110, "sp": 0, "dur": 24, "allow_move_while_casting": false},
	{"slot": 6, "key": "6", "name": "Piercing Bolt", "kind": "skill", "skill_id": 27, "edf_index": 1, "cd": 2.2, "fp": 55, "sp": 25, "mult": 1.55, "range_m": 26.0, "allow_move_while_casting": false},
	{"slot": 7, "key": "7", "name": "Vital Recovery", "kind": "heal", "cd": 8.0, "fp": 60, "sp": 0, "allow_move_while_casting": false},
	{"slot": 8, "key": "8", "name": "Sovereign Overdrive", "kind": "buff_overdrive", "eff_id": 303, "cd": 20.0, "fp": 160, "sp": 60, "dur": 15, "allow_move_while_casting": false},
]

## Sample actions that only change this computer.
const SAMPLE_KINDS: Array[String] = ["buff_speed", "buff_shield", "heal", "buff_overdrive"]

## A player's sample slots are empty until the player fills them; a game master and the offline stage keep them.
func _fit_sample_slots() -> void:
	var changed: bool = false
	for i: int in range(mini(_skill_bar_defs.size(), SKILL_BAR_DEFS.size())):
		var sample: Dictionary = SKILL_BAR_DEFS[i]
		if not str(sample["kind"]) in SAMPLE_KINDS or bool(_skill_bar_defs[i].get("picked", false)):
			continue
		var want: Dictionary = sample.duplicate(true) if ClientSession.may_show_local() \
			else {"slot": sample["slot"], "key": sample["key"], "name": "", "kind": "empty", "cd": 0.0, "fp": 0, "sp": 0}
		if str(_skill_bar_defs[i]["kind"]) != str(want["kind"]):
			_skill_bar_defs[i] = want
			changed = true
	if changed:
		hotbar_defs_changed.emit(_skill_bar_defs)

var player_path: NodePath = NodePath("../LocalPlayer")
var crowd_manager_path: NodePath = NodePath("../ChipWarCrowdManager")
var nameplates_visible: bool = true
var authentic_vfx_glb_count: int = 0
var rigged_monster_actor_count: int = 0
var monster_aura_fx_count: int = 0
var last_prereq_block_reason: String = ""

const BOSS_PRESET_CATALOG: Dictionary = {
	"belphegor": {"serial": 910101, "net_index": 201, "name": "BELPHEGOR", "level": 65, "hp": 250000, "glb": "belphegor.glb", "tint": Color("#e85a4f")},
	"calliana_princess": {"serial": 910102, "net_index": 202, "name": "CALLIANA PRINCESS", "level": 65, "hp": 210000, "glb": "calliana_princess.glb", "tint": Color("#b980f0")},
	"dagan": {"serial": 910103, "net_index": 203, "name": "DAGAN", "level": 65, "hp": 320000, "glb": "dagan.glb", "tint": Color("#e0a84b")},
	"holystone_keeper": {"serial": 910104, "net_index": 204, "name": "HOLYSTONE KEEPER", "level": 65, "hp": 400000, "glb": "holystone_keeper.glb", "tint": Color("#64c8f0")},
}

var _skill_bar_defs: Array[Dictionary] = []
var _combat_vfx: CombatVfxPool = null
var _auto_serial: int = 0
var _auto_slot: int = 1
# An attack that waits until the character has walked into range.
const NPC_STOP_M: float = 3.0
## A monster counts as attacking this long after its last hit on anyone.
const AGGRO_MS: int = 8000
## A press of the attack key shorter than this is one attack; a longer one attacks for as long as it is held.
const HOLD_MS: int = 300
## An attack the server never answered is forgotten after this.
const ANSWER_TIMEOUT_MS: int = 2000
const BASIC_ATTACK: Dictionary = {"name": "Attack", "kind": "gen", "cd": 1.0, "fp": 0, "sp": 0, "range_m": 6.5}
## Sent attacks waiting for the server's answer, oldest first. The server answers in order.
var _pending: Array[Dictionary] = []
## Added to the normal attack's pace each time the server says it came too soon.
var _delay_extra: float = 0.0
var _attack_key: Key = KEY_NONE
var _attack_key_at: int = 0
var _single_attack: bool = false
var _aggro_until: Dictionary = {} # serial -> Time.get_ticks_msec()
var _queued_serial: int = 0
var _queued_slot: int = 1
var _queued_walking: bool = false
var _range_scale: float = 1.0
var _range_refusals: int = 0
var _traversal_vfx: TraversalVfxPool = null
var _actors: Dictionary = {}
var _live: Node = null # monsters and NPCs reported by the server
var _cooldowns: Dictionary = {}
var _selected_serial: int = 0
var _target_ring: MeshInstance3D = null
var _overdrive_active: bool = false
## Buffs and heals waiting for the server: "source:index" -> the slot that asked.
var _asked: Dictionary = {}
var _own_force: Dictionary = {}      # the last remastered force of the player: {code, key, source, at}
var _radar_emit_accum: float = 0.0
var _rng: RandomNumberGenerator = RandomNumberGenerator.new()

# Authentic Cora Animus 3D Companion State
var _animus_node: Node3D = null
var _animus_ap: AnimationPlayer = null
var _animus_slug: String = ""
var _animus_stance: String = "FOLLOW"
var _animus_attack_cd: float = 0.0
var _animus_moving: bool = false

# Authentic Bellato MAU (`Unit`) & Faction Guard Tower (`GuardTower`) Showcase State
var _mau_node: Node3D = null
var _mau_ap: AnimationPlayer = null
var _mau_slug: String = ""
var _mau_moving: bool = false
var _mau_attack_cd: float = 0.0
var _deployed_towers: Array[Node3D] = []
var _tower_attack_cds: Dictionary = {}
var combat_ai_enabled: bool = false
var _corpus_spawn_serial: int = 85000
var _corpus_preview_nodes: Array[Node3D] = []
var _map_preview_nodes: Array[Node3D] = []

func _ready() -> void:
	add_to_group(&"combat_director")
	_rng.seed = 0x4152026
	_skill_bar_defs.clear()
	for sdef: Dictionary in SKILL_BAR_DEFS:
		_skill_bar_defs.append(sdef.duplicate(true))
		_cooldowns[int(sdef["slot"])] = 0.0
	_bind_default_edf_indices()

	_combat_vfx = CombatVfxPoolScript.new()
	_combat_vfx.name = "CombatVfxPool"
	add_child(_combat_vfx)
	authentic_vfx_glb_count = _combat_vfx.authentic_vfx_glb_count

	_traversal_vfx = TraversalVfxPoolScript.new()
	_traversal_vfx.name = "TraversalVfxPool"
	add_child(_traversal_vfx)

	# Native case 18 is not proof that every Tab/LMB selection uses that effect.
	if CombatVfxPool.legacy_preview_enabled():
		_build_target_ring()
	ClientSession.remote_actor_moved.connect(_on_remote_actor_moved)
	_live = LiveActorDirector.new()
	_live.name = "LiveActors"
	add_child(_live)
	_live.setup(self)
	ClientSession.combat_resolved.connect(_on_wire_combat_resolved)
	ClientSession.target_changed.connect(_on_target_changed)
	ClientSession.player_changed.connect(_on_player_changed)
	ClientSession.player_gone.connect(func(serial: int, _reason: int) -> void: remove_live_actor(serial))
	ClientSession.entered_field.connect(_on_entered_field)
	ClientSession.attack_failed.connect(_on_attack_refused)
	ClientSession.actor_died.connect(_on_actor_died)
	ClientSession.actor_stood_up.connect(func(serial: int) -> void: _set_actor_fallen(serial, false))
	ClientSession.left_field.connect(_on_left_field)
	ClientSession.vitals_changed.connect(func(_a: int, _b: int, _c: int, _d: int, _e: int, _f: int, _g: int, _h: int) -> void:
		if _selected_serial == SELF_SERIAL and bool(ClientSession.active_target.get("is_self", false)):
			_publish_selected_target()
	)
	ClientSession.boss_spawn_requested.connect(func(slug: String) -> void: spawn_boss_by_slug(slug))
	ClientSession.entered_field.connect(func(_s: int, _m: int, _p: Vector3) -> void: _fit_sample_slots())
	ClientSession.gm_state_changed.connect(func(_gm: bool) -> void: _fit_sample_slots())
	ClientSession.left_field.connect(_fit_sample_slots)
	_fit_sample_slots()
	ClientSession.cast_answered.connect(_on_cast_answered)
	ClientSession.mau_command_requested.connect(func(arg: String) -> void: handle_mau_command(arg))
	ClientSession.tower_command_requested.connect(func(arg: String) -> void: handle_tower_command(arg))
	ClientSession.ai_sandbox_toggled.connect(func(en: bool) -> void: set_combat_ai_enabled(en))
	ClientSession.corpus_spawn_requested.connect(func(dom: String, q: String) -> void: spawn_corpus_entity(dom, q))
	ClientSession.corpus_vfx_requested.connect(func(code: String) -> void: preview_corpus_vfx(code))
	ClientSession.map_corpus_preview_toggled.connect(func(en: bool) -> void: toggle_map_corpus_preview(en))
	ClientSession.skill_force_catalog_loaded.connect(func(_sc: int, _fc: int) -> void: _bind_default_edf_indices())
	ThemeManager.theme_changed.connect(func(_id: String, _tok: Dictionary) -> void: _refresh_target_ring_theme())

func _bind_default_edf_indices() -> void:
	if not ClientSession.skill_force_loaded:
		return
	var first_melee_idx: int = -1
	var second_melee_idx: int = -1
	for rec: Dictionary in ClientSession.skill_catalog:
		var wf: String = str(rec.get("weapon_family", "")).to_upper()
		var req_pt: int = int(rec.get("required_pt", 1))
		if wf == "MELEE" and req_pt <= 50:
			var r_idx: int = int(rec.get("index", 0))
			if first_melee_idx < 0:
				first_melee_idx = r_idx
			elif second_melee_idx < 0:
				second_melee_idx = r_idx
				break
	if first_melee_idx >= 0 and _skill_bar_defs.size() >= 2:
		_skill_bar_defs[1]["edf_index"] = first_melee_idx
		_skill_bar_defs[1]["skill_id"] = first_melee_idx
	if second_melee_idx >= 0 and _skill_bar_defs.size() >= 6:
		_skill_bar_defs[5]["edf_index"] = second_melee_idx
	elif first_melee_idx >= 0 and _skill_bar_defs.size() >= 6:
		_skill_bar_defs[5]["edf_index"] = first_melee_idx
	if first_melee_idx >= 0 and _skill_bar_defs.size() >= 6:
		_skill_bar_defs[5]["skill_id"] = int(_skill_bar_defs[5]["edf_index"])

	if not ClientSession.force_catalog.is_empty() and _skill_bar_defs.size() >= 4:
		var first_force: Dictionary = ClientSession.force_catalog[0]
		_skill_bar_defs[3]["edf_index"] = int(first_force.get("index", 0))

func get_combat_vfx_pool() -> CombatVfxPool:
	return _combat_vfx

func get_traversal_vfx_pool() -> TraversalVfxPool:
	return _traversal_vfx

func get_skill_defs() -> Array[Dictionary]:
	return _skill_bar_defs

func assign_hotbar_slot(slot_num: int, name_str: String, kind: String, edf_index: int) -> void:
	if slot_num < 1 or slot_num > _skill_bar_defs.size():
		return
	var sdef: Dictionary = _skill_bar_defs[slot_num - 1]
	sdef["name"] = name_str
	sdef["kind"] = kind
	sdef["edf_index"] = edf_index
	if kind == "skill":
		sdef["skill_id"] = edf_index # The number the server gets.
	sdef["picked"] = true
	sdef["range_m"] = 22.0 if kind == "force" else 8.5
	sdef["mult"] = 2.15 if kind == "force" else 1.85
	hotbar_defs_changed.emit(_skill_bar_defs)

func can_skill_move_while_casting(slot_num: int) -> bool:
	if slot_num < 1 or slot_num > _skill_bar_defs.size():
		return false
	var sdef: Dictionary = _skill_bar_defs[slot_num - 1]
	return bool(sdef.get("allow_move_while_casting", false))

func get_vfx_pool_stats() -> Dictionary:
	var stats: Dictionary = _combat_vfx.get_pool_stats() if _combat_vfx != null else {}
	if _traversal_vfx != null:
		var t_stats: Dictionary = _traversal_vfx.get_pool_stats()
		for k_var: Variant in t_stats.keys():
			stats[str(k_var)] = t_stats[k_var]
	stats["tier0_actor_count"] = _actors.size()
	stats["tier0_actor_cap"] = MAX_FULL_NODE_ACTORS
	stats["monster_aura_fx_count"] = monster_aura_fx_count
	return stats

func spawn_melee_slash_vfx(origin_pos: Vector3, yaw_rad: float, scale_mult: float = 1.0) -> void:
	if _combat_vfx != null:
		_combat_vfx.spawn_melee_slash(origin_pos, yaw_rad, scale_mult)

func spawn_traversal_vfx(
	kind: String,
	world_pos: Vector3,
	_yaw_rad: float = 0.0,
	surface_type: String = "DRY_EARTH",
	scale_mult: float = 1.0,
	extra_dir: Vector3 = Vector3.FORWARD
) -> void:
	if _traversal_vfx != null:
		_traversal_vfx.emit_event(kind, world_pos, surface_type, scale_mult, extra_dir)

func get_actor_world_position(serial: int) -> Variant:
	if not _actors.has(serial):
		return null
	var rec: Dictionary = _actors[serial]
	var n: Node3D = rec.get("node", null) as Node3D
	return n.global_position if n != null else null

func toggle_nameplates_visible() -> bool:
	nameplates_visible = not nameplates_visible
	for ser_var: Variant in _actors.keys():
		var rec: Dictionary = _actors[int(ser_var)]
		var n: Node3D = rec.get("node", null) as Node3D
		if n != null:
			var tag: Node3D = n.get_node_or_null("Nameplate3D") as Node3D
			if tag != null:
				tag.visible = nameplates_visible
	ClientSession.push_system_chat("Character Nameplates -> %s ([=])" % ["VISIBLE" if nameplates_visible else "HIDDEN"], "SYSTEM")
	return nameplates_visible

func clear_dummy_sentinels() -> void:
	var to_remove: Array[int] = []
	for ser_var: Variant in _actors.keys():
		var ser: int = int(ser_var)
		var rec: Dictionary = _actors[ser]
		if bool(rec.get("is_dummy", false)):
			var n: Node3D = rec.get("node", null) as Node3D
			if n != null and is_instance_valid(n):
				n.queue_free()
			to_remove.append(ser)
	for ser: int in to_remove:
		_actors.erase(ser)
		if _selected_serial == ser:
			_selected_serial = 0
			_publish_selected_target()
	rigged_monster_actor_count = 0
	monster_aura_fx_count = 0

func spawn_plaza_training_sentinels(origin_pos: Vector3) -> void:
	var presets: Array[Dictionary] = [
		{"serial": 900101, "net_index": 101, "name": "CALIANA ARCHER", "level": 63, "hp": 32000, "offset": Vector3(3.2, 0.0, -4.2), "talic": 5, "tint": Color("#a98fd4"), "glb": "caliana_archer.glb", "boss": false, "patrol_r": 2.2},
		{"serial": 900102, "net_index": 102, "name": "EISEN ASSAULTER", "level": 65, "hp": 48000, "offset": Vector3(-5.0, 0.0, -6.4), "talic": 6, "tint": Color("#d9606c"), "glb": "eisen_assaulter.glb", "boss": true, "patrol_r": 2.6},
		{"serial": 900103, "net_index": 103, "name": "FLEM SCOUT", "level": 61, "hp": 26000, "offset": Vector3(0.4, 0.0, -9.8), "talic": 7, "tint": Color("#d8b065"), "glb": "flem.glb", "boss": false, "patrol_r": 2.4},
	]
	var space: PhysicsDirectSpaceState3D = get_world_3d().direct_space_state
	for p: Dictionary in presets:
		var ser: int = int(p["serial"])
		if _actors.has(ser):
			continue
		var desired: Vector3 = origin_pos + (p["offset"] as Vector3)
		if space != null:
			var q: PhysicsRayQueryParameters3D = PhysicsRayQueryParameters3D.create(desired + Vector3(0.0, 25.0, 0.0), desired - Vector3(0.0, 35.0, 0.0))
			q.collision_mask = 2
			var hit: Dictionary = space.intersect_ray(q)
			if not hit.is_empty():
				var hp_pos: Vector3 = hit["position"]
				desired = hp_pos
		_create_or_update_actor(
			ser,
			int(p["net_index"]),
			str(p["name"]),
			int(p["level"]),
			true,
			true,
			int(p["hp"]),
			desired,
			int(p["talic"]),
			p["tint"] as Color,
			str(p.get("glb", "")),
			bool(p.get("boss", false)),
			float(p.get("patrol_r", 2.2))
		)

func spawn_boss_by_slug(raw_slug: String) -> bool:
	if not ClientSession.may_show_local():
		return false
	var key: String = raw_slug.strip_edges().to_lower()
	if key == "princess":
		key = "calliana_princess"
	elif key == "keeper" or key == "hsk":
		key = "holystone_keeper"
	if not BOSS_PRESET_CATALOG.has(key):
		if not key.is_empty() and spawn_corpus_entity("monsters", key):
			return true
		ClientSession.push_system_chat(
			"Usage: %boss <belphegor | calliana_princess | dagan | holystone_keeper | any monster ID>",
			"SYSTEM"
		)
		return false
	var bdef: Dictionary = BOSS_PRESET_CATALOG[key] as Dictionary
	var p_node: Node3D = get_node_or_null(player_path) as Node3D
	var origin: Vector3 = p_node.global_position if p_node != null else ClientSession.local_godot_pos
	var fwd: Vector3 = (-p_node.global_transform.basis.z) if p_node != null else Vector3.FORWARD
	fwd.y = 0.0
	if fwd.length_squared() < 0.001:
		fwd = Vector3.FORWARD
	fwd = fwd.normalized()
	var desired: Vector3 = origin + fwd * 7.5
	var space: PhysicsDirectSpaceState3D = get_world_3d().direct_space_state if get_world_3d() != null else null
	if space != null:
		var q: PhysicsRayQueryParameters3D = PhysicsRayQueryParameters3D.create(desired + Vector3(0.0, 25.0, 0.0), desired - Vector3(0.0, 35.0, 0.0))
		q.collision_mask = 2
		var hit: Dictionary = space.intersect_ray(q)
		if not hit.is_empty():
			desired = hit["position"] as Vector3
	var ser: int = int(bdef["serial"])
	if _actors.has(ser):
		var old_rec: Dictionary = _actors[ser] as Dictionary
		var old_n: Node3D = old_rec.get("node", null) as Node3D
		if old_n != null and is_instance_valid(old_n):
			old_n.queue_free()
		_actors.erase(ser)
	_create_or_update_actor(
		ser,
		int(bdef["net_index"]),
		str(bdef["name"]),
		int(bdef["level"]),
		true,
		true,
		int(bdef["hp"]),
		desired,
		7,
		bdef["tint"] as Color,
		str(bdef["glb"]),
		true,
		3.0
	)
	if _actors.has(ser):
		var new_rec: Dictionary = _actors[ser] as Dictionary
		var new_n: Node3D = new_rec.get("node", null) as Node3D
		if new_n != null:
			var to_p: Vector3 = origin - new_n.global_position
			to_p.y = 0.0
			if to_p.length_squared() > 0.01:
				new_n.rotation.y = atan2(-to_p.x, -to_p.z)
	select_target_by_serial(ser)
	ClientSession.push_system_chat("World Boss Summoned -> %s (%s)" % [str(bdef["name"]), str(bdef["glb"])], "COMBAT")
	return true

func summon_animus(slug: String, stance: String = "FOLLOW") -> bool:
	# No animus request goes to the server yet: a player must not see one that is not there.
	if not ClientSession.may_show_local():
		return false
	recall_animus()
	var clean_slug: String = slug.strip_edges().to_lower()
	if clean_slug.is_empty():
		return false
	var p_node: Node3D = get_node_or_null(player_path) as Node3D
	var p_pos: Vector3 = p_node.global_position if p_node != null else ClientSession.local_godot_pos
	var right_v: Vector3 = (p_node.global_transform.basis.x) if p_node != null else Vector3.RIGHT
	right_v.y = 0.0
	right_v = right_v.normalized() if right_v.length_squared() > 0.001 else Vector3.RIGHT
	var spawn_pos: Vector3 = p_pos + right_v * 2.2
	var space: PhysicsDirectSpaceState3D = get_world_3d().direct_space_state if get_world_3d() != null else null
	if space != null:
		var q: PhysicsRayQueryParameters3D = PhysicsRayQueryParameters3D.create(spawn_pos + Vector3(0.0, 15.0, 0.0), spawn_pos - Vector3(0.0, 25.0, 0.0))
		q.collision_mask = 2
		var hit: Dictionary = space.intersect_ray(q)
		if not hit.is_empty():
			spawn_pos = hit["position"] as Vector3

	var root: Node3D = Node3D.new()
	root.name = "CoraAnimus_%s" % clean_slug
	add_child(root)
	root.global_position = spawn_pos

	var an_paths: Dictionary = MapLoader.resolve_asset_glb_paths("animus", "%s.glb" % clean_slug)
	var an_scene: Node3D = MapLoader.load_glb_scene_static(str(an_paths["res"]), str(an_paths["abs"]))
	if an_scene == null:
		var an_corpus_res: String = CorpusCatalog.resolve_asset_with_fallback("animus", clean_slug, "")
		if not an_corpus_res.is_empty():
			an_scene = MapLoader.load_glb_scene_static(an_corpus_res, ProjectSettings.globalize_path(an_corpus_res))
	if an_scene != null:
		an_scene.name = "RiggedAnimus"
		root.add_child(an_scene)
		_animus_ap = _configure_monster_anim_player(an_scene)
	else:
		var fallback_mi: MeshInstance3D = MeshInstance3D.new()
		var cap: CapsuleMesh = CapsuleMesh.new()
		cap.radius = 0.36
		cap.height = 1.65
		fallback_mi.mesh = cap
		fallback_mi.position = Vector3(0.0, 0.85, 0.0)
		root.add_child(fallback_mi)
		_animus_ap = null

	var tag: Label3D = Label3D.new()
	tag.name = "Nameplate3D"
	tag.text = "[ANIMUS] %s" % clean_slug.to_upper()
	tag.font_size = 22
	tag.outline_size = 5
	tag.modulate = Color("#c8a8ff")
	tag.outline_modulate = Color(0.02, 0.03, 0.06, 0.92)
	tag.billboard = BaseMaterial3D.BILLBOARD_ENABLED
	tag.pixel_size = 0.0040
	var an_bounds: AABB = MapLoader.actor_bounds(an_paths)
	tag.position = Vector3.UP * (an_bounds.end.y if an_bounds.has_volume() else 2.35)
	tag.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	root.add_child(tag)

	if p_node != null:
		root.rotation.y = p_node.rotation.y
	_animus_node = root
	_animus_slug = clean_slug
	_animus_stance = stance.to_upper()
	_animus_moving = false
	_animus_attack_cd = 0.0
	ClientSession.push_system_chat("Summoned Cora Animus -> %s (Stance: %s)." % [clean_slug.to_upper(), _animus_stance], "SYSTEM")
	return true

func recall_animus() -> void:
	if _animus_node != null and is_instance_valid(_animus_node):
		_animus_node.queue_free()
	if not _animus_slug.is_empty():
		ClientSession.push_system_chat("Recalled Cora Animus -> %s." % _animus_slug.to_upper(), "SYSTEM")
	_animus_node = null
	_animus_ap = null
	_animus_slug = ""
	_animus_moving = false

func set_animus_stance(stance: String) -> void:
	_animus_stance = stance.strip_edges().to_upper()
	if not _animus_slug.is_empty():
		ClientSession.push_system_chat("Animus %s Stance -> %s." % [_animus_slug.to_upper(), _animus_stance], "SYSTEM")

func get_animus_state() -> Dictionary:
	return {
		"active": _animus_node != null and is_instance_valid(_animus_node),
		"slug": _animus_slug,
		"stance": _animus_stance,
	}

func _tick_animus_companion(delta: float) -> void:
	if _animus_node == null or not is_instance_valid(_animus_node):
		return
	if _animus_attack_cd > 0.0:
		_animus_attack_cd = maxf(0.0, _animus_attack_cd - delta)
	var p_node: Node3D = get_node_or_null(player_path) as Node3D
	var p_pos: Vector3 = p_node.global_position if p_node != null else ClientSession.local_godot_pos
	var right_v: Vector3 = p_node.global_transform.basis.x if p_node != null else Vector3.RIGHT
	right_v.y = 0.0
	right_v = right_v.normalized() if right_v.length_squared() > 0.001 else Vector3.RIGHT

	var desired_pos: Vector3 = _animus_node.global_position
	var engage_target_pos: Vector3 = Vector3.ZERO
	var has_target_engage: bool = false

	if _animus_stance == "ATTK" and _selected_serial != 0 and _actors.has(_selected_serial):
		var trec: Dictionary = _actors[_selected_serial] as Dictionary
		var tnode: Node3D = trec.get("node", null) as Node3D
		if tnode != null and is_instance_valid(tnode):
			engage_target_pos = tnode.global_position
			has_target_engage = true
			desired_pos = engage_target_pos
	elif combat_ai_enabled and _animus_stance != "HOLD":
		var ai_t: Dictionary = _find_nearest_hostile(_animus_node.global_position, 24.0, _selected_serial)
		if not ai_t.is_empty():
			var tn: Node3D = ai_t["node"] as Node3D
			engage_target_pos = tn.global_position
			has_target_engage = true
			desired_pos = engage_target_pos
		else:
			desired_pos = p_pos + right_v * 2.2
	elif _animus_stance != "HOLD":
		desired_pos = p_pos + right_v * 2.2

	var diff: Vector3 = desired_pos - _animus_node.global_position
	diff.y = 0.0
	var dist: float = diff.length()
	var stop_dist: float = 2.8 if has_target_engage else 0.45
	var w3d: World3D = get_world_3d()
	if _animus_stance != "HOLD" and dist > stop_dist:
		var move_spd: float = 5.4 if dist > 6.0 else 3.6
		var step_res: Dictionary = MonsterMotor.step_grounded_move(
			_animus_node, w3d, diff, move_spd, dist - stop_dist, delta, 8.0, 0.65, 12.0
		)
		var did_move: bool = bool(step_res.get("moved", false))
		if did_move and not _animus_moving:
			_animus_moving = true
			if _animus_ap != null and is_instance_valid(_animus_ap) and _animus_ap.has_animation(&"Walk"):
				_animus_ap.play(&"Walk", 0.14)
		elif not did_move and _animus_moving:
			_animus_moving = false
			if _animus_ap != null and is_instance_valid(_animus_ap) and _animus_ap.has_animation(&"Idle"):
				_animus_ap.play(&"Idle", 0.16)
	else:
		MonsterMotor.snap_to_ground(_animus_node, w3d, delta, 10.0, false)
		if _animus_moving:
			_animus_moving = false
			if _animus_ap != null and is_instance_valid(_animus_ap) and _animus_ap.has_animation(&"Idle"):
				_animus_ap.play(&"Idle", 0.16)
		if has_target_engage:
			var to_t: Vector3 = engage_target_pos - _animus_node.global_position
			to_t.y = 0.0
			if to_t.length_squared() > 0.01:
				_animus_node.rotation.y = lerp_angle(_animus_node.rotation.y, atan2(-to_t.x, -to_t.z), clampf(delta * 7.5, 0.0, 1.0))
			if _animus_attack_cd <= 0.0:
				_animus_attack_cd = 1.65
				if _animus_ap != null and is_instance_valid(_animus_ap) and _animus_ap.has_animation(&"Attack"):
					_animus_ap.play(&"Attack", 0.10)
					if _animus_ap.has_animation(&"Idle"):
						_animus_ap.queue(&"Idle")
				if combat_ai_enabled:
					var hit_t: Dictionary = _find_nearest_hostile(_animus_node.global_position, 6.5, _selected_serial)
					if not hit_t.is_empty():
						_apply_ai_companion_damage(hit_t, _animus_slug.to_upper(), _rng.randi_range(1450, 2650), _animus_node.global_position, false)

func handle_mau_command(arg: String) -> bool:
	var clean: String = arg.strip_edges().to_lower()
	if clean in ["off", "dismiss", "recall", "clear"]:
		dismiss_mau_unit()
		return true
	if clean.is_empty():
		ClientSession.push_system_chat("Usage: %mau <goliath | catapult | any MAU ID | off>", "SYSTEM")
		return false
	return spawn_mau_unit(clean)

func spawn_mau_unit(slug: String) -> bool:
	if not ClientSession.may_show_local():
		return false
	dismiss_mau_unit()
	var clean_slug: String = slug.strip_edges().to_lower()
	var p_node: Node3D = get_node_or_null(player_path) as Node3D
	var p_pos: Vector3 = p_node.global_position if p_node != null else ClientSession.local_godot_pos
	var left_v: Vector3 = -(p_node.global_transform.basis.x) if p_node != null else Vector3.LEFT
	left_v.y = 0.0
	left_v = left_v.normalized() if left_v.length_squared() > 0.001 else Vector3.LEFT
	var spawn_pos: Vector3 = p_pos + left_v * 3.2
	var g_sample: Dictionary = MonsterMotor.sample_ground(get_world_3d(), spawn_pos, 14.0, 24.0)
	if bool(g_sample.get("hit", false)):
		spawn_pos.y = float(g_sample["y"])

	var root: Node3D = Node3D.new()
	root.name = "BellatoMAU_%s" % clean_slug
	add_child(root)
	root.global_position = spawn_pos

	var u_paths: Dictionary = MapLoader.resolve_asset_glb_paths("units", "%s.glb" % clean_slug)
	var u_scene: Node3D = MapLoader.load_glb_scene_static(str(u_paths["res"]), str(u_paths["abs"]))
	if u_scene == null:
		var mau_res: String = CorpusCatalog.resolve_asset_with_fallback("mau", clean_slug, "")
		if not mau_res.is_empty():
			u_scene = MapLoader.load_glb_scene_static(mau_res, ProjectSettings.globalize_path(mau_res))
	if u_scene != null:
		u_scene.name = "RiggedMAU"
		root.add_child(u_scene)
		_mau_ap = _configure_monster_anim_player(u_scene, true)
	else:
		var fb: MeshInstance3D = MeshInstance3D.new()
		var box: BoxMesh = BoxMesh.new()
		box.size = Vector3(1.8, 3.2, 1.6)
		fb.mesh = box
		fb.position = Vector3(0.0, 1.6, 0.0)
		root.add_child(fb)
		_mau_ap = null

	var tag: Label3D = Label3D.new()
	tag.name = "Nameplate3D"
	tag.text = "[BELLATO MAU] %s" % clean_slug.to_upper()
	tag.font_size = 22
	tag.outline_size = 5
	tag.modulate = Color("#7ac4ea")
	tag.outline_modulate = Color(0.02, 0.03, 0.06, 0.92)
	tag.billboard = BaseMaterial3D.BILLBOARD_ENABLED
	tag.pixel_size = 0.0044
	var unit_bounds: AABB = MapLoader.actor_bounds(u_paths)
	tag.position = Vector3.UP * (unit_bounds.end.y if unit_bounds.has_volume() else 4.1)
	tag.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	root.add_child(tag)

	if p_node != null:
		root.rotation.y = p_node.rotation.y
	_mau_node = root
	_mau_slug = clean_slug
	_mau_moving = false
	ClientSession.push_system_chat("Deployed Bellato MAU -> %s (grounded via MonsterMotor; type %%mau off to dismiss)." % clean_slug.to_upper(), "SYSTEM")
	return true

func dismiss_mau_unit() -> void:
	if _mau_node != null and is_instance_valid(_mau_node):
		_mau_node.queue_free()
	if not _mau_slug.is_empty():
		ClientSession.push_system_chat("Dismissed Bellato MAU -> %s." % _mau_slug.to_upper(), "SYSTEM")
	_mau_node = null
	_mau_ap = null
	_mau_slug = ""
	_mau_moving = false

func _tick_mau_companion(delta: float) -> void:
	if _mau_node == null or not is_instance_valid(_mau_node):
		return
	if _mau_attack_cd > 0.0:
		_mau_attack_cd = maxf(0.0, _mau_attack_cd - delta)
	var p_node: Node3D = get_node_or_null(player_path) as Node3D
	var p_pos: Vector3 = p_node.global_position if p_node != null else ClientSession.local_godot_pos
	var left_v: Vector3 = -(p_node.global_transform.basis.x) if p_node != null else Vector3.LEFT
	left_v.y = 0.0
	left_v = left_v.normalized() if left_v.length_squared() > 0.001 else Vector3.LEFT
	var desired_pos: Vector3 = p_pos + left_v * 3.2
	var ai_target: Dictionary = {}
	var is_ranged_mau: bool = (_mau_slug == "catapult")
	var engage_range: float = 14.0 if is_ranged_mau else 3.8
	if combat_ai_enabled:
		ai_target = _find_nearest_hostile(_mau_node.global_position, 26.0, _selected_serial)
		if not ai_target.is_empty():
			var tn: Node3D = ai_target["node"] as Node3D
			desired_pos = tn.global_position
	var diff: Vector3 = desired_pos - _mau_node.global_position
	diff.y = 0.0
	var dist: float = diff.length()
	var stop_dist: float = engage_range if not ai_target.is_empty() else 0.85
	var w3d: World3D = get_world_3d()
	if dist > stop_dist:
		var spd: float = 5.6 if dist > 7.0 else 3.4
		var step_res: Dictionary = MonsterMotor.step_grounded_move(
			_mau_node, w3d, diff, spd, dist - stop_dist, delta, 5.5, 1.15, 10.0
		)
		var did_move: bool = bool(step_res.get("moved", false))
		if did_move:
			_mau_moving = true
			if _mau_ap != null and is_instance_valid(_mau_ap):
				var clip: StringName = &"Run" if (dist > 7.0 and _mau_ap.has_animation(&"Run")) else &"Walk"
				if _mau_ap.current_animation != clip and _mau_ap.has_animation(clip):
					_mau_ap.play(clip, 0.16)
		elif _mau_moving:
			_mau_moving = false
			if _mau_ap != null and is_instance_valid(_mau_ap) and _mau_ap.has_animation(&"Idle"):
				_mau_ap.play(&"Idle", 0.16)
	else:
		MonsterMotor.snap_to_ground(_mau_node, w3d, delta, 10.0, false)
		if _mau_moving:
			_mau_moving = false
			if _mau_ap != null and is_instance_valid(_mau_ap) and _mau_ap.has_animation(&"Idle"):
				_mau_ap.play(&"Idle", 0.16)
		if not ai_target.is_empty():
			var tn2: Node3D = ai_target["node"] as Node3D
			var to_t: Vector3 = tn2.global_position - _mau_node.global_position
			to_t.y = 0.0
			if to_t.length_squared() > 0.01:
				_mau_node.rotation.y = lerp_angle(_mau_node.rotation.y, atan2(-to_t.x, -to_t.z), clampf(delta * 6.5, 0.0, 1.0))
			if _mau_attack_cd <= 0.0:
				_mau_attack_cd = 2.05
				if _mau_ap != null and is_instance_valid(_mau_ap) and _mau_ap.has_animation(&"Attack"):
					_mau_ap.play(&"Attack", 0.10)
					if _mau_ap.has_animation(&"Idle"):
						_mau_ap.queue(&"Idle")
				_apply_ai_companion_damage(ai_target, "MAU " + _mau_slug.to_upper(), _rng.randi_range(2650, 4400), _mau_node.global_position, is_ranged_mau)

func handle_tower_command(arg: String) -> bool:
	var clean: String = arg.strip_edges().to_lower()
	if clean in ["clear", "off", "remove"]:
		clear_guard_towers()
		return true
	if clean.is_empty():
		ClientSession.push_system_chat("Usage: %tower <bellato | cora | accretia | any tower ID | clear>", "SYSTEM")
		return false
	return deploy_guard_tower(clean)

func deploy_guard_tower(faction: String) -> bool:
	if not ClientSession.may_show_local():
		return false
	var clean: String = faction.strip_edges().to_lower()
	var slug: String = "%s_tower" % clean
	var p_node: Node3D = get_node_or_null(player_path) as Node3D
	var p_pos: Vector3 = p_node.global_position if p_node != null else ClientSession.local_godot_pos
	var fwd_v: Vector3 = -(p_node.global_transform.basis.z) if p_node != null else Vector3.FORWARD
	fwd_v.y = 0.0
	fwd_v = fwd_v.normalized() if fwd_v.length_squared() > 0.001 else Vector3.FORWARD
	var spawn_pos: Vector3 = p_pos + fwd_v * 3.8
	var g_sample: Dictionary = MonsterMotor.sample_ground(get_world_3d(), spawn_pos, 14.0, 24.0)
	if bool(g_sample.get("hit", false)):
		spawn_pos.y = float(g_sample["y"])

	var root: Node3D = Node3D.new()
	root.name = "GuardTower_%s_%d" % [clean, _deployed_towers.size() + 1]
	add_child(root)
	root.global_position = spawn_pos

	var t_paths: Dictionary = MapLoader.resolve_asset_glb_paths("towers", "%s.glb" % slug)
	var t_scene: Node3D = MapLoader.load_glb_scene_static(str(t_paths["res"]), str(t_paths["abs"]))
	if t_scene == null:
		var twr_res: String = CorpusCatalog.resolve_asset_with_fallback("towers", clean, "")
		if not twr_res.is_empty():
			t_scene = MapLoader.load_glb_scene_static(twr_res, ProjectSettings.globalize_path(twr_res))
	if t_scene != null:
		t_scene.name = "RiggedGuardTower"
		root.add_child(t_scene)
		var tap: AnimationPlayer = _configure_monster_anim_player(t_scene)
		if tap != null and tap.has_animation(&"Create"):
			tap.play(&"Create", 0.05)
			if tap.has_animation(&"Idle"):
				tap.queue(&"Idle")
	else:
		var fb: MeshInstance3D = MeshInstance3D.new()
		var cyl: CylinderMesh = CylinderMesh.new()
		cyl.top_radius = 0.45
		cyl.bottom_radius = 0.85
		cyl.height = 3.2
		fb.mesh = cyl
		fb.position = Vector3(0.0, 1.6, 0.0)
		root.add_child(fb)

	var col_hex: String = "#7ac4ea" if clean == "bellato" else ("#b488e8" if clean == "cora" else "#e06868")
	var tag: Label3D = Label3D.new()
	tag.name = "Nameplate3D"
	tag.text = "[%s GUARD TOWER]" % clean.to_upper()
	tag.font_size = 20
	tag.outline_size = 5
	tag.modulate = Color(col_hex)
	tag.outline_modulate = Color(0.02, 0.03, 0.06, 0.92)
	tag.billboard = BaseMaterial3D.BILLBOARD_ENABLED
	tag.pixel_size = 0.0040
	var tower_bounds: AABB = MapLoader.actor_bounds(t_paths)
	tag.position = Vector3.UP * (tower_bounds.end.y if tower_bounds.has_volume() else 3.6)
	tag.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	root.add_child(tag)

	root.rotation.y = atan2(-fwd_v.x, -fwd_v.z)
	_deployed_towers.append(root)
	ClientSession.push_system_chat("Deployed %s Guard Tower (%d active; type %%tower clear to remove)." % [clean.to_upper(), _deployed_towers.size()], "SYSTEM")
	return true

func clear_guard_towers() -> void:
	for t: Node3D in _deployed_towers:
		if is_instance_valid(t):
			t.queue_free()
	_deployed_towers.clear()
	_tower_attack_cds.clear()
	ClientSession.push_system_chat("Cleared all deployed Guard Towers.", "SYSTEM")

func set_combat_ai_enabled(enabled: bool) -> void:
	combat_ai_enabled = enabled
	ClientSession.combat_ai_enabled = enabled
	ClientSession.push_system_chat(
		"Live Combat Sandbox AI -> %s (Towers, Animus, MAU & Hostile Monsters %s)." % [
			"ENGAGED" if enabled else "PAUSED",
			"active" if enabled else "standing by"
		],
		"COMBAT"
	)

func _find_nearest_hostile(origin: Vector3, max_range_m: float, prefer_serial: int = 0) -> Dictionary:
	if prefer_serial != 0 and _actors.has(prefer_serial):
		var pref: Dictionary = _actors[prefer_serial]
		var pn: Node3D = pref.get("node", null) as Node3D
		if pn != null and is_instance_valid(pn) and int(pref.get("hp", 0)) > 0 and origin.distance_to(pn.global_position) <= max_range_m:
			return pref
	var best: Dictionary = {}
	var best_d: float = max_range_m
	for ser_var: Variant in _actors.keys():
		var rec: Dictionary = _actors[int(ser_var)]
		if not bool(rec.get("is_monster", false)) or int(rec.get("hp", 0)) <= 0:
			continue
		var n: Node3D = rec.get("node", null) as Node3D
		if n == null or not is_instance_valid(n):
			continue
		var d: float = origin.distance_to(n.global_position)
		if d < best_d:
			best_d = d
			best = rec
	return best

func _apply_ai_companion_damage(target_rec: Dictionary, attacker_label: String, dmg: int, origin_pos: Vector3, is_ranged: bool) -> void:
	var t_node: Node3D = target_rec.get("node", null) as Node3D
	if t_node == null or not is_instance_valid(t_node):
		return
	var new_hp: int = maxi(0, int(target_rec["hp"]) - dmg)
	target_rec["hp"] = new_hp
	target_rec["combat_engage_timer"] = 6.5
	target_rec["patrol_moving"] = false
	if _combat_vfx != null:
		var col: Color = ThemeManager.get_color("accent_secondary")
		if is_ranged:
			var muzzle_y: float = 3.25 if attacker_label == "TOWER" else 1.85
			var bolt_from: Vector3 = origin_pos + Vector3(0.0, muzzle_y, 0.0)
			var bolt_to: Vector3 = t_node.global_position + Vector3(0.0, 1.35, 0.0)
			_combat_vfx.spawn_tower_bolt(bolt_from, bolt_to, col, 1.25 if attacker_label == "TOWER" else 1.0)
		else:
			var dir_xz: Vector3 = t_node.global_position - origin_pos
			_combat_vfx.spawn_melee_slash(origin_pos + Vector3(0.0, 1.3, 0.0), atan2(-dir_xz.x, -dir_xz.z), 1.15)
			_combat_vfx.spawn_hit_impact(t_node.global_position + Vector3(0.0, 1.25, 0.0), col, 1.0, false, false)
		_combat_vfx.spawn_floating_text(t_node.global_position + Vector3(0.0, 2.3, 0.0), "%s %d" % [attacker_label, dmg], col)
	if AudioDirector != null:
		AudioDirector.play_combat_3d("hit_impact", t_node.global_position)
	var m_ap: AnimationPlayer = target_rec.get("anim_player", null) as AnimationPlayer
	if m_ap != null and is_instance_valid(m_ap) and m_ap.has_animation(&"Hit"):
		m_ap.play(&"Hit", 0.06)
		if m_ap.has_animation(&"Idle"):
			m_ap.queue(&"Idle")
	if new_hp == 0:
		monster_defeated.emit(str(target_rec["name"]), int(target_rec["serial"]))
		if bool(target_rec.get("is_dummy", false)):
			target_rec["hp"] = int(target_rec["max_hp"])
	if int(target_rec["serial"]) == _selected_serial:
		_publish_selected_target()

func _tick_guard_towers(delta: float) -> void:
	if not combat_ai_enabled or _deployed_towers.is_empty():
		return
	for t_node: Node3D in _deployed_towers:
		if not is_instance_valid(t_node):
			continue
		var tid: int = t_node.get_instance_id()
		var cd: float = maxf(0.0, float(_tower_attack_cds.get(tid, 0.0)) - delta)
		_tower_attack_cds[tid] = cd
		var target_rec: Dictionary = _find_nearest_hostile(t_node.global_position, 28.0, 0)
		if target_rec.is_empty():
			continue
		var tn: Node3D = target_rec["node"] as Node3D
		var to_t: Vector3 = tn.global_position - t_node.global_position
		to_t.y = 0.0
		if to_t.length_squared() > 0.01:
			t_node.rotation.y = lerp_angle(t_node.rotation.y, atan2(-to_t.x, -to_t.z), clampf(delta * 6.0, 0.0, 1.0))
		if cd <= 0.0:
			_tower_attack_cds[tid] = 1.80
			var tap: AnimationPlayer = _find_animation_player_recursive(t_node)
			if tap != null and tap.has_animation(&"Attack"):
				tap.play(&"Attack", 0.08)
				if tap.has_animation(&"Idle"):
					tap.queue(&"Idle")
			_apply_ai_companion_damage(target_rec, "TOWER", _rng.randi_range(1850, 3400), t_node.global_position, true)

func _on_entered_field(_world_serial: int, _map_index: int, _spawn_pos: Vector3) -> void:
	clear_dummy_sentinels()
	var crowd_mgr: Node = get_node_or_null(crowd_manager_path)
	if crowd_mgr != null and crowd_mgr.has_method("clear_live_overflow_actors"):
		crowd_mgr.call("clear_live_overflow_actors")

func _configure_monster_anim_player(node: Node, loop_run: bool = false) -> AnimationPlayer:
	var ap: AnimationPlayer = _find_animation_player_recursive(node)
	if ap == null:
		return null
	for aname: StringName in ap.get_animation_list():
		var anim: Animation = ap.get_animation(aname)
		if anim == null:
			continue
		var s: String = String(aname)
		anim.loop_mode = Animation.LOOP_LINEAR if (s in ["Idle", "Walk"] or (loop_run and s == "Run")) else Animation.LOOP_NONE
		for t_idx: int in range(anim.get_track_count()):
			if anim.track_get_type(t_idx) == Animation.TYPE_ROTATION_3D:
				anim.track_set_interpolation_type(t_idx, Animation.INTERPOLATION_LINEAR)
	if ap.has_animation(&"Idle"):
		ap.play(&"Idle")
	return ap

func _find_animation_player_recursive(node: Node) -> AnimationPlayer:
	if node is AnimationPlayer:
		return node as AnimationPlayer
	for c: Node in node.get_children():
		var found: AnimationPlayer = _find_animation_player_recursive(c)
		if found != null:
			return found
	return null

func _find_skeleton_recursive(node: Node) -> Skeleton3D:
	if node is Skeleton3D:
		return node as Skeleton3D
	for c: Node in node.get_children():
		var found: Skeleton3D = _find_skeleton_recursive(c)
		if found != null:
			return found
	return null

func _create_or_update_actor(
	serial: int,
	net_index: int,
	actor_name: String,
	level: int,
	is_monster: bool,
	is_dummy: bool,
	max_hp: int,
	ground_pos: Vector3,
	talic_lvl: int = 4,
	tint: Color = Color("#d9606c"),
	monster_glb: String = "",
	is_boss: bool = false,
	patrol_radius: float = 0.0
) -> void:
	var rec: Dictionary = _actors.get(serial, {})
	if rec.is_empty():
		var root: Node3D = Node3D.new()
		root.name = "Actor_%d" % serial
		add_child(root)

		var rigged_loaded: bool = false
		var monster_ap: AnimationPlayer = null
		var monster_skel: Skeleton3D = null
		var aura_fx: MonsterAuraFx = null
		var tag_height_y: float = 2.30
		var bounds: AABB = AABB()

		if not monster_glb.is_empty():
			var m_paths: Dictionary = {"res": monster_glb, "abs": ProjectSettings.globalize_path(monster_glb)} if monster_glb.begins_with("res://") else MapLoader.resolve_asset_glb_paths("monsters", monster_glb)
			var m_scene: Node3D = MapLoader.load_glb_scene_static(str(m_paths["res"]), str(m_paths["abs"]))
			if m_scene != null:
				m_scene.name = "RiggedMonster"
				root.add_child(m_scene)
				monster_skel = _find_skeleton_recursive(m_scene)
				monster_ap = _configure_monster_anim_player(m_scene)
				rigged_loaded = true
				rigged_monster_actor_count += 1
				var slug_key: String = monster_glb.get_basename().to_lower()
				bounds = MapLoader.actor_bounds(m_paths)
				if bounds.has_volume():
					tag_height_y = bounds.end.y

				# MonsterAuraFx rejects unverified legacy bindings outside preview.
				var cand_fx: MonsterAuraFx = MonsterAuraFxScript.new()
				cand_fx.name = "MonsterAuraFx"
				if cand_fx.configure_for_monster(slug_key):
					root.add_child(cand_fx)
					aura_fx = cand_fx
					monster_aura_fx_count += 1
				else:
					cand_fx.free()

		if not rigged_loaded:
			var mesh_inst: MeshInstance3D = MeshInstance3D.new()
			var cap: CapsuleMesh = CapsuleMesh.new()
			cap.radius = 0.48 if is_dummy else 0.42
			cap.height = 1.95 if is_dummy else 1.75
			cap.radial_segments = 16
			cap.rings = 4
			mesh_inst.mesh = cap
			mesh_inst.position = Vector3(0.0, cap.height * 0.5, 0.0)
			mesh_inst.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_ON if is_dummy else GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
			mesh_inst.visibility_range_end = 110.0

			if CombatVfxPool.legacy_preview_enabled():
				var smat: ShaderMaterial = ShaderMaterial.new()
				smat.shader = TalicShader
				smat.set_shader_parameter("albedo_tint", tint.darkened(0.45))
				smat.set_shader_parameter("metallic_base", 0.76)
				smat.set_shader_parameter("roughness_base", 0.26)
				smat.set_shader_parameter("talic_level", talic_lvl)
				smat.set_shader_parameter("talic_color", tint)
				smat.set_shader_parameter("pulse_speed", 2.1)
				mesh_inst.material_override = smat
			root.add_child(mesh_inst)

		var area: Area3D = Area3D.new()
		area.collision_layer = 4
		area.collision_mask = 0
		area.set_meta("target_serial", serial)
		var col: CollisionShape3D = CollisionShape3D.new()
		if bounds.has_volume():
			var selection: BoxShape3D = BoxShape3D.new()
			selection.size = bounds.size
			col.shape = selection
			col.position = bounds.get_center()
		else:
			var cshape: CapsuleShape3D = CapsuleShape3D.new()
			cshape.radius = 0.68
			cshape.height = 2.20
			col.shape = cshape
			col.position = Vector3(0.0, 1.10, 0.0)
		area.add_child(col)
		root.add_child(area)

		var tag: Label3D = Label3D.new()
		tag.name = "Nameplate3D"
		tag.text = "[LV %d] %s" % [level, actor_name]
		tag.font_size = 24
		tag.outline_size = 6
		tag.modulate = tint.lightened(0.25)
		tag.outline_modulate = Color(0.02, 0.03, 0.06, 0.92)
		tag.billboard = BaseMaterial3D.BILLBOARD_ENABLED
		tag.no_depth_test = false
		tag.pixel_size = 0.0042
		tag.position = Vector3(0.0, tag_height_y, 0.0)
		tag.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		tag.visibility_range_end = 44.0
		tag.visible = nameplates_visible
		root.add_child(tag)

		root.global_position = ground_pos
		rec = {
			"serial": serial,
			"net_index": net_index,
			"name": actor_name,
			"level": level,
			"is_monster": is_monster,
			"is_dummy": is_dummy,
			"is_boss": is_boss,
			"hp": max_hp,
			"max_hp": max_hp,
			"node": root,
			"rigged": rigged_loaded,
			"anim_player": monster_ap,
			"skeleton": monster_skel,
			"aura_fx": aura_fx,
			"glb": monster_glb,
			"home_pos": ground_pos,
			"patrol_radius": patrol_radius,
			"patrol_target": ground_pos,
			"patrol_wait": _rng.randf_range(1.6, 4.2),
			"patrol_moving": false,
			"combat_engage_timer": 0.0,
		}
		_actors[serial] = rec
	else:
		var node: Node3D = rec.get("node", null) as Node3D
		if node != null:
			node.global_position = ground_pos
		if net_index > 0:
			rec["net_index"] = net_index

func _on_remote_actor_moved(serial: int, net_index: int, pos: Vector3, has_target: bool, target_xz: Vector2, is_monster: bool) -> void:
	if is_monster and _live.is_live():
		_live.moved(serial, pos, has_target, target_xz)
		return
	if not _actors.has(serial) and _actors.size() - _live.shown_count() >= MAX_FULL_NODE_ACTORS:
		var crowd_mgr: Node = get_node_or_null(crowd_manager_path)
		if crowd_mgr != null and crowd_mgr.has_method("upsert_live_overflow_actor"):
			crowd_mgr.call("upsert_live_overflow_actor", serial, pos, target_xz, has_target, 2 if is_monster else -1)
			return
	var label: String = ("HOSTILE #%d" % serial) if is_monster else ("COLONIST #%d" % serial)
	if not is_monster and ClientSession.players.has(serial) and str(ClientSession.players[serial]["name"]) != "":
		label = str(ClientSession.players[serial]["name"])
	var col: Color = ThemeManager.get_color("faction_accretia" if is_monster else "accent_secondary")
	_create_or_update_actor(serial, net_index, label, 65, is_monster, false, 40000, pos, 4, col)
	if not is_monster:
		# The server sends neither for a stranger: the numbers above are placeholders.
		_actors[serial]["has_level"] = false
		_actors[serial]["has_hp"] = false
	if not is_monster and ClientSession.players.has(serial):
		_on_player_changed(ClientSession.players[serial])

func add_live_actor(serial: int, net_index: int, actor_name: String, level: int, is_monster: bool, max_hp: int, pos: Vector3, tint: Color, glb_path: String, model_scale: float) -> void:
	_create_or_update_actor(serial, net_index, actor_name, level, is_monster, false, max_hp, pos, 4, tint, glb_path)
	var rec: Dictionary = _actors[serial]
	var root: Node3D = rec["node"] as Node3D
	var tag: Label3D = root.get_node_or_null("Nameplate3D") as Label3D
	if tag != null and not is_monster:
		tag.text = actor_name
	_describe_actor(serial, "monster" if is_monster else "npc")
	var model: Node3D = root.get_node_or_null("RiggedMonster") as Node3D
	if model != null and not is_equal_approx(model_scale, 1.0):
		model.scale *= model_scale
		if tag != null:
			tag.position.y *= model_scale
		for child: Node in root.get_children():
			if child is Area3D:
				(child as Area3D).scale = Vector3.ONE * model_scale

## An NPC has a role ("FORCE") and an own name ("Methud"), two fields of the original table. Overhead only
## the role is shown. Both are in the actor record, the nameplate's "rf_actor" meta and the active target.
func set_npc_names(serial: int, role: String, own_name: String) -> void:
	if not _actors.has(serial):
		return
	var rec: Dictionary = _actors[serial]
	rec["role"] = role
	rec["own_name"] = own_name
	var tag: Label3D = _nameplate(rec)
	if tag != null:
		tag.text = role
	_describe_actor(serial, "npc")

func _nameplate(rec: Dictionary) -> Label3D:
	var root: Node3D = rec.get("node", null) as Node3D
	return root.get_node_or_null("Nameplate3D") as Label3D if root != null else null

## What the name overlay reads. Keys that are not known are left out.
## 0 Bellato, 1 Cora, 2 Accretia, as the server numbers the races.
func _own_race() -> int:
	var faction: String = ClientSession.local_faction
	return 1 if faction.begins_with("HOLY") else (2 if faction.begins_with("ACCRETIA") else 0)

func _describe_actor(serial: int, kind: String) -> void:
	var rec: Dictionary = _actors[serial]
	rec["kind"] = kind
	var tag: Label3D = _nameplate(rec)
	if tag == null:
		return
	var meta: Dictionary = {"serial": serial, "kind": kind, "name": str(rec.get("own_name", rec.get("name", "")))}
	if str(rec.get("role", "")) != "":
		meta["role"] = str(rec["role"])
	# The name plate marks a player of another race (bit 0 of the code is the sex).
	if kind == "player" and int(rec.get("race_code", -1)) >= 0:
		meta["enemy"] = int(rec["race_code"]) >> 1 != _own_race()
	if kind == "monster":
		meta["level"] = int(rec.get("level", 0))
		if _aggro_until.has(serial):
			meta["aggro"] = true
	tag.set_meta("rf_actor", meta)

func get_actor_node(serial: int) -> Node3D:
	if not _actors.has(serial):
		return null
	return (_actors[serial] as Dictionary).get("node", null) as Node3D

func set_actor_walking(serial: int, walking: bool) -> void:
	if not _actors.has(serial):
		return
	var ap: AnimationPlayer = (_actors[serial] as Dictionary).get("anim_player", null) as AnimationPlayer
	if ap == null or ap.current_animation == &"Attack":
		return
	var wanted: StringName = &"Walk" if walking and ap.has_animation(&"Walk") else &"Idle"
	if ap.current_animation != wanted and ap.has_animation(wanted):
		ap.play(wanted, 0.16)

## `linger_sec` above zero plays the death clip and frees the model after it.
func remove_live_actor(serial: int, linger_sec: float = 0.0) -> void:
	if not _actors.has(serial):
		return
	var rec: Dictionary = _actors[serial]
	var root: Node3D = rec.get("node", null) as Node3D
	var ap: AnimationPlayer = rec.get("anim_player", null) as AnimationPlayer
	if rec.get("aura_fx", null) != null:
		monster_aura_fx_count = maxi(0, monster_aura_fx_count - 1)
	if bool(rec.get("rigged", false)):
		rigged_monster_actor_count = maxi(0, rigged_monster_actor_count - 1)
	_actors.erase(serial)
	if _selected_serial == serial:
		_selected_serial = 0
		_publish_selected_target()
	if root == null:
		return
	if linger_sec <= 0.0 or ap == null or not ap.has_animation(&"Death"):
		root.queue_free()
		return
	for child: Node in root.get_children():
		if child is Area3D:
			(child as Area3D).collision_layer = 0
		elif child is Label3D:
			(child as Label3D).visible = false
	ap.play(&"Death", 0.1)
	var fade: Tween = root.create_tween()
	fade.tween_interval(linger_sec)
	fade.tween_callback(root.queue_free)

func _build_target_ring() -> void:
	_target_ring = MeshInstance3D.new()
	_target_ring.name = "TargetSelectionRing"
	var torus: TorusMesh = TorusMesh.new()
	torus.inner_radius = 0.72
	torus.outer_radius = 0.86
	torus.rings = 32
	torus.ring_segments = 12
	_target_ring.mesh = torus
	_target_ring.visible = false
	_target_ring.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	add_child(_target_ring)
	_refresh_target_ring_theme()

func _refresh_target_ring_theme() -> void:
	if _target_ring == null:
		return
	var mat: StandardMaterial3D = StandardMaterial3D.new()
	mat.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	mat.albedo_color = ThemeManager.get_color("accent_gold")
	_target_ring.material_override = mat

func select_target_by_serial(serial: int) -> void:
	if not _actors.has(serial):
		return
	_selected_serial = serial
	_publish_selected_target()

## Left click on the own character or on the own portrait.
func select_self() -> void:
	_selected_serial = SELF_SERIAL
	_publish_selected_target()

func cycle_nearest_target() -> void:
	if _actors.is_empty():
		return
	var p_pos: Vector3 = ClientSession.local_godot_pos
	var candidates: Array[Dictionary] = []
	for ser_var: Variant in _actors.keys():
		var rec: Dictionary = _actors[int(ser_var)]
		var n: Node3D = rec.get("node", null) as Node3D
		if n == null:
			continue
		var dist: float = p_pos.distance_to(n.global_position)
		if dist <= 85.0:
			candidates.append({"serial": int(rec["serial"]), "dist": dist})
	if candidates.is_empty():
		return
	candidates.sort_custom(func(a: Dictionary, b: Dictionary) -> bool: return float(a["dist"]) < float(b["dist"]))
	var cur_idx: int = -1
	for i: int in range(candidates.size()):
		if int(candidates[i]["serial"]) == _selected_serial:
			cur_idx = i
			break
	var next_serial: int = int(candidates[(cur_idx + 1) % candidates.size()]["serial"])
	select_target_by_serial(next_serial)

func _publish_selected_target() -> void:
	if _selected_serial == SELF_SERIAL:
		if _target_ring != null:
			_target_ring.visible = false
		ClientSession.set_active_target({
			"serial": SELF_SERIAL,
			"net_index": 0,
			"name": ClientSession.local_char_name,
			"level": ClientSession.local_level,
			"hp": ClientSession.local_hp,
			"max_hp": ClientSession.local_max_hp,
			"is_monster": false,
			"is_self": true,
			"distance_m": 0.0,
		})
		return
	if _selected_serial == 0 or not _actors.has(_selected_serial):
		if _target_ring != null:
			_target_ring.visible = false
		ClientSession.clear_active_target()
		return
	var rec: Dictionary = _actors[_selected_serial]
	# Without a server nobody takes a dead monster away.
	if not ClientSession.is_in_world() and bool(rec["is_monster"]) and int(rec["hp"]) <= 0:
		_selected_serial = 0
		_publish_selected_target()
		return
	var n: Node3D = rec.get("node", null) as Node3D
	var dist_m: float = ClientSession.local_godot_pos.distance_to(n.global_position) if n != null else 0.0
	if n != null and _target_ring != null:
		_target_ring.visible = true
		_target_ring.global_position = n.global_position + Vector3(0.0, 0.06, 0.0)
	ClientSession.set_active_target({
		"serial": int(rec["serial"]),
		"net_index": int(rec["net_index"]),
		"name": str(rec["name"]),
		"kind": str(rec.get("kind", "")),
		"aggro": _aggro_until.has(int(rec["serial"])),
		"role": str(rec.get("role", "")),
		"own_name": str(rec.get("own_name", "")),
		"level": int(rec["level"]),
		"has_level": bool(rec.get("has_level", true)),
		"has_hp": bool(rec.get("has_hp", true)),
		"hp": int(rec["hp"]),
		"max_hp": int(rec["max_hp"]),
		"is_monster": bool(rec["is_monster"]),
		"distance_m": dist_m,
	})

func _unhandled_input(event: InputEvent) -> void:
	var focus_owner: Control = get_viewport().gui_get_focus_owner()
	var typing: bool = (focus_owner is LineEdit) or (focus_owner is TextEdit)
	if event is InputEventKey:
		var ke: InputEventKey = event as InputEventKey
		if not ke.pressed or ke.echo:
			return
		if KeybindManager.matches_action(ke, "AUTO_TARGET", typing):
			cycle_nearest_target()
			get_viewport().set_input_as_handled()
		elif KeybindManager.matches_action(ke, "HIDE_CHAR_NAME", typing):
			toggle_nameplates_visible()
			get_viewport().set_input_as_handled()
		elif not typing and ke.keycode == KEY_ESCAPE and _selected_serial != 0:
			_selected_serial = 0
			_publish_selected_target()
			get_viewport().set_input_as_handled()
		elif not typing and ke.keycode >= KEY_1 and ke.keycode <= KEY_8 and not ke.ctrl_pressed and not ke.alt_pressed and not ke.shift_pressed:
			var slot_num: int = int(ke.keycode - KEY_1) + 1
			_reset_range()
			trigger_hotbar_slot(slot_num)
			get_viewport().set_input_as_handled()
		elif ke.keycode >= KEY_F1 and ke.keycode <= KEY_F8 and ke.ctrl_pressed and not ke.alt_pressed:
			var belt_slot: int = int(ke.keycode - KEY_F1) + 1
			_reset_range()
			trigger_hotbar_slot(belt_slot)
			get_viewport().set_input_as_handled()

## Metres at which this slot reaches this actor.
func attack_reach(slot_num: int, serial: int) -> float:
	var sdef: Dictionary = _slot_def(slot_num)
	var kind: String = str(sdef["kind"])
	var row: int = -1
	if _live != null and _actors.has(serial) and bool((_actors[serial] as Dictionary).get("is_monster", false)):
		row = int(_live.call("table_row", serial))
	# The same index that is sent to the server for this slot.
	var index: int = int(sdef.get("skill_id", 1)) if kind == "skill" else int(sdef.get("edf_index", -1))
	return AttackRange.metres(kind, index, ClientSession.equipment_items, AttackRange.target_width(row),
		float(sdef.get("range_m", 8.0)), ClientSession.RF_TO_GODOT_SCALE)

## Left click on a monster: walk up and attack. On an NPC: walk up only.
func request_attack(serial: int) -> void:
	var player: Node = get_node_or_null(player_path)
	if not _actors.has(serial) or player == null or not player.has_method("start_approach"):
		return
	_drop_queued()
	_reset_range()
	player.call("halt_walk")
	if not bool((_actors[serial] as Dictionary).get("is_monster", false)):
		player.call("start_approach", serial, NPC_STOP_M)
		return
	_queue_attack(serial, 1)

func _reset_range() -> void:
	_range_scale = 1.0
	_range_refusals = 0
	_single_attack = false

func _queue_attack(serial: int, slot_num: int) -> void:
	_queued_serial = serial
	_queued_slot = slot_num
	_queued_walking = false

func _drop_queued(stop_auto: bool = true) -> void:
	var player: Node = get_node_or_null(player_path)
	if _queued_walking and player != null and player.has_method("cancel_approach"):
		player.call("cancel_approach")
	_queued_serial = 0
	_queued_walking = false
	if stop_auto:
		_auto_serial = 0

func _tick_queued_attack() -> void:
	if _queued_serial == 0:
		return
	var player: Node = get_node_or_null(player_path)
	if ClientSession.is_dead or player == null or not player.has_method("start_approach") \
			or _selected_serial != _queued_serial or not _actors.has(_queued_serial):
		_drop_queued()
		return
	var rec: Dictionary = _actors[_queued_serial]
	var node: Node3D = rec.get("node", null) as Node3D
	if node == null or int(rec.get("hp", 1)) <= 0 or bool(rec.get("fallen", false)):
		_drop_queued()
		return
	var state: int = int(player.call("approach_state"))
	if state == 1 and _queued_walking:
		return
	if _queued_walking:
		if state != 2:
			_drop_queued() # moved by hand, or the way is blocked
			return
		_queued_walking = false
	var reach: float = attack_reach(_queued_slot, _queued_serial) * _range_scale
	if ClientSession.local_godot_pos.distance_to(node.global_position) <= reach:
		if bool(player.call("is_walking_by_hand")):
			_drop_queued()
		elif float(_cooldowns.get(_queued_slot, 0.0)) <= 0.01:
			var slot_num: int = _queued_slot
			_drop_queued(false)
			trigger_hotbar_slot(slot_num)
		return
	if not bool(player.call("start_approach", _queued_serial, reach - clampf(reach * 0.08, 0.4, 1.0))):
		_drop_queued()
		return
	_queued_walking = true

## A normal attack goes on until the target is gone, another is picked, or the character walks away.
func _tick_auto_attack() -> void:
	if _auto_serial == 0 or _queued_serial != 0:
		return
	var player: CharacterBody3D = get_node_or_null(player_path) as CharacterBody3D
	if not ClientSession.is_in_world() or ClientSession.is_dead or player == null \
			or _selected_serial != _auto_serial or not _actors.has(_auto_serial) \
			or Vector2(player.velocity.x, player.velocity.z).length() > 0.5:
		_auto_serial = 0
		return
	var node: Node3D = (_actors[_auto_serial] as Dictionary).get("node", null) as Node3D
	var sdef: Dictionary = _slot_def(_auto_slot)
	if node == null:
		return
	if ClientSession.local_godot_pos.distance_to(node.global_position) > attack_reach(_auto_slot, _auto_serial) * _range_scale:
		_queue_attack(_auto_serial, _auto_slot) # the target walked off: follow it
		return
	if float(_cooldowns.get(_auto_slot, 0.0)) <= 0.01:
		trigger_hotbar_slot(_auto_slot)

func _on_attack_refused(code: int) -> void:
	var shot: Dictionary = _next_answered()
	# -3 out of range: the server has the target elsewhere. Go a little closer, three times at most.
	if code == -3 and not shot.is_empty() and _actors.has(int(shot["serial"])) and _range_refusals < 3:
		_range_refusals += 1
		_range_scale = 0.75
		_cooldowns[int(shot["slot"])] = 0.5
		_queue_attack(int(shot["serial"]), int(shot["slot"]))
		return
	# -5 too fast: wait a little longer from now on. The other codes listed are about a skill or force.
	if code == -5 and not shot.is_empty() and str(shot["kind"]) == "gen":
		_delay_extra = minf(_delay_extra + 0.1, 1.0)
		_cooldowns[int(shot["slot"])] = AttackRange.delay_sec(ClientSession.equipment_items) + _delay_extra
	elif not code in [-5, -14, -15, -16, -25, -30]:
		_auto_serial = 0

## The attack the next answer from the server belongs to; empty when none waits.
func _next_answered() -> Dictionary:
	while not _pending.is_empty() and Time.get_ticks_msec() - int(_pending[0]["at"]) > ANSWER_TIMEOUT_MS:
		_pending.pop_front()
	return {} if _pending.is_empty() else _pending.pop_front()

## Swing, sound and effects of one of this character's attacks.
func _show_attack(shot: Dictionary) -> void:
	var player: Node3D = get_node_or_null(player_path) as Node3D
	var t_pos: Vector3 = shot["target_pos"]
	var serial: int = int(shot["serial"])
	var t_node: Node3D = (_actors[serial] as Dictionary).get("node", null) as Node3D if _actors.has(serial) else null
	var sdef: Dictionary = shot["sdef"]
	if player != null and player.has_method("trigger_combat_action_swing"):
		# Walking off in the meantime is not taken back by a late answer.
		if bool(shot["allow_move"]) or not (player.has_method("is_walking_by_hand") and bool(player.call("is_walking_by_hand"))):
			player.call("trigger_combat_action_swing", t_pos, bool(shot["allow_move"]))
	var p_origin: Vector3 = player.global_position if player != null else ClientSession.local_godot_pos
	var p_yaw: float = player.rotation.y if player != null else ClientSession.local_yaw_rad
	var kind: String = str(shot["kind"])
	if kind == "gen":
		if _combat_vfx != null:
			_combat_vfx.spawn_melee_slash(p_origin, p_yaw, 1.0, "basic")
		if AudioDirector != null:
			AudioDirector.play_combat_3d("melee_swing", p_origin)
	elif kind == "skill":
		if _combat_vfx != null:
			_combat_vfx.spawn_melee_slash(p_origin, p_yaw, 1.28, "skill")
			_combat_vfx.spawn_skill_aura(p_origin, ClientSession.active_talic_color, "skill")
		if AudioDirector != null:
			AudioDirector.play_combat_3d("melee_swing", p_origin)
	elif kind == "force":
		var shown: bool = t_node != null and _show_own_force(sdef, p_origin, t_node)
		if _combat_vfx != null and not shown:
			_combat_vfx.spawn_force_nova(t_pos)
			_combat_vfx.spawn_skill_aura(p_origin, ThemeManager.get_color("accent_secondary"), "skill")
		if AudioDirector != null:
			AudioDirector.play_combat_3d("force_nova", t_pos)

## Slot 0 is the plain normal attack, for when the first hotbar slot holds something else.
func _slot_def(slot_num: int) -> Dictionary:
	return BASIC_ATTACK if slot_num == 0 else _skill_bar_defs[slot_num - 1]

## The attack key (ATTACK, Space) went down: attack the target, and keep at it while the key is held.
func attack_key_pressed(keycode: Key) -> void:
	_attack_key = keycode
	_attack_key_at = Time.get_ticks_msec()
	_single_attack = false
	if _queued_serial == 0:
		_reset_range()
		trigger_hotbar_slot(_basic_slot())

func _basic_slot() -> int:
	return 1 if str((_skill_bar_defs[0] as Dictionary)["kind"]) == "gen" else 0

func _attack_key_held() -> bool:
	var focus_owner: Control = get_viewport().gui_get_focus_owner()
	if focus_owner is LineEdit or focus_owner is TextEdit or not Input.is_key_pressed(_attack_key):
		return false
	return not KeybindManager.chatting_mode or Input.is_key_pressed(KEY_CTRL)

func _tick_attack_key() -> void:
	if _attack_key == KEY_NONE:
		return
	if not _attack_key_held():
		_attack_key = KEY_NONE
		if Time.get_ticks_msec() - _attack_key_at >= HOLD_MS:
			_drop_queued() # held and let go: stop walking and attacking
		else:
			_single_attack = true # a tap: this one attack, no more
			_auto_serial = 0
		return
	var player: Node = get_node_or_null(player_path)
	var slot_num: int = _basic_slot()
	if _queued_serial != 0 or _auto_serial != 0 or not _actors.has(_selected_serial) or float(_cooldowns.get(slot_num, 0.0)) > 0.01 \
			or bool((_actors[_selected_serial] as Dictionary).get("fallen", false)) or not _pending.is_empty() \
			or (player != null and player.has_method("is_walking_by_hand") and bool(player.call("is_walking_by_hand"))):
		return
	trigger_hotbar_slot(slot_num)

## Puts the name the server gave on another player's figure.
func _on_player_changed(player: Dictionary) -> void:
	var serial: int = int(player.get("serial", 0))
	var known: String = str(player.get("name", ""))
	if known.is_empty() or not _actors.has(serial):
		return
	var rec: Dictionary = _actors[serial]
	rec["name"] = known
	rec["own_name"] = known
	rec["race_code"] = int(player.get("race_code", rec.get("race_code", -1)))
	var tag: Label3D = _nameplate(rec)
	if tag != null:
		tag.text = known
	_describe_actor(serial, "player")
	if serial == _selected_serial:
		_publish_selected_target()

## The x button of the frame and a map change empty the target: the selection goes with it.
func _on_target_changed(info: Dictionary) -> void:
	if info.is_empty() and _selected_serial != 0:
		_selected_serial = 0
		_auto_serial = 0
		if _target_ring != null:
			_target_ring.visible = false

func _on_actor_died(serial: int) -> void:
	if serial == _queued_serial:
		_drop_queued()
	_auto_serial = 0 if _auto_serial == serial else _auto_serial
	_set_actor_fallen(serial, true)

func _set_actor_fallen(serial: int, fallen: bool) -> void:
	if not _actors.has(serial):
		return
	var rec: Dictionary = _actors[serial]
	rec["fallen"] = fallen
	var root: Node3D = rec.get("node", null) as Node3D
	var ap: AnimationPlayer = rec.get("anim_player", null) as AnimationPlayer
	if root == null:
		return
	if ap != null and ap.has_animation(&"Death"):
		ap.play(&"Death" if fallen else &"Idle", 0.1)
	else:
		root.rotation.x = PI * 0.5 if fallen else 0.0

func _on_left_field() -> void:
	_drop_queued()
	_pending.clear()
	_attack_key = KEY_NONE
	_auto_serial = 0
	for serial_var: Variant in _actors.keys():
		remove_live_actor(int(serial_var))
	_on_entered_field(0, 0, Vector3.ZERO)

func trigger_hotbar_slot(slot_num: int) -> void:
	if ClientSession.is_dead or slot_num < 0 or slot_num > _skill_bar_defs.size():
		return
	var rem_cd: float = float(_cooldowns.get(slot_num, 0.0))
	if rem_cd > 0.01:
		return

	var sdef: Dictionary = _slot_def(slot_num)
	var kind: String = str(sdef["kind"])
	if kind == "empty" or (kind in SAMPLE_KINDS and not ClientSession.may_show_local()):
		return
	var fp_cost: int = int(sdef.get("fp", 0))
	var sp_cost: int = int(sdef.get("sp", 0))
	var allow_move: bool = bool(sdef.get("allow_move_while_casting", false))
	# A skill from the table that helps never goes to an enemy. The own actions 2, 4 and 6 only borrow a table row.
	var aid: Dictionary = SkillTargets.find(kind == "force", int(sdef.get("edf_index", -1))) if kind in ["skill", "force"] and bool(sdef.get("picked", false)) else {}
	if not aid.is_empty():
		fp_cost = int(aid["fp"])
		sp_cost = int(aid["sp"])

	# Milestone 4: Validate weapon family & PT mastery prerequisites via `SkillForce.edf`
	if kind == "skill" or kind == "force":
		var edf_idx: int = int(sdef.get("edf_index", 0))
		var prereq: Dictionary = ClientSession.validate_skill_prerequisites(edf_idx, kind == "force")
		if not bool(prereq.get("allowed", true)):
			last_prereq_block_reason = str(prereq.get("reason", "Prerequisite not met"))
			ClientSession.push_system_chat("%s blocked: %s" % [str(sdef["name"]), last_prereq_block_reason], "COMBAT")
			return
		last_prereq_block_reason = ""

	# On a server the costs and refusals are the server's; the numbers in this table are for the offline stage.
	var online: bool = ClientSession.is_in_world()
	if online and kind in ["gen", "skill", "force"]:
		fp_cost = 0
		sp_cost = 0
	if ClientSession.local_fp < fp_cost or ClientSession.local_sp < sp_cost:
		ClientSession.push_system_chat("Insufficient FP/SP for %s." % str(sdef["name"]), "COMBAT")
		return

	if not aid.is_empty():
		if online:
			_request_aid(slot_num, sdef, aid)
		else:
			_cast_aid(slot_num, sdef, aid)
		return

	var player: Node3D = get_node_or_null(player_path) as Node3D

	if kind in ["gen", "skill", "force"]:
		if _selected_serial == 0 or not _actors.has(_selected_serial):
			cycle_nearest_target()
		if _selected_serial == 0 or not _actors.has(_selected_serial):
			ClientSession.push_system_chat("Select a target first ([Tab] or LMB).", "COMBAT")
			return

		var target_rec: Dictionary = _actors[_selected_serial]
		var t_node: Node3D = target_rec.get("node", null) as Node3D
		if t_node == null:
			return
		_drop_queued(false) # a new attack replaces one that still waits
		if kind == "force" and ClientSession.active_phase == "in_world_active" and _force_serial_of(sdef) < 0:
			ClientSession.push_system_chat("You have not learned this force.", "COMBAT")
			return
		var dist: float = ClientSession.local_godot_pos.distance_to(t_node.global_position)
		if dist > attack_reach(slot_num, _selected_serial) * _range_scale:
			_queue_attack(_selected_serial, slot_num)
			return

		var online_swing: bool = ClientSession.active_phase == "in_world_active" and not bool(target_rec.get("is_dummy", false))
		var force_serial: int = _force_serial_of(sdef) if kind == "force" else -1
		if kind == "force" and force_serial < 0 and ClientSession.active_phase == "in_world_active":
			ClientSession.push_system_chat("You have not learned this force.", "COMBAT")
			return

		ClientSession.adjust_local_vitals(0, -fp_cost, -sp_cost, 0)
		# A normal attack on a server keeps the server's own pace, which comes from the worn equipment.
		_cooldowns[slot_num] = AttackRange.delay_sec(ClientSession.equipment_items) + _delay_extra if online and kind == "gen" else float(sdef["cd"])
		cooldowns_updated.emit(_cooldowns)

		# The character stands and faces the target before the request goes out.
		if player != null and player.has_method("halt_for_attack"):
			player.call("halt_for_attack", t_node.global_position, allow_move)

		var dst_id: int = 1 if bool(target_rec["is_monster"]) else 0
		var dst_idx: int = int(target_rec["net_index"])
		var sent: bool = false
		if kind == "gen":
			sent = ClientSession.send_attack_gen(dst_id, dst_idx, 0, 65535)
			if online and not _single_attack:
				_auto_serial = _selected_serial
				_auto_slot = slot_num
		elif kind == "skill":
			sent = ClientSession.send_attack_skill(dst_id, dst_idx, 0, int(sdef.get("skill_id", 1)), t_node.global_position)
		elif force_serial >= 0:
			sent = ClientSession.send_attack_force(dst_id, dst_idx, force_serial, t_node.global_position)

		var shot: Dictionary = {"at": Time.get_ticks_msec(), "serial": _selected_serial, "slot": slot_num, "kind": kind,
			"sdef": sdef, "allow_move": allow_move, "target_pos": t_node.global_position}
		if online_swing:
			# Swing, sound and effects wait for the server's answer: a refused attack shows nothing.
			if sent:
				_pending.append(shot)
		else:
			_show_attack(shot)

		if ClientSession.active_phase != "in_world_active" or bool(target_rec.get("is_dummy", false)):
			var is_pierce: bool = (slot_num == 6)
			_simulate_local_hit(target_rec, str(sdef["name"]), float(sdef.get("mult", 1.0)), is_pierce)
			if kind == "force":
				_show_own_force_hit(PackedVector3Array([t_node.global_position]))
	elif kind == "buff_speed":
		ClientSession.adjust_local_vitals(0, -fp_cost, -sp_cost, 0)
		_cooldowns[slot_num] = float(sdef["cd"])
		cooldowns_updated.emit(_cooldowns)
		ClientSession.upsert_buff(int(sdef["eff_id"]), "VELOCITY +28%", int(sdef["dur"]), true)
		if _combat_vfx != null:
			_combat_vfx.spawn_skill_aura(ClientSession.local_godot_pos, ThemeManager.get_color("accent_secondary"), "speed")
		ClientSession.push_system_chat("Activated Velocity Surge (+28% movement speed for 18s).", "COMBAT")
	elif kind == "buff_shield":
		ClientSession.adjust_local_vitals(0, -fp_cost, -sp_cost, 1800)
		_cooldowns[slot_num] = float(sdef["cd"])
		cooldowns_updated.emit(_cooldowns)
		ClientSession.upsert_buff(int(sdef["eff_id"]), "AEGIS SHIELD", int(sdef["dur"]), false)
		if _combat_vfx != null:
			_combat_vfx.spawn_skill_aura(ClientSession.local_godot_pos, ThemeManager.get_color("accent_gold"), "shield")
		ClientSession.push_system_chat("Aegis Barrier restored +1,800 DP.", "COMBAT")
	elif kind == "heal":
		ClientSession.adjust_local_vitals(3500, -fp_cost + 1800, 900, 0)
		_cooldowns[slot_num] = float(sdef["cd"])
		cooldowns_updated.emit(_cooldowns)
		if _combat_vfx != null:
			_combat_vfx.spawn_skill_aura(ClientSession.local_godot_pos, ThemeManager.get_color("status_ok"), "heal")
			_combat_vfx.spawn_floating_text(ClientSession.local_godot_pos + Vector3(0.0, 2.0, 0.0), "+3,500 HP", ThemeManager.get_color("status_ok"))
		ClientSession.push_system_chat("Vital Recovery restored +3,500 HP / +1,800 FP.", "COMBAT")
	elif kind == "buff_overdrive":
		ClientSession.adjust_local_vitals(0, -fp_cost, -sp_cost, 0)
		_cooldowns[slot_num] = float(sdef["cd"])
		cooldowns_updated.emit(_cooldowns)
		_overdrive_active = true
		ClientSession.upsert_buff(int(sdef["eff_id"]), "OVERDRIVE +30% CRIT", int(sdef["dur"]), false)
		ClientSession.set_talic_tier_index(4)
		if _combat_vfx != null:
			_combat_vfx.spawn_skill_aura(ClientSession.local_godot_pos, ThemeManager.get_color("accent_gold_high"), "overdrive")
		ClientSession.push_system_chat("Sovereign Overdrive engaged (+7 Talic resonance & +30% Critical).", "COMBAT")

## Remastered look of the force in this slot, found by its row in the force table. False when it has none yet.
## The own actions of the first eight slots only borrow a row, so they never count.
## The serial the server expects for this hotbar force. A slot nobody filled casts the first learned one.
func _force_serial_of(sdef: Dictionary) -> int:
	if bool(sdef.get("picked", false)):
		return ClientSession.force_serial_for(int(sdef.get("edf_index", -1)))
	return int(ClientSession.force_items[0]["serial"]) if not ClientSession.force_items.is_empty() else -1

func _show_own_force(sdef: Dictionary, source: Vector3, target: Node3D) -> bool:
	_own_force = {}
	var fx: Node = get_node_or_null("../RfEffectPlayer")
	var code: String = RfForces.code_of(int(sdef.get("edf_index", -1))) if bool(sdef.get("picked", false)) else ""
	if fx == null or code.is_empty() or not bool(fx.get("ok")):
		return false
	var key: int = int(fx.call("cast_force", code, LOCAL_FORCE_LEVEL, source, target.global_position, VfxBudget.Relation.SELF, true, target))
	_own_force = {"code": code, "key": key, "source": source, "at": Time.get_ticks_msec()}
	return true

func _show_own_force_hit(targets: PackedVector3Array) -> void:
	if _own_force.is_empty():
		return
	var since: float = float(Time.get_ticks_msec() - int(_own_force["at"])) / 1000.0
	if since < OWN_FORCE_SEC:
		get_node("../RfEffectPlayer").call("hit_force", _own_force["code"], LOCAL_FORCE_LEVEL, _own_force["source"], targets, VfxBudget.Relation.SELF, _own_force["key"], since)
	_own_force = {}

## Result `[5, 9]`. The own force already shows its attack. That of somebody else starts here, because nothing comes before it.
func _show_wire_force(res: Dictionary, targets: PackedVector3Array) -> void:
	var kind: Variant = res.get("kind", "")
	if targets.is_empty() or typeof(kind) != TYPE_DICTIONARY or not (kind as Dictionary).has("Force"):
		return
	var serial: int = int(res.get("attacker_serial", 0))
	if serial == ClientSession.local_world_serial:
		_show_own_force_hit(targets)
		return
	var fx: Node = get_node_or_null("../RfEffectPlayer")
	var force: Dictionary = (kind as Dictionary)["Force"]
	var code: String = RfForces.code_of(int(force.get("force_index", -1)))
	if fx == null or code.is_empty() or not bool(fx.get("ok")):
		return
	var from: Variant = get_actor_world_position(serial)
	var source: Vector3 = from if typeof(from) == TYPE_VECTOR3 else targets[0]
	var relation: int = VfxBudget.Relation.TARGET if serial == _selected_serial else VfxBudget.Relation.OTHER
	var target: Node3D = null
	for t: Dictionary in res["targets"]:
		if int(t.get("dst_serial", 0)) == ClientSession.local_world_serial:
			relation = VfxBudget.Relation.ATTACKER
		# The first one that was really hit, as in `targets`.
		if target == null and int(t.get("damage", 0)) > 0:
			target = _force_target(int(t.get("dst_serial", 0)))
	var level: int = int(force.get("force_level", 1))
	var key: int = int(fx.call("cast_force", code, level, source, targets[0], relation, typeof(from) == TYPE_VECTOR3, target))
	fx.call("hit_force", code, level, source, targets, relation, key)

func _force_target(serial: int) -> Node3D:
	if serial == ClientSession.local_world_serial:
		return get_node_or_null(player_path) as Node3D
	return (_actors.get(serial, {}) as Dictionary).get("node", null) as Node3D

## Asks the server for a buff or heal. The cooldown, the bars and the buff follow only from its answer.
func _request_aid(slot_num: int, sdef: Dictionary, aid: Dictionary) -> void:
	var title: String = str(sdef["name"])
	var ally: Dictionary = _selected_ally() if str(aid["mode"]) == "ally" else {}
	var target: Dictionary = {}
	if not ally.is_empty():
		target = {"kind": 0, "serial": _selected_serial, "net_index": int(ally["net_index"])}
	var is_force: bool = str(sdef["kind"]) == "force"
	var index: int = ClientSession.force_serial_for(int(sdef["edf_index"])) if is_force else int(sdef["edf_index"])
	if is_force and index < 0:
		ClientSession.push_system_chat("%s is not in your force box." % title, "COMBAT")
		return
	var sent: bool = ClientSession.use_force(index, target) if is_force else ClientSession.use_skill(index, target)
	if sent:
		_asked["%s:%d" % ["force" if is_force else "skill", index]] = {"slot": slot_num, "title": title, "cd": float(aid["cd"])}

func _on_cast_answered(info: Dictionary) -> void:
	var key: String = "%s:%d" % [str(info["source"]), int(info["index"])]
	if not _asked.has(key):
		return
	var asked: Dictionary = _asked[key]
	_asked.erase(key)
	if int(info["err"]) != 0:
		ClientSession.push_system_chat("%s refused: %s." % [asked["title"], str(info["reason"]).replace("_", " ")], "COMBAT")
		return
	_cooldowns[int(asked["slot"])] = float(asked["cd"])
	cooldowns_updated.emit(_cooldowns)
	ClientSession.push_system_chat("%s used." % asked["title"], "COMBAT")

## Buffs, heals and other help. They go to the selected member of the own party, otherwise to the player.
## Another player's race is not known here, so only party members count as allies: they are always of the own race.
func _cast_aid(slot_num: int, sdef: Dictionary, aid: Dictionary) -> void:
	var ally: Dictionary = _selected_ally() if str(aid["mode"]) == "ally" else {}
	var node: Node3D = ally.get("node", null) as Node3D
	var title: String = str(sdef["name"])
	var does: String = str(aid.get("does", ""))
	if node != null and ClientSession.local_godot_pos.distance_to(node.global_position) > ALLY_RANGE_M:
		ClientSession.push_system_chat("%s is too far away for %s." % [str(ally["name"]), title], "COMBAT")
		return
	if does == "revive" and (int(ally.get("hp", 0)) > 0 if node != null else ClientSession.local_hp > 0):
		ClientSession.push_system_chat("%s is for a fallen ally. Select one first." % title, "COMBAT")
		return
	if int(aid["hp"]) > 0 and ClientSession.local_hp <= int(aid["hp"]):
		ClientSession.push_system_chat("Insufficient HP for %s." % title, "COMBAT")
		return

	ClientSession.adjust_local_vitals(-int(aid["hp"]), -int(aid["fp"]), -int(aid["sp"]), 0)
	_cooldowns[slot_num] = float(aid["cd"])
	cooldowns_updated.emit(_cooldowns)
	var pos: Vector3 = node.global_position if node != null else ClientSession.local_godot_pos
	var look: String = "heal" if does in ["hp", "fp", "sp"] else ("speed" if bool(aid.get("speed", false)) else "shield")
	if _combat_vfx != null:
		_combat_vfx.spawn_skill_aura(pos, ThemeManager.get_color({"heal": "status_ok", "speed": "accent_secondary"}.get(look, "accent_gold")), look)
	if node != null:
		ClientSession.push_system_chat("%s on %s." % [title, str(ally["name"])], "COMBAT")
	else:
		_aid_yourself(title, int(sdef["edf_index"]), str(sdef["kind"]) == "force", aid)

func _aid_yourself(title: String, idx: int, is_force: bool, aid: Dictionary) -> void:
	var rate: float = float(aid.get("rate", 0.0))
	var base: int = LOCAL_FORCE_EFFECT if is_force else LOCAL_SKILL_EFFECT
	var gain: int = 0
	match str(aid.get("does", "")):
		"hp":
			gain = int(ClientSession.local_max_hp * rate)
			ClientSession.adjust_local_vitals(gain, 0, 0, 0)
			ClientSession.push_system_chat("%s on yourself, +%d HP." % [title, gain], "COMBAT")
		"fp":
			gain = int(ClientSession.local_max_fp * rate)
			ClientSession.adjust_local_vitals(0, gain, 0, 0)
			ClientSession.push_system_chat("%s on yourself, +%d FP." % [title, gain], "COMBAT")
		"sp":
			gain = int(ClientSession.local_max_sp * rate)
			ClientSession.adjust_local_vitals(0, 0, gain, 0)
			ClientSession.push_system_chat("%s on yourself, +%d SP." % [title, gain], "COMBAT")
		"longer_skill", "longer_force":
			var from: int = LOCAL_FORCE_EFFECT if str(aid["does"]) == "longer_force" else LOCAL_SKILL_EFFECT
			for b: Dictionary in ClientSession.active_buffs.duplicate():
				var id: int = int(b["effect_index"])
				if id >= from and id < from + LOCAL_SKILL_EFFECT:
					var full: int = int(SkillTargets.find(from == LOCAL_FORCE_EFFECT, id - from).get("sec", 0))
					ClientSession.upsert_buff(id, str(b["title"]), mini(int(b["left_sec"]) + int(full * rate), full * 2), bool(b.get("is_speed", false)))
			ClientSession.push_system_chat("%s on yourself." % title, "COMBAT")
		"clear":
			for b: Dictionary in ClientSession.active_buffs.duplicate():
				if int(b["effect_index"]) >= LOCAL_SKILL_EFFECT:
					ClientSession.upsert_buff(int(b["effect_index"]), str(b["title"]), 0)
			ClientSession.push_system_chat("%s on yourself." % title, "COMBAT")
		_:
			if int(aid.get("sec", 0)) > 0:
				ClientSession.upsert_buff(base + idx, title, int(aid["sec"]), bool(aid.get("speed", false)))
			ClientSession.push_system_chat("%s on yourself." % title, "COMBAT")

func _selected_ally() -> Dictionary:
	if not _actors.has(_selected_serial) or bool(_actors[_selected_serial].get("is_monster", true)):
		return {}
	for m: Dictionary in ClientSession.party_members:
		if int(m.get("serial", 0)) == _selected_serial:
			return _actors[_selected_serial]
	return {}

func _simulate_local_hit(target_rec: Dictionary, ability_name: String, mult: float, is_pierce: bool = false) -> void:
	var talic_bonus: float = 1.0 + float(ClientSession.active_talic_level) * 0.08
	var base_dmg: float = _rng.randf_range(2150.0, 2890.0) * mult * talic_bonus
	var crit_chance: float = 0.55 if _overdrive_active else 0.25
	var is_crit: bool = _rng.randf() < crit_chance
	if is_crit:
		base_dmg *= 1.65
	var dmg: int = maxi(1, int(roundf(base_dmg)))

	var new_hp: int = maxi(0, int(target_rec["hp"]) - dmg)
	target_rec["hp"] = new_hp
	target_rec["combat_engage_timer"] = 6.5
	target_rec["patrol_moving"] = false

	var t_node: Node3D = target_rec.get("node", null) as Node3D
	if t_node != null and _combat_vfx != null:
		var col: Color = ThemeManager.get_color("accent_gold_high" if is_crit else "accent_secondary")
		var label_txt: String = ("CRIT  %d!" % dmg) if is_crit else str(dmg)
		_combat_vfx.spawn_floating_text(t_node.global_position + Vector3(0.0, 2.25, 0.0), label_txt, col)
		_combat_vfx.spawn_hit_impact(t_node.global_position + Vector3(0.0, 1.20, 0.0), col, 1.25 if is_crit else 1.0, is_crit, is_pierce)
	if t_node != null and AudioDirector != null:
		AudioDirector.play_combat_3d("crit_impact" if is_crit else "hit_impact", t_node.global_position)

	var m_ap: AnimationPlayer = target_rec.get("anim_player", null) as AnimationPlayer
	if m_ap != null and is_instance_valid(m_ap):
		if new_hp == 0 and m_ap.has_animation(&"Death"):
			m_ap.play(&"Death", 0.08)
			if m_ap.has_animation(&"Idle"):
				m_ap.queue(&"Idle")
		elif m_ap.has_animation(&"Hit"):
			m_ap.play(&"Hit", 0.06)
			if m_ap.has_animation(&"Idle"):
				m_ap.queue(&"Idle")

	ClientSession.push_system_chat(
		"%s hit %s for %d damage%s." % [ability_name, str(target_rec["name"]), dmg, " (CRITICAL)" if is_crit else ""],
		"COMBAT"
	)
	if new_hp == 0:
		monster_defeated.emit(str(target_rec["name"]), int(target_rec["serial"]))
		if bool(target_rec.get("is_dummy", false)):
			target_rec["hp"] = int(target_rec["max_hp"])
			ClientSession.push_system_chat("%s integrity reset to 100%%." % str(target_rec["name"]), "COMBAT")
	_publish_selected_target()

## `attacker_id` 0 is a player.
func _note_aggro(res_dict: Dictionary) -> void:
	var serial: int = int(res_dict.get("attacker_serial", 0))
	if int(res_dict.get("attacker_id", 0)) == 0 or not _actors.has(serial) or str((_actors[serial] as Dictionary).get("kind", "")) != "monster":
		return
	var fresh: bool = not _aggro_until.has(serial)
	_aggro_until[serial] = Time.get_ticks_msec() + AGGRO_MS
	if fresh:
		_refresh_aggro(serial)

func _expire_aggro() -> void:
	for serial: int in _aggro_until.keys():
		if Time.get_ticks_msec() >= int(_aggro_until[serial]) or not _actors.has(serial):
			_aggro_until.erase(serial)
			if _actors.has(serial):
				_refresh_aggro(serial)

func _refresh_aggro(serial: int) -> void:
	_describe_actor(serial, "monster")
	if serial == _selected_serial:
		_publish_selected_target()

func _on_wire_combat_resolved(res_dict: Dictionary) -> void:
	_note_aggro(res_dict)
	if int(res_dict.get("attacker_id", -1)) == 0 and int(res_dict.get("attacker_serial", 0)) == ClientSession.local_world_serial:
		var shot: Dictionary = _next_answered()
		if not shot.is_empty():
			_show_attack(shot)
	var is_crit: bool = bool(res_dict.get("critical", false))
	var targets_var: Variant = res_dict.get("targets", [])
	if typeof(targets_var) != TYPE_ARRAY:
		return
	var struck: PackedVector3Array = PackedVector3Array()
	for t_var: Variant in (targets_var as Array):
		if typeof(t_var) != TYPE_DICTIONARY:
			continue
		var td: Dictionary = t_var
		var dst_ser: int = int(td.get("dst_serial", 0))
		var dmg: int = int(td.get("damage", 0))
		var at: Variant = ClientSession.local_godot_pos if dst_ser == ClientSession.local_world_serial else get_actor_world_position(dst_ser)
		if dmg > 0 and typeof(at) == TYPE_VECTOR3:
			struck.append(at as Vector3)
		if dst_ser == ClientSession.local_world_serial:
			ClientSession.adjust_local_vitals(-dmg, 0, 0, 0)
			if _combat_vfx != null:
				var danger_col: Color = ThemeManager.get_color("status_danger")
				_combat_vfx.spawn_floating_text(ClientSession.local_godot_pos + Vector3(0.0, 2.1, 0.0), "-%d" % dmg, danger_col)
				_combat_vfx.spawn_hit_impact(ClientSession.local_godot_pos + Vector3(0.0, 1.15, 0.0), danger_col, 1.0)
		elif _actors.has(dst_ser):
			var rec: Dictionary = _actors[dst_ser]
			var prev_hp: int = int(rec["hp"])
			var next_hp: int = maxi(0, prev_hp - dmg)
			rec["hp"] = next_hp
			rec["combat_engage_timer"] = 6.5
			var n: Node3D = rec.get("node", null) as Node3D
			if n != null and _combat_vfx != null:
				var col: Color = ThemeManager.get_color("accent_gold_high" if is_crit else "accent_secondary")
				_combat_vfx.spawn_floating_text(n.global_position + Vector3(0.0, 2.25, 0.0), ("CRIT %d!" % dmg) if is_crit else str(dmg), col)
				_combat_vfx.spawn_hit_impact(n.global_position + Vector3(0.0, 1.20, 0.0), col, 1.25 if is_crit else 1.0, is_crit, false)
			if prev_hp > 0 and next_hp == 0 and bool(rec.get("is_monster", false)):
				monster_defeated.emit(str(rec["name"]), dst_ser)
			if dst_ser == _selected_serial:
				_publish_selected_target()
	_show_wire_force(res_dict, struck)

func _tick_monster_ai_and_auras(delta: float) -> void:
	var p_pos: Vector3 = ClientSession.local_godot_pos
	for ser_var: Variant in _actors.keys():
		var rec: Dictionary = _actors[int(ser_var)]

		if not bool(rec.get("is_dummy", false)):
			continue
		var n: Node3D = rec.get("node", null) as Node3D
		if n == null or not is_instance_valid(n):
			continue
		var m_ap: AnimationPlayer = rec.get("anim_player", null) as AnimationPlayer
		var engage_t: float = float(rec.get("combat_engage_timer", 0.0))
		var is_targeted: bool = int(rec["serial"]) == _selected_serial

		if engage_t > 0.0:
			engage_t = maxf(0.0, engage_t - delta)
			rec["combat_engage_timer"] = engage_t

		var w3d: World3D = get_world_3d()
		var to_p_full: Vector3 = p_pos - n.global_position
		var to_p: Vector3 = Vector3(to_p_full.x, 0.0, to_p_full.z)
		var dist_p: float = to_p.length()
		var ai_aggro: bool = combat_ai_enabled and (engage_t > 0.0 or is_targeted or dist_p <= 16.0)

		# Live Combat Sandbox AI (`%ai on`): chase & strike back with authentic Attack + boss_atk.glb
		if ai_aggro:
			var is_boss_actor: bool = bool(rec.get("is_boss", false))
			var melee_reach: float = 4.6 if is_boss_actor else 2.6
			var atk_cd: float = maxf(0.0, float(rec.get("ai_attack_cd", 0.0)) - delta)
			rec["ai_attack_cd"] = atk_cd
			if dist_p > melee_reach:
				var chase_spd: float = 2.65 if is_boss_actor else 3.15
				var obs_r: float = 1.45 if is_boss_actor else 0.72
				MonsterMotor.step_grounded_move(n, w3d, to_p, chase_spd, dist_p - melee_reach, delta, 5.5, obs_r, 12.0)
				if m_ap != null and is_instance_valid(m_ap) and m_ap.current_animation != &"Walk" and m_ap.current_animation != &"Attack" and m_ap.has_animation(&"Walk"):
					m_ap.play(&"Walk", 0.14)
			else:
				MonsterMotor.snap_to_ground(n, w3d, delta, 10.0, false)
				if to_p.length_squared() > 0.04:
					n.rotation.y = lerp_angle(n.rotation.y, atan2(-to_p.x, -to_p.z), clampf(delta * 6.5, 0.0, 1.0))
				if atk_cd <= 0.0:
					rec["ai_attack_cd"] = 3.0 if is_boss_actor else 2.35
					if m_ap != null and is_instance_valid(m_ap) and m_ap.has_animation(&"Attack"):
						m_ap.play(&"Attack", 0.08)
						if m_ap.has_animation(&"Idle"):
							m_ap.queue(&"Idle")
					var afx: MonsterAuraFx = rec.get("aura_fx", null) as MonsterAuraFx
					if afx != null and is_instance_valid(afx):
						afx.play_attack_vfx()
					var raw_dmg: int = _rng.randi_range(620, 1180) if is_boss_actor else _rng.randi_range(180, 420)
					var min_safe_hp: int = maxi(1, int(roundf(float(maxi(100, ClientSession.local_max_hp)) * 0.10)))
					var applied: int = maxi(0, mini(raw_dmg, ClientSession.local_hp - min_safe_hp))
					if applied > 0:
						ClientSession.adjust_local_vitals(-applied, 0, 0, 0)
					if _combat_vfx != null:
						var dcol: Color = ThemeManager.get_color("status_danger")
						_combat_vfx.spawn_hit_impact(p_pos + Vector3(0.0, 1.15, 0.0), dcol, 1.2 if is_boss_actor else 0.9)
						_combat_vfx.spawn_floating_text(p_pos + Vector3(0.0, 2.15, 0.0), "-%d" % raw_dmg, dcol)
					if AudioDirector != null:
						AudioDirector.play_combat_3d("hit_impact", p_pos)
			rec["patrol_moving"] = false
			continue

		# Smooth idle-to-combat facing when targeted or recently struck (AI off)
		if engage_t > 0.0 or is_targeted:
			MonsterMotor.snap_to_ground(n, w3d, delta, 10.0, false)
			if to_p.length_squared() > 0.04:
				var target_yaw: float = atan2(-to_p.x, -to_p.z)
				n.rotation.y = lerp_angle(n.rotation.y, target_yaw, clampf(delta * 5.5, 0.0, 1.0))
			if bool(rec.get("patrol_moving", false)):
				rec["patrol_moving"] = false
				if m_ap != null and is_instance_valid(m_ap) and m_ap.current_animation == &"Walk" and m_ap.has_animation(&"Idle"):
					m_ap.play(&"Idle", 0.16)
			continue

		# Ambient patrol around home anchor when calm
		var patrol_r: float = float(rec.get("patrol_radius", 0.0))
		if patrol_r <= 0.1:
			MonsterMotor.snap_to_ground(n, w3d, delta, 8.0, false)
			continue
		if bool(rec.get("patrol_moving", false)):
			var dest: Vector3 = rec.get("patrol_target", n.global_position) as Vector3
			var diff: Vector3 = dest - n.global_position
			diff.y = 0.0
			var dist: float = diff.length()
			if dist <= 0.20:
				rec["patrol_moving"] = false
				rec["patrol_wait"] = _rng.randf_range(2.2, 4.8)
				if m_ap != null and is_instance_valid(m_ap) and m_ap.current_animation == &"Walk" and m_ap.has_animation(&"Idle"):
					m_ap.play(&"Idle", 0.18)
			else:
				var move_speed: float = 1.05
				var obs_r: float = 1.45 if bool(rec.get("is_boss", false)) else 0.72
				var step_res: Dictionary = MonsterMotor.step_grounded_move(
					n, w3d, diff, move_speed, dist, delta, 4.5, obs_r, 12.0
				)
				if bool(step_res.get("blocked", false)):
					rec["patrol_moving"] = false
					rec["patrol_wait"] = _rng.randf_range(1.2, 2.8)
					if m_ap != null and is_instance_valid(m_ap) and m_ap.current_animation == &"Walk" and m_ap.has_animation(&"Idle"):
						m_ap.play(&"Idle", 0.18)
		else:
			MonsterMotor.snap_to_ground(n, w3d, delta, 8.0, false)
			var wait_t: float = float(rec.get("patrol_wait", 2.0)) - delta
			if wait_t <= 0.0:
				var home: Vector3 = rec.get("home_pos", n.global_position) as Vector3
				var ang: float = _rng.randf_range(0.0, TAU)
				var rad: float = _rng.randf_range(0.45 * patrol_r, patrol_r)
				rec["patrol_target"] = Vector3(home.x + cos(ang) * rad, home.y, home.z + sin(ang) * rad)
				rec["patrol_moving"] = true
				if m_ap != null and is_instance_valid(m_ap) and m_ap.current_animation == &"Idle" and m_ap.has_animation(&"Walk"):
					m_ap.play(&"Walk", 0.18)
			else:
				rec["patrol_wait"] = wait_t

func _process(delta: float) -> void:
	var cd_changed: bool = false
	for slot_var: Variant in _cooldowns.keys():
		var slot_id: int = int(slot_var)
		var cur_cd: float = float(_cooldowns[slot_id])
		if cur_cd > 0.0:
			_cooldowns[slot_id] = maxf(0.0, cur_cd - delta)
			cd_changed = true
	if cd_changed:
		cooldowns_updated.emit(_cooldowns)

	_expire_aggro()
	_tick_attack_key()
	_tick_queued_attack()
	_tick_auto_attack()
	_tick_monster_ai_and_auras(delta)
	_tick_animus_companion(delta)
	_tick_mau_companion(delta)
	_tick_guard_towers(delta)

	if _target_ring != null and _target_ring.visible and _selected_serial != 0 and _actors.has(_selected_serial):
		_target_ring.rotation.y = wrapf(_target_ring.rotation.y + delta * 1.4, -PI, PI)
		var rec: Dictionary = _actors[_selected_serial]
		var n: Node3D = rec.get("node", null) as Node3D
		if n != null:
			_target_ring.global_position = n.global_position + Vector3(0.0, 0.06, 0.0)

	_radar_emit_accum += delta
	if _radar_emit_accum >= 0.15:
		_radar_emit_accum = 0.0
		var snap: Array[Dictionary] = []
		for ser_var: Variant in _actors.keys():
			var rec: Dictionary = _actors[int(ser_var)]
			var n: Node3D = rec.get("node", null) as Node3D
			if n != null:
				snap.append({
					"serial": int(rec["serial"]),
					"pos": n.global_position,
					"is_monster": bool(rec["is_monster"]),
					"is_selected": int(rec["serial"]) == _selected_serial,
				})
		actors_snapshot_updated.emit(snap)


func _compute_front_grounded_pos(dist_m: float = 5.5) -> Vector3:
	var p_node: Node3D = get_node_or_null(player_path) as Node3D
	var origin: Vector3 = p_node.global_position if p_node != null else ClientSession.local_godot_pos
	var fwd: Vector3 = (-p_node.global_transform.basis.z) if p_node != null else Vector3.FORWARD
	fwd.y = 0.0
	if fwd.length_squared() < 0.001:
		fwd = Vector3.FORWARD
	fwd = fwd.normalized()
	var desired: Vector3 = origin + fwd * dist_m
	var g_sample: Dictionary = MonsterMotor.sample_ground(get_world_3d(), desired, 18.0, 28.0)
	if bool(g_sample.get("hit", false)):
		desired.y = float(g_sample["y"])
	return desired


func _attach_authentic_entity_vfx(parent_node: Node3D, entity_key: String, slot_name: String = "idle_aura") -> bool:
	if parent_node == null or entity_key.is_empty():
		return false
	var binding: Dictionary = CorpusCatalog.get_entity_vfx_binding(entity_key)
	if binding.is_empty():
		return false
	var vfx_code: String = ""
	var val: Variant = binding.get(slot_name, "")
	if typeof(val) == TYPE_STRING:
		vfx_code = str(val).strip_edges()
	elif typeof(val) == TYPE_ARRAY and not (val as Array).is_empty():
		vfx_code = str((val as Array)[0]).strip_edges()
	if vfx_code.is_empty():
		return false
	var vfx_res: String = CorpusCatalog.resolve_asset_with_fallback("vfx", vfx_code, "")
	if vfx_res.is_empty():
		return false
	var vfx_scene: Node3D = MapLoader.load_glb_scene_static(vfx_res, ProjectSettings.globalize_path(vfx_res))
	if vfx_scene == null:
		return false
	vfx_scene.name = "AuthenticBindingVfx_%s" % slot_name
	parent_node.add_child(vfx_scene)
	var ap: AnimationPlayer = _configure_monster_anim_player(vfx_scene)
	if ap != null and not ap.get_animation_list().is_empty():
		var first_anim: StringName = StringName(ap.get_animation_list()[0])
		ap.play(first_anim)
	return true


func spawn_corpus_entity(domain: String, query: String) -> bool:
	if not ClientSession.may_show_local():
		return false
	var dkey: String = domain.strip_edges().to_lower()
	var clean_q: String = query.strip_edges().to_lower()
	if dkey == "animus":
		if clean_q in ["off", "dismiss", "recall", "clear"]:
			recall_animus()
			return true
		var an_item: Dictionary = CorpusCatalog.find_first_match("animus", clean_q)
		var an_slug: String = str(an_item.get("id", clean_q))
		return summon_animus(an_slug, "FOLLOW")
	if dkey == "mau":
		return handle_mau_command(clean_q)
	if dkey == "towers":
		return handle_tower_command(clean_q)
	if clean_q.is_empty():
		ClientSession.push_system_chat("Usage: %%spawn <id|filter> | %%npc <id> | %%vfx <id>", "SYSTEM")
		return false

	var item: Dictionary = CorpusCatalog.find_first_match(dkey, clean_q)
	var res_p: String = CorpusCatalog.resolve_asset_with_fallback(dkey, clean_q, "")
	if res_p.is_empty():
		ClientSession.push_system_chat("No match in CorpusCatalog[%s] for '%s'." % [dkey, clean_q], "SYSTEM")
		return false

	var iid: String = str(item.get("id", clean_q))
	var spawn_pos: Vector3 = _compute_front_grounded_pos(6.0 if dkey == "monsters" else 4.2)
	var p_node: Node3D = get_node_or_null(player_path) as Node3D
	var origin: Vector3 = p_node.global_position if p_node != null else ClientSession.local_godot_pos

	if dkey == "monsters":
		_corpus_spawn_serial += 1
		var ser: int = _corpus_spawn_serial
		var is_boss_flag: bool = (iid in CorpusCatalog.get_boss_ids())
		_create_or_update_actor(
			ser,
			ser % 4096,
			iid.to_upper(),
			65 if is_boss_flag else 50,
			true,
			true,
			280000 if is_boss_flag else 32000,
			spawn_pos,
			7 if is_boss_flag else 4,
			Color("#e86a48") if is_boss_flag else Color("#8fc9ea"),
			res_p,
			is_boss_flag,
			2.6
		)
		if _actors.has(ser):
			var rec: Dictionary = _actors[ser] as Dictionary
			var n: Node3D = rec.get("node", null) as Node3D
			if n != null:
				var to_p: Vector3 = origin - n.global_position
				to_p.y = 0.0
				if to_p.length_squared() > 0.01:
					n.rotation.y = atan2(-to_p.x, -to_p.z)
				_attach_authentic_entity_vfx(n, iid, "idle_aura")
		select_target_by_serial(ser)
		ClientSession.push_system_chat("Spawned RF 4.15 Monster -> %s" % iid.to_upper(), "COMBAT")
		return true

	# NPCs or ModelItems preview node (grounded, facing player -Z)
	var root: Node3D = Node3D.new()
	root.name = "CorpusPreview_%s_%s" % [dkey, iid]
	add_child(root)
	root.global_position = spawn_pos
	var scene_node: Node3D = MapLoader.load_glb_scene_static(res_p, ProjectSettings.globalize_path(res_p))
	if scene_node == null:
		root.queue_free()
		return false
	root.add_child(scene_node)
	_configure_monster_anim_player(scene_node)
	var to_player: Vector3 = origin - spawn_pos
	to_player.y = 0.0
	if to_player.length_squared() > 0.01:
		root.rotation.y = atan2(-to_player.x, -to_player.z)

	var tag: Label3D = Label3D.new()
	tag.text = "[%s] %s" % [dkey.to_upper(), iid.to_upper()]
	tag.font_size = 20
	tag.outline_size = 4
	tag.modulate = Color("#8fe8b8") if dkey == "npcs" else Color("#f0d7a0")
	tag.outline_modulate = Color(0.02, 0.03, 0.06, 0.92)
	tag.billboard = BaseMaterial3D.BILLBOARD_ENABLED
	tag.pixel_size = 0.0040
	tag.position = Vector3(0.0, 2.25 if dkey == "npcs" else 1.2, 0.0)
	tag.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	root.add_child(tag)

	_corpus_preview_nodes.append(root)
	if _corpus_preview_nodes.size() > 16:
		var oldest: Node3D = _corpus_preview_nodes.pop_front() as Node3D
		if oldest != null and is_instance_valid(oldest):
			oldest.queue_free()
	ClientSession.push_system_chat("Spawned %s -> %s" % [dkey.to_upper(), iid.to_upper()], "SYSTEM")
	return true


func preview_corpus_vfx(code: String) -> bool:
	var clean_c: String = code.strip_edges().to_lower()
	if clean_c.is_empty():
		ClientSession.push_system_chat("Usage: %vfx <id|filter>", "SYSTEM")
		return false
	if clean_c.get_slice(" ", 0) in ["aura", "force"]:
		var demo: Node = get_node_or_null("../RfVfxDemo")
		return demo != null and bool(demo.call("run", clean_c))
	var spawn_pos: Vector3 = _compute_front_grounded_pos(4.0) + Vector3(0.0, 0.85, 0.0)
	var res: Dictionary = ChefVfxPlayerScript.spawn_preview(self, clean_c, spawn_pos, 1.0)
	if not bool(res.get("ok", false)):
		ClientSession.push_system_chat("VFX not found in Chef/.EFF or CorpusCatalog: %s" % clean_c, "SYSTEM")
		return false
	var mode_str: String = str(res.get("mode", "single_r3e"))
	var layers_n: int = int(res.get("layers", 1))
	var lbl: String = str(res.get("label", clean_c)).to_upper()
	ClientSession.push_system_chat("Previewing RF 4.15 VFX (%s, %d layers) -> %s" % [mode_str, layers_n, lbl], "COMBAT")
	return true


func toggle_map_corpus_preview(enabled: bool) -> void:
	for n: Node3D in _map_preview_nodes:
		if is_instance_valid(n):
			n.queue_free()
	_map_preview_nodes.clear()
	if not enabled:
		ClientSession.push_system_chat("Cleared map corpus preview actors.", "SYSTEM")
		return
	var map_nm: String = ClientSession.active_map_name
	var npc_ids: Array[String] = CorpusCatalog.list_map_matched_ids("npcs", map_nm, 4)
	var mob_ids: Array[String] = CorpusCatalog.list_map_matched_ids("monsters", map_nm, 4)
	var p_node: Node3D = get_node_or_null(player_path) as Node3D
	var origin: Vector3 = p_node.global_position if p_node != null else ClientSession.local_godot_pos
	var spawned_count: int = 0
	var idx: int = 0
	for pair_dom: String in ["npcs", "monsters"]:
		var src_ids: Array[String] = npc_ids if pair_dom == "npcs" else mob_ids
		for iid: String in src_ids:
			var res_p: String = CorpusCatalog.resolve_asset_with_fallback(pair_dom, iid, "")
			if res_p.is_empty():
				continue
			var scene_n: Node3D = MapLoader.load_glb_scene_static(res_p, ProjectSettings.globalize_path(res_p))
			if scene_n == null:
				continue
			var ang: float = float(idx) * (TAU / 8.0)
			var pos: Vector3 = origin + Vector3(cos(ang) * 7.0, 0.0, sin(ang) * 7.0)
			var g_sample: Dictionary = MonsterMotor.sample_ground(get_world_3d(), pos, 18.0, 28.0)
			if bool(g_sample.get("hit", false)):
				pos.y = float(g_sample["y"])
			var holder: Node3D = Node3D.new()
			holder.name = "MapPreview_%s_%s" % [pair_dom, iid]
			add_child(holder)
			holder.global_position = pos
			holder.add_child(scene_n)
			_configure_monster_anim_player(scene_n)
			var to_p: Vector3 = origin - pos
			to_p.y = 0.0
			if to_p.length_squared() > 0.01:
				holder.rotation.y = atan2(-to_p.x, -to_p.z)
			_map_preview_nodes.append(holder)
			spawned_count += 1
			idx += 1
	ClientSession.push_system_chat("Map Corpus Preview (%s) -> spawned %d grounded actors." % [map_nm, spawned_count], "SYSTEM")

