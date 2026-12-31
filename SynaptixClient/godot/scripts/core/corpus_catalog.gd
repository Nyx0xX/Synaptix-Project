class_name CorpusCatalog
extends RefCounted
## Lazy Runtime Catalog Loader & Indexed Search Engine for Full-Corpus RF 4.15 Assets
## (`core/corpus_catalog.gd`).
## - Strictly typed for Godot 4.8 (`inferred_declaration = 2`): ZERO `:=` anywhere.
## - Honors precedence: `custom_4k` > `generated` > legacy preset fallback.
## - Loads per-domain `*_catalog.json`, `entity_vfx_bindings.json`, and `sprite_catalog.json` lazily.

const GENERATED_ROOT: String = "res://assets/generated"
const CUSTOM_4K_ROOT: String = "res://assets/custom_4k"

const DOMAIN_CATALOG_PATHS: Dictionary = {
	"monsters": "monsters/monster_catalog.json",
	"animus": "animus/animus_catalog.json",
	"mau": "mau/mau_catalog.json",
	"weapons": "weapons/weapon_catalog.json",
	"shields": "shields/shield_catalog.json",
	"boosters": "boosters/booster_catalog.json",
	"mounts": "mounts/mount_catalog.json",
	"modelitems": "modelitems/modelitem_catalog.json",
	"armor": "armor/armor_catalog.json",
	"player_parts": "player_parts/player_parts_catalog.json",
	"towers": "towers/tower_catalog.json",
	"vfx": "vfx/vfx_catalog.json",
	"npcs": "npcs/npc_catalog.json",
	"sprites": "sprites/sprite_catalog.json",
}

const DOMAIN_ORDER: Array[String] = [
	"weapons",
	"shields",
	"boosters",
	"mounts",
	"armor",
	"player_parts",
	"monsters",
	"npcs",
	"animus",
	"mau",
	"towers",
	"vfx",
	"modelitems",
	"sprites",
]

const BOSS_TOKENS: Array[String] = [
	"boss", "belphegor", "dagan", "dagon", "dagnue", "calliana_princess",
	"holystone_keeper", "keeper", "rockjaw", "caliana_queen", "queen",
	"taraven", "blink", "soul_sinder", "icy_black", "thor", "lord",
	"king", "emperor", "guardian", "dragon", "infernal",
]

static var _domain_cache: Dictionary = {}
static var _domain_ordered_ids: Dictionary = {}
static var _domain_categories: Dictionary = {}
static var _vfx_bindings_loaded: bool = false
static var _vfx_bindings: Dictionary = {}
static var _sprite_tex_cache: Dictionary = {}
static var _item_names_loaded: bool = false
static var _item_names_by_stem: Dictionary = {}


static func clear_cache() -> void:
	_domain_cache.clear()
	_domain_ordered_ids.clear()
	_domain_categories.clear()
	_vfx_bindings_loaded = false
	_vfx_bindings.clear()
	_sprite_tex_cache.clear()
	_item_names_loaded = false
	_item_names_by_stem.clear()


static func _load_json_dict(res_path: String) -> Dictionary:
	var abs_p: String = ProjectSettings.globalize_path(res_path)
	var target: String = res_path if FileAccess.file_exists(res_path) else abs_p
	if not FileAccess.file_exists(target):
		return {}
	var txt: String = FileAccess.get_file_as_string(target)
	var parsed: Variant = JSON.parse_string(txt)
	if typeof(parsed) == TYPE_DICTIONARY:
		return parsed as Dictionary
	return {}


static func _extract_category(domain: String, item: Dictionary) -> String:
	var dkey: String = domain.to_lower()
	if dkey == "weapons":
		return str(item.get("weapon_type", "weapon"))
	if dkey == "armor" or dkey == "player_parts":
		var race: String = str(item.get("race", "COMMON"))
		var slot: String = str(item.get("slot", "part"))
		return "%s/%s" % [race, slot]
	if dkey == "sprites":
		return str(item.get("category", "ui"))
	if dkey == "vfx":
		return str(item.get("category", "effect"))
	if dkey == "monsters":
		return "boss" if _is_boss_entry(str(item.get("id", "")), item) else "monster"
	return dkey


static func _is_boss_entry(iid: String, item: Dictionary) -> bool:
	if bool(item.get("is_boss", false)):
		return true
	var low: String = iid.to_lower()
	for tok: String in BOSS_TOKENS:
		if low.find(tok) >= 0:
			return true
	return false


static func _ensure_domain(domain: String) -> Dictionary:
	var dkey: String = domain.strip_edges().to_lower()
	if _domain_cache.has(dkey):
		return _domain_cache[dkey] as Dictionary
	var by_id: Dictionary = {}
	var ordered: Array[String] = []
	var cats_seen: Dictionary = {}
	var cats_list: Array[String] = []
	var rel_var: Variant = DOMAIN_CATALOG_PATHS.get(dkey, "")
	var rel_p: String = str(rel_var)
	if not rel_p.is_empty():
		var data: Dictionary = _load_json_dict(GENERATED_ROOT.path_join(rel_p))
		var items_var: Variant = data.get("items", [])
		if typeof(items_var) == TYPE_ARRAY:
			for item_var: Variant in (items_var as Array):
				if typeof(item_var) != TYPE_DICTIONARY:
					continue
				var item: Dictionary = item_var as Dictionary
				var iid: String = str(item.get("id", "")).strip_edges().to_lower()
				if not iid.is_empty():
					if not by_id.has(iid):
						ordered.append(iid)
					by_id[iid] = item
					var cat: String = _extract_category(dkey, item)
					if not cat.is_empty() and not cats_seen.has(cat):
						cats_seen[cat] = true
						cats_list.append(cat)
				var stem: String = str(item.get("stem", "")).strip_edges().to_lower()
				if not stem.is_empty() and not by_id.has(stem):
					by_id[stem] = item
	ordered.sort()
	cats_list.sort()
	_domain_cache[dkey] = by_id
	_domain_ordered_ids[dkey] = ordered
	_domain_categories[dkey] = cats_list
	return by_id


static func get_item(domain: String, code: String) -> Dictionary:
	var tbl: Dictionary = _ensure_domain(domain)
	var key: String = code.strip_edges().to_lower()
	if tbl.has(key):
		return tbl[key] as Dictionary
	return {}


static func find_first_match(domain: String, query: String) -> Dictionary:
	var clean: String = query.strip_edges().to_lower()
	if clean.is_empty():
		return {}
	var exact: Dictionary = get_item(domain, clean)
	if not exact.is_empty():
		return exact
	var dkey: String = domain.strip_edges().to_lower()
	var tbl: Dictionary = _ensure_domain(dkey)
	var ordered: Array[String] = _domain_ordered_ids.get(dkey, []) as Array[String]
	for iid: String in ordered:
		if iid.find(clean) >= 0:
			return tbl[iid] as Dictionary
		var dname: String = get_display_name(dkey, iid).to_lower()
		if not dname.is_empty() and dname.find(clean) >= 0:
			return tbl[iid] as Dictionary
	return {}


static func list_ids(domain: String, filter_text: String = "", max_count: int = 500) -> Array[String]:
	var dkey: String = domain.strip_edges().to_lower()
	_ensure_domain(dkey)
	var ordered: Array[String] = _domain_ordered_ids.get(dkey, []) as Array[String]
	var needle: String = filter_text.strip_edges().to_lower()
	var cap: int = max_count if max_count > 0 else ordered.size()
	var out: Array[String] = []
	if needle.is_empty():
		var lim: int = mini(cap, ordered.size())
		for i: int in range(lim):
			out.append(ordered[i])
		return out
	for iid: String in ordered:
		var hit: bool = iid.find(needle) >= 0
		if not hit:
			var dname: String = get_display_name(dkey, iid).to_lower()
			hit = not dname.is_empty() and dname.find(needle) >= 0
		if hit:
			out.append(iid)
			if out.size() >= cap:
				break
	return out


static func list_ids_page(domain: String, filter_text: String, page_idx: int, page_size: int) -> Dictionary:
	var dkey: String = domain.strip_edges().to_lower()
	_ensure_domain(dkey)
	var ordered: Array[String] = _domain_ordered_ids.get(dkey, []) as Array[String]
	var needle: String = filter_text.strip_edges().to_lower()
	var matched: Array[String] = []
	if needle.is_empty():
		matched = ordered
	else:
		for iid: String in ordered:
			if iid.find(needle) >= 0:
				matched.append(iid)
			else:
				var dname: String = get_display_name(dkey, iid).to_lower()
				if not dname.is_empty() and dname.find(needle) >= 0:
					matched.append(iid)
	var total: int = matched.size()
	var safe_size: int = maxi(1, page_size)
	var page_count: int = maxi(1, int(ceil(float(total) / float(safe_size))))
	var clamped_page: int = clampi(page_idx, 0, page_count - 1)
	var start_i: int = clamped_page * safe_size
	var end_i: int = mini(total, start_i + safe_size)
	var slice_ids: Array[String] = []
	for i: int in range(start_i, end_i):
		slice_ids.append(matched[i])
	return {
		"ids": slice_ids,
		"total": total,
		"page": clamped_page,
		"page_count": page_count,
	}


static func get_all_categories(domain: String) -> Array[String]:
	var dkey: String = domain.strip_edges().to_lower()
	_ensure_domain(dkey)
	var raw_cats: Variant = _domain_categories.get(dkey, [])
	if typeof(raw_cats) == TYPE_ARRAY:
		return (raw_cats as Array[String]).duplicate()
	return []


static func get_boss_ids() -> Array[String]:
	var tbl: Dictionary = _ensure_domain("monsters")
	var ordered: Array[String] = _domain_ordered_ids.get("monsters", []) as Array[String]
	var bosses: Array[String] = []
	for iid: String in ordered:
		var item: Dictionary = tbl[iid] as Dictionary
		if _is_boss_entry(iid, item):
			bosses.append(iid)
	return bosses


static func get_domain_count(domain: String) -> int:
	var dkey: String = domain.strip_edges().to_lower()
	_ensure_domain(dkey)
	var ordered: Array[String] = _domain_ordered_ids.get(dkey, []) as Array[String]
	return ordered.size()


static func get_domain_summary() -> Dictionary:
	var summary: Dictionary = {}
	var grand_total: int = 0
	for dkey: String in DOMAIN_ORDER:
		var cnt: int = get_domain_count(dkey)
		summary[dkey] = cnt
		grand_total += cnt
	summary["total"] = grand_total
	return summary


static func list_map_matched_ids(domain: String, map_name: String, max_count: int = 8) -> Array[String]:
	var clean_map: String = map_name.strip_edges().to_lower()
	if clean_map.is_empty():
		return []
	var tokens: Array[String] = [clean_map]
	if clean_map.begins_with("neutralbs"):
		tokens.append("neutralb")
		tokens.append("bellato")
	elif clean_map.begins_with("neutralcs"):
		tokens.append("neutralc")
		tokens.append("cora")
	elif clean_map.begins_with("neutralas") or clean_map.begins_with("neutrala"):
		tokens.append("neutrala")
		tokens.append("acc")
	elif clean_map.find("platform") >= 0:
		tokens.append("platform")
	elif clean_map.find("cauldron") >= 0:
		tokens.append("cauldron")
		tokens.append("lava")
	elif clean_map.find("mountain") >= 0:
		tokens.append("beast")
		tokens.append("mountain")
	elif clean_map.find("exile") >= 0:
		tokens.append("exile")
		tokens.append("outcast")
	elif clean_map.find("elven") >= 0 or clean_map.find("elf") >= 0:
		tokens.append("elf")

	var dkey: String = domain.strip_edges().to_lower()
	_ensure_domain(dkey)
	var ordered: Array[String] = _domain_ordered_ids.get(dkey, []) as Array[String]
	var out: Array[String] = []
	for tok: String in tokens:
		for iid: String in ordered:
			if iid.find(tok) >= 0 and not (iid in out):
				out.append(iid)
				if out.size() >= max_count:
					return out
	return out


static func _res_or_abs_exists(res_p: String) -> bool:
	if res_p.is_empty():
		return false
	return ResourceLoader.exists(res_p) or FileAccess.file_exists(ProjectSettings.globalize_path(res_p))


static func resolve_glb_res_path(domain: String, code: String, fallback_res: String = "") -> String:
	return resolve_asset_with_fallback(domain, code, fallback_res)


static func resolve_asset_with_fallback(domain: String, code: String, legacy_fallback: String = "") -> String:
	var dkey: String = domain.strip_edges().to_lower()
	var clean_code: String = code.strip_edges().to_lower()
	if not clean_code.is_empty():
		# 1. Highest priority: custom_4k override
		var c4k_fname: String = clean_code if clean_code.ends_with(".glb") else (clean_code + ".glb")
		var c4k_res: String = CUSTOM_4K_ROOT.path_join(dkey).path_join(c4k_fname)
		if _res_or_abs_exists(c4k_res):
			return c4k_res
	# 2. Full-corpus generated catalog
	var item: Dictionary = find_first_match(dkey, clean_code)
	var glb_rel: String = str(item.get("glb_rel", "")).strip_edges()
	if not glb_rel.is_empty():
		var gen_res: String = GENERATED_ROOT.path_join(glb_rel)
		if _res_or_abs_exists(gen_res):
			return gen_res
	# 3. Legacy preset fallback
	if not legacy_fallback.is_empty() and _res_or_abs_exists(legacy_fallback):
		return legacy_fallback
	return legacy_fallback


static func resolve_sprite_atlas(code: String, frame_index: int = 0) -> Dictionary:
	var item: Dictionary = find_first_match("sprites", code)
	if item.is_empty():
		return {}
	var sheet_rel: String = str(item.get("sheet_rel", "")).strip_edges()
	var frames_var: Variant = item.get("frames", [])
	var rect: Rect2 = Rect2(0.0, 0.0, float(item.get("sheet_w", 64)), float(item.get("sheet_h", 64)))
	if typeof(frames_var) == TYPE_ARRAY and not (frames_var as Array).is_empty():
		var frames_arr: Array = frames_var as Array
		var fidx: int = clampi(frame_index, 0, frames_arr.size() - 1)
		if typeof(frames_arr[fidx]) == TYPE_DICTIONARY:
			var fdict: Dictionary = frames_arr[fidx] as Dictionary
			var f_sheet: String = str(fdict.get("sheet_rel", "")).strip_edges()
			if not f_sheet.is_empty():
				sheet_rel = f_sheet
			rect = Rect2(
				float(fdict.get("x", 0)),
				float(fdict.get("y", 0)),
				maxf(1.0, float(fdict.get("w", 32))),
				maxf(1.0, float(fdict.get("h", 32)))
			)
	if sheet_rel.is_empty():
		return {}
	var res_p: String = GENERATED_ROOT.path_join(sheet_rel)
	var tex: Texture2D = null
	if _sprite_tex_cache.has(res_p):
		tex = _sprite_tex_cache[res_p] as Texture2D
	elif ResourceLoader.exists(res_p):
		var loaded: Resource = ResourceLoader.load(res_p)
		if loaded is Texture2D:
			tex = loaded as Texture2D
			_sprite_tex_cache[res_p] = tex
	else:
		var abs_p: String = ProjectSettings.globalize_path(res_p)
		if FileAccess.file_exists(abs_p):
			var img: Image = Image.load_from_file(abs_p)
			if img != null and not img.is_empty():
				tex = ImageTexture.create_from_image(img)
				_sprite_tex_cache[res_p] = tex
	var atlas: AtlasTexture = null
	if tex != null:
		atlas = AtlasTexture.new()
		atlas.atlas = tex
		atlas.region = rect
	return {
		"id": str(item.get("id", code)),
		"res_path": res_p,
		"region": rect,
		"texture": tex,
		"atlas_texture": atlas,
	}


static func get_monster(code: String) -> Dictionary:
	return get_item("monsters", code)


static func get_animus(code: String) -> Dictionary:
	return get_item("animus", code)


static func get_mau(code: String) -> Dictionary:
	return get_item("mau", code)


static func get_weapon(code: String) -> Dictionary:
	return get_item("weapons", code)


static func get_shield(code: String) -> Dictionary:
	return get_item("shields", code)


static func get_booster(code: String) -> Dictionary:
	return get_item("boosters", code)


static func get_mount(code: String) -> Dictionary:
	return get_item("mounts", code)


static func get_armor(code: String) -> Dictionary:
	return get_item("armor", code)


static func get_player_part(code: String) -> Dictionary:
	return get_item("player_parts", code)


static func get_tower(code: String) -> Dictionary:
	return get_item("towers", code)


static func get_vfx(code: String) -> Dictionary:
	return get_item("vfx", code)


static func get_npc(code: String) -> Dictionary:
	return get_item("npcs", code)


static func get_sprite(code: String) -> Dictionary:
	return get_item("sprites", code)


static func get_entity_vfx_binding(key: String) -> Dictionary:
	if not _vfx_bindings_loaded:
		_vfx_bindings_loaded = true
		var data: Dictionary = _load_json_dict(GENERATED_ROOT.path_join("vfx/entity_vfx_bindings.json"))
		var b_var: Variant = data.get("bindings", {})
		if typeof(b_var) == TYPE_DICTIONARY:
			_vfx_bindings = b_var as Dictionary
	var low: String = key.strip_edges().to_lower()
	if _vfx_bindings.has(low):
		return _vfx_bindings[low] as Dictionary
	for bk_var: Variant in _vfx_bindings.keys():
		var bk: String = str(bk_var)
		if not low.is_empty() and (bk.find(low) >= 0 or low.find(bk) >= 0):
			return _vfx_bindings[bk] as Dictionary
	return {}


static func _ensure_item_names() -> Dictionary:
	if not _item_names_loaded:
		_item_names_loaded = true
		var data: Dictionary = _load_json_dict(GENERATED_ROOT.path_join("item_names_index.json"))
		var stems_var: Variant = data.get("by_stem", {})
		if typeof(stems_var) == TYPE_DICTIONARY:
			_item_names_by_stem = stems_var as Dictionary
	return _item_names_by_stem


static func get_item_name_meta(code: String) -> Dictionary:
	var names: Dictionary = _ensure_item_names()
	var key: String = code.strip_edges().to_lower()
	if names.has(key):
		return names[key] as Dictionary
	return {}


static func get_display_name(domain: String, code: String) -> String:
	var meta: Dictionary = get_item_name_meta(code)
	if not meta.is_empty():
		var dn: String = str(meta.get("display_name", "")).strip_edges()
		if not dn.is_empty():
			return dn
	var item: Dictionary = get_item(domain, code)
	var inline_dn: String = str(item.get("display_name", "")).strip_edges()
	if not inline_dn.is_empty():
		return inline_dn
	return code
