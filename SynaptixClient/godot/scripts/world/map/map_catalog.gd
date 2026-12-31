class_name MapCatalog
extends RefCounted
## Authentic 53-Map RF 4.15 Registry & Case-Exact NTFS Path Resolver (`world/map/map_catalog.gd`).
## - Loads `res://assets/generated/maps/map_catalog.json` once and caches canonical on-disk map IDs,
##   official English display names (`neutralB` = Solus Settlement, `neutralC` = Haram Stockade,
##   `neutralA` = Armory 213, etc.), and BGM tracks.
## - Provides `resolve_exact_filename()` using a cached `DirAccess` scan so Windows/Linux/macOS
##   never emit `Case mismatch` warnings when callers pass `NeutralBS1` vs `neutralBS1`.

const CATALOG_RES_PATH: String = "res://assets/generated/maps/map_catalog.json"

static var _loaded: bool = false
static var _entries: Array[Dictionary] = []
static var _by_lower: Dictionary = {}
static var _dir_cache: Dictionary = {}

static func _ensure_loaded() -> void:
	if _loaded:
		return
	_loaded = true
	_entries.clear()
	_by_lower.clear()
	var abs_p: String = ProjectSettings.globalize_path(CATALOG_RES_PATH)
	var target: String = CATALOG_RES_PATH if FileAccess.file_exists(CATALOG_RES_PATH) else abs_p
	if not FileAccess.file_exists(target):
		return
	var txt: String = FileAccess.get_file_as_string(target)
	var parsed: Variant = JSON.parse_string(txt)
	if typeof(parsed) != TYPE_DICTIONARY:
		return
	var maps_var: Variant = (parsed as Dictionary).get("maps", [])
	if typeof(maps_var) != TYPE_ARRAY:
		return
	for item_var: Variant in (maps_var as Array):
		if typeof(item_var) != TYPE_DICTIONARY:
			continue
		var d: Dictionary = item_var as Dictionary
		var mid: String = str(d.get("id", "")).strip_edges()
		if mid.is_empty():
			continue
		_entries.append(d)
		_by_lower[mid.to_lower()] = d

static func get_all_entries() -> Array[Dictionary]:
	_ensure_loaded()
	return _entries

static func get_entry(map_id: String) -> Dictionary:
	_ensure_loaded()
	var low: String = map_id.strip_edges().to_lower()
	if _by_lower.has(low):
		return _by_lower[low] as Dictionary
	return {}

static func get_canonical_id(raw_id: String) -> String:
	var entry: Dictionary = get_entry(raw_id)
	if not entry.is_empty():
		return str(entry.get("id", raw_id))
	return raw_id.strip_edges()

static func get_display_name(map_id: String) -> String:
	var entry: Dictionary = get_entry(map_id)
	if not entry.is_empty():
		return str(entry.get("display_name", map_id))
	return map_id

static func get_bgm_track(map_id: String) -> String:
	var entry: Dictionary = get_entry(map_id)
	if not entry.is_empty():
		return str(entry.get("bgm", ""))
	return ""

static func resolve_exact_filename(dir_abs: String, filename: String) -> String:
	if dir_abs.is_empty() or filename.is_empty():
		return filename
	var norm_dir: String = dir_abs.simplify_path()
	if not _dir_cache.has(norm_dir):
		var map_dict: Dictionary = {}
		# In an exported package globalize_path() only strips "res://", and what is left is a folder inside the package.
		var list_dir: String = norm_dir if norm_dir.is_absolute_path() else "res://" + norm_dir
		var da: DirAccess = DirAccess.open(list_dir)
		if da != null:
			da.list_dir_begin()
			var entry_name: String = da.get_next()
			while not entry_name.is_empty():
				if entry_name != "." and entry_name != "..":
					map_dict[entry_name.to_lower()] = entry_name
					# A package lists an imported or converted file only by its "<name>.import" or "<name>.remap".
					var real_name: String = entry_name.trim_suffix(".import").trim_suffix(".remap")
					if not map_dict.has(real_name.to_lower()):
						map_dict[real_name.to_lower()] = real_name
				entry_name = da.get_next()
			da.list_dir_end()
		_dir_cache[norm_dir] = map_dict

	var lookup: Dictionary = _dir_cache[norm_dir] as Dictionary
	var low: String = filename.to_lower()
	if lookup.has(low):
		return str(lookup[low])
	return filename

static func resolve_exact_rel_path(dir_abs: String, rel_path: String) -> String:
	if dir_abs.is_empty() or rel_path.is_empty():
		return rel_path
	var parts: PackedStringArray = rel_path.replace("\\", "/").split("/", false)
	var cur_dir: String = dir_abs
	var resolved: PackedStringArray = PackedStringArray()
	for part: String in parts:
		var exact: String = resolve_exact_filename(cur_dir, part)
		resolved.append(exact)
		cur_dir = cur_dir.path_join(exact)
	return "/".join(resolved)
