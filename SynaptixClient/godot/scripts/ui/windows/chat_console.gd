class_name ChatConsoleWindow
extends RefCounted
## Chat at the bottom left (`Enter`, `Ctrl+Shift+H`) (`ui/windows/chat_console.gd`).

const Ignore: GDScript = preload("res://scripts/ui/social/ignore_list.gd")
const ChatGuard: GDScript = preload("res://scripts/ui/chat_guard.gd")
const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")
const Text: GDScript = preload("res://scripts/ui/text.gd")
## The server drops a Race or Trade line without an answer; a line that went out comes back within this time.
const ECHO_WAIT: float = 4.0
const SEND_CHANNELS: Array[String] = ["NORMAL", "PARTY", "GUILD", "RACE", "TRADE"]
const TABS: Array[Array] = [["ALL", "All"], ["NORMAL", "Normal"], ["RACE", "Race"], ["PARTY", "Party"], ["GUILD", "Guild"], ["COMBAT", "Combat"], ["SYSTEM", "System"]]
## The server takes this many bytes in one chat line.
const LINE_BYTES: int = 253
## From here on the field shows how much is used.
const COUNT_FROM: int = 180
const KEEP: int = 160
## Channels with a colour of their own: the token `chat_<channel>` of the theme.
const TONED: Array[String] = ["PARTY", "GUILD", "RACE", "WHISPER", "TRADE"]

var panel: PanelContainer = null
var input_edit: LineEdit = null
var _used: Label = null
var _log: RichTextLabel = null
var _channel_btn: Button = null
var _tabs: Dictionary = {}
var _filter: String = "ALL"
var _send_channel: String = "NORMAL"
var _entries: Array[Dictionary] = []
## Lines sent and not yet back, by channel.
var _unsent: Dictionary = {}

func build(parent_root: Control) -> void:
	panel = Kit.hud_panel(parent_root, "ChatConsolePanel", 470.0)
	panel.set_anchors_and_offsets_preset(Control.PRESET_BOTTOM_LEFT)
	panel.grow_vertical = Control.GROW_DIRECTION_BEGIN
	panel.offset_left = Kit.GUTTER
	panel.offset_bottom = -30.0
	var box: VBoxContainer = Kit.col(Kit.pad(panel, 4, 0, 4, 4), 4)
	_tabs = Kit.tabs(box, TABS, func(id: String) -> void:
		_filter = id
		Kit.pick(_tabs, id)
		rebuild_log()
	)
	# Without a listener the session writes its own English line.
	if ClientSession.has_signal("whisper_refused"):
		ClientSession.connect("whisper_refused", func(code: int) -> void:
			append_message("SYSTEM" if _filter == "ALL" else _filter, "SYSTEM", Text.t("chat.whisper_refused.%d" % clampi(code, 0, 1)), true)
		)
	Kit.pick(_tabs, _filter)
	_log = RichTextLabel.new()
	_log.bbcode_enabled = false
	_log.scroll_following = true
	_log.selection_enabled = true
	# A sender's name carries the player menu on the right button.
	_log.meta_underlined = false
	var under: Array = [""]
	_log.meta_hover_started.connect(func(meta: Variant) -> void: under[0] = str(meta))
	_log.meta_hover_ended.connect(func(_meta: Variant) -> void: under[0] = "")
	_log.gui_input.connect(func(event: InputEvent) -> void:
		var click: InputEventMouseButton = event as InputEventMouseButton
		if click != null and click.pressed and click.button_index == MOUSE_BUTTON_RIGHT and not str(under[0]).is_empty():
			_log.get_tree().call_group(&"player_menu", &"open", {"name": under[0]})
	)
	_log.custom_minimum_size = Vector2(440.0, 158.0)
	Kit.pad(box, 9, 2, 5, 2).add_child(_log)
	_log.theme_changed.connect(rebuild_log)

	var line: HBoxContainer = Kit.row(box, 4)
	_channel_btn = Kit.button(line, "Normal", _next_channel)
	_channel_btn.custom_minimum_size.x = 76.0
	_channel_btn.tooltip_text = Text.t("chat.channel.tip")
	input_edit = LineEdit.new()
	input_edit.placeholder_text = Text.t("chat.rule.normal")
	input_edit.custom_minimum_size.y = 30.0
	Kit.wide(input_edit)
	input_edit.text_submitted.connect(_submit)
	line.add_child(input_edit)
	_used = Kit.label(line, "", &"RfNumMuted")
	_used.visible = false
	input_edit.text_changed.connect(_limit)

## Cuts the input at the server's limit, in bytes: a letter outside English takes two to four.
func _limit(text: String) -> void:
	var cut: String = text
	while cut.to_utf8_buffer().size() > LINE_BYTES:
		cut = cut.left(-1)
	if cut != text:
		var at: int = input_edit.caret_column
		input_edit.text = cut
		input_edit.caret_column = mini(at, cut.length())
	var bytes: int = cut.to_utf8_buffer().size()
	_used.visible = bytes >= COUNT_FROM
	_used.text = "%d / %d" % [bytes, LINE_BYTES]

func _next_channel() -> void:
	_send_channel = SEND_CHANNELS[(SEND_CHANNELS.find(_send_channel) + 1) % SEND_CHANNELS.size()]
	_channel_btn.text = _send_channel.capitalize()
	input_edit.placeholder_text = Text.t("chat.rule." + _send_channel.to_lower())

func _submit(raw_txt: String) -> void:
	var trimmed: String = raw_txt.strip_edges()
	# Nothing reads "/" commands: such a line would go out as text that others read, a whisper included.
	if ChatGuard.is_slash(trimmed) and not _send_slash(trimmed):
		input_edit.text = raw_txt
		input_edit.caret_column = raw_txt.length()
		input_edit.grab_focus.call_deferred()
		return
	if ChatGuard.is_slash(trimmed):
		trimmed = ""
	input_edit.clear()
	_limit("")
	input_edit.release_focus()
	if not trimmed.is_empty():
		# Commands and whispers do not go to the channel.
		if _send_channel in ["RACE", "TRADE"] and ClientSession.is_in_world() and not trimmed.begins_with("%") and not trimmed.begins_with("/"):
			_expect_echo(_send_channel)
		ClientSession.send_chat_message(_send_channel, trimmed)

## A "/" line: true when it was sent as a whisper, else a system line says why it was held.
func _send_slash(line: String) -> bool:
	var why: String = ChatGuard.handle(line)
	if why.is_empty():
		return true
	append_message("SYSTEM" if _filter == "ALL" else _filter, "SYSTEM", Text.t(why), true)
	return false

func _expect_echo(channel: String) -> void:
	var ticket: int = int(_unsent.get(channel, 0)) + 1
	_unsent[channel] = ticket
	(Engine.get_main_loop() as SceneTree).create_timer(ECHO_WAIT).timeout.connect(func() -> void:
		if int(_unsent.get(channel, 0)) == ticket:
			_unsent.erase(channel)
			append_message("SYSTEM" if _filter == "ALL" else channel, "SYSTEM", Text.t("chat.unsent." + channel.to_lower()), true)
	)

func prefill_whisper(target_name: String) -> void:
	var who: String = target_name.strip_edges()
	if panel == null or who.is_empty():
		return
	panel.visible = true
	input_edit.text = "/w %s " % who
	input_edit.caret_column = input_edit.text.length()
	input_edit.grab_focus()

func append_message(channel: String, sender: String, text: String, is_system: bool) -> void:
	if not is_system and Ignore.has(sender):
		return
	if not is_system and sender == ClientSession.local_char_name:
		_unsent.erase(channel)
	var rec: Dictionary = {"channel": channel, "sender": sender, "text": text, "is_system": is_system, "time": Time.get_time_string_from_system().left(5)}
	_entries.append(rec)
	if _entries.size() > KEEP:
		_entries.pop_front()
		rebuild_log()
	else:
		_write(rec)

func rebuild_log() -> void:
	if _log == null:
		return
	_log.clear()
	for rec: Dictionary in _entries:
		_write(rec)

func _write(rec: Dictionary) -> void:
	var ch: String = str(rec["channel"])
	if _log == null or (_filter != "ALL" and ch != _filter):
		return
	if _log.get_parsed_text() != "":
		_log.newline()
	_log.push_mono()
	_log.push_color(Kit.c("text_muted"))
	_log.add_text(str(rec["time"]) + " ")
	_log.pop()
	_log.pop()
	var tone: Color = Kit.c("chat_%s" % ch.to_lower()) if ch in TONED else Kit.c("text_primary")
	if bool(rec["is_system"]):
		tone = Kit.c("text_secondary")
	_log.push_color(tone)
	if bool(rec["is_system"]):
		_log.add_text(str(rec["text"]))
	else:
		_log.push_meta(str(rec["sender"]))
		_log.add_text("[%s]" % rec["sender"])
		_log.pop()
		_log.add_text(" " + str(rec["text"]))
	_log.pop()
