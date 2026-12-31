class_name MonsterAuraFx
extends Node3D
## The old JSON pairs stock meshes with demo monster names. No native
## monster -> track binding is established by that file. Preview only.

const VFX_MAP_RES_PATH: String = "res://assets/generated/vfx/monster_vfx_map.json"
const VFX_MAP_FALLBACK_PATH: String = "res://assets/generated/vfx/monsters/monster_vfx_map.json"

const BOSS_AMBIENT_SCALES: Dictionary = {
	"calliana_princess": 1.15,
	"belphegor": 1.45,
	"dagan": 2.25,
	"holystone_keeper": 3.25,
}

static var _vfx_map_loaded: bool = false
static var _vfx_map: Dictionary = {}

var _spawn_node: Node3D = null
var _spawn_ap: AnimationPlayer = null
var _spawn_timer: float = 0.0
var _spawn_active: bool = false
var _ambient_node: Node3D = null
var _ambient_ap: AnimationPlayer = null
var _attack_glb_name: String = ""
var _attack_fx_node: Node3D = null
var _attack_fx_ap: AnimationPlayer = null
var _attack_fx_timer: float = 0.0


static func _ensure_vfx_map_loaded() -> void:
	if _vfx_map_loaded:
		return
	_vfx_map_loaded = true
	var text: String = ""
	for cand_path: String in ["res://assets/custom_4k/vfx/monster_vfx_map.json", VFX_MAP_RES_PATH, VFX_MAP_FALLBACK_PATH]:
		if ResourceLoader.exists(cand_path) or FileAccess.file_exists(cand_path):
			text = FileAccess.get_file_as_string(cand_path)
			break
		var abs_path: String = ProjectSettings.globalize_path(cand_path)
		if FileAccess.file_exists(abs_path):
			text = FileAccess.get_file_as_string(abs_path)
			break
	if text.is_empty():
		return
	var parsed: Variant = JSON.parse_string(text)
	if typeof(parsed) == TYPE_DICTIONARY:
		var pd: Dictionary = parsed as Dictionary
		if pd.has("monsters") and typeof(pd["monsters"]) == TYPE_DICTIONARY:
			_vfx_map = pd["monsters"] as Dictionary
		else:
			_vfx_map = pd


static func get_monster_vfx_entry(monster_slug: String) -> Dictionary:
	_ensure_vfx_map_loaded()
	var key: String = monster_slug.strip_edges().to_lower()
	if _vfx_map.has(key) and typeof(_vfx_map[key]) == TYPE_DICTIONARY:
		return _vfx_map[key] as Dictionary
	return {}


static func _load_vfx_glb(rel_glb: String) -> Node3D:
	if rel_glb.is_empty():
		return null
	var clean_rel: String = rel_glb.replace("\\", "/")
	var paths: Dictionary = MapLoader.resolve_asset_glb_paths("vfx", clean_rel)
	var node: Node3D = MapLoader.load_glb_scene_static(str(paths["res"]), str(paths["abs"]))
	if node == null and not clean_rel.begins_with("monsters/"):
		var alt: Dictionary = MapLoader.resolve_asset_glb_paths("vfx/monsters", clean_rel)
		node = MapLoader.load_glb_scene_static(str(alt["res"]), str(alt["abs"]))
	return node


func configure_for_monster(monster_slug: String) -> bool:
	if not CombatVfxPool.legacy_preview_enabled():
		return false
	var key: String = monster_slug.strip_edges().to_lower()
	var entry: Dictionary = get_monster_vfx_entry(key)
	if entry.is_empty():
		return false

	var loaded_any: bool = false

	# The 960-face stone mesh is not a magic circle.
	var spawn_glb: String = str(entry.get("spawn", ""))
	if not spawn_glb.is_empty():
		var s_node: Node3D = _load_vfx_glb(spawn_glb)
		if s_node != null and _prepare_effect(s_node, false, false):
			s_node.name = "AuthenticBossSpawnBurst"
			add_child(s_node)
			_spawn_node = s_node
			_spawn_ap = _find_animation_player_recursive(s_node)
			_spawn_timer = _play_clip(_spawn_ap, false)
			_spawn_active = _spawn_timer > 0.0
			s_node.visible = _spawn_active
			loaded_any = _spawn_active

	var ambient_glb: String = str(entry.get("ambient", ""))
	if not ambient_glb.is_empty() and not ambient_glb.ends_with("boss_born.glb"):
		var a_node: Node3D = _load_vfx_glb(ambient_glb)
		var is_circle_box: bool = ambient_glb in ["force_fire_circle.glb", "force_mcircle.glb"]
		if a_node != null and _prepare_effect(a_node, is_circle_box, true):
			a_node.name = "AuthenticBossAmbientAura"
			var aura_scale: float = float(BOSS_AMBIENT_SCALES.get(key, 1.25))
			a_node.scale = Vector3(aura_scale, 0.14 if is_circle_box else aura_scale, aura_scale)
			a_node.position = Vector3(0.0, 0.28, 0.0)
			add_child(a_node)
			_ambient_node = a_node
			_ambient_ap = _find_animation_player_recursive(a_node)
			_play_clip(_ambient_ap, true)
			loaded_any = true

	_attack_glb_name = str(entry.get("attack", ""))
	if not _attack_glb_name.is_empty():
		loaded_any = true

	return loaded_any


func play_attack_vfx() -> void:
	if _attack_glb_name.is_empty():
		return
	if _attack_fx_node == null or not is_instance_valid(_attack_fx_node):
		var atk_node: Node3D = _load_vfx_glb(_attack_glb_name)
		if atk_node == null or not _prepare_effect(atk_node, false, false):
			return
		atk_node.name = "AuthenticMonsterAttackVfx"
		add_child(atk_node)
		_attack_fx_node = atk_node
		_attack_fx_ap = _find_animation_player_recursive(atk_node)

	_attack_fx_node.visible = true
	_attack_fx_timer = _play_clip(_attack_fx_ap, false)
	if _attack_fx_timer <= 0.0:
		# boss_atk.spt: live_time 2 / time_speed 2 for ONE particle.
		# Preview still lacks the full 15-particle staggered emitter.
		_attack_fx_timer = 2.0 / 2.0


func _process(delta: float) -> void:
	if _spawn_active and _spawn_node != null and is_instance_valid(_spawn_node):
		_spawn_timer -= delta
		if _spawn_timer <= 0.0:
			_spawn_active = false
			_spawn_node.visible = false
			if _spawn_ap != null and is_instance_valid(_spawn_ap):
				_spawn_ap.stop()
	if _attack_fx_timer > 0.0:
		_attack_fx_timer -= delta
		if _attack_fx_timer <= 0.0 and _attack_fx_node != null and is_instance_valid(_attack_fx_node):
			_attack_fx_node.visible = false
			if is_instance_valid(_attack_fx_ap):
				_attack_fx_ap.stop()


static func _prepare_effect(node: Node3D, circle: bool, additive: bool) -> bool:
	var mats: Array[Material] = []
	if CombatVfxPool.prepare_vfx_materials(node, mats, circle, additive) and not mats.is_empty():
		return true
	node.free()
	return false


static func _play_clip(ap: AnimationPlayer, looping: bool) -> float:
	if ap == null or not ap.has_animation(&"DefaultLoop"):
		return 0.0
	# Local library: imported animations may be shared with other pool slots.
	if not ap.has_animation_library(&"vfx_local"):
		var clip: Animation = ap.get_animation(&"DefaultLoop").duplicate() as Animation
		clip.loop_mode = Animation.LOOP_LINEAR if looping else Animation.LOOP_NONE
		var library: AnimationLibrary = AnimationLibrary.new()
		library.add_animation(&"clip", clip)
		ap.add_animation_library(&"vfx_local", library)
	ap.play(&"vfx_local/clip")
	ap.seek(0.0, true)
	return ap.get_animation(&"vfx_local/clip").length


static func _find_animation_player_recursive(node: Node) -> AnimationPlayer:
	if node is AnimationPlayer:
		return node as AnimationPlayer
	for child: Node in node.get_children():
		var found: AnimationPlayer = _find_animation_player_recursive(child)
		if found != null:
			return found
	return null
