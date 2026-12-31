class_name ChatConsoleWindow
extends RefCounted
## Chat at the bottom left (`Enter`, `Ctrl+Shift+H`) (`ui/windows/chat_console.gd`).

const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")
const SEND_CHANNELS: Array[String] = ["NORMAL", "PARTY", "GUILD", "RACE", "TRADE"]
const TABS: Array[Array] = [["ALL", "All"], ["NORMAL", "Normal"], ["RACE", "Race"], ["PARTY", "Party"], ["GUILD", "Guild"], ["COMBAT", "Combat"], ["SYSTEM", "System"]]
const KEEP: int = 160
const TONES: Dictionary = {
	"PARTY": Color("#6fcdf2"),
	"GUILD": Color("#7fd6a4"),
	"RACE": Color("#e59ad6"),
	"WHISPER": Color("#c9a4f5"),
	"TRADE": Color("#e8c173"),
}

var panel: PanelContainer = null
var input_edit: LineEdit = null
var _log: RichTextLabel = null
var _channel_btn: Button = null
var _tabs: Dictionary = {}
var _filter: String = "ALL"
var _send_channel: String = "NORMAL"
var _entries: Array[Dictionary] = []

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
	Kit.pick(_tabs, _filter)
	_log = RichTextLabel.new()
	_log.bbcode_enabled = false
	_log.scroll_following = true
	_log.selection_enabled = true
	_log.custom_minimum_size = Vector2(440.0, 158.0)
	Kit.pad(box, 9, 2, 5, 2).add_child(_log)
	_log.theme_changed.connect(rebuild_log)

	var line: HBoxContainer = Kit.row(box, 4)
	_channel_btn = Kit.button(line, "Normal", _next_channel)
	_channel_btn.custom_minimum_size.x = 76.0
	_channel_btn.tooltip_text = "Change the channel you write in"
	input_edit = LineEdit.new()
	input_edit.placeholder_text = "Press Enter to chat"
	input_edit.custom_minimum_size.y = 30.0
	Kit.wide(input_edit)
	input_edit.text_submitted.connect(_submit)
	line.add_child(input_edit)

func _next_channel() -> void:
	_send_channel = SEND_CHANNELS[(SEND_CHANNELS.find(_send_channel) + 1) % SEND_CHANNELS.size()]
	_channel_btn.text = _send_channel.capitalize()

func _submit(raw_txt: String) -> void:
	var trimmed: String = raw_txt.strip_edges()
	input_edit.clear()
	input_edit.release_focus()
	if not trimmed.is_empty():
		ClientSession.send_chat_message(_send_channel, trimmed)

func prefill_whisper(target_name: String) -> void:
	var who: String = target_name.strip_edges()
	if panel == null or who.is_empty():
		return
	panel.visible = true
	input_edit.text = "/w %s " % who
	input_edit.caret_column = input_edit.text.length()
	input_edit.grab_focus()

func append_message(channel: String, sender: String, text: String, is_system: bool) -> void:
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
	var tone: Color = TONES.get(ch, Kit.c("text_primary"))
	if bool(rec["is_system"]):
		tone = Kit.c("text_secondary")
	_log.push_color(tone)
	_log.add_text(str(rec["text"]) if bool(rec["is_system"]) else "[%s] %s" % [rec["sender"], rec["text"]])
	_log.pop()
