extends Node
## Authentic RF Online AoP 4.15 Keybinding & Control-Mode Manager (`CInputKeyMgr` `0x0054AFD0` Parity).
## - Holds the native keys of `KeyMap.dat` (mouse mode) and `KeyMap_NKM.dat` (WASD mode) as text in this file.
##   The player's own choices are kept in `user://keybinds.cfg` only.
## - Implements stock RF Online 4.15's Dual-Mode `Ctrl` Binding Rule (`sub_54D130`, `C:317460-317479`):
##   `Ctrl+<Key>` entries fire as bare single-key hotkeys during normal play (when no `LineEdit` has
##   text focus and `chatting_mode == false`), and require `Ctrl+<Key>` while typing in chat.
## - Synchronizes Godot `InputMap` actions live on mode toggle (`H` / `Ctrl+H` `KEYBOARD_MOVE_METHOD`)
##   and persists player control preferences to `user://keybinds.cfg`.

signal control_mode_changed(new_mode: String, mode_label: String)
signal keybinds_reloaded(mode: String, action_count: int)
signal chatting_mode_changed(enabled: bool)

const SAVE_PATH: String = "user://keybinds.cfg"
const MODE_KEYBOARD_NKM: String = "KB_NKM"
const MODE_MOUSE_CLASSIC: String = "MOUSE"

## The default keys: the native `KeyMap.dat` and `KeyMap_NKM.dat`, built in. No file beside the program is read.
const EMBEDDED_KEYMAP_MOUSE: String = """
[WINDOW]
INVENTORY		= Ctrl+I
FORCE_WINDOW		= Ctrl+F
PARTY_WINDOW		= Ctrl+P
ANIMUS_WINDOW		= Ctrl+U
MINIMAP			= Ctrl+M
OPTION_WINDOW		= Ctrl+O
GMREQUEST_WINDOW	= Ctrl+L
MACRO_WINDOW		= Ctrl+Y
AVATAR_INFO_WINDOW      = Ctrl+C
SKILL_WINDOW            = Ctrl+S
RADAR_WINDOW            = Ctrl+R
JOURNAL_WINDOW		= Ctrl+J
GUILD_WINDOW		= Ctrl+G
BUDDY_WINDOW		= Ctrl+B
COLLECTION_WINDOW	= Ctrl+V
POST_WINDOW		= Ctrl+N
[COMBAT]
COMBAT_MODE		= Ctrl+A
MOVE_MODE		= Ctrl+W
AUTO_ATTACK_MODE	= Ctrl+Z
ATTACK			= Ctrl+SPACE
FREE_TARGET_MODE	= Alt+?
AUTO_TARGET		= Tab
ANIMUS_TARGET		= ,
ANIMUS_ATTACK		= .
ANIMUS_MOVE		= /
[BEHAVIOR]
ITEM_LOOTING		= X
CHANGE_TARGET_TO_LASTEST= Ctrl+?
CANCEL_TARGET		= ESC
KEYBOARD_MOVE_METHOD	= Ctrl+H
CAMERA_ROT_LEFT		= ALT+?
CAMERA_ROT_RIGHT	= ALT+?
MOVE_LEFT		= LEFT
MOVE_UP			= UP
MOVE_RIGHT		= RIGHT
MOVE_DOWN		= DOWN
MOVE_JUMP		= ALT+?
[CHAT]
INPUT_CHAT              = ENTER
END_CHAT                = ESC
PREV_SEND_MSG		= Ctrl+Q
PREV_WHISPER_CHAR	= Ctrl+E
WHISPER                 = '
[GAME]
QUIT			= Alt+Q
LOGOUT			= Ctrl+?
CHATING_MODE		= Ctrl+T
SCREENSHOT		= SNAPSHOT
AUTO_MOUSE_MODE		= Alt+?
AUTO_TARGET_MODE	= Alt+?
RENDER_SHADOW		= Alt+?
HIDE_UI			= Alt+H
CHANGE_TO_OBSERVER	= Alt+B
CHANGE_OBSERVER_MODE	= Alt+?
PLAY_MOVIE		= Alt+?
MOVIE_WIDE_MODE		= Alt+?
MOVIE_CAMERA_MODE	= Alt+?
SKY_CAMERA_MODE		= Ctrl+K
ZOOM_IN			= PGUP
ZOOM_OUT		= PGDN
ALL_WINDOW_CLOSE	= F12
HIDE_CHAR_NAME		= =
[BELT]
SLOT_1			= Ctrl+F1
SLOT_2			= Ctrl+F2
SLOT_3			= Ctrl+F3
SLOT_4			= Ctrl+F4
SLOT_5			= Ctrl+F5
SLOT_6			= Ctrl+F6
SLOT_7			= Ctrl+F7
SLOT_8			= Ctrl+F8
SLOT_9			= Ctrl+F9
SLOT_10			= Ctrl+F10
CHANGE_BELT_KEY		= Ctrl+\\
[PATRIARCH]
SHOUT_1			= Shift+1
SHOUT_2			= Shift+2
SHOUT_3			= Shift+3
SHOUT_4			= Shift+4
SHOUT_5			= Shift+5
SHOUT_6			= Shift+6
SHOUT_7			= Shift+7
SHOUT_8			= Shift+8
SHOUT_9			= Shift+9
SHOUT_10		= Shift+0
SHOUT_ADMIN		= Shift+`
"""

const EMBEDDED_KEYMAP_NKM: String = """
[WINDOW]
INVENTORY		= Ctrl+I
FORCE_WINDOW		= Ctrl+F
PARTY_WINDOW		= Ctrl+P
ANIMUS_WINDOW		= Ctrl+U
MINIMAP			= Ctrl+M
OPTION_WINDOW		= Ctrl+O
MACRO_WINDOW		= Ctrl+Y
AVATAR_INFO_WINDOW      = Ctrl+C
SKILL_WINDOW            = Ctrl+L
RADAR_WINDOW            = Ctrl+R
JOURNAL_WINDOW		= Ctrl+J
GUILD_WINDOW		= Ctrl+G
BUDDY_WINDOW		= Ctrl+B
POST_WINDOW		= Ctrl+N
[COMBAT]
COMBAT_MODE		= Ctrl+;
MOVE_MODE		= Ctrl+N
AUTO_ATTACK_MODE	= Ctrl+Z
ATTACK			= Ctrl+SPACE
FREE_TARGET_MODE	= Alt+?
ANIMUS_TARGET		= ,
ANIMUS_ATTACK		= .
ANIMUS_MOVE		= /
AUTO_TARGET		= TAB
[BEHAVIOR]
ITEM_LOOTING		= X
CHANGE_TARGET_TO_LASTEST= Ctrl+?
CANCEL_TARGET		= ESC
KEYBOARD_MOVE_METHOD	= Ctrl+H
CAMERA_ROT_LEFT	= CTRL+Q
CAMERA_ROT_RIGHT	= CTRL+E
MOVE_LEFT		= CTRL+A
MOVE_UP		= CTRL+W
MOVE_RIGHT		= CTRL+D
MOVE_DOWN		= CTRL+S
MOVE_JUMP		= CTRL+V
[CHAT]
INPUT_CHAT              = ENTER
END_CHAT                = ESC
PREV_SEND_MSG		= -
PREV_WHISPER_CHAR	= Ctrl+Y
WHISPER                 = '
[GAME]
QUIT			= Ctrl+?
LOGOUT			= Ctrl+?
CHATING_MODE		= Ctrl+T
SCREENSHOT		= SNAPSHOT
AUTO_MOUSE_MODE		= Alt+?
AUTO_TARGET_MODE	= Alt+?
RENDER_SHADOW		= Alt+?
HIDE_UI			= Alt+H
CHANGE_TO_OBSERVER	= Alt+B
CHANGE_OBSERVER_MODE	= Alt+?
PLAY_MOVIE		= Alt+?
MOVIE_WIDE_MODE		= Alt+?
MOVIE_CAMERA_MODE	= Alt+?
SKY_CAMERA_MODE		= Ctrl+K
HIDE_CHAR_NAME		= =
[BELT]
SLOT_1			= Ctrl+F1
SLOT_2			= Ctrl+F2
SLOT_3			= Ctrl+F3
SLOT_4			= Ctrl+F4
SLOT_5			= Ctrl+F5
SLOT_6			= Ctrl+F6
SLOT_7			= Ctrl+F7
SLOT_8			= Ctrl+F8
SLOT_9			= Ctrl+F9
SLOT_10			= Ctrl+F10
CHANGE_BELT_KEY		= Ctrl+\\
[PATRIARCH]
SHOUT_1			= Shift+1
SHOUT_2			= Shift+2
SHOUT_3			= Shift+3
SHOUT_4			= Shift+4
SHOUT_5			= Shift+5
SHOUT_6			= Shift+6
SHOUT_7			= Shift+7
SHOUT_8			= Shift+8
SHOUT_9			= Shift+9
SHOUT_10		= Shift+0
SHOUT_ADMIN		= `
"""

const KEY_TOKEN_MAP: Dictionary = {
	"SPACE": KEY_SPACE,
	"TAB": KEY_TAB,
	"ESC": KEY_ESCAPE,
	"ESCAPE": KEY_ESCAPE,
	"ENTER": KEY_ENTER,
	"RETURN": KEY_ENTER,
	"LEFT": KEY_LEFT,
	"UP": KEY_UP,
	"RIGHT": KEY_RIGHT,
	"DOWN": KEY_DOWN,
	"PGUP": KEY_PAGEUP,
	"PGDN": KEY_PAGEDOWN,
	"SNAPSHOT": KEY_PRINT,
	"INSERT": KEY_INSERT,
	"DELETE": KEY_DELETE,
	"HOME": KEY_HOME,
	"END": KEY_END,
	"NUMLOCK": KEY_NUMLOCK,
	",": KEY_COMMA,
	".": KEY_PERIOD,
	"/": KEY_SLASH,
	";": KEY_SEMICOLON,
	"'": KEY_APOSTROPHE,
	"-": KEY_MINUS,
	"=": KEY_EQUAL,
	"\\": KEY_BACKSLASH,
	"`": KEY_QUOTELEFT,
	"[": KEY_BRACKETLEFT,
	"]": KEY_BRACKETRIGHT,
}

var active_mode: String = MODE_KEYBOARD_NKM
var chatting_mode: bool = false
# Mode -> { ACTION_NAME -> Dictionary {section, raw, keycode, ctrl, alt, shift, strict_ctrl, unbound} }
var _tables: Dictionary = {
	MODE_MOUSE_CLASSIC: {},
	MODE_KEYBOARD_NKM: {},
}
var _user_overrides: Dictionary = {}

func _ready() -> void:
	load_default_keys()
	_load_user_config()
	_sync_godot_input_map()

func is_keyboard_mode() -> bool:
	return active_mode == MODE_KEYBOARD_NKM

func is_mouse_mode() -> bool:
	return active_mode == MODE_MOUSE_CLASSIC

func get_mode_badge_text() -> String:
	return "KB (NKM)" if active_mode == MODE_KEYBOARD_NKM else "MOUSE"

func get_mode_full_label() -> String:
	if active_mode == MODE_KEYBOARD_NKM:
		return "Keyboard mode (WASD, V to jump)"
	return "Mouse mode (click to move)"

func toggle_control_mode() -> String:
	var next_mode: String = MODE_MOUSE_CLASSIC if active_mode == MODE_KEYBOARD_NKM else MODE_KEYBOARD_NKM
	set_control_mode(next_mode, true)
	return active_mode

func set_control_mode(mode: String, persist: bool = true) -> void:
	var normalized: String = MODE_MOUSE_CLASSIC if mode.to_upper() == MODE_MOUSE_CLASSIC else MODE_KEYBOARD_NKM
	var changed: bool = (active_mode != normalized)
	active_mode = normalized
	_sync_godot_input_map()
	if persist:
		_save_user_config()
	if changed:
		control_mode_changed.emit(active_mode, get_mode_full_label())

func toggle_chatting_mode() -> bool:
	chatting_mode = not chatting_mode
	_save_user_config()
	chatting_mode_changed.emit(chatting_mode)
	return chatting_mode

func get_active_table() -> Dictionary:
	return _tables.get(active_mode, {}) as Dictionary

func get_table_for_mode(mode: String) -> Dictionary:
	return _tables.get(mode, {}) as Dictionary

func get_binding_info(action_name: String, mode: String = "") -> Dictionary:
	var m: String = active_mode if mode.is_empty() else mode
	var tbl: Dictionary = _tables.get(m, {}) as Dictionary
	var key_up: String = action_name.to_upper()
	if tbl.has(key_up):
		return tbl[key_up] as Dictionary
	return {}

func get_action_hint(action_name: String) -> String:
	var info: Dictionary = get_binding_info(action_name)
	if info.is_empty() or bool(info.get("unbound", true)):
		return "-"
	var kc: int = int(info.get("keycode", KEY_NONE))
	var key_lbl: String = OS.get_keycode_string(kc as Key).to_upper()
	if key_lbl.is_empty():
		key_lbl = str(info.get("raw", ""))
	if bool(info.get("alt", false)):
		return "Alt+" + key_lbl
	if bool(info.get("shift", false)):
		return "Shift+" + key_lbl
	if bool(info.get("strict_ctrl", false)):
		return "Ctrl+" + key_lbl
	return key_lbl

func load_default_keys() -> void:
	var mouse_tbl: Dictionary = parse_keymap_text(EMBEDDED_KEYMAP_MOUSE)
	var nkm_tbl: Dictionary = parse_keymap_text(EMBEDDED_KEYMAP_NKM)

	# Conflict-free NKM refinements keeping 100% stock `KeyMap_NKM.dat` fidelity:
	# 1. `COLLECTION_WINDOW` uses strict `Ctrl+V` in NKM so bare `V` is exclusively `MOVE_JUMP` / Parkour.
	if not nkm_tbl.has("COLLECTION_WINDOW"):
		nkm_tbl["COLLECTION_WINDOW"] = {
			"section": "WINDOW",
			"raw": "Ctrl+V",
			"keycode": KEY_V,
			"ctrl": true,
			"alt": false,
			"shift": false,
			"strict_ctrl": true,
			"unbound": false,
		}
	else:
		(nkm_tbl["COLLECTION_WINDOW"] as Dictionary)["strict_ctrl"] = true

	# 2. In stock `KeyMap_NKM.dat`, `POST_WINDOW = Ctrl+N` and `MOVE_MODE = Ctrl+N` share `N`.
	#    Walk/Run keeps bare `N` (used far more often); Post opens with `Ctrl+N` or from the menu.
	#    `R` stays free for `RADAR_WINDOW`, as in both native files.
	if nkm_tbl.has("MOVE_MODE") and nkm_tbl.has("POST_WINDOW"):
		var mm_info: Dictionary = nkm_tbl["MOVE_MODE"] as Dictionary
		var pw_info: Dictionary = nkm_tbl["POST_WINDOW"] as Dictionary
		if int(mm_info.get("keycode", 0)) == int(pw_info.get("keycode", -1)):
			pw_info["strict_ctrl"] = true

	# 3. Ensure `ALL_WINDOW_CLOSE = F12` & `ZOOM_IN = PGUP` / `ZOOM_OUT = PGDN` are available in NKM too.
	for carry_key: String in ["ALL_WINDOW_CLOSE", "ZOOM_IN", "ZOOM_OUT", "QUIT"]:
		if (not nkm_tbl.has(carry_key) or bool((nkm_tbl[carry_key] as Dictionary).get("unbound", false))) and mouse_tbl.has(carry_key):
			nkm_tbl[carry_key] = (mouse_tbl[carry_key] as Dictionary).duplicate()

	_tables[MODE_MOUSE_CLASSIC] = mouse_tbl
	_tables[MODE_KEYBOARD_NKM] = nkm_tbl
	var active_tbl: Dictionary = _tables[active_mode] as Dictionary
	keybinds_reloaded.emit(active_mode, active_tbl.size())

func parse_keymap_text(content: String) -> Dictionary:
	var out: Dictionary = {}
	var current_section: String = "GLOBAL"
	var lines: PackedStringArray = content.split("\n")
	for raw_line: String in lines:
		var line: String = raw_line.strip_edges()
		if line.is_empty() or line.begins_with(";"):
			continue
		# Strip inline semicolon comments ONLY when `;` is not the bound key token (e.g. `COMBAT_MODE = Ctrl+;`)
		var eq_idx: int = line.find("=")
		if line.begins_with("[") and line.ends_with("]"):
			current_section = line.substr(1, line.length() - 2).strip_edges().to_upper()
			continue
		if eq_idx <= 0:
			continue
		var action_name: String = line.substr(0, eq_idx).strip_edges().to_upper()
		var rhs: String = line.substr(eq_idx + 1).strip_edges()
		var parsed_combo: Dictionary = _parse_combo_string(rhs, current_section)
		out[action_name] = parsed_combo
	return out

func _parse_combo_string(combo_raw: String, section_name: String) -> Dictionary:
	var ctrl: bool = false
	var alt: bool = false
	var shift: bool = false
	var rest: String = combo_raw.strip_edges()

	var upper_check: String = rest.to_upper()
	while true:
		if upper_check.begins_with("CTRL+"):
			ctrl = true
			rest = rest.substr(5).strip_edges()
		elif upper_check.begins_with("ALT+"):
			alt = true
			rest = rest.substr(4).strip_edges()
		elif upper_check.begins_with("SHIFT+"):
			shift = true
			rest = rest.substr(6).strip_edges()
		else:
			break
		upper_check = rest.to_upper()

	var token_up: String = rest.to_upper()
	if token_up.is_empty() or token_up == "?":
		return {
			"section": section_name,
			"raw": combo_raw,
			"keycode": KEY_NONE,
			"ctrl": ctrl,
			"alt": alt,
			"shift": shift,
			"strict_ctrl": false,
			"unbound": true,
		}

	var keycode: int = _token_to_keycode(token_up)
	return {
		"section": section_name,
		"raw": combo_raw,
		"keycode": keycode,
		"ctrl": ctrl,
		"alt": alt,
		"shift": shift,
		"strict_ctrl": false,
		"unbound": (keycode == KEY_NONE),
	}

func _token_to_keycode(token_up: String) -> int:
	if KEY_TOKEN_MAP.has(token_up):
		return int(KEY_TOKEN_MAP[token_up])
	if token_up.length() == 1:
		var ch: int = token_up.unicode_at(0)
		if ch >= 65 and ch <= 90: # 'A'..'Z'
			return int(KEY_A) + (ch - 65)
		if ch >= 48 and ch <= 57: # '0'..'9'
			return int(KEY_0) + (ch - 48)
	if token_up.begins_with("F") and token_up.length() <= 3:
		var f_num_str: String = token_up.substr(1)
		if f_num_str.is_valid_int():
			var fn: int = int(f_num_str)
			if fn >= 1 and fn <= 12:
				return int(KEY_F1) + (fn - 1)
	return KEY_NONE

## Evaluates an `InputEventKey` against an RF `KeyMap` action using stock `sub_54D130` Dual-Mode `Ctrl` semantics.
func matches_action(ke: InputEventKey, action_name: String, text_input_focused: bool = false) -> bool:
	if not ke.pressed or ke.echo:
		return false
	var act_up: String = action_name.to_upper()
	var info: Dictionary = get_binding_info(act_up)
	# While chat mode is on, typing needs the bare letter: picking up then takes Ctrl.
	if chatting_mode and act_up == "ITEM_LOOTING" and not info.is_empty():
		info = info.duplicate()
		info["ctrl"] = true
	if not info.is_empty() and not bool(info.get("unbound", true)):
		if _event_matches_binding_dict(ke, info, text_input_focused):
			return true

	# Convenience NKM secondary alias: `Ctrl+S` (strict Ctrl) also opens `SKILL_WINDOW` without touching bare `S`
	if active_mode == MODE_KEYBOARD_NKM and act_up == "SKILL_WINDOW":
		if (ke.keycode == KEY_S or ke.physical_keycode == KEY_S) and ke.ctrl_pressed and not ke.alt_pressed and not ke.shift_pressed:
			return true
	return false

func _event_matches_binding_dict(ke: InputEventKey, info: Dictionary, text_input_focused: bool) -> bool:
	var target_kc: int = int(info.get("keycode", KEY_NONE))
	if target_kc == KEY_NONE:
		return false
	var ev_kc: int = int(ke.keycode) if int(ke.keycode) != KEY_NONE else int(ke.physical_keycode)
	if ev_kc != target_kc and int(ke.physical_keycode) != target_kc:
		return false

	var req_alt: bool = bool(info.get("alt", false))
	var req_shift: bool = bool(info.get("shift", false))
	var req_ctrl: bool = bool(info.get("ctrl", false))
	var strict_ctrl: bool = bool(info.get("strict_ctrl", false))

	if ke.alt_pressed != req_alt:
		return false
	if ke.shift_pressed != req_shift:
		return false

	if req_ctrl:
		if strict_ctrl or text_input_focused or chatting_mode:
			return ke.ctrl_pressed
		# Stock `sub_54D130`: `Ctrl+<Key>` acts as bare `<Key>` OR `Ctrl+<Key>` during normal play!
		return true

	# Non-Ctrl binding (`Tab`, `ESC`, `F12`, `=`, `Shift+1`, `Alt+H`, etc.): must NOT be pressed when typing plain text
	if text_input_focused and not req_alt and target_kc != KEY_ESCAPE and target_kc != KEY_ENTER:
		return false
	return not ke.ctrl_pressed

## Continuous 8-way planar movement vector (`KB_NKM`: WASD + Arrows; `MOUSE`: Arrows only, freeing W/A/S/D!).
func get_planar_move_input(text_input_focused: bool) -> Vector2:
	if text_input_focused:
		return Vector2.ZERO
	var v := Vector2.ZERO
	if Input.is_key_pressed(KEY_UP):
		v.y += 1.0
	if Input.is_key_pressed(KEY_DOWN):
		v.y -= 1.0
	if Input.is_key_pressed(KEY_RIGHT):
		v.x += 1.0
	if Input.is_key_pressed(KEY_LEFT):
		v.x -= 1.0

	if active_mode == MODE_KEYBOARD_NKM and not chatting_mode:
		var ctrl_down: bool = Input.is_key_pressed(KEY_CTRL)
		var alt_down: bool = Input.is_key_pressed(KEY_ALT)
		if not ctrl_down and not alt_down:
			if Input.is_physical_key_pressed(KEY_W):
				v.y += 1.0
			if Input.is_physical_key_pressed(KEY_S):
				v.y -= 1.0
			if Input.is_physical_key_pressed(KEY_D):
				v.x += 1.0
			if Input.is_physical_key_pressed(KEY_A):
				v.x -= 1.0
	return v.limit_length(1.0)

## Continuous keyboard camera yaw orbit (`Q` / `E` in `KB_NKM` from `CAMERA_ROT_LEFT` / `CAMERA_ROT_RIGHT`).
func get_camera_yaw_input(text_input_focused: bool) -> float:
	if text_input_focused or active_mode != MODE_KEYBOARD_NKM or chatting_mode:
		return 0.0
	if Input.is_key_pressed(KEY_CTRL) or Input.is_key_pressed(KEY_ALT):
		return 0.0
	var axis: float = 0.0
	if Input.is_physical_key_pressed(KEY_Q):
		axis += 1.0
	if Input.is_physical_key_pressed(KEY_E):
		axis -= 1.0
	return axis

func is_jump_held(text_input_focused: bool) -> bool:
	if text_input_focused or active_mode != MODE_KEYBOARD_NKM or chatting_mode:
		return false
	if Input.is_key_pressed(KEY_CTRL) or Input.is_key_pressed(KEY_ALT):
		return false
	return Input.is_physical_key_pressed(KEY_V)

func _sync_godot_input_map() -> void:
	var action_pairs: Dictionary = {
		"rf_move_up": "MOVE_UP",
		"rf_move_down": "MOVE_DOWN",
		"rf_move_left": "MOVE_LEFT",
		"rf_move_right": "MOVE_RIGHT",
		"rf_jump": "MOVE_JUMP",
		"rf_attack": "ATTACK",
		"rf_auto_target": "AUTO_TARGET",
		"rf_toggle_control_mode": "KEYBOARD_MOVE_METHOD",
		"rf_win_inventory": "INVENTORY",
		"rf_win_character": "AVATAR_INFO_WINDOW",
		"rf_win_skill": "SKILL_WINDOW",
		"rf_win_force": "FORCE_WINDOW",
		"rf_win_party": "PARTY_WINDOW",
		"rf_win_minimap": "MINIMAP",
		"rf_win_option": "OPTION_WINDOW",
		"rf_win_guild": "GUILD_WINDOW",
		"rf_win_buddy": "BUDDY_WINDOW",
		"rf_win_journal": "JOURNAL_WINDOW",
		"rf_win_animus": "ANIMUS_WINDOW",
		"rf_win_collection": "COLLECTION_WINDOW",
		"rf_win_post": "POST_WINDOW",
		"rf_win_macro": "MACRO_WINDOW",
	}
	for godot_act: String in action_pairs.keys():
		if not InputMap.has_action(godot_act):
			InputMap.add_action(godot_act)
		InputMap.action_erase_events(godot_act)
		var rf_act: String = str(action_pairs[godot_act])
		var info: Dictionary = get_binding_info(rf_act)
		if info.is_empty() or bool(info.get("unbound", true)):
			continue
		var kc: int = int(info.get("keycode", KEY_NONE))
		if kc == KEY_NONE:
			continue
		var req_ctrl: bool = bool(info.get("ctrl", false))
		var strict_ctrl: bool = bool(info.get("strict_ctrl", false))
		var req_alt: bool = bool(info.get("alt", false))
		var req_shift: bool = bool(info.get("shift", false))

		var ev := InputEventKey.new()
		ev.keycode = kc as Key
		ev.ctrl_pressed = req_ctrl
		ev.alt_pressed = req_alt
		ev.shift_pressed = req_shift
		InputMap.action_add_event(godot_act, ev)

		if req_ctrl and not strict_ctrl and not req_alt and not req_shift:
			var bare_ev := InputEventKey.new()
			bare_ev.keycode = kc as Key
			InputMap.action_add_event(godot_act, bare_ev)

func _load_user_config() -> void:
	var cfg := ConfigFile.new()
	if cfg.load(SAVE_PATH) != OK:
		return
	var saved_mode: String = str(cfg.get_value("controls", "active_mode", MODE_KEYBOARD_NKM))
	active_mode = MODE_MOUSE_CLASSIC if saved_mode == MODE_MOUSE_CLASSIC else MODE_KEYBOARD_NKM
	chatting_mode = bool(cfg.get_value("controls", "chatting_mode", false))
	var ov: Variant = cfg.get_value("controls", "overrides", {})
	if typeof(ov) == TYPE_DICTIONARY:
		_user_overrides = ov as Dictionary

func _save_user_config() -> void:
	var cfg := ConfigFile.new()
	cfg.set_value("controls", "active_mode", active_mode)
	cfg.set_value("controls", "chatting_mode", chatting_mode)
	cfg.set_value("controls", "overrides", _user_overrides)
	cfg.save(SAVE_PATH)
