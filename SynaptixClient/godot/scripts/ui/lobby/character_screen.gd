extends CanvasLayer
## Character screen: the three places of the account, creation with a live preview, deletion with a second question.
## It opens on `character_list_received` and closes on entering the field. Lists change only when the server answers;
## a request without an answer gives its button back after `WAIT` seconds.

signal logged_out

const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")
const Facts: GDScript = preload("res://scripts/ui/lobby/lobby_facts.gd")
const Preview: GDScript = preload("res://scripts/ui/lobby/character_preview.gd")
const WAIT: float = 3.0
const LEFT_W: float = 400.0
const RIGHT_W: float = 380.0

var _root: Control = null
var _back: TextureRect = null
var _shade: GradientTexture2D = null
var _preview: TextureRect = null
var _note: PanelContainer = null
var _note_text: Label = null
var _list_side: PanelContainer = null
var _slots: VBoxContainer = null
var _actions: VBoxContainer = null
var _who: Label = null
var _what: Label = null
var _enter: Button = null
var _delete: Button = null
var _make_side: PanelContainer = null
var _make_body: VBoxContainer = null
var _look_side: PanelContainer = null
var _look_body: VBoxContainer = null
var _name_edit: LineEdit = null
var _name_hint: Label = null
var _create: Button = null
var _ask_layer: ColorRect = null
var _ask_text: Label = null

var _characters: Dictionary = {}
var _slot: int = 0
var _making: bool = false
var _race_sex: int = 0
var _class: String = ""
var _shape: int = 0
var _busy: String = ""
var _ticket: int = 0

func _ready() -> void:
	layer = 12
	visible = false
	_build()
	ThemeManager.theme_changed.connect(func(_id: String, _tok: Dictionary) -> void: _paint())
	ThemeManager.race_changed.connect(func(_id: String) -> void: _paint())
	ClientSession.character_list_received.connect(_on_list)
	ClientSession.entered_field.connect(func(_ws: int, _mi: int, _pos: Vector3) -> void: close())
	if ClientSession.has_signal("character_created"):
		ClientSession.connect("character_created", _on_created)
	if ClientSession.has_signal("character_deleted"):
		ClientSession.connect("character_deleted", _on_deleted)

func close() -> void:
	_busy = ""
	_ask_layer.visible = false
	visible = false

## A refusal while entering. The connection still stands, so the player stays here.
func show_refusal(text: String) -> void:
	_free()
	_say(text, true)

func _unhandled_input(event: InputEvent) -> void:
	if not visible:
		return
	var key: InputEventKey = event as InputEventKey
	if key != null:
		get_viewport().set_input_as_handled() # Nothing behind this screen may react.
		if key.pressed and not key.echo and key.keycode == KEY_ESCAPE:
			if _ask_layer.visible:
				_ask_layer.visible = false
			elif _making and _busy.is_empty():
				_show_list()

# --- Building ----------------------------------------------------------------

func _build() -> void:
	_root = Kit.root(self, "CharacterRoot")
	_shade = GradientTexture2D.new()
	_shade.fill = GradientTexture2D.FILL_RADIAL
	_shade.fill_from = Vector2(0.5, 0.52)
	_shade.fill_to = Vector2(0.5, 1.12)
	_shade.width = 512
	_shade.height = 288
	_shade.gradient = Gradient.new()
	_back = TextureRect.new()
	_back.texture = _shade
	_back.expand_mode = TextureRect.EXPAND_IGNORE_SIZE
	_back.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	_back.mouse_filter = Control.MOUSE_FILTER_STOP
	_root.add_child(_back)
	_preview = Preview.new()
	_preview.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	_preview.offset_bottom = -138.0
	_root.add_child(_preview)

	var frame: MarginContainer = Kit.pad(_root, 40, 40, 40, 40)
	frame.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	frame.mouse_filter = Control.MOUSE_FILTER_IGNORE
	var sides: HBoxContainer = Kit.row(frame, 0)
	sides.mouse_filter = Control.MOUSE_FILTER_IGNORE
	_build_list(sides)
	_build_creation(sides)
	Kit.gap(sides)
	_build_look(sides)
	_build_actions(frame)

	_note = PanelContainer.new()
	_note.name = "CharacterNote"
	_note.theme_type_variation = &"RfWell"
	_note.size_flags_horizontal = Control.SIZE_SHRINK_CENTER
	_note.size_flags_vertical = Control.SIZE_SHRINK_BEGIN
	_note.visible = false
	_note_text = Kit.label(_note, "", &"RfStrong")
	_note_text.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	_note_text.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	_note_text.custom_minimum_size.x = 420.0
	frame.add_child(_note)
	_build_question()
	_paint()
	get_viewport().size_changed.connect(_zoom)
	_zoom()

## This screen has room to spare, so its words are larger than in the game windows, most of all in a small window.
func _zoom() -> void:
	Kit.fill(_root)
	var pixels: float = get_viewport().get_visible_rect().size.y * get_viewport().get_screen_transform().get_scale().y
	var more: float = clampf(1.2 * 1080.0 / maxf(pixels, 1.0), 1.2, 1.5)
	_root.scale *= more
	_root.size /= more

func _side(parent: Node, node_name: String, icon: String, title: String, width: float) -> Dictionary:
	var win: Dictionary = Kit.window(parent, node_name, icon, title, width)
	(win["close"] as Button).visible = false
	(win["panel"] as PanelContainer).size_flags_vertical = Control.SIZE_SHRINK_CENTER
	return win

func _build_list(sides: Control) -> void:
	var win: Dictionary = _side(sides, "CharacterList", "leader", "Your characters", LEFT_W)
	_list_side = win["panel"]
	_slots = Kit.col(win["body"], 8)
	Kit.button(win["foot"], "Log out", _log_out)

func _build_creation(sides: Control) -> void:
	var win: Dictionary = _side(sides, "CharacterCreation", "leader", "New character", LEFT_W)
	_make_side = win["panel"]
	_make_body = win["body"]
	Kit.button(win["foot"], "Back to the list", _show_list)

func _build_look(sides: Control) -> void:
	var win: Dictionary = _side(sides, "CharacterLook", "eye", "Look and name", RIGHT_W)
	_look_side = win["panel"]
	_look_body = Kit.col(win["body"], 0)
	Kit.label(win["body"], "Name", &"RfHead")
	_name_edit = Kit.search(win["body"], "Name of the character", func(_txt: String) -> void: _check_name())
	_name_edit.max_length = Facts.NAME_BYTES
	_name_edit.text_submitted.connect(func(_txt: String) -> void: _send_create())
	_name_hint = Kit.label(win["body"], "", &"RfMuted", true)
	_name_hint.custom_minimum_size = Vector2(RIGHT_W - 40.0, 34.0)
	_create = Kit.button(win["foot"], "Create character", _send_create, &"RfPrimary")
	Kit.wide(_create)

func _build_actions(frame: Control) -> void:
	_actions = Kit.col(frame, 6)
	_actions.name = "CharacterActions"
	_actions.size_flags_horizontal = Control.SIZE_SHRINK_CENTER
	_actions.size_flags_vertical = Control.SIZE_SHRINK_END
	_who = Kit.label(_actions, "", &"RfBig")
	_what = Kit.label(_actions, "", &"RfMuted")
	for lbl: Label in [_who, _what]:
		lbl.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	var line: HBoxContainer = Kit.row(_actions, 10)
	line.alignment = BoxContainer.ALIGNMENT_CENTER
	_enter = Kit.button(line, "Enter the world", _send_enter, &"RfPrimary")
	_enter.custom_minimum_size = Vector2(220.0, 38.0)
	_delete = Kit.button(line, "Delete", _ask_delete)
	_delete.custom_minimum_size = Vector2(110.0, 38.0)

func _build_question() -> void:
	_ask_layer = ColorRect.new()
	_ask_layer.name = "DeleteQuestion"
	_ask_layer.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	_ask_layer.visible = false
	_root.add_child(_ask_layer)
	var middle: CenterContainer = CenterContainer.new()
	middle.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	_ask_layer.add_child(middle)
	var win: Dictionary = _side(middle, "DeletePanel", "x", "Delete this character?", 440.0)
	(win["panel"] as PanelContainer).visible = true
	_ask_text = Kit.label(win["body"], "", &"", true)
	_ask_text.custom_minimum_size.x = 400.0
	Kit.gap(win["foot"])
	Kit.button(win["foot"], "Keep", func() -> void: _ask_layer.visible = false, &"RfPrimary")
	Kit.button(win["foot"], "Delete for good", _send_delete)

## The glow behind the character takes the colour of the race.
func _paint() -> void:
	var glow: Color = ThemeManager.get_active_accent(ThemeManager.Scope.RACE)
	var dark: Color = Kit.c("abyss", 1.0)
	_shade.gradient.offsets = PackedFloat32Array([0.0, 0.45, 1.0])
	_shade.gradient.colors = PackedColorArray([dark.lerp(glow, 0.24), dark.lerp(glow, 0.08), dark])
	_ask_layer.color = Color(dark, 0.72)
	_preview.call("set_rim", glow.lerp(Color.WHITE, 0.45))

# --- The three places --------------------------------------------------------

func _on_list(characters: Array) -> void:
	_characters.clear()
	for entry: Variant in characters:
		if entry is Dictionary:
			var at: int = int((entry as Dictionary).get("slot_index", -1))
			if at >= 0 and at < Facts.SLOTS:
				_characters[at] = entry
	if not visible:
		_say("")
		_slot = 0
		visible = true
		Input.mouse_mode = Input.MOUSE_MODE_VISIBLE
	if not _characters.has(_slot) and not _characters.is_empty():
		_slot = int(_characters.keys().min())
	_free()
	# While a new character is being made, a late list only refreshes the places.
	if not _making:
		_show_list()

func _show_list() -> void:
	_making = false
	_name_edit.release_focus()
	_list_side.visible = true
	_make_side.visible = false
	_look_side.visible = false
	_actions.visible = true
	_fill_list.call_deferred()

func _fill_list() -> void:
	Kit.clear(_slots)
	for at: int in range(Facts.SLOTS):
		var card: PanelContainer = PanelContainer.new()
		card.name = "Place%d" % at
		card.theme_type_variation = &"RfWellOn" if at == _slot else &"RfWell"
		card.custom_minimum_size.y = 74.0
		_slots.add_child(card)
		card.gui_input.connect(func(ev: InputEvent) -> void:
			var mb: InputEventMouseButton = ev as InputEventMouseButton
			if mb != null and mb.pressed and mb.button_index == MOUSE_BUTTON_LEFT and _busy.is_empty():
				AudioDirector.play_ui_click()
				_slot = at
				_fill_list.call_deferred()
		)
		var line: HBoxContainer = Kit.row(card, 12)
		if _characters.has(at):
			var ch: Dictionary = _characters[at]
			var race: String = Facts.RACES[Facts.race_of(int(ch.get("race_sex_code", 0)))]
			Kit.picture(line, Kit.race_picture(race), 46.0)
			Kit.name_block(line, str(ch.get("name", "")), "%s, %s" % [Kit.race_name(race), Facts.class_text(str(ch.get("class_code", "")))])
			Kit.label(line, "Level %d" % int(ch.get("level", 1)), &"RfNum").size_flags_vertical = Control.SIZE_SHRINK_CENTER
		else:
			Kit.name_block(line, "Empty place", "Place %d of %d" % [at + 1, Facts.SLOTS])
			var make: Button = Kit.button(line, "Create", func() -> void: _start_creation(at))
			make.disabled = not ClientSession.has_method("create_character") or not _busy.is_empty()
	_show_selected()

func _show_selected() -> void:
	var there: bool = _characters.has(_slot)
	_who.visible = there
	_enter.visible = there
	_delete.visible = there
	_what.text = "Choose an empty place to create a character." if not there else ""
	if not there:
		_preview.call("show_character", -1, 0)
		return
	var ch: Dictionary = _characters[_slot]
	var race_sex: int = clampi(int(ch.get("race_sex_code", 0)), 0, 4)
	var lock: int = int(ch.get("lock_type", 0))
	_who.text = str(ch.get("name", ""))
	_what.text = "Level %d %s, %s Dalant, %s Gold" % [int(ch.get("level", 1)), Facts.class_text(str(ch.get("class_code", ""))), Kit.money(int(ch.get("dalant", 0))), Kit.money(int(ch.get("gold", 0)))]
	if lock != 0:
		_what.text = str(Facts.LOCKS.get(lock, "This character is locked (code %d)." % lock))
	_enter.disabled = lock != 0 or not _busy.is_empty()
	_delete.disabled = not ClientSession.has_method("delete_character") or not _busy.is_empty()
	ThemeManager.set_race_from_faction(Facts.RACES[Facts.race_of(race_sex)])
	_preview.call("show_character", race_sex, int(ch.get("base_shape", 0)))

func _send_enter() -> void:
	if not _characters.has(_slot):
		return
	_wait("enter", "Entering the world...")
	ClientSession.select_character(_slot)

func _log_out() -> void:
	ClientSession.disconnect_session()
	close()
	logged_out.emit()

# --- Deletion ----------------------------------------------------------------

func _ask_delete() -> void:
	if not _characters.has(_slot):
		return
	var ch: Dictionary = _characters[_slot]
	_ask_text.text = "%s, level %d %s, will be gone with everything that belongs to it. This cannot be undone." % [str(ch.get("name", "")), int(ch.get("level", 1)), Facts.class_text(str(ch.get("class_code", "")))]
	_ask_layer.visible = true

func _send_delete() -> void:
	_ask_layer.visible = false
	_wait("delete", "Deleting...")
	if not bool(ClientSession.call("delete_character", _slot)):
		show_refusal("The request could not be sent. Log in again.")

func _on_deleted(code: int, slot: int) -> void:
	_free()
	if code != 0:
		_say(Facts.answer(Facts.DELETE_CODES, code), true)
		return
	var gone: String = str((_characters.get(slot, {}) as Dictionary).get("name", "The character"))
	_characters.erase(slot)
	_say("%s is deleted." % gone)
	if not _making:
		_show_list()

# --- Creation ----------------------------------------------------------------

func _start_creation(at: int) -> void:
	_slot = at
	_making = true
	_say("")
	_shape = 0
	_name_edit.text = ""
	_race_sex = 0
	if not _characters.is_empty():
		_race_sex = Facts.race_of(int((_characters.values()[0] as Dictionary).get("race_sex_code", 0))) * 2
	_class = Facts.first_classes(Facts.race_of(_race_sex))[0]
	_list_side.visible = false
	_actions.visible = false
	_make_side.visible = true
	_look_side.visible = true
	_check_name()
	_refill()

func _refill() -> void:
	_fill_creation.call_deferred()

func _fill_creation() -> void:
	Kit.clear(_make_body)
	var race: int = Facts.race_of(_race_sex)
	Kit.label(_make_body, "Race", &"RfHead")
	var races: HBoxContainer = Kit.row(_make_body, 8)
	for id: int in range(3):
		var b: Button = Kit.button(races, Facts.RACES[id].capitalize(), _pick_race.bind(id), &"RfSeg")
		b.name = "Race%d" % id
		b.icon = Kit.race_picture(Facts.RACES[id])
		b.icon_alignment = HORIZONTAL_ALIGNMENT_CENTER
		b.vertical_icon_alignment = VERTICAL_ALIGNMENT_TOP
		b.add_theme_constant_override("icon_max_width", 58)
		b.custom_minimum_size.y = 98.0
		b.toggle_mode = true
		b.set_pressed_no_signal(id == race)
		b.disabled = not _characters.is_empty() and id != race
		if b.disabled:
			b.tooltip_text = "All characters of an account belong to one race."
		Kit.wide(b)
	if not _characters.is_empty():
		Kit.label(_make_body, "Your account belongs to the %s." % Facts.RACES[race].capitalize(), &"RfMuted")

	if race != 2:
		Kit.label(_make_body, "Sex", &"RfHead")
		var sexes: HBoxContainer = Kit.row(_make_body, 8)
		for def: Array in [[0, "Male"], [1, "Female"]]:
			var code: int = race * 2 + int(def[0])
			var b: Button = Kit.button(sexes, str(def[1]), _pick_body.bind(code), &"RfSeg")
			b.name = "Sex%d" % int(def[0])
			b.toggle_mode = true
			b.set_pressed_no_signal(code == _race_sex)
			b.custom_minimum_size.y = 32.0
			Kit.wide(b)

	Kit.label(_make_body, "First class", &"RfHead")
	var classes: VBoxContainer = Kit.col(_make_body, 0)
	for code: String in Facts.first_classes(race):
		var line: HBoxContainer = Kit.item(classes, code == _class, _pick_class.bind(code))
		line.get_parent().name = code
		var words: VBoxContainer = Kit.col(line, 1)
		Kit.wide(words)
		Kit.label(words, Facts.class_text(code), &"RfStrong")
		Kit.label(words, Facts.class_note(code), &"RfMuted") # Never wrapped: a new wrapped label asks for far too much height for a frame, and the whole screen would stay that tall.

	Kit.clear(_look_body)
	for def: Array in Facts.PARTS:
		if not Facts.has_choice(_race_sex, str(def[0])):
			continue
		var place: int = int(def[2])
		var line: HBoxContainer = Kit.option(_look_body, "Head" if race == 2 and def[0] == "helmet" else str(def[1]))
		var less: Button = Kit.button(line, "<", _step.bind(place, -1), &"RfMini")
		var number: Label = Kit.label(line, "%d / %d" % [Facts.part_look(_shape, place) + 1, Facts.LOOKS], &"RfNum")
		number.custom_minimum_size.x = 48.0
		number.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
		number.size_flags_vertical = Control.SIZE_SHRINK_CENTER
		var more: Button = Kit.button(line, ">", _step.bind(place, 1), &"RfMini")
		less.name = "Less%d" % place
		more.name = "More%d" % place
		for b: Button in [less, more]:
			b.custom_minimum_size = Vector2(28.0, 26.0)
	var free: MarginContainer = Kit.pad(_look_body, 0, 10, 0, 4)
	Kit.button(free, "Surprise me", _mix)
	ThemeManager.set_race_from_faction(Facts.RACES[race])
	_preview.call("show_character", _race_sex, _shape)

func _pick_race(id: int) -> void:
	if id != Facts.race_of(_race_sex):
		_race_sex = id * 2
		_class = Facts.first_classes(id)[0]
		_shape = 0
	_refill()

func _pick_body(code: int) -> void:
	if code != _race_sex:
		_race_sex = code
		_shape = 0
	_refill()

func _pick_class(code: String) -> void:
	_class = code
	_refill()

func _step(place: int, by: int) -> void:
	_shape = Facts.with_look(_shape, place, posmod(Facts.part_look(_shape, place) + by, Facts.LOOKS))
	_refill()

func _mix() -> void:
	for def: Array in Facts.PARTS:
		if Facts.has_choice(_race_sex, str(def[0])):
			_shape = Facts.with_look(_shape, int(def[2]), randi_range(0, Facts.LOOKS - 1))
	_refill()

func _check_name() -> void:
	var fault: String = Facts.name_fault(_name_edit.text)
	var used: int = _name_edit.text.to_utf8_buffer().size()
	_create.disabled = not fault.is_empty() or not _busy.is_empty()
	var bad: bool = not fault.is_empty() and used > 0
	_name_hint.theme_type_variation = &"RfBad" if bad else &"RfMuted"
	_name_hint.text = fault if bad else "%d of %d. No spaces." % [used, Facts.NAME_BYTES]

func _send_create() -> void:
	if not _making or not _busy.is_empty() or not Facts.name_fault(_name_edit.text).is_empty():
		return
	_wait("create", "Creating %s..." % _name_edit.text)
	if not bool(ClientSession.call("create_character", _slot, _name_edit.text, _race_sex, _class, _shape)):
		show_refusal("The request could not be sent. Log in again.")

func _on_created(code: int, slot: int) -> void:
	_free()
	if code != 0:
		_say(Facts.answer(Facts.CREATE_CODES, code), true)
		if code in [25, 47] and _making:
			_name_edit.grab_focus()
			_name_edit.select_all()
		return
	_slot = clampi(slot, 0, Facts.SLOTS - 1)
	_say("%s is ready." % _name_edit.text)
	_show_list()

# --- Waiting and messages ----------------------------------------------------

func _wait(what: String, text: String) -> void:
	_busy = what
	_ticket += 1
	var mine: int = _ticket
	_say(text)
	_refresh_buttons()
	get_tree().create_timer(WAIT).timeout.connect(func() -> void:
		if _ticket == mine and not _busy.is_empty():
			show_refusal("The server did not answer. Try again.")
	)

func _free() -> void:
	_busy = ""
	_ticket += 1
	_refresh_buttons()

func _refresh_buttons() -> void:
	_check_name()
	if not _making:
		_fill_list.call_deferred()

func _say(text: String, bad: bool = false) -> void:
	_note.visible = not text.is_empty()
	_note_text.text = text
	_note_text.theme_type_variation = &"RfBad" if bad else &"RfStrong"
