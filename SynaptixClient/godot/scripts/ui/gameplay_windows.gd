extends CanvasLayer
## Coordinator for the HUD blocks around the player and for all windows (`scripts/ui/windows/`).
## - `ESC` closes the window opened last, `F12` (`ALL_WINDOW_CLOSE`) closes all.
## - Windows are dragged by the 42 px header and never leave the screen.
## - Looks come from one shared theme (`scripts/ui/kit/rf_kit.gd`), so F10 needs no code here.

const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")
const RadarFrame: GDScript = preload("res://scripts/ui/windows/radar_frame.gd")
const MapView: GDScript = preload("res://scripts/ui/windows/map_window.gd")
const LinkStore: GDScript = preload("res://scripts/ui/link_store.gd")
const LinkBoard: GDScript = preload("res://scripts/ui/windows/link_board_window.gd")
const AnimusFrame: GDScript = preload("res://scripts/ui/windows/animus_frame.gd")
const CharacterWindow: GDScript = preload("res://scripts/ui/windows/character_window.gd")
const Tip: GDScript = preload("res://scripts/ui/rf_tip.gd")
const Register: GDScript = preload("res://scripts/ui/window_register.gd")
const TOAST_SEC: float = 2.85

var combat_director_path: NodePath = NodePath("../CombatDirector")

var _root: Control = null
## Windows built from their line in the register, by id.
var _extra: Dictionary = {}

var _target_win: TargetFrameWindow = TargetFrameWindow.new()
var _party_win: PartyFrameWindow = PartyFrameWindow.new()
var _chat_win: ChatConsoleWindow = ChatConsoleWindow.new()
var _quickbar_win: QuickbarWindow = QuickbarWindow.new()
var _radar_win: RefCounted = RadarFrame.new()
var _map_win: RefCounted = MapView.new()
var _animus_frame: RefCounted = AnimusFrame.new()
var _links: Node = LinkStore.new()
var _board_win: RefCounted = LinkBoard.new()
var _character_win: RefCounted = CharacterWindow.new()
var _arsenal_win: ArsenalWindow = ArsenalWindow.new()
var _sf_win: SkillForceWindow = SkillForceWindow.new()
var _macro_win: MacroWindow = MacroWindow.new()
var _journal_win: JournalWindow = JournalWindow.new()
var _guild_win: GuildRosterWindow = GuildRosterWindow.new()
var _animus_win: AnimusWindow = AnimusWindow.new()
var _collection_win: CollectionWindow = CollectionWindow.new()
var _post_win: PostWindow = PostWindow.new()
var _gm_win: GmRequestWindow = GmRequestWindow.new()
var _corpus_win: CorpusBrowserPanel = CorpusBrowserPanel.new()

# Windows, last opened at the end, and the window being dragged
var _modal_stack: Array[PanelContainer] = []
var _draggable_modals: Array[PanelContainer] = []

var _toast_panel: PanelContainer = null
var _toast_title_lbl: Label = null
var _toast_sub_lbl: Label = null
var _toast_timer: float = 0.0
var _slow_wait: float = 0.0
var last_dispatched_window_action: String = ""
var toast_trigger_count: int = 0
## Whispers that came in while the chat was hidden. The number shows on the Chat button.
var _missed_whispers: int = 0

func _ready() -> void:
	layer = 9
	_build_windows_tree()
	_build_registered()
	_target_win.refresh_buffs()
	_party_win.refresh_list(ClientSession.party_members)

	KeybindManager.control_mode_changed.connect(func(_mode: String, full_lbl: String) -> void:
		show_hotkey_toast("Control scheme changed", full_lbl, false)
		_refresh_window_keys()
	)
	ClientSession.hud_visibility_changed.connect(func(vis: bool) -> void: _root.visible = vis)
	ClientSession.target_changed.connect(func(t: Dictionary) -> void: _target_win.refresh_target(t))
	ClientSession.buff_updated.connect(func(_b: Dictionary) -> void: _target_win.refresh_buffs())
	ClientSession.chat_received.connect(func(ch: String, snd: String, txt: String, is_sys: bool) -> void:
		_chat_win.append_message(ch, snd, txt, is_sys)
		if ch == "WHISPER" and not _chat_win.panel.visible:
			_missed_whispers += 1
	)
	ClientSession.party_updated.connect(func(m: Array) -> void:
		_party_win.refresh_list(m)
		_guild_win.refresh_ui()
	)
	ClientSession.talic_resonance_changed.connect(func(_lv: int, _nm: String, _c: Color) -> void: _character_win.call("refresh_ui"))
	ClientSession.weapon_changed.connect(func(_id: String, _nm: String, _g: String) -> void:
		_character_win.call("refresh_ui")
		_sf_win.refresh_content()
		_refresh_quickbar()
	)
	ClientSession.armor_slot_changed.connect(func(_sl: String, tr: String) -> void:
		_character_win.call("refresh_ui")
		_journal_win.record_armor_equipped(tr)
	)
	ClientSession.map_switch_requested.connect(func(mname: String) -> void: _journal_win.record_map_travel(mname))
	ClientSession.map_portal_moved.connect(func(res: Dictionary) -> void:
		_journal_win.record_map_travel(str(res.get("map_name", ClientSession.active_map_name)))
	)
	ClientSession.pt_masteries_changed.connect(func(_pm: Dictionary) -> void:
		_character_win.call("refresh_ui")
		_sf_win.refresh_content()
		_refresh_quickbar()
	)
	ClientSession.skill_force_catalog_loaded.connect(func(_sc: int, _fc: int) -> void:
		_sf_win.refresh_content()
		_refresh_quickbar()
	)
	ClientSession.vitals_changed.connect(func(_a: int, _b: int, _c: int, _d: int, _e: int, _f: int, _g: int, _h: int) -> void: _character_win.call("refresh_vitals"))
	ClientSession.collection_bonuses_changed.connect(func(_bon: Dictionary) -> void: _character_win.call("refresh_ui"))
	ClientSession.currency_changed.connect(func(_d: int, _g: int) -> void:
		_post_win.refresh_ui()
		_arsenal_win.refresh_money()
	)
	ClientSession.identity_changed.connect(func(_n: String, _lv: int, _f: String, _pr: String) -> void:
		_character_win.call("refresh_ui")
		_guild_win.refresh_ui()
		_gm_win.refresh_ui()
	)

	var director: Node = get_node_or_null(combat_director_path)
	if director != null:
		if director.has_signal("cooldowns_updated"):
			director.connect("cooldowns_updated", func(cds: Dictionary) -> void: _links.call("update_cooldowns", cds))
		if director.has_signal("hotbar_defs_changed"):
			director.connect("hotbar_defs_changed", func(_defs: Array) -> void: _refresh_quickbar())
		if director.has_signal("actors_snapshot_updated"):
			director.connect("actors_snapshot_updated", func(snap: Array) -> void: _on_actors(director, snap))
		if director.has_signal("monster_defeated"):
			director.connect("monster_defeated", func(mname: String, _ser: int) -> void:
				_journal_win.record_monster_defeated(mname)
				_collection_win.record_monster_defeated(mname)
			)

	get_viewport().size_changed.connect(_on_viewport_resized)
	_on_viewport_resized.call_deferred()
	ClientSession.push_system_chat("Welcome to Reforged Faith Online. Settings [%s], all windows are in the menu at the bottom right." % Kit.hint("OPTION_WINDOW", "O"))

func _director_call(method: String, args: Array = []) -> Variant:
	var director: Node = get_node_or_null(combat_director_path)
	return director.callv(method, args) if director != null and director.has_method(method) else null

func _refresh_quickbar() -> void:
	_links.call("refresh")
	_macro_win.refresh_ui()

func _refresh_window_keys() -> void:
	_character_win.call("set_key", Kit.hint("AVATAR_INFO_WINDOW", "C"))
	_arsenal_win.set_key(Kit.hint("INVENTORY", "I"))
	_animus_win.set_key(Kit.hint("ANIMUS_WINDOW", "U"))
	_collection_win.set_key(Kit.hint("COLLECTION_WINDOW", "V"))
	_post_win.set_key(Kit.hint("POST_WINDOW", "N"))
	_gm_win.set_key(Kit.hint("GMREQUEST_WINDOW"))
	_macro_win.set_key(Kit.hint("MACRO_WINDOW", "Y"))
	_journal_win.set_key(Kit.hint("JOURNAL_WINDOW", "J"))
	_sf_win.refresh_content()
	_guild_win.refresh_ui()

# --- Window stack and dragging -----------------------------------------------

func _register_draggable_modal(modal: PanelContainer) -> void:
	if modal == null or _draggable_modals.has(modal):
		return
	_draggable_modals.append(modal)
	Kit.draggable(modal)
	modal.gui_input.connect(func(ev: InputEvent) -> void:
		var mb: InputEventMouseButton = ev as InputEventMouseButton
		if mb != null and mb.pressed and mb.button_index == MOUSE_BUTTON_LEFT:
			_push_modal(modal)
	)
	modal.visibility_changed.connect(func() -> void:
		if modal.visible:
			_push_modal(modal)
		else:
			_modal_stack.erase(modal)
	)

func _push_modal(modal: PanelContainer) -> void:
	_modal_stack.erase(modal)
	_modal_stack.append(modal)
	modal.move_to_front()

func _pop_top_visible_modal() -> bool:
	for i: int in range(_modal_stack.size() - 1, -1, -1):
		var top: PanelContainer = _modal_stack[i]
		if top.visible and not _is_pinned(top):
			top.visible = false # `visibility_changed` takes it off the stack.
			return true
	return false

func _is_pinned(modal: Control) -> bool:
	return modal == _board_win.get("panel") and bool(_links.get("pinned"))

func _on_viewport_resized() -> void:
	Kit.fill(_root)
	for modal: PanelContainer in _draggable_modals:
		Kit.place(modal, _root.size)
	_fit_hud()
	get_tree().call_group(&"hud_shell", &"set_radar_room", _radar_win.call("get_width"))

## On a narrow screen (4:3) the bottom row is too short, so the chat goes above the quickbar and the animus above the menu.
func _fit_hud() -> void:
	var narrow: bool = _root.size.x < 1700.0
	var animus: Control = _animus_frame.get("panel") as Control
	var bar_height: float = (_quickbar_win.panel.get_parent() as Control).size.y
	_board_win.call("set_room_below", bar_height + 60.0)
	Kit.place(_board_win.get("panel") as Control, _root.size)
	_chat_win.panel.offset_bottom = -30.0 - (bar_height + Kit.GUTTER * 2.0 if narrow else 0.0)
	animus.offset_bottom = -140.0 if narrow else -30.0
	animus.offset_right = -Kit.GUTTER - (0.0 if narrow else Kit.GUTTER + Kit.MENU_W)

# --- State other scripts ask for ----------------------------------------------

func is_skill_force_window_open() -> bool:
	return _sf_win.panel.visible or (_character_win.get("panel") as Control).visible

## "AVATAR" is the character window now. The name stays for the scripts that ask.
func get_active_skill_force_tab() -> String:
	return "AVATAR" if (_character_win.get("panel") as Control).visible and not _sf_win.panel.visible else _sf_win.active_tab

func is_macro_window_open() -> bool:
	return _macro_win.panel.visible

func is_journal_window_open() -> bool:
	return _journal_win.panel.visible

func is_guild_window_open() -> bool:
	return _guild_win.panel.visible

func get_guild_roster_tab() -> String:
	return _guild_win.active_tab

func is_animus_window_open() -> bool:
	return _animus_win.panel.visible

func is_collection_window_open() -> bool:
	return _collection_win.panel.visible

func is_post_window_open() -> bool:
	return _post_win.panel.visible

func is_gm_request_window_open() -> bool:
	return _gm_win.panel.visible

func is_corpus_browser_open() -> bool:
	return _corpus_win.panel.visible

func is_window_open(action: String) -> bool:
	match action:
		"CHAT":
			return _chat_win.panel.visible
		"RADAR_WINDOW":
			return (_radar_win.get("panel") as Control).get_parent_control().visible
		"SKILL_WINDOW":
			return _sf_win.panel.visible
		"FORCE_WINDOW":
			return _sf_win.panel.visible and _sf_win.active_tab == "FORCE"
	var win: Object = {
		"AVATAR_INFO_WINDOW": _character_win, "INVENTORY": _arsenal_win, "MACRO_WINDOW": _macro_win, "JOURNAL_WINDOW": _journal_win,
		"GUILD_WINDOW": _guild_win, "ANIMUS_WINDOW": _animus_win, "COLLECTION_WINDOW": _collection_win, "POST_WINDOW": _post_win,
		"GMREQUEST_WINDOW": _gm_win, "CORPUS_BROWSER": _corpus_win, "LINK_BOARD": _board_win,
	}.get(action, _extra.get(action)) as Object
	return win != null and (win.get("panel") as Control).visible

## Red number on the menu button.
func get_window_badge(action: String) -> int:
	if not Register.allowed(action):
		return 0
	match action:
		"POST_WINDOW":
			return _post_win.get_unread_count()
		"JOURNAL_WINDOW":
			return _journal_win.get_claimable_count()
		"CHAT":
			return _missed_whispers
	return 0

func _process(delta: float) -> void:
	_macro_win.tick(delta)
	_quickbar_win.tick()
	if _toast_timer > 0.0:
		_toast_timer = maxf(0.0, _toast_timer - delta)
		_toast_panel.visible = _toast_timer > 0.0
		_toast_panel.modulate.a = clampf(_toast_timer / 0.45, 0.0, 1.0)
	_radar_win.call("tick", delta, get_node_or_null("../AtmosphereDirector"))
	_map_win.call("tick", delta)
	_slow_wait -= delta
	if _slow_wait <= 0.0:
		_slow_wait = 0.25
		var state: Variant = _director_call("get_animus_state")
		if state is Dictionary:
			var slug: String = str(state.get("slug", "")) if bool(state.get("active", false)) else ""
			_animus_win.sync_runtime_state({"slug": slug, "stance": str(state.get("stance", "FOLLOW"))})
			_animus_frame.call("show_state", _animus_win.get_entry(slug), str(state.get("stance", "FOLLOW")))

func show_hotkey_toast(title_txt: String, sub_txt: String, log_to_chat: bool = true) -> void:
	toast_trigger_count += 1
	if _toast_panel != null:
		_toast_title_lbl.text = title_txt
		_toast_sub_lbl.text = sub_txt
		_toast_panel.modulate.a = 1.0
		_toast_panel.visible = true
		_toast_panel.reset_size()
		_toast_timer = TOAST_SEC
	if log_to_chat:
		ClientSession.push_system_chat("%s: %s" % [title_txt, sub_txt], "SYSTEM")

func _toggle(win: Object) -> void:
	var panel: Control = win.get("panel") as Control
	if not panel.visible and win.has_method("refresh_ui"):
		win.call("refresh_ui")
	panel.visible = not panel.visible

## Small, medium or large, from the settings.
func set_radar_size(id: String) -> void:
	Kit.set_pref("radar_size", id)
	_radar_win.call("set_size", id)
	get_tree().call_group(&"hud_shell", &"set_radar_room", _radar_win.call("get_width"))

func open_asset_browser() -> void:
	dispatch_keymap_window_action("CORPUS_BROWSER")

## The radar and the large map share one snapshot; each entry gets what the nameplate knows about the actor.
func _on_actors(director: Node, snap: Array) -> void:
	for entry: Dictionary in snap:
		var node: Node = director.call("get_actor_node", int(entry["serial"])) as Node
		var tag: Node = node.get_node_or_null("Nameplate3D") if node != null else null
		entry["actor"] = tag.get_meta("rf_actor", {}) if tag != null else {}
	(_radar_win.get("canvas") as Control).call("set_actors_snapshot", snap)
	_map_win.set("actors", snap)

func dispatch_keymap_window_action(action_name: String) -> bool:
	var act_up: String = action_name.to_upper()
	last_dispatched_window_action = act_up
	if not Register.allowed(act_up):
		return false
	if _extra.has(act_up):
		_toggle(_extra[act_up])
		return true
	match act_up:
		"INVENTORY":
			_toggle(_arsenal_win)
		"AVATAR_INFO_WINDOW":
			_toggle(_character_win)
		"SKILL_WINDOW", "FORCE_WINDOW":
			_sf_win.toggle_tab(act_up.trim_suffix("_WINDOW"))
			if _sf_win.panel.visible:
				_journal_win.record_skill_force_inspected()
				var board: PanelContainer = _board_win.get("panel")
				if board.visible:
					_push_modal(board) # Stays on top, so skills can be dragged onto it.
		"MACRO_WINDOW":
			_toggle(_macro_win)
		"JOURNAL_WINDOW":
			_toggle(_journal_win)
		"GUILD_WINDOW":
			_guild_win.toggle_tab("GUILD")
		"BUDDY_WINDOW":
			_guild_win.toggle_tab("BUDDY")
		"ANIMUS_WINDOW":
			_toggle(_animus_win)
		"COLLECTION_WINDOW":
			_toggle(_collection_win)
		"POST_WINDOW":
			_toggle(_post_win)
		"GMREQUEST_WINDOW":
			_toggle(_gm_win)
		"PARTY_WINDOW":
			_party_win.panel.visible = not _party_win.panel.visible
		"MINIMAP":
			_toggle(_map_win)
		"RADAR_WINDOW":
			var radar: Control = (_radar_win.get("panel") as Control).get_parent_control() # With the quest list.
			radar.visible = not radar.visible
		"CHAT":
			_chat_win.panel.visible = not _chat_win.panel.visible
		"OPTION_WINDOW":
			GraphicsSettings.request_toggle_panel()
		"CORPUS_BROWSER":
			if Register.allowed(act_up) and (load("res://scripts/ui/gm_gate.gd") as GDScript).call("is_gm"): # Checked twice on purpose.
				_corpus_win.toggle()
		"LINK_BOARD":
			_toggle(_board_win)
		"ALL_WINDOW_CLOSE":
			for modal: PanelContainer in _draggable_modals:
				modal.visible = _is_pinned(modal) and modal.visible
			show_hotkey_toast("All windows closed", "Press %s any time to clear the screen." % Kit.hint("ALL_WINDOW_CLOSE", "F12"), false)
		"ITEM_LOOTING":
			show_hotkey_toast("Loot", "Nothing on the ground within 10 m.", true)
		"CHATING_MODE":
			var cm_on: bool = KeybindManager.toggle_chatting_mode()
			show_hotkey_toast("Direct chat %s" % ("on" if cm_on else "off"), "While it is on, shortcuts need Ctrl (%s)." % Kit.hint("CHATING_MODE", "Ctrl+T"), true)
		_:
			return false
	return true

func _unhandled_input(event: InputEvent) -> void:
	var ke: InputEventKey = event as InputEventKey
	if ke == null or not ke.pressed or ke.echo:
		return
	var vp: Viewport = get_viewport()
	var focus_owner: Control = vp.gui_get_focus_owner()
	var typing: bool = (focus_owner is LineEdit) or (focus_owner is TextEdit)
	if typing and ke.keycode == KEY_ESCAPE:
		focus_owner.release_focus()
		vp.set_input_as_handled()
		return
	if not typing and (ke.keycode == KEY_ENTER or ke.keycode == KEY_KP_ENTER):
		_chat_win.panel.visible = true
		_chat_win.input_edit.grab_focus()
		vp.set_input_as_handled()
		return
	elif ke.keycode == KEY_H and ke.ctrl_pressed and ke.shift_pressed:
		dispatch_keymap_window_action("CHAT")
		vp.set_input_as_handled()
		return
	elif not typing and ke.keycode == KEY_ESCAPE:
		if _pop_top_visible_modal():
			vp.set_input_as_handled()
			return

	for act_id: String in Register.key_actions():
		if KeybindManager.matches_action(ke, act_id, typing) and dispatch_keymap_window_action(act_id):
			vp.set_input_as_handled()
			return

# --- Building ----------------------------------------------------------------

## Windows with a `script` in the register.
func _build_registered() -> void:
	for e: Dictionary in Register.WINDOWS:
		if not e.has("script"):
			continue
		var win: RefCounted = (load(str(e["script"])) as GDScript).new()
		win.call("build", _root)
		var panel: PanelContainer = win.get("panel")
		panel.visible = false
		_register_draggable_modal(panel)
		if win.has_method("bind"):
			win.call("bind", ClientSession)
		_extra[str(e["id"])] = win

func _build_windows_tree() -> void:
	_root = Kit.root(self, "GameplayWindowsRoot")
	var set_stance: Callable = func(stance: String) -> void: _director_call("set_animus_stance", [stance])
	var open: Callable = dispatch_keymap_window_action

	_target_win.build(_root)
	_party_win.build(_root, show_hotkey_toast)
	var menu: Control = preload("res://scripts/ui/player_menu.gd").new()
	_root.add_child(menu)
	menu.setup(_chat_win.prefill_whisper)
	_radar_win.call("build", _root, func() -> void:
		var client: Node = get_parent()
		if client != null and client.has_method("get_portal_manager"):
			(client.call("get_portal_manager") as Object).call("toggle_travel_matrix")
	, func() -> void: get_tree().call_group(&"atmosphere_drawer", &"toggle"))
	_chat_win.build(_root)
	_chat_win.panel.visible = bool(Kit.pref("chat_on", true))
	_chat_win.panel.visibility_changed.connect(func() -> void:
		if _root.visible: # HIDE_UI hides everything, that is no choice about the chat.
			Kit.set_pref("chat_on", _chat_win.panel.visible)
			if _chat_win.panel.visible:
				_missed_whispers = 0
	)
	var tip: CanvasLayer = Tip.new()
	tip.name = "HoverText"
	add_child(tip)
	_links.name = "LinkStore"
	add_child(_links)
	_links.call("setup", _director_call, _macro_win.get_macros, _macro_win.run_macro)
	_links.connect("said", show_hotkey_toast.bind(false))
	_links.connect("board_key", open.bind("LINK_BOARD"))
	_links.connect("browser_key", open.bind("CORPUS_BROWSER"))
	_quickbar_win.build(_root, _links, open.bind("MACRO_WINDOW"), open.bind("LINK_BOARD"))
	_animus_frame.call("build", _root, set_stance, open.bind("ANIMUS_WINDOW"))
	(_quickbar_win.panel.get_parent() as Control).resized.connect(_fit_hud)
	_build_hotkey_toast_banner()

	_character_win.call("build", _root)
	_arsenal_win.build(_root, _links)
	_board_win.call("build", _root, _links)
	_sf_win.build(_root, _links)
	_links.connect("changed", _sf_win.refresh_hotbar)
	_macro_win.build(_root, _quickbar_win.refresh_potions, _links)
	_macro_win.get_store().connect("said", show_hotkey_toast.bind(false))
	_journal_win.build(_root, func() -> void:
		_radar_win.call("refresh_tracker", _journal_win.get_open_quests(), _journal_win.show_on_hud and Register.allowed("JOURNAL_WINDOW"), open.bind("JOURNAL_WINDOW"))
	)
	_guild_win.build(_root, func(target_name: String) -> void: _chat_win.prefill_whisper(target_name))
	_animus_win.build(_root, func(slug: String, stance: String) -> void: _director_call("summon_animus", [slug, stance])
	, func() -> void: _director_call("recall_animus"), set_stance)
	_collection_win.build(_root)
	_post_win.build(_root, show_hotkey_toast)
	_gm_win.build(_root, show_hotkey_toast)
	_corpus_win.build(_root)
	_map_win.call("build", _root)
	_refresh_window_keys()
	add_to_group(&"gameplay_windows_gm")
	# Back to character selection: no window of the old character stays open.
	if ClientSession.has_signal(&"left_field"):
		ClientSession.connect(&"left_field", func() -> void: dispatch_keymap_window_action("ALL_WINDOW_CLOSE"))

	for win: Object in [_character_win, _arsenal_win, _sf_win, _macro_win, _journal_win, _guild_win, _animus_win, _collection_win, _post_win, _gm_win, _corpus_win, _board_win, _map_win]:
		_register_draggable_modal(win.get("panel") as PanelContainer)

func _build_hotkey_toast_banner() -> void:
	_toast_panel = Kit.hud_panel(_root, "HotkeyToastBanner", 320.0)
	_toast_panel.set_anchors_and_offsets_preset(Control.PRESET_CENTER_TOP)
	_toast_panel.grow_horizontal = Control.GROW_DIRECTION_BOTH
	_toast_panel.offset_top = 112.0
	_toast_panel.z_index = 200 # A message stays in front of the windows.
	_toast_panel.mouse_filter = Control.MOUSE_FILTER_IGNORE
	_toast_panel.visible = false
	var box: VBoxContainer = Kit.col(Kit.pad(_toast_panel, 18, 8, 18, 9), 1)
	_toast_title_lbl = Kit.label(box, "", &"RfStrong")
	_toast_title_lbl.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	_toast_sub_lbl = Kit.label(box, "", &"RfMuted")
	_toast_sub_lbl.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
