class_name CollectionWindow
extends RefCounted
## Relic collection (`ui/windows/collection_window.gd`). Registered relics add up in `ClientSession.set_collection_bonuses(...)`.

const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")
const CATEGORY: Dictionary = {"FIELD": "Field monster", "ARSENAL": "Weapon", "BOSS": "Boss"}

const RELIC_ENTRIES: Array[Dictionary] = [
	{"id": "caliana_crest", "corpus_domain": "monsters", "corpus_hint": "caliana", "name": "Caliana Archer's Bow Crest", "category": "FIELD", "atk": 120, "def": 40, "hp": 250, "fp": 80, "match_token": "CALIANA ARCHER", "default_unlocked": true},
	{"id": "eisen_core", "corpus_domain": "monsters", "corpus_hint": "eisen", "name": "Eisen Assaulter Armor Core", "category": "FIELD", "atk": 95, "def": 140, "hp": 400, "fp": 0, "match_token": "EISEN ASSAULTER", "default_unlocked": true},
	{"id": "flem_shard", "corpus_domain": "monsters", "corpus_hint": "flem", "name": "Flem Carapace Resonance Shard", "category": "FIELD", "atk": 75, "def": 85, "hp": 200, "fp": 60, "match_token": "FLEM", "default_unlocked": false},
	{"id": "hora_blueprint", "corpus_domain": "weapons", "corpus_hint": "hora", "name": "Hora Vulcan Forge Blueprint", "category": "ARSENAL", "atk": 180, "def": 60, "hp": 300, "fp": 100, "match_token": "HORA", "default_unlocked": true},
	{"id": "belphegor_horn", "corpus_domain": "monsters", "corpus_hint": "belphegor", "name": "Belphegor's Abyssal Horn", "category": "BOSS", "atk": 320, "def": 180, "hp": 850, "fp": 150, "match_token": "BELPHEGOR", "default_unlocked": false},
	{"id": "princess_crown", "corpus_domain": "monsters", "corpus_hint": "calliana", "name": "Calliana Princess Crown", "category": "BOSS", "atk": 260, "def": 160, "hp": 600, "fp": 320, "match_token": "CALLIANA PRINCESS", "default_unlocked": false},
	{"id": "dagan_seal", "corpus_domain": "monsters", "corpus_hint": "dagan", "name": "Dagan's Ancient War Seal", "category": "BOSS", "atk": 360, "def": 240, "hp": 950, "fp": 120, "match_token": "DAGAN", "default_unlocked": false},
	{"id": "holystone_prism", "corpus_domain": "monsters", "corpus_hint": "keeper", "name": "Holystone Keeper Prism", "category": "BOSS", "atk": 410, "def": 290, "hp": 1200, "fp": 400, "match_token": "HOLYSTONE KEEPER", "default_unlocked": false},
]

var panel: PanelContainer = null
var _win: Dictionary = {}
var _list: VBoxContainer = null
var _summary: Label = null
var _count: Label = null
var _unlocked_ids: Dictionary = {}
var _filter_text: String = ""

func build(parent_root: Control) -> void:
	for rec: Dictionary in RELIC_ENTRIES:
		if bool(rec["default_unlocked"]):
			_unlocked_ids[str(rec["id"])] = true
	_win = Kit.window(parent_root, "CollectionWindowPanel", "relic", "Relic Collection", 620.0, Vector2(500.0, 0.0))
	panel = _win["panel"]
	var body: VBoxContainer = _win["body"]
	Kit.search(body, "Search relics", func(txt: String) -> void:
		_filter_text = txt.strip_edges().to_lower()
		refresh_ui()
	)
	_list = Kit.scroll(body, 424.0)
	var foot: HBoxContainer = _win["foot"]
	_count = Kit.label(foot, "", &"RfMuted")
	Kit.gap(foot)
	_summary = Kit.label(foot, "", &"RfOk")
	_push_bonuses_to_session()
	refresh_ui()

func set_key(key: String) -> void:
	Kit.set_key(_win, key)

func record_monster_defeated(monster_name: String) -> void:
	# The relics are samples: a player gets no "new relic" message from them.
	if not (load("res://scripts/ui/window_register.gd") as GDScript).call("allowed", "COLLECTION_WINDOW"):
		return
	var up_name: String = monster_name.to_upper()
	for rec: Dictionary in RELIC_ENTRIES:
		if not _unlocked_ids.has(str(rec["id"])) and up_name.contains(str(rec["match_token"])):
			ClientSession.push_system_chat("New relic: %s." % str(rec["name"]), "SYSTEM")
			_set_unlocked(str(rec["id"]), true)

func _set_unlocked(id: String, on: bool) -> void:
	if on:
		_unlocked_ids[id] = true
	else:
		_unlocked_ids.erase(id)
	_push_bonuses_to_session()
	refresh_ui()

func compute_bonuses() -> Dictionary:
	var out: Dictionary = {"atk": 0, "def": 0, "hp": 0, "fp": 0, "unlocked": 0, "total": RELIC_ENTRIES.size()}
	for rec: Dictionary in RELIC_ENTRIES:
		if _unlocked_ids.has(str(rec["id"])):
			out["unlocked"] += 1
			for k: String in ["atk", "def", "hp", "fp"]:
				out[k] += int(rec[k])
	return out

func _push_bonuses_to_session() -> void:
	ClientSession.set_collection_bonuses(compute_bonuses())

func refresh_ui() -> void:
	if panel == null or _list == null:
		return
	var bon: Dictionary = compute_bonuses()
	_count.text = "%d of %d relics" % [int(bon["unlocked"]), int(bon["total"])]
	_summary.text = "Attack +%d   Defense +%d   HP +%d   FP +%d" % [int(bon["atk"]), int(bon["def"]), int(bon["hp"]), int(bon["fp"])]
	Kit.clear(_list)
	for rec: Dictionary in RELIC_ENTRIES:
		var category: String = str(CATEGORY[rec["category"]])
		if not _filter_text.is_empty() and not ("%s %s" % [rec["name"], category]).to_lower().contains(_filter_text):
			continue
		var id: String = rec["id"]
		var on: bool = _unlocked_ids.has(id)
		var line: HBoxContainer = Kit.item(_list)
		Kit.symbol(line, "melee" if rec["category"] == "ARSENAL" else "relic", 26.0, "accent_active" if on else "text_dim")
		var box: VBoxContainer = Kit.name_block(line, str(rec["name"]), "%s, attack +%d, defense +%d, HP +%d, FP +%d" % [category, int(rec["atk"]), int(rec["def"]), int(rec["hp"]), int(rec["fp"])])
		if not on:
			(box.get_child(0) as Label).theme_type_variation = &"RfMuted"
		Kit.button(line, "Remove" if on else "Register", func() -> void: _set_unlocked.call_deferred(id, not on)).custom_minimum_size.x = 86.0
	if _list.get_child_count() == 0:
		Kit.label(_list, "No relic has this name.", &"RfMuted")
