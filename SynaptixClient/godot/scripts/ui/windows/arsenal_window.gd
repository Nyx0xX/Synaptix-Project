class_name ArsenalWindow
extends RefCounted
## Inventory (`ui/windows/arsenal_window.gd`): all five bags on one page of 10 x 10, as in the mockup.
## The bag content below is a sample until the server sends the real one. Worn gear is in the character window.

const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")
const CELLS: int = 100
## Macro that drinks this potion.
const POTION_LINKS: Dictionary = {"PT-HP": 0, "PT-FP": 1, "PT-SP": 2}
const TABS: Array[Array] = [["", "All"], ["WEAPON", "Weapon"], ["ARMOR", "Armor"], ["POTION", "Potion"], ["LOOT", "Loot"], ["TALIC", "Talic"]]

const BAG_ITEMS: Array[Dictionary] = [
	{"code": "WP-65", "corpus_domain": "weapons", "corpus_hint": "sword", "name": "Hora Vulcan Blade", "desc": "Level 65 greatsword", "cell": 15, "kind": "WEAPON", "count": 1, "grade": 10},
	{"code": "SH-65", "corpus_domain": "shields", "corpus_hint": "shield", "name": "Patron Aegis Shield", "desc": "Level 65 shield", "cell": 22, "kind": "ARMOR", "count": 1, "grade": 4},
	{"code": "TL-IG", "corpus_domain": "modelitems", "corpus_hint": "talic", "name": "Ignis Talic", "desc": "Upgrades weapon attack", "cell": 50, "kind": "TALIC", "count": 14},
	{"code": "TL-FV", "corpus_domain": "modelitems", "corpus_hint": "talic", "name": "Favor Talic", "desc": "Upgrades armour defense", "cell": 55, "kind": "TALIC", "count": 9},
	{"code": "PT-HP", "corpus_domain": "modelitems", "corpus_hint": "potion", "name": "HP Charger 5000", "desc": "Restores HP at once", "cell": 46, "kind": "POTION", "count": 99},
	{"code": "PT-FP", "corpus_domain": "modelitems", "corpus_hint": "potion", "name": "FP Charger 2500", "desc": "Restores FP", "cell": 44, "kind": "POTION", "count": 99},
	{"code": "PT-SP", "corpus_domain": "modelitems", "corpus_hint": "potion", "name": "SP Charger 1500", "desc": "Restores SP", "cell": 47, "kind": "POTION", "count": 99},
	{"code": "OR-G3", "corpus_domain": "modelitems", "corpus_hint": "ore", "name": "Red Ore +3", "desc": "Raw ore from the Crag Mine core", "cell": 69, "kind": "LOOT", "count": 42},
	{"code": "OR-B3", "corpus_domain": "modelitems", "corpus_hint": "ore", "name": "Blue Ore +3", "desc": "Raw ore from the Crag Mine core", "cell": 66, "kind": "LOOT", "count": 31},
	{"code": "AM-EL", "corpus_domain": "modelitems", "corpus_hint": "amulet", "name": "Elemental Amulet", "desc": "Accessory", "cell": 26, "kind": "ARMOR", "count": 1, "grade": 7},
	{"code": "RG-EL", "corpus_domain": "modelitems", "corpus_hint": "ring", "name": "Ring of Precision", "desc": "Accessory", "cell": 23, "kind": "ARMOR", "count": 1, "grade": 7},
	{"code": "JP-65", "corpus_domain": "boosters", "corpus_hint": "boost", "name": "Ether Booster Lv65", "desc": "Worn on the back, for flight", "cell": 32, "kind": "ARMOR", "count": 1, "grade": 2},
]

var panel: PanelContainer = null
var _win: Dictionary = {}
var _tabs: Dictionary = {}
var _filter: String = ""
var _query: String = ""
var _items: Array = []
var _slots: Array[Button] = []
var _money: Array[Label] = []
var _store: Node = null

## `store` is the Link Board: potions can be dragged onto it.
func build(parent_root: Control, store: Node) -> void:
	_store = store
	_items = BAG_ITEMS.duplicate()
	_win = Kit.window(parent_root, "ArsenalPanel", "inv", "Inventory", 533.0, Vector2(-310.0, 100.0))
	panel = _win["panel"]
	var body: VBoxContainer = _win["body"]
	var defs: Array = []
	for t: Array in TABS:
		var n: int = 0
		for it: Dictionary in BAG_ITEMS:
			n += int(str(t[0]).is_empty() or str(it["kind"]) == str(t[0]))
		defs.append([t[0], "%s %d" % [t[1], n]])
	_tabs = Kit.tabs(body, defs, func(id: String) -> void:
		_filter = id
		refresh_ui()
	)
	var tools: HBoxContainer = Kit.row(body, 8)
	Kit.search(tools, "Search items", func(txt: String) -> void:
		_query = txt.strip_edges().to_lower()
		refresh_ui()
	)
	Kit.button(tools, "Sort", _sort, &"", "sort")
	var line: HBoxContainer = Kit.row(body, 5)
	var bags: VBoxContainer = Kit.col(line, 3)
	for i: int in range(10):
		var n: Label = Kit.label(bags, str(floori(i / 2.0) + 1) if i % 2 == 0 else "", &"RfNumMuted")
		n.custom_minimum_size = Vector2(12.0, 46.0)
		n.vertical_alignment = VERTICAL_ALIGNMENT_CENTER
		n.tooltip_text = "Bag"
	var grid: GridContainer = Kit.grid(line, 10, 3)
	for i: int in range(CELLS):
		_slots.append(Kit.slot(grid, 46.0))
	Kit.label(body, "Sample items: the server does not send your bag to this client yet.", &"RfMuted")
	var foot: HBoxContainer = _win["foot"]
	for title: String in ["Dalant", "Gold"]:
		Kit.label(foot, title, &"RfMuted")
		_money.append(Kit.label(foot, "", &"RfGold"))
	Kit.gap(foot)
	Kit.label(foot, "%d/%d" % [BAG_ITEMS.size(), CELLS], &"RfNumMuted")
	refresh_ui()

func set_key(key: String) -> void:
	Kit.set_key(_win, key)

func _sort() -> void:
	var order: Array[String] = ["WEAPON", "ARMOR", "POTION", "TALIC", "LOOT"]
	_items.sort_custom(func(a: Dictionary, b: Dictionary) -> bool:
		var ka: int = order.find(str(a["kind"]))
		var kb: int = order.find(str(b["kind"]))
		return str(a["name"]) < str(b["name"]) if ka == kb else ka < kb
	)
	refresh_ui()

func _lookup_corpus_label(domain: String, stem_or_hint: String, fallback_name: String) -> String:
	if stem_or_hint.is_empty():
		return fallback_name
	var nmeta: Dictionary = CorpusCatalog.get_item_name_meta(stem_or_hint)
	if not nmeta.is_empty():
		var lv: int = int(nmeta.get("level_req", 0))
		var nm: String = str(nmeta.get("name", fallback_name))
		return "%s (Lv.%d)" % [nm, lv] if lv > 0 else nm
	var page: Dictionary = CorpusCatalog.list_ids_page(domain, stem_or_hint, 0, 1)
	var ids: Array[String] = page.get("ids", []) as Array[String]
	return CorpusCatalog.get_display_name(domain, ids[0]) if not ids.is_empty() else fallback_name

func get_highlighted_preset_code() -> String:
	return ClientSession.local_preset_code

func refresh_money() -> void:
	if _money.size() == 2:
		_money[0].text = Kit.money(ClientSession.local_dalant)
		_money[1].text = Kit.money(ClientSession.local_gold)

func refresh_ui() -> void:
	if panel == null:
		return
	Kit.pick(_tabs, _filter)
	for i: int in range(_slots.size()):
		var s: Button = _slots[i]
		if i >= _items.size():
			s.set("art", null)
			s.tooltip_text = ""
			continue
		var it: Dictionary = _items[i]
		var match_kind: bool = _filter.is_empty() or str(it["kind"]) == _filter
		s.set("dim", not match_kind or (not _query.is_empty() and not str(it["name"]).to_lower().contains(_query)))
		s.set("grade", Kit.GRADES[int(it["grade"])] if it.has("grade") and not bool(s.get("dim")) else Color.TRANSPARENT)
		s.set("count_text", str(it["count"]) if int(it["count"]) > 1 else "")
		s.set("art", Kit.icon(int(it["cell"])))
		s.tooltip_text = "%s\n%s\nSample item" % [it["name"], it["desc"]]
		if POTION_LINKS.has(it["code"]):
			s.tooltip_text += "\nDrag it to the quickbar or the Link Board"
			_store.call("offer", s, {"t": "macro", "i": POTION_LINKS[it["code"]]})
		else:
			s.set_drag_forwarding(Callable(), Callable(), Callable())
	refresh_money()
