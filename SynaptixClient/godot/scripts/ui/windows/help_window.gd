extends RefCounted
## Help: the controls as they are bound now, and short pages on what this client does differently. All words come
## from the text service. Built and opened from the register line (`window_register.gd`).

const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")
const Text: GDScript = preload("res://scripts/ui/text.gd")
const WIDTH: float = 560.0
const HEIGHT: float = 400.0
const KEY_W: float = 150.0
## Engine key names that read badly.
const KEY_NAMES: Dictionary = {"SEMICOLON": ";", "EQUAL": "=", "COMMA": ",", "PERIOD": ".", "SLASH": "/", "APOSTROPHE": "'", "PAGEUP": "Page Up", "PAGEDOWN": "Page Down", "SPACE": "Space", "TAB": "Tab"}
## Page id -> number of lines `help.<id>.1`, `.2`, … The first page is built from the bindings.
const PAGES: Array[Array] = [["keys", 0], ["bag", 5], ["cards", 3], ["party", 5], ["players", 3], ["chat", 4]]
## Window actions with a key, in the order shown. One without a key in this control mode is left out.
const WINDOW_KEYS: Array[String] = ["INVENTORY", "AVATAR_INFO_WINDOW", "SKILL_WINDOW", "FORCE_WINDOW", "PARTY_WINDOW", "GUILD_WINDOW", "BUDDY_WINDOW", "MINIMAP", "RADAR_WINDOW", "JOURNAL_WINDOW", "ANIMUS_WINDOW", "COLLECTION_WINDOW", "POST_WINDOW", "MACRO_WINDOW", "OPTION_WINDOW", "GMREQUEST_WINDOW"]
const ACTION_KEYS: Array[String] = ["ATTACK", "AUTO_TARGET", "AUTO_ATTACK_MODE", "COMBAT_MODE", "MOVE_MODE", "MOVE_JUMP", "ITEM_LOOTING", "ZOOM_IN", "ZOOM_OUT", "HIDE_CHAR_NAME", "CHATING_MODE", "ALL_WINDOW_CLOSE", "KEYBOARD_MOVE_METHOD"]

var panel: PanelContainer = null
var _windows: Node = null
var _search: LineEdit = null
var _tabs: Dictionary = {}
var _list: VBoxContainer = null
var _page: String = "keys"

func build(parent: Node) -> void:
	_windows = parent.get_parent()
	var win: Dictionary = Kit.window(parent, "HelpPanel", "wait", Text.t("help.title"), WIDTH, Vector2.ZERO, false)
	panel = win["panel"]
	var body: VBoxContainer = win["body"]
	_search = Kit.search(body, Text.t("help.search"), func(_t: String) -> void: refresh_ui())
	var defs: Array = []
	for page: Array in PAGES:
		defs.append([page[0], Text.t("help.tab." + str(page[0]))])
	_tabs = Kit.tabs(body, defs, show_page)
	_list = Kit.scroll(body, HEIGHT)
	_list.add_theme_constant_override("separation", 6)
	KeybindManager.control_mode_changed.connect(func(_m: String, _l: String) -> void: refresh_ui())
	KeybindManager.keybinds_reloaded.connect(func(_m: String, _n: int) -> void: refresh_ui())

func show_page(id: String) -> void:
	_page = id
	_search.text = ""
	refresh_ui()

func refresh_ui() -> void:
	if _list == null:
		return
	Kit.clear(_list)
	var wanted: String = _search.text.strip_edges().to_lower()
	Kit.pick(_tabs, _page if wanted.is_empty() else "")
	var found: int = 0
	for page: Array in PAGES:
		var id: String = str(page[0])
		if wanted.is_empty() and id != _page:
			continue
		for row: Array in _rows(id, int(page[1])):
			if not wanted.is_empty() and not (str(row[0]) + " " + str(row[1])).to_lower().contains(wanted):
				continue
			found += 1
			_line(str(row[0]), str(row[1]))
	if found == 0:
		Kit.label(_list, Text.t("help.none"), &"RfMuted")
	Kit.fit(panel)

func _line(key: String, text: String) -> void:
	var line: HBoxContainer = Kit.row(_list, 10)
	if not key.is_empty():
		var k: Label = Kit.label(line, key, &"RfStrong", true)
		k.custom_minimum_size.x = KEY_W
		k.size_flags_horizontal = Control.SIZE_SHRINK_BEGIN
		k.size_flags_vertical = Control.SIZE_SHRINK_BEGIN
	var words: Label = Kit.label(line, text, &"", true)
	words.size_flags_horizontal = Control.SIZE_EXPAND_FILL

## [key or "", text] of a page.
func _rows(id: String, count: int) -> Array:
	var out: Array = []
	if id != "keys":
		for n: int in range(1, count + 1):
			var key: String = "help.%s.%d" % [id, n]
			# Said only once the client can send a whisper.
			if ClientSession.has_method("send_whisper") and Text.has(key + "w"):
				key += "w"
			out.append(["", Text.t(key)])
		return out
	out.append(["", Text.t("help.mode." + ("keyboard" if KeybindManager.is_keyboard_mode() else "mouse"))])
	_add(out, _joined(["MOVE_UP", "MOVE_LEFT", "MOVE_DOWN", "MOVE_RIGHT"]), "help.key.move")
	_add(out, _joined(["CAMERA_ROT_LEFT", "CAMERA_ROT_RIGHT"]), "help.key.camera")
	for action: String in ACTION_KEYS:
		_add(out, _key(action), "help.key." + action)
	_add(out, Text.t("help.k.enter"), "help.key.chat")
	_add(out, Text.t("help.k.esc"), "help.key.esc")
	# The bar keys are fixed; the rows follow the "rows swapped" choice.
	var links: Object = _windows.get("_links") as Object if _windows != null else null
	if links != null:
		var row: int = int(links.get("ROW"))
		for first: int in [0, 1, 2]:
			_add(out, "%s – %s" % [links.call("key_name", first * row), links.call("key_name", first * row + row - 1)], "help.key.bar%d" % (first + 1))
		_add(out, "Ctrl+\\", "help.key.swap")
		_add(out, "K", "help.key.board")
	for action: String in WINDOW_KEYS:
		if (load("res://scripts/ui/window_register.gd") as GDScript).call("allowed", action):
			_add(out, _key(action), "help.key." + action)
	return out

func _add(out: Array, key: String, text_key: String) -> void:
	if not key.is_empty():
		out.append([key, Text.t(text_key)])

func _key(action: String) -> String:
	var hint: String = str(KeybindManager.get_action_hint(action))
	if hint == "-":
		return ""
	var parts: PackedStringArray = hint.split("+")
	var last: String = parts[parts.size() - 1]
	parts[parts.size() - 1] = str(KEY_NAMES.get(last, last))
	return "+".join(parts)

func _joined(actions: Array) -> String:
	var keys: PackedStringArray = PackedStringArray()
	for action: String in actions:
		var k: String = _key(action)
		if not k.is_empty():
			keys.append(k)
	return "  ".join(keys)
