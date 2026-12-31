class_name GmRequestWindow
extends RefCounted
## GM support (`ui/windows/gm_request_window.gd`). Tickets stay on this computer until the server has a ticket queue.

const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")
const TICKET_CATEGORIES: Array[String] = ["BUG REPORT", "STUCK / MAP", "ACCOUNT / BILLING", "HARASSMENT", "ITEM RESTORE"]

var panel: PanelContainer = null
var selected_category: String = "BUG REPORT"
var _win: Dictionary = {}
var _cats: Dictionary = {}
var _msg_edit: TextEdit = null
var _meta: Label = null
var _history: VBoxContainer = null
var _toast_cb: Callable = Callable()
var _next_ticket_num: int = 4151
var _tickets: Array[Dictionary] = []

func build(parent_root: Control, toast_cb: Callable) -> void:
	_toast_cb = toast_cb
	_win = Kit.window(parent_root, "GmRequestWindowPanel", "npc", "GM Support", 560.0, Vector2(500.0, 200.0))
	panel = _win["panel"]
	var body: VBoxContainer = _win["body"]
	var defs: Array = []
	for cat: String in TICKET_CATEGORIES:
		defs.append([cat, cat.capitalize().replace(" / ", ", ")])
	_cats = Kit.tabs(body, defs, func(id: String) -> void:
		selected_category = id
		refresh_ui()
	, &"RfSeg")
	_msg_edit = TextEdit.new()
	_msg_edit.placeholder_text = "What happened, and where?"
	_msg_edit.wrap_mode = TextEdit.LINE_WRAPPING_BOUNDARY
	_msg_edit.custom_minimum_size.y = 120.0
	body.add_child(_msg_edit)
	Kit.label(body, "Your tickets", &"RfHead")
	_history = Kit.scroll(body, 130.0)
	var foot: HBoxContainer = _win["foot"]
	_meta = Kit.label(foot, "", &"RfMuted")
	Kit.gap(foot)
	Kit.button(foot, "Save ticket", _submit_ticket, &"RfPrimary")
	refresh_ui()

func set_key(key: String) -> void:
	Kit.set_key(_win, key)

func _submit_ticket() -> void:
	var msg: String = _msg_edit.text.strip_edges()
	if msg.is_empty():
		_toast_cb.call("GM support", "Write what happened first.", false)
		return
	var ticket_id: String = "TKT-%d" % _next_ticket_num
	_next_ticket_num += 1
	_tickets.push_front({"id": ticket_id, "category": selected_category, "map": ClientSession.active_map_name, "message": msg, "status": "QUEUED"})
	_msg_edit.clear()
	_toast_cb.call("Ticket saved", "%s, %s. It is kept on this computer." % [ticket_id, selected_category.capitalize()], true)
	refresh_ui()

func refresh_ui() -> void:
	if panel == null or _history == null:
		return
	Kit.pick(_cats, selected_category)
	_meta.text = "%s, %s" % [ClientSession.local_char_name, MapCatalog.get_display_name(ClientSession.active_map_name)]
	Kit.clear(_history)
	if _tickets.is_empty():
		Kit.label(_history, "No tickets in this session.", &"RfMuted")
	for t: Dictionary in _tickets:
		var line: HBoxContainer = Kit.item(_history)
		var box: VBoxContainer = Kit.col(line, 1)
		Kit.wide(box)
		Kit.label(box, "%s, %s" % [str(t["category"]).capitalize(), MapCatalog.get_display_name(str(t["map"]))], &"RfStrong")
		Kit.label(box, str(t["message"]), &"RfMuted", true)
		Kit.label(line, str(t["id"]), &"RfNumMuted")
