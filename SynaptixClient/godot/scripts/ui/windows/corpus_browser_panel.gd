class_name CorpusBrowserPanel
extends RefCounted
## Asset browser (`ui/windows/corpus_browser_panel.gd`): equip, spawn or preview any converted RF 4.15 asset.
## 24 rows per page, so it stays quick with thousands of assets.

const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")
const PAGE_SIZE: int = 24
const WORN: Array[String] = ["weapons", "shields", "boosters", "mounts", "armor", "player_parts"]

const BROWSE_TABS: Array[Dictionary] = [
	{"domain": "weapons", "label": "Weapons", "action": "Equip", "icon": "sword"},
	{"domain": "shields", "label": "Shields", "action": "Equip", "icon": "shield"},
	{"domain": "boosters", "label": "Boosters", "action": "Equip", "icon": "run"},
	{"domain": "mounts", "label": "Mounts", "action": "Mount", "icon": "run"},
	{"domain": "armor", "label": "Armour", "action": "Equip", "icon": "char"},
	{"domain": "player_parts", "label": "Body parts", "action": "Equip", "icon": "char"},
	{"domain": "monsters", "label": "Monsters", "action": "Spawn", "icon": "foe"},
	{"domain": "npcs", "label": "NPCs", "action": "Spawn", "icon": "npc"},
	{"domain": "animus", "label": "Animus", "action": "Call", "icon": "animus"},
	{"domain": "mau", "label": "MAU", "action": "Deploy", "icon": "gear"},
	{"domain": "towers", "label": "Towers", "action": "Deploy", "icon": "gate"},
	{"domain": "vfx", "label": "Effects", "action": "Preview", "icon": "star"},
	{"domain": "modelitems", "label": "Drops", "action": "Spawn", "icon": "relic"},
]

var panel: PanelContainer = null
var active_domain: String = "weapons"
var current_page: int = 0
var _filter_text: String = ""
var _selected_id: String = ""
var _win: Dictionary = {}
var _tabs: Dictionary = {}
var _search_edit: LineEdit = null
var _list: VBoxContainer = null
var _page_lbl: Label = null
var _prev_btn: Button = null
var _next_btn: Button = null
var _icon: Button = null
var _name: Label = null
var _meta: Label = null
var _action_btn: Button = null

func build(parent_root: Control) -> void:
	_win = Kit.window(parent_root, "CorpusBrowserPanel", "eye", "Asset Browser", 720.0, Vector2.ZERO)
	panel = _win["panel"]
	var body: VBoxContainer = _win["body"]
	Kit.set_key(_win, "Ctrl+Shift+F9")
	var defs: Array = []
	for tdef: Dictionary in BROWSE_TABS:
		defs.append([tdef["domain"], tdef["label"]])
	_tabs = Kit.tabs(body, defs, select_domain, &"RfSeg")
	var line: HBoxContainer = Kit.row(body, 8)
	_search_edit = Kit.search(line, "Search by name or id", func(txt: String) -> void:
		_filter_text = txt
		current_page = 0
		refresh_ui()
	)
	Kit.button(line, "Clear", func() -> void:
		_search_edit.clear()
		_filter_text = ""
		current_page = 0
		refresh_ui()
	)
	_prev_btn = Kit.button(line, "Back", func() -> void:
		current_page = maxi(0, current_page - 1)
		refresh_ui()
	)
	_page_lbl = Kit.label(line, "", &"RfNumMuted")
	_page_lbl.custom_minimum_size.x = 96.0
	_page_lbl.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	_next_btn = Kit.button(line, "Next", func() -> void:
		current_page += 1
		refresh_ui()
	)
	_list = Kit.scroll(body, 380.0)
	var foot: HBoxContainer = _win["foot"]
	_icon = Kit.slot(foot, 46.0)
	var names: VBoxContainer = Kit.name_block(foot, " ", " ")
	_name = names.get_child(0) as Label
	_meta = names.get_child(1) as Label
	Kit.button(foot, "Remove", _on_clear_pressed).tooltip_text = "Takes off or removes what you tried in this group"
	_action_btn = Kit.button(foot, "Equip", _on_primary_action_pressed, &"RfPrimary")

func toggle() -> void:
	if panel == null:
		return
	if not panel.visible:
		refresh_ui()
	panel.visible = not panel.visible

func select_domain(domain: String) -> void:
	active_domain = domain.strip_edges().to_lower()
	current_page = 0
	_selected_id = ""
	refresh_ui()

func _tab_meta(domain: String) -> Dictionary:
	for tdef: Dictionary in BROWSE_TABS:
		if str(tdef["domain"]) == domain:
			return tdef
	return {"domain": domain, "label": domain.capitalize(), "action": "Apply", "icon": "relic"}

func refresh_ui() -> void:
	if panel == null or _list == null:
		return
	var summary: Dictionary = CorpusCatalog.get_domain_summary()
	for tdef: Dictionary in BROWSE_TABS:
		var dom: String = tdef["domain"]
		(_tabs[dom] as Button).text = "%s %d" % [tdef["label"], int(summary.get(dom, 0))]
	Kit.pick(_tabs, active_domain)
	var page_data: Dictionary = CorpusCatalog.list_ids_page(active_domain, _filter_text, current_page, PAGE_SIZE)
	current_page = int(page_data.get("page", 0))
	var page_count: int = int(page_data.get("page_count", 1))
	var ids: Array[String] = page_data.get("ids", []) as Array[String]
	_page_lbl.text = "%d / %d" % [current_page + 1, page_count]
	_page_lbl.tooltip_text = "%d assets" % int(page_data.get("total", 0))
	_prev_btn.disabled = current_page <= 0
	_next_btn.disabled = current_page >= page_count - 1
	_action_btn.text = str(_tab_meta(active_domain)["action"])
	_action_btn.disabled = ids.is_empty()
	if ids.is_empty():
		_selected_id = ""
	elif not ids.has(_selected_id):
		_selected_id = ids[0]
	Kit.clear(_list)
	if ids.is_empty():
		Kit.label(_list, "Nothing found.", &"RfMuted")
	for iid: String in ids:
		var item: Dictionary = CorpusCatalog.get_item(active_domain, iid)
		var line: HBoxContainer = Kit.item(_list, iid == _selected_id, func() -> void:
			_selected_id = iid
			refresh_ui.call_deferred()
		)
		var title: Label = Kit.label(line, CorpusCatalog.get_display_name(active_domain, iid), &"RfStrong")
		title.text_overrun_behavior = TextServer.OVERRUN_TRIM_ELLIPSIS
		Kit.wide(title)
		var tag: String = ""
		match active_domain:
			"weapons":
				tag = str(item.get("weapon_type", "")) + (", dual" if bool(item.get("dual_wield", false)) else "")
			"armor", "player_parts":
				tag = "%s, %s" % [item.get("race", ""), item.get("slot", "")]
			"vfx":
				tag = str(item.get("category", ""))
		Kit.label(line, tag, &"RfMuted")
		Kit.label(line, iid, &"RfNumMuted")
	_show_selected()

func _show_selected() -> void:
	_icon.set("line_art", true)
	_icon.set("art", Kit.line_icon(str(_tab_meta(active_domain)["icon"])))
	if _selected_id.is_empty():
		_name.text = "Nothing selected"
		_meta.text = ""
		return
	_name.text = CorpusCatalog.get_display_name(active_domain, _selected_id)
	var nmeta: Dictionary = CorpusCatalog.get_item_name_meta(_selected_id)
	var bits: PackedStringArray = []
	if int(nmeta.get("level_req", 0)) > 0:
		bits.append("Level %d" % int(nmeta["level_req"]))
	for key: String in ["kind", "category"]:
		if not str(nmeta.get(key, "")).is_empty():
			bits.append(str(nmeta[key]))
	bits.append(str(CorpusCatalog.get_item(active_domain, _selected_id).get("glb_rel", "")))
	_meta.text = ", ".join(bits)

func _on_primary_action_pressed() -> void:
	if _selected_id.is_empty():
		return
	if active_domain in WORN:
		ClientSession.request_corpus_equip(active_domain, _selected_id)
	elif active_domain == "vfx":
		ClientSession.request_corpus_vfx(_selected_id)
	else:
		ClientSession.request_corpus_spawn(active_domain, _selected_id)

func _on_clear_pressed() -> void:
	if active_domain in WORN:
		ClientSession.request_corpus_equip(active_domain, "off")
	elif active_domain == "animus":
		ClientSession.request_corpus_spawn("animus", "off")
	elif active_domain == "mau":
		ClientSession.mau_command_requested.emit("off")
	elif active_domain == "towers":
		ClientSession.tower_command_requested.emit("clear")
