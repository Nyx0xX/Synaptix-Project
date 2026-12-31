class_name ModularArmorRig
extends Node
## Modular 5-Slot Armor Hot-Swap Controller (`player/equipment/modular_armor_rig.gd`).
## - Dynamically hot-swaps authentic RF Online 4.15 `helmet`, `upper`, `lower`, `gauntlet`, and `shoe`
##   skinned `.glb` pieces (`<prefix>_<tier>_<slot>.glb` for `bm`, `bf`, `cm`, `cf`, `aa`) onto the
##   character's active `Skeleton3D` with zero z-fighting against base surfaces and zero skeleton desync.
## - Prioritizes `res://assets/custom_4k/armor/` before `res://assets/generated/armor/`.

const ARMOR_SLOTS: Array[String] = ["helmet", "upper", "lower", "gauntlet", "shoe"]
const ARMOR_TIERS: Array[Dictionary] = [
	{"id": "t0_recruit", "short": "T0", "label": "T0 Recruit"},
	{"id": "t1_warrior", "short": "T1", "label": "T1 Warrior"},
	{"id": "t2_ranger", "short": "T2", "label": "T2 Ranger"},
	{"id": "t3_mystic", "short": "T3", "label": "T3 Mystic"},
]

const VALID_RACE_PREFIXES: Array[String] = ["bm", "bf", "cm", "cf", "aa"]

const BASE_SURFACE_KEYWORDS: Dictionary = {
	"helmet": ["helmet", "helm", "head"],
	"upper": ["upper", "chest", "torso"],
	"lower": ["lower", "leg", "pants"],
	"gauntlet": ["glove", "gauntlet", "hand"],
	"shoe": ["shoe", "boot", "foot"],
}

var active_preset_code: String = "BM"
var swapped_slot_count: int = 0
var active_slot_tiers: Dictionary = {}
var active_slot_nodes: Dictionary = {}

var _char_root: Node3D = null
var _target_skel: Skeleton3D = null
var _base_mesh: MeshInstance3D = null
var _base_surface_map: Dictionary = {}
var _hide_surface_mat: StandardMaterial3D = null

static func preset_to_armor_prefix(preset_code: String) -> String:
	var p: String = preset_code.strip_edges().to_lower()
	if p in VALID_RACE_PREFIXES:
		return p
	return "bm"

static func build_slot_glb_filename(preset_code: String, tier_id: String, slot_name: String) -> String:
	return "%s_%s_%s.glb" % [preset_to_armor_prefix(preset_code), tier_id, slot_name]

static func _excluded(preset_code: String, fname: String) -> bool:
	var path: String = "res://assets/generated/armor/%s_excluded.json" % preset_to_armor_prefix(preset_code)
	if not FileAccess.file_exists(path):
		return false
	var entries: Variant = JSON.parse_string(FileAccess.get_file_as_string(path))
	return entries is Dictionary and (entries as Dictionary).has(fname)

static func has_slot_asset(preset_code: String, tier_id: String, slot_name: String) -> bool:
	var fname: String = build_slot_glb_filename(preset_code, tier_id, slot_name)
	var paths: Dictionary = MapLoader.resolve_asset_glb_paths("armor", fname)
	var res_p: String = str(paths.get("res", ""))
	if not res_p.begins_with("res://assets/custom_4k/") and _excluded(preset_code, fname):
		return false
	var abs_p: String = str(paths.get("abs", ""))
	if not res_p.is_empty() and ResourceLoader.exists(res_p):
		return true
	if not abs_p.is_empty() and FileAccess.file_exists(abs_p):
		return true
	return false

static func has_any_race_armor(preset_code: String) -> bool:
	for tier_entry: Dictionary in ARMOR_TIERS:
		var tid: String = str(tier_entry.get("id", ""))
		if tid.is_empty():
			continue
		for slot_name: String in ARMOR_SLOTS:
			if has_slot_asset(preset_code, tid, slot_name):
				return true
	return false

func _ready() -> void:
	_hide_surface_mat = StandardMaterial3D.new()
	_hide_surface_mat.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA_SCISSOR
	_hide_surface_mat.alpha_scissor_threshold = 0.999
	_hide_surface_mat.albedo_color = Color(0.0, 0.0, 0.0, 0.0)

func bind_character(char_root: Node3D, preset_code: String) -> void:
	clear_swapped_slots()
	_char_root = char_root
	active_preset_code = preset_code.strip_edges().to_upper()
	_target_skel = _find_skeleton_recursive(char_root)
	_base_mesh = _find_primary_mesh_recursive(char_root)
	_base_surface_map.clear()

	if _base_mesh != null and _base_mesh.mesh != null:
		var sc: int = _base_mesh.mesh.get_surface_count()
		for s_idx: int in range(sc):
			var mat: Material = _base_mesh.get_active_material(s_idx)
			var mname: String = mat.resource_name.to_lower() if mat != null else ""
			for slot_name: String in ARMOR_SLOTS:
				var kws: Array = BASE_SURFACE_KEYWORDS[slot_name] as Array
				for kw_var: Variant in kws:
					if mname.contains(str(kw_var)):
						# Each RF part can contain multiple primitives (e.g. both gloves).
						if not _base_surface_map.has(slot_name):
							_base_surface_map[slot_name] = {}
						_base_surface_map[slot_name][s_idx] = _base_mesh.get_surface_override_material(s_idx)
						break

func clear_swapped_slots() -> void:
	for slot_var: Variant in active_slot_nodes.keys():
		var slot_s: String = str(slot_var)
		var node: Node3D = active_slot_nodes[slot_s] as Node3D
		if node != null and is_instance_valid(node):
			node.queue_free()
		_restore_base_surface(slot_s)
	active_slot_nodes.clear()
	active_slot_tiers.clear()
	swapped_slot_count = 0

func apply_all_slots(slot_tiers: Dictionary) -> int:
	var applied: int = 0
	for slot_name: String in ARMOR_SLOTS:
		var tier_id: String = str(slot_tiers.get(slot_name, "t0_recruit"))
		if swap_slot(slot_name, tier_id):
			applied += 1
	return applied

func swap_slot(slot_name: String, tier_id: String) -> bool:
	if not (slot_name in ARMOR_SLOTS):
		return false
	if _char_root == null or not is_instance_valid(_char_root) or _target_skel == null or not is_instance_valid(_target_skel):
		return false

	# Remove previous mounted piece for this slot
	if active_slot_nodes.has(slot_name):
		var old_n: Node3D = active_slot_nodes[slot_name] as Node3D
		if old_n != null and is_instance_valid(old_n):
			old_n.queue_free()
		active_slot_nodes.erase(slot_name)

	# Multi-race modular armor `.glb` resolution (`<prefix>_<tier>_<slot>.glb`)
	var fname: String = build_slot_glb_filename(active_preset_code, tier_id, slot_name)
	var paths: Dictionary = MapLoader.resolve_asset_glb_paths("armor", fname)
	var excluded: bool = _excluded(active_preset_code, fname)
	var donor_root: Node3D = null
	# Leave the base visible rather than loading a stale, substituted tier.
	if not excluded or str(paths["res"]).begins_with("res://assets/custom_4k/"):
		donor_root = MapLoader.load_glb_scene_static(str(paths["res"]), str(paths["abs"]), not excluded)
	if donor_root == null:
		_restore_base_surface(slot_name)
		active_slot_tiers[slot_name] = "t0_recruit"
		swapped_slot_count = active_slot_nodes.size()
		return tier_id == "t0_recruit"

	var donor_mi: MeshInstance3D = _find_primary_mesh_recursive(donor_root)
	if donor_mi == null or donor_mi.mesh == null:
		donor_root.queue_free()
		_restore_base_surface(slot_name)
		swapped_slot_count = active_slot_nodes.size()
		return false

	var new_mi: MeshInstance3D = MeshInstance3D.new()
	new_mi.name = "ArmorSlot_%s_%s_%s" % [preset_to_armor_prefix(active_preset_code), slot_name, tier_id]
	new_mi.mesh = donor_mi.mesh
	new_mi.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_ON
	if donor_mi.skin != null:
		new_mi.skin = donor_mi.skin.duplicate() as Skin
	if _base_mesh != null:
		new_mi.transform = _base_mesh.transform
	else:
		new_mi.transform = donor_mi.transform

	var mount_parent: Node = _base_mesh.get_parent() if _base_mesh != null else _target_skel.get_parent()
	mount_parent.add_child(new_mi)
	new_mi.skeleton = new_mi.get_path_to(_target_skel)
	donor_root.queue_free()

	_hide_base_surface(slot_name)
	active_slot_nodes[slot_name] = new_mi
	active_slot_tiers[slot_name] = tier_id
	swapped_slot_count = active_slot_nodes.size()
	return true

func _hide_base_surface(slot_name: String) -> void:
	if _base_mesh == null or not is_instance_valid(_base_mesh):
		return
	if _base_surface_map.has(slot_name):
		var surfaces: Dictionary = _base_surface_map[slot_name]
		for s_idx: int in surfaces:
			_base_mesh.set_surface_override_material(s_idx, _hide_surface_mat)

func _restore_base_surface(slot_name: String) -> void:
	if _base_mesh == null or not is_instance_valid(_base_mesh):
		return
	if _base_surface_map.has(slot_name):
		var surfaces: Dictionary = _base_surface_map[slot_name]
		for s_idx: int in surfaces:
			_base_mesh.set_surface_override_material(s_idx, surfaces[s_idx] as Material)

func _find_skeleton_recursive(node: Node) -> Skeleton3D:
	if node is Skeleton3D:
		return node as Skeleton3D
	for c: Node in node.get_children():
		var found: Skeleton3D = _find_skeleton_recursive(c)
		if found != null:
			return found
	return null

func _find_primary_mesh_recursive(node: Node) -> MeshInstance3D:
	if node is MeshInstance3D:
		return node as MeshInstance3D
	for c: Node in node.get_children():
		var found: MeshInstance3D = _find_primary_mesh_recursive(c)
		if found != null:
			return found
	return null
