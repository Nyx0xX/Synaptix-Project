extends RefCounted
## Friends: who is online and where, add by name, whisper conversations, party invite, remove with a question, and
## the ignore list of this PC. Friend requests show as side cards. Built and opened from the register line.
## Core contract Addition 6; until the session has the members, the window says so and shows no example.

const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")
const Text: GDScript = preload("res://scripts/ui/text.gd")
const Dialogs: GDScript = preload("res://scripts/ui/items/item_dialogs.gd")
const Ignore: GDScript = preload("res://scripts/ui/social/ignore_list.gd")
const ChatGuard: GDScript = preload("res://scripts/ui/chat_guard.gd")
const Maps: GDScript = preload("res://scripts/world/map/server_map_table.gd")
const MapNames: GDScript = preload("res://scripts/world/map/map_catalog.gd")
const WIDTH: float = 430.0
const LIST_HEIGHT: float = 250.0
const TALK_HEIGHT: float = 130.0
## Lines kept for each conversation, until the game is closed.
const TALK_KEEP: int = 60

var panel: PanelContainer = null
var _root: Node = null
var _dialogs: Control = null
var _tabs: Dictionary = {}
var _tab: String = "friends"
var _add_row: HBoxContainer = null
var _name: LineEdit = null
var _note: Label = null
var _list: VBoxContainer = null
var _talk: VBoxContainer = null
var _talk_title: Label = null
var _talk_lines: VBoxContainer = null
var _talk_input: LineEdit = null
var _peer: String = ""
## peer name -> Array of [outgoing, text].
var _talks: Dictionary = {}

func build(parent: Node) -> void:
	_root = parent
	var win: Dictionary = Kit.window(parent, "FriendsPanel", "social", Text.t("friends.title"), WIDTH, Vector2.ZERO, false)
	panel = win["panel"]
	var body: VBoxContainer = win["body"]
	_tabs = Kit.tabs(body, [["friends", Text.t("friends.tab")], ["ignored", Text.t("friends.tab_ignored")]], func(id: String) -> void:
		_tab = id
		_note.text = ""
		refresh_ui()
	)
	_add_row = Kit.row(body, 8)
	_name = LineEdit.new()
	_name.max_length = 16
	_name.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_name.text_submitted.connect(func(_t: String) -> void: _add())
	_add_row.add_child(_name)
	Kit.button(_add_row, Text.t("friends.add"), _add)
	_note = Kit.label(body, "", &"RfMuted", true)
	_list = Kit.scroll(body, LIST_HEIGHT)
	_talk = Kit.col(body, 4)
	Kit.rule(_talk)
	_talk_title = Kit.label(_talk, "", &"RfStrong")
	_talk_lines = Kit.scroll(_talk, TALK_HEIGHT)
	_talk_input = LineEdit.new()
	_talk_input.placeholder_text = Text.t("friends.write")
	_talk_input.keep_editing_on_text_submit = true
	_talk_input.text_submitted.connect(_send)
	_talk.add_child(_talk_input)
	_talk.visible = false
	_dialogs = Dialogs.new()
	parent.add_child(_dialogs)

func bind(session: Node) -> void:
	if session.has_signal("friends_updated"):
		session.connect("friends_updated", func(_list_now: Array) -> void: refresh_ui())
	if session.has_signal("friend_requested"):
		session.connect("friend_requested", _requested)
	if session.has_signal("friend_notice"):
		session.connect("friend_notice", _noticed)
	if session.has_signal("whisper_received"):
		session.connect("whisper_received", _heard)
	if session.has_signal("returned_to_lobby"):
		session.connect("returned_to_lobby", func(_code: int) -> void:
			_talks.clear()
			_peer = ""
		)

## Opens the conversation with this player.
func talk_to(who: String) -> void:
	_peer = who
	_tab = "friends"
	panel.visible = true
	refresh_ui()
	_talk_input.grab_focus.call_deferred()

func refresh_ui() -> void:
	if _list == null:
		return
	Kit.pick(_tabs, _tab)
	var connected: bool = ClientSession.has_method("add_friend")
	_add_row.visible = _tab == "ignored" or connected
	_name.placeholder_text = Text.t("friends.name")
	Kit.clear(_list)
	if _tab == "ignored":
		_fill_ignored()
	else:
		_fill_friends(connected)
	_fill_talk()
	Kit.fit(panel)

func _fill_friends(connected: bool) -> void:
	if not connected:
		Kit.label(_list, Text.t("friends.not_yet"), &"RfMuted", true)
	var seen: Variant = ClientSession.get("friends")
	var friends: Array = (seen as Array).duplicate() if seen is Array else []
	friends.sort_custom(func(a: Dictionary, b: Dictionary) -> bool:
		if bool(a["online"]) != bool(b["online"]):
			return bool(a["online"])
		return str(a["name"]).naturalnocasecmp_to(str(b["name"])) < 0
	)
	if connected and friends.is_empty():
		Kit.label(_list, Text.t("friends.none"), &"RfMuted", true)
	var known: Dictionary = {}
	for friend: Dictionary in friends:
		known[str(friend["name"])] = true
		_friend_row(friend)
	# People who whispered and are no friends: their conversation must be reachable.
	for who: String in _talks:
		if not known.has(who):
			var line: HBoxContainer = Kit.row(_list, 6)
			var name_label: Label = Kit.label(line, who, &"RfStrong")
			Kit.wide(name_label)
			Kit.button(line, Text.t("player.whisper"), talk_to.bind(who), &"RfSmall")

func _friend_row(friend: Dictionary) -> void:
	var who: String = str(friend["name"])
	var serial: int = int(friend["serial"])
	var online: bool = bool(friend["online"])
	var line: HBoxContainer = Kit.row(_list, 6)
	line.name = "friend_%d" % serial
	var box: VBoxContainer = Kit.col(line, 0)
	box.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	Kit.label(box, who, &"RfStrong" if online else &"RfMuted")
	Kit.label(box, _place(friend), &"RfOk" if online else &"RfMuted")
	var whisper: Button = Kit.button(line, Text.t("player.whisper"), talk_to.bind(who), &"RfSmall")
	whisper.disabled = not online or not ClientSession.has_method("send_whisper")
	var invite: Button = Kit.button(line, Text.t("player.invite"), func() -> void: ClientSession.call("invite_by_name", who), &"RfSmall")
	invite.disabled = not online or not ClientSession.has_method("invite_by_name")
	Kit.icon_button(line, "x", Text.t("friends.remove_tip", {"player": who}), func() -> void:
		_dialogs.call("ask", Text.t("friends.remove_title"), Text.t("friends.remove_ask", {"player": who}), func() -> void:
			if not bool(ClientSession.call("remove_friend", serial)):
				_note.text = Text.t("friends.unsent")
		)
	, Vector2(22.0, 22.0), 12)

## Only what the server said: no place for someone offline, no made-up map name.
func _place(friend: Dictionary) -> String:
	if not bool(friend["online"]):
		return Text.t("friends.offline")
	var index: int = int(friend.get("map_index", -1))
	var id: String = Maps.map_id_for(index) if index >= 0 else ""
	return Text.t("friends.online") if id.is_empty() else Text.t("friends.online_at", {"map": MapNames.get_display_name(id)})

func _fill_ignored() -> void:
	var ignored: PackedStringArray = Ignore.names()
	Kit.label(_list, Text.t("friends.ignore_note"), &"RfMuted", true)
	for who: String in ignored:
		var line: HBoxContainer = Kit.row(_list, 6)
		var name_label: Label = Kit.label(line, who, &"RfStrong")
		Kit.wide(name_label)
		Kit.button(line, Text.t("player.unignore"), func() -> void:
			Ignore.remove(who)
			refresh_ui()
		, &"RfSmall")

func _add() -> void:
	var who: String = _name.text.strip_edges()
	if who.is_empty():
		return
	if _tab == "ignored":
		Ignore.add(who)
		_name.clear()
		refresh_ui()
		return
	if not ClientSession.has_method("add_friend"):
		return
	# The server answers nothing to a request that went out: these are the client's own words.
	if bool(ClientSession.call("add_friend", who)):
		_note.text = Text.t("friends.sent", {"player": who})
		_name.clear()
	else:
		_note.text = Text.t("friends.unsent")

func _requested(info: Dictionary) -> void:
	var who: String = str(info.get("name", ""))
	var serial: int = int(info.get("serial", 0))
	if Ignore.has(who):
		return
	var card: Node = _root.get_tree().get_first_node_in_group(&"side_card")
	if card == null:
		return
	card.call("offer", "friend", Text.t("friends.title"), Text.t("friends.asked", {"player": who}),
		func() -> void: ClientSession.call("answer_friend_request", true, serial),
		func() -> void: ClientSession.call("answer_friend_request", false, serial))

func _noticed(code: String, info: Dictionary) -> void:
	var values: Dictionary = {"player": str(info.get("name", "")), "old": str(info.get("old_name", ""))}
	var key: String = "friends.notice." + code
	if code == "refused":
		key = "friends.refused.%d" % int(info.get("code", 0))
	if Text.has(key):
		ClientSession.push_system_chat(Text.t(key, values))
	refresh_ui()

func _heard(who: String, text: String, outgoing: bool) -> void:
	if Ignore.has(who) and not outgoing:
		return
	var lines: Array = _talks.get(who, [])
	lines.append([outgoing, text])
	if lines.size() > TALK_KEEP:
		lines.pop_front()
	_talks[who] = lines
	if panel.visible:
		refresh_ui()

func _fill_talk() -> void:
	_talk.visible = _tab == "friends" and not _peer.is_empty()
	if not _talk.visible:
		return
	_talk_title.text = Text.t("friends.talk", {"player": _peer})
	Kit.clear(_talk_lines)
	for line: Array in _talks.get(_peer, []):
		Kit.label(_talk_lines, Text.t("friends.line_out" if line[0] else "friends.line_in", {"player": _peer, "text": line[1]}), &"RfMuted" if line[0] else &"", true)
	var bar: VScrollBar = (_talk_lines.get_parent() as ScrollContainer).get_v_scroll_bar()
	bar.set_deferred("value", 100000.0)

func _send(text: String) -> void:
	var line: String = text.strip_edges()
	if line.is_empty() or _peer.is_empty():
		return
	var why: String = ChatGuard.handle("/w %s %s" % [_peer, line])
	if why.is_empty():
		_talk_input.clear()
	else:
		_note.text = Text.t(why)
