class_name PostWindow
extends RefCounted
## Post (`ui/windows/post_window.gd`): inbox and a parcel form. Mail is a local sample until the server sends the real post.

const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")
const HINT_ICONS: Dictionary = {"talic": 50, "potion": 46, "box": 79}

var panel: PanelContainer = null
var active_tab: String = "INBOX"
var _win: Dictionary = {}
var _tabs: Dictionary = {}
var _inbox: VBoxContainer = null
var _compose: VBoxContainer = null
var _list: VBoxContainer = null
var _preview: VBoxContainer = null
var _claim_btn: Button = null
var _send_btn: Button = null
var _wallet: Label = null
var _to_edit: LineEdit = null
var _subj_edit: LineEdit = null
var _dalant_edit: LineEdit = null
var _body_edit: TextEdit = null
var _toast_cb: Callable = Callable()
var _selected_mail_idx: int = 0
var _next_mail_id: int = 104
var _mails: Array[Dictionary] = [
	{"id": 101, "sender": "HQ Quartermaster", "subject": "Chip War supplies", "body": "Your weekly Dalant and a box of Keen Talics for the Crag Mine.", "dalant": 250000, "item": "Keen Talic Box x2", "item_hint": "talic", "claimed": false, "read": false},
	{"id": 102, "sender": "Archon Council", "subject": "Sette desert scouting", "body": "Monsters are moving near the Sette portals. Keep your potions stocked and tell us what you see.", "dalant": 125000, "item": "HP Charger 5000 x25", "item_hint": "potion", "claimed": false, "read": false},
	{"id": 103, "sender": "Auction house", "subject": "Sold: Hora Alloy", "body": "Your item was sold. The rest of the money is in this mail.", "dalant": 50000, "item": "", "item_hint": "", "claimed": true, "read": true},
]

func build(parent_root: Control, toast_cb: Callable) -> void:
	_toast_cb = toast_cb
	_win = Kit.window(parent_root, "PostWindowPanel", "post", "Post", 560.0, Vector2(270.0, 0.0))
	panel = _win["panel"]
	var body: VBoxContainer = _win["body"]
	_tabs = Kit.tabs(body, [["INBOX", "Inbox"], ["COMPOSE", "Write"]], func(id: String) -> void:
		active_tab = id
		refresh_ui()
	)
	_inbox = Kit.col(body, 10)
	_list = Kit.scroll(_inbox, 204.0)
	var well: PanelContainer = PanelContainer.new()
	well.theme_type_variation = &"RfWell"
	_inbox.add_child(well)
	_preview = Kit.col(well, 6)

	_compose = Kit.col(body, 8)
	_to_edit = _field("To", "Character name, empty = yourself")
	_subj_edit = _field("Subject", "Subject")
	_dalant_edit = _field("Dalant", "0")
	_body_edit = TextEdit.new()
	_body_edit.placeholder_text = "Message"
	_body_edit.wrap_mode = TextEdit.LINE_WRAPPING_BOUNDARY
	_body_edit.custom_minimum_size.y = 150.0
	_compose.add_child(_body_edit)

	var foot: HBoxContainer = _win["foot"]
	Kit.label(foot, "Dalant", &"RfMuted")
	_wallet = Kit.label(foot, "", &"RfGold")
	Kit.gap(foot)
	Kit.label(foot, "Sample mail, kept on this computer", &"RfMuted")
	_claim_btn = Kit.button(foot, "Collect", _claim_selected_attachment, &"RfPrimary")
	_send_btn = Kit.button(foot, "Send test parcel", _send_local_parcel, &"RfPrimary")
	refresh_ui()

func _field(title: String, hint: String) -> LineEdit:
	var line: HBoxContainer = Kit.row(_compose, 10)
	Kit.label(line, title, &"RfMuted").custom_minimum_size.x = 60.0
	return Kit.search(line, hint, func(_txt: String) -> void: pass)

func set_key(key: String) -> void:
	Kit.set_key(_win, key)

func get_unread_count() -> int:
	return _mails.filter(func(m: Dictionary) -> bool: return not bool(m["read"])).size()

func _claim_selected_attachment() -> void:
	if _selected_mail_idx < 0 or _selected_mail_idx >= _mails.size():
		return
	var m: Dictionary = _mails[_selected_mail_idx]
	if bool(m["claimed"]):
		return
	m["claimed"] = true
	m["read"] = true
	var parts: PackedStringArray = []
	if int(m["dalant"]) > 0:
		ClientSession.add_currency(int(m["dalant"]), 0)
		parts.append("%s Dalant" % Kit.money(int(m["dalant"])))
	if not str(m["item"]).is_empty():
		parts.append(str(m["item"]))
	_toast_cb.call("Collected", ", ".join(parts), true)
	refresh_ui()

func _send_local_parcel() -> void:
	var to_s: String = _to_edit.text.strip_edges()
	var subj_s: String = _subj_edit.text.strip_edges()
	var body_s: String = _body_edit.text.strip_edges()
	var dal_val: int = clampi(int(_dalant_edit.text.strip_edges()), 0, ClientSession.local_dalant)
	if to_s.is_empty():
		to_s = ClientSession.local_char_name
	if subj_s.is_empty():
		subj_s = "Parcel"
	if dal_val > 0:
		ClientSession.add_currency(-dal_val, 0)
	_mails.push_front({
		"id": _next_mail_id, "sender": "%s to %s" % [ClientSession.local_char_name, to_s], "subject": subj_s,
		"body": body_s if not body_s.is_empty() else "Test parcel.", "dalant": dal_val,
		"item": "Field Supply Crate" if dal_val == 0 else "", "item_hint": "box" if dal_val == 0 else "", "claimed": false, "read": false,
	})
	_next_mail_id += 1
	_selected_mail_idx = 0
	for e: LineEdit in [_to_edit, _subj_edit, _dalant_edit]:
		e.clear()
	_body_edit.clear()
	active_tab = "INBOX"
	_toast_cb.call("Parcel sent", "%s to %s" % [subj_s, to_s], true)
	refresh_ui()

func _mail_icon(parent: Node, m: Dictionary, px: float) -> void:
	var cell: int = int(HINT_ICONS.get(str(m["item_hint"]), -1))
	var s: Button = Kit.slot(parent, px, Kit.icon(cell) if cell >= 0 else Kit.line_icon("coin"))
	s.set("line_art", cell < 0)
	s.set("dim", bool(m["claimed"]))
	s.mouse_filter = Control.MOUSE_FILTER_PASS

func refresh_ui() -> void:
	if panel == null:
		return
	(_tabs["INBOX"] as Button).text = "Inbox %d" % _mails.size()
	Kit.pick(_tabs, active_tab)
	_wallet.text = Kit.money(ClientSession.local_dalant)
	_inbox.visible = active_tab == "INBOX"
	_compose.visible = active_tab == "COMPOSE"
	_claim_btn.visible = _inbox.visible
	_send_btn.visible = _compose.visible
	Kit.clear(_list)
	Kit.clear(_preview)
	for i: int in range(_mails.size()):
		var m: Dictionary = _mails[i]
		var line: HBoxContainer = Kit.item(_list, i == _selected_mail_idx, func() -> void:
			_selected_mail_idx = i
			_mails[i]["read"] = true
			refresh_ui.call_deferred()
		)
		_mail_icon(line, m, 36.0)
		Kit.name_block(line, str(m["subject"]), str(m["sender"]))
		if not bool(m["read"]):
			Kit.label(line, "New", &"RfAccent")
		elif bool(m["claimed"]):
			Kit.label(line, "Collected", &"RfMuted")
	_claim_btn.disabled = true
	if _selected_mail_idx < 0 or _selected_mail_idx >= _mails.size():
		Kit.label(_preview, "Choose a mail.", &"RfMuted")
		return
	var sel: Dictionary = _mails[_selected_mail_idx]
	_claim_btn.disabled = bool(sel["claimed"])
	Kit.label(_preview, str(sel["subject"]), &"RfName")
	Kit.label(_preview, str(sel["body"]), &"", true)
	var att: HBoxContainer = Kit.row(_preview, 10)
	if not str(sel["item"]).is_empty():
		Kit.label(att, str(sel["item"]), &"RfStrong")
	if int(sel["dalant"]) > 0:
		Kit.label(att, "Dalant", &"RfMuted")
		Kit.label(att, Kit.money(int(sel["dalant"])), &"RfGold")
