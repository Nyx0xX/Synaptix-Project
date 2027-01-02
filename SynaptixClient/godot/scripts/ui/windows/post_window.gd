extends RefCounted
## Post / Mail window (`MSG_TYPE = 58`). Strictly server-authoritative; zero sample data.

const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")
const Text: GDScript = preload("res://scripts/ui/text.gd")
const Items: GDScript = preload("res://scripts/ui/items/item_library.gd")
const WIDTH: float = 520.0

var panel: PanelContainer = null
var _session: Node = null
var _tab: String = "inbox"
var _tabs: Dictionary = {}
var _inbox_box: VBoxContainer = null
var _compose_box: VBoxContainer = null
var _list_box: VBoxContainer = null
var _detail_lbl: Label = null
var _claim_btn: Button = null
var _delete_btn: Button = null
var _recv_input: LineEdit = null
var _title_input: LineEdit = null
var _body_input: TextEdit = null
var _gold_input: LineEdit = null
var _attach_serial: int = 65535
var _attach_lbl: Label = null
var _bag_pick_box: VBoxContainer = null
var _status_lbl: Label = null
var _toast_cb: Callable = Callable()

func build(parent: Node, toast_cb: Callable = Callable()) -> void:
	_toast_cb = toast_cb
	var win: Dictionary = Kit.window(parent, "PostPanel", "economy", Text.t("post.title"), WIDTH, Vector2.ZERO, false)
	panel = win["panel"]
	var body: VBoxContainer = win["body"]

	_tabs = Kit.tabs(
		body,
		[["inbox", Text.t("post.tab.inbox")], ["compose", Text.t("post.tab.compose")]],
		func(id: String) -> void:
			_tab = id
			refresh_ui()
	)

	# --- Inbox tab ---
	_inbox_box = Kit.col(body, 6)
	var bar: HBoxContainer = Kit.row(_inbox_box, 6)
	Kit.button(bar, Text.t("post.refresh"), func() -> void:
		if _session != null:
			_session.post_list()
	, &"RfSmall")
	Kit.gap(bar)
	_claim_btn = Kit.button(bar, Text.t("post.claim"), func() -> void:
		if _session != null:
			var pl: int = int(_session.post.get("selected_place", -1))
			if pl >= 0:
				_session.post_claim(pl)
	, &"RfPrimary")
	_delete_btn = Kit.button(bar, Text.t("post.delete"), func() -> void:
		if _session != null:
			var pl: int = int(_session.post.get("selected_place", -1))
			if pl >= 0:
				_session.post_delete(pl)
	, &"RfSmall")
	_list_box = Kit.scroll(_inbox_box, 140.0)
	_detail_lbl = Kit.label(_inbox_box, Text.t("post.select_hint"), &"RfMuted", true)

	# --- Compose tab ---
	_compose_box = Kit.col(body, 6)
	_recv_input = LineEdit.new()
	_recv_input.placeholder_text = Text.t("post.compose.receiver")
	_recv_input.max_length = 16
	_compose_box.add_child(_recv_input)
	_title_input = LineEdit.new()
	_title_input.placeholder_text = Text.t("post.compose.title")
	_title_input.max_length = 20
	_compose_box.add_child(_title_input)
	_body_input = TextEdit.new()
	_body_input.custom_minimum_size = Vector2(0.0, 72.0)
	_compose_box.add_child(_body_input)
	var g_row: HBoxContainer = Kit.row(_compose_box, 6)
	_gold_input = LineEdit.new()
	_gold_input.placeholder_text = Text.t("post.compose.gold")
	_gold_input.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	g_row.add_child(_gold_input)
	Kit.button(g_row, Text.t("post.compose.send"), _on_send_pressed, &"RfPrimary")
	_attach_lbl = Kit.label(_compose_box, Text.t("post.compose.no_attach"), &"RfMuted")
	_bag_pick_box = Kit.scroll(_compose_box, 90.0)

	_status_lbl = Kit.label(body, "", &"RfMuted", true)
	Text.watch(panel, refresh_ui)
	bind(ClientSession)

func set_key(_k: String) -> void:
	pass

func get_unread_count() -> int:
	if _session == null:
		return 0
	var count: int = 0
	for row: Variant in _session.post.get("inbox", []):
		if row is Dictionary and int((row as Dictionary).get("state", 1)) == 0:
			count += 1
	return count

func bind(session: Node) -> void:
	if session == null or _session == session:
		return
	_session = session
	_session.post_updated.connect(refresh_ui)
	_session.post_result.connect(_on_post_result)
	_session.bag_changed.connect(func(_c: int, _items: Array) -> void: refresh_ui())
	refresh_ui()

func refresh_ui() -> void:
	if panel == null:
		return
	_inbox_box.visible = (_tab == "inbox")
	_compose_box.visible = (_tab == "compose")
	if _session == null:
		return
	if _tab == "inbox":
		_rebuild_inbox()
	else:
		_rebuild_bag_picker()

func _rebuild_inbox() -> void:
	for c: Node in _list_box.get_children():
		c.queue_free()
	var inbox: Array = _session.post.get("inbox", [])
	var sel_place: int = int(_session.post.get("selected_place", -1))
	_claim_btn.disabled = (sel_place < 0)
	_delete_btn.disabled = (sel_place < 0)
	if inbox.is_empty():
		Kit.label(_list_box, Text.t("post.empty"), &"RfMuted", true)
	else:
		for row: Variant in inbox:
			if not (row is Dictionary):
				continue
			var d: Dictionary = row as Dictionary
			var pl: int = int(d.get("place", 0))
			var sender: String = str(d.get("sender", ""))
			var title: String = str(d.get("title", ""))
			var hbox: HBoxContainer = Kit.row(_list_box, 6)
			var lbl: Label = Kit.label(hbox, "[%d] %s: %s" % [pl, sender, title], &"RfHead" if pl == sel_place else &"")
			lbl.size_flags_horizontal = Control.SIZE_EXPAND_FILL
			Kit.button(hbox, Text.t("post.read"), func() -> void:
				_session.post_read(pl)
			, &"RfSmall")
	var content: Dictionary = _session.post.get("selected_content", {})
	if content.is_empty():
		_detail_lbl.text = Text.t("post.select_hint")
	else:
		var gold_v: int = int(content.get("gold", 0))
		var item_v: Variant = content.get("item", null)
		var item_txt: String = ""
		if item_v is Dictionary:
			var id: Dictionary = item_v as Dictionary
			item_txt = " | %s x%d" % [Items.name_of(int(id.get("table_code", 0)), int(id.get("item_index", 0))), int(id.get("amount", 1))]
		_detail_lbl.text = "%s\nGold: %d%s" % [str(content.get("content", "")), gold_v, item_txt]

func _rebuild_bag_picker() -> void:
	for c: Node in _bag_pick_box.get_children():
		c.queue_free()
	for entry: Variant in _session.bag_items:
		if not (entry is Dictionary):
			continue
		var d: Dictionary = entry as Dictionary
		var ser: int = int(d.get("serial", 0))
		var tcode: int = int(d.get("table_code", 0))
		var iidx: int = int(d.get("item_index", 0))
		var amt: int = maxi(1, int(d.get("amount", 1)))
		var row: HBoxContainer = Kit.row(_bag_pick_box, 6)
		var lbl: Label = Kit.label(row, "%s x%d" % [Items.name_of(tcode, iidx), amt], &"RfNum")
		lbl.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		Kit.button(row, Text.t("post.compose.attach"), func() -> void:
			_attach_serial = ser
			_attach_lbl.text = Text.t("post.compose.attached", {"name": Items.name_of(tcode, iidx)})
		, &"RfSmall")

func _on_send_pressed() -> void:
	if _session == null:
		return
	var gtxt: String = _gold_input.text.strip_edges()
	var gval: int = int(gtxt) if gtxt.is_valid_int() else 0
	var amt: int = 1 if _attach_serial != 65535 else 0
	_session.post_send(_recv_input.text, _title_input.text, _body_input.text, _attach_serial, amt, gval, 0)

func _on_post_result(op: String, code: int) -> void:
	if code == 0:
		if op == "send":
			_attach_serial = 65535
			_attach_lbl.text = Text.t("post.compose.no_attach")
			_title_input.text = ""
			_body_input.text = ""
			_gold_input.text = ""
		_status_lbl.text = Text.t("post.ok." + op)
		return
	var key: String = "post.err." + str(code)
	var msg: String = Text.t(key)
	_status_lbl.text = msg if msg != key else Text.t("post.err.generic", {"code": str(code)})
