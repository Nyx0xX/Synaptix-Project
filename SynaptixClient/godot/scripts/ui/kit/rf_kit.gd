extends RefCounted
## Shared parts of the interface: one Godot `Theme` made from the ThemeManager tokens, and small builders for
## windows, tabs, rows, slots and bars. Give a panel root `Kit.theme()` and everything below it follows F10.
## Text looks are type variations: RfTitle, RfName, RfStrong, RfMuted, RfNum, RfNumMuted, RfGold, RfOk, RfBad, RfAccent, RfRace.

const Slot: GDScript = preload("res://scripts/ui/kit/rf_slot.gd")
const Bar: GDScript = preload("res://scripts/ui/kit/rf_bar.gd")
const Switch: GDScript = preload("res://scripts/ui/kit/rf_switch.gd")
const ATLAS: Texture2D = preload("res://assets/ui_kit/atlas.res")
const LINE: Texture2D = preload("res://assets/ui_kit/line.res")
## The sealed animus portraits of the original game, then line signs that replaced unclear ones. Eight in a row.
const SIGNS: Texture2D = preload("res://assets/ui_kit/signs.res")
const SIGN_COLS: int = 8
const SIGN_IDS: Array[String] = ["sealed_paimon", "sealed_hecate", "sealed_inanna", "sealed_isis", "skill", "animus", "macro", "npc", "eye", "relic", "wait", "gate", "chat", "radar", "foe", "leader", "coin", "melee", "range", "support", "ether", "storm", "snow", "fog", "dust"]
const INDEX: JSON = preload("res://assets/ui_kit/index.res")
## The body font of every theme: I, l, 1 and O, 0 are told apart, Latin and Cyrillic.
const SANS: FontFile = preload("res://assets/ui_kit/firasans.res")
const SANS_BOLD: FontFile = preload("res://assets/ui_kit/firasans_semibold.res")
const SERIF: FontFile = preload("res://assets/ui_kit/cinzel.res")
## Title face with more game character. Short titles only: its I and l look alike.
const GAME: FontFile = preload("res://assets/ui_kit/chakrapetch_semibold.res")
const CELL: float = 64.0
const HEAD: float = 42.0
const GUTTER: float = 14.0
## Width of the menu at the bottom right. Other HUD blocks keep this room free.
const MENU_W: float = 248.0
## Border colours of the item grades, as in the mockup.
const GRADES: Array[Color] = [Color("#c8d9ff"), Color("#ffff80"), Color("#bd91ff"), Color("#fc9d07"), Color("#0099ff"), Color("#ffccff"), Color("#9af0fc"), Color("#66ff66"), Color("#66ff66"), Color("#ecd0a6"), Color("#ff5a3c"), Color("#59b4ff")]

static var _theme: Theme = null
static var _key: String = ""
static var _icons: Dictionary = {}
static var _fonts: Dictionary = {}

# --- Icons -------------------------------------------------------------------

static func icon(cell: int) -> Texture2D:
	if cell < 0:
		return null
	if not _icons.has(cell):
		var tex: AtlasTexture = AtlasTexture.new()
		tex.atlas = ATLAS
		var cols: int = int(INDEX.data["cols"])
		tex.region = Rect2(Vector2(cell % cols, floori(cell / float(cols))) * CELL, Vector2(CELL, CELL))
		_icons[cell] = tex
	return _icons[cell]

## The line sign of `id`: the newer sheet first, then the first one.
static func line_icon(id: String) -> Texture2D:
	if not _icons.has(id):
		var tex: AtlasTexture = AtlasTexture.new()
		var at: int = SIGN_IDS.find(id)
		var cols: int = SIGN_COLS
		tex.atlas = SIGNS
		if at < 0:
			tex.atlas = LINE
			at = int((INDEX.data["line"] as Dictionary).get(id, 0))
			cols = int(INDEX.data["line_cols"])
		tex.region = Rect2(Vector2(at % cols, floori(at / float(cols))) * CELL, Vector2(CELL, CELL))
		_icons[id] = tex
	return _icons[id]

## True for a coloured picture, false for a line sign that takes the colour of the theme.
static func has_pic(id: String) -> bool:
	return id.begins_with("sealed_")

## Puts `id` into a picture. Only line signs take a theme colour.
static func show_pic(rect: TextureRect, id: String, look: String = "text_secondary") -> void:
	rect.texture = line_icon(id)
	if has_pic(id):
		rect.remove_meta(&"tint")
		rect.self_modulate = Color.WHITE
	else:
		tint(rect, look)

static func symbol(parent: Node, id: String, px: float, look: String = "text_secondary") -> TextureRect:
	var rect: TextureRect = picture(parent, null, px)
	show_pic(rect, id, look)
	return rect

## [cell, name, text] of a skill or force from the game's own tables. Empty when unknown.
static func skill_entry(is_force: bool, idx: int) -> Array:
	return (INDEX.data["force" if is_force else "skill"] as Dictionary).get(str(idx), [])

static func race_id(faction: String) -> String:
	for id: String in ["bellato", "cora", "accretia"]:
		if faction.to_lower().contains(id):
			return id
	return "bellato"

static func race_picture(faction: String) -> Texture2D:
	return load("res://assets/ui_kit/race_%s.res" % race_id(faction)) as Texture2D

static func race_name(faction: String) -> String:
	return race_id(faction).capitalize()

## Colour of an item grade in the active theme. A grade the theme does not know looks like grade 0.
static func grade(g: int) -> Color:
	return ThemeManager.get_color("grade_%d" % g, ThemeManager.get_color("grade_0", GRADES[0]))

# --- Theme -------------------------------------------------------------------

static func c(role: String, alpha: float = -1.0) -> Color:
	var tone: Color = ThemeManager.get_color(role)
	if alpha >= 0.0:
		tone.a = alpha
	return tone

static func money(value: int) -> String:
	var digits: String = str(absi(value))
	var out: String = ""
	for i: int in range(digits.length()):
		if i > 0 and (digits.length() - i) % 3 == 0:
			out += ","
		out += digits[i]
	return ("-" if value < 0 else "") + out

static func hint(action: String, fallback: String = "") -> String:
	var h: String = str(KeybindManager.get_action_hint(action))
	return fallback if h.is_empty() or h == "-" else h

## Fonts are kept for good: text on screen still points at them while a new theme is handed out.
## The body font comes in two files; the title font is variable.
static func _weight(base: FontFile, w: int) -> FontVariation:
	var id: String = "%d %d" % [base.get_instance_id(), w]
	if not _fonts.has(id):
		var f: FontVariation = FontVariation.new()
		if base == SANS:
			f.base_font = SANS_BOLD if w >= 550 else SANS
		else:
			f.base_font = base
			f.variation_opentype = {TextServerManager.get_primary_interface().name_to_tag("wght"): w}
			f.fallbacks = [SANS_BOLD]
		_fonts[id] = f
	return _fonts[id]

## Numbers, keys and codes: the body font with digits of equal width, the same on every PC.
static func _mono(w: int) -> FontVariation:
	if not _fonts.has(w):
		var f: FontVariation = FontVariation.new()
		f.base_font = SANS_BOLD if w >= 550 else SANS
		f.opentype_features = {TextServerManager.get_primary_interface().name_to_tag("tnum"): 1}
		_fonts[w] = f
	return _fonts[w]

static func _flat(bg: Color, edge: Color = Color.TRANSPARENT, h: float = 0.0, v: float = 0.0) -> StyleBoxFlat:
	var sb: StyleBoxFlat = StyleBoxFlat.new()
	sb.bg_color = bg
	if edge.a > 0.0:
		sb.set_border_width_all(1)
		sb.border_color = edge
	sb.set_corner_radius_all(2)
	sb.anti_aliasing = false
	sb.content_margin_left = h
	sb.content_margin_right = h
	sb.content_margin_top = v
	sb.content_margin_bottom = v
	return sb

static func _under(tone: Color, px: int, h: float, top: float, bottom: float, bg: Color = Color.TRANSPARENT) -> StyleBoxFlat:
	var sb: StyleBoxFlat = _flat(bg, Color.TRANSPARENT, h, 0.0)
	sb.set_corner_radius_all(0)
	sb.border_width_bottom = px
	sb.border_color = tone
	sb.content_margin_top = top
	sb.content_margin_bottom = bottom
	return sb

static func _block(size: Vector2i, tone: Color) -> ImageTexture:
	var img: Image = Image.create_empty(size.x, size.y, false, Image.FORMAT_RGBA8)
	img.fill(tone)
	return ImageTexture.create_from_image(img)

static func _label(t: Theme, id: StringName, font: Font, px: int, tone: Color) -> void:
	t.set_type_variation(id, &"Label")
	t.set_font(&"font", id, font)
	t.set_font_size(&"font_size", id, px)
	t.set_color(&"font_color", id, tone)

static func _btn(t: Theme, id: StringName, boxes: Array[StyleBox], tones: Array[Color], font: Font, px: int) -> void:
	if id != &"Button":
		t.set_type_variation(id, &"Button")
	var states: Array[StringName] = [&"normal", &"hover", &"pressed", &"disabled"]
	for i: int in range(4):
		t.set_stylebox(states[i], id, boxes[i])
	t.set_stylebox(&"hover_pressed", id, boxes[2])
	t.set_stylebox(&"focus", id, StyleBoxEmpty.new())
	var roles: Array[String] = ["%s_color", "%s_hover_color", "%s_pressed_color", "%s_disabled_color"]
	for kind: String in ["font", "icon"]:
		for i: int in range(4):
			var role: String = ("font_color" if kind == "font" else "icon_normal_color") if i == 0 else roles[i] % kind
			t.set_color(role, id, tones[i])
		t.set_color("%s_focus_color" % kind, id, tones[0])
		t.set_color("%s_hover_pressed_color" % kind, id, tones[2])
	t.set_font(&"font", id, font)
	t.set_font_size(&"font_size", id, px)
	t.set_constant(&"h_separation", id, 7)
	t.set_constant(&"icon_max_width", id, 16)

## The shared theme for the active F10 look. A new one is made when the look or the race changes.
static func theme() -> Theme:
	var key: String = ThemeManager.active_theme_id + ThemeManager.active_race_id
	if _theme != null and _key == key:
		return _theme
	_key = key
	var t: Theme = Theme.new()
	_theme = t
	var body: FontVariation = _weight(SANS, 420)
	var mid: FontVariation = _weight(SANS, 500)
	var bold: FontVariation = _weight(SANS, 600)
	var num: FontVariation = _mono(400)
	var num_bold: FontVariation = _mono(600)
	t.default_font = body
	t.default_font_size = 13
	var primary: Color = c("text_primary")
	var second: Color = c("text_secondary")
	var muted: Color = c("text_muted")
	var dim: Color = c("text_dim").lerp(muted, 0.35)
	var accent: Color = c("accent_active")
	var high: Color = c("accent_active_high")
	var hair: Color = c("border_hairline")
	var strong: Color = c("border_strong")
	var abyss: Color = c("abyss")

	t.set_color(&"font_color", &"Label", second)
	t.set_constant(&"line_spacing", &"Label", 2)
	# Upgraded Classic keeps plain titles, the two episodes use the carved letters.
	var title_face: String = str(ThemeManager.theme_info().get("title_font", "sans"))
	var titles: Font = _weight(SERIF, 640) if title_face == "serif" else (_weight(GAME, 600) if title_face == "game" else bold)
	_label(t, &"RfTitle", titles, 16, primary)
	_label(t, &"RfName", bold, 15, primary)
	_label(t, &"RfBig", bold, 20, primary)
	_label(t, &"RfStrong", bold, 13, primary)
	_label(t, &"RfHead", bold, 13, primary)
	_label(t, &"RfMuted", body, 12, muted)
	_label(t, &"RfNum", num, 12, primary)
	_label(t, &"RfNumMuted", num, 12, muted)
	_label(t, &"RfGold", num_bold, 13, c("value_gold_high"))
	_label(t, &"RfOk", mid, 12, c("status_ok"))
	_label(t, &"RfBad", mid, 12, c("status_danger"))
	_label(t, &"RfWarn", num, 12, c("status_warn"))
	_label(t, &"RfAccent", mid, 12, high)
	_label(t, &"RfRace", bold, 13, ThemeManager.get_active_accent(ThemeManager.Scope.RACE).lerp(Color.WHITE, 0.2))
	_label(t, &"RfKey", num, 12, muted)
	t.set_stylebox(&"normal", &"RfKey", _flat(Color(abyss, 0.5), hair, 5.0, 1.0))
	_label(t, &"RfChip", num, 12, high)
	t.set_stylebox(&"normal", &"RfChip", _flat(Color.TRANSPARENT, Color(accent, 0.6), 6.0, 1.0))
	_label(t, &"RfLevel", num_bold, 12, abyss)
	t.set_stylebox(&"normal", &"RfLevel", _flat(ThemeManager.get_active_accent(ThemeManager.Scope.RACE), Color.TRANSPARENT, 7.0, 1.0))

	var plain: StyleBoxFlat = _flat(Color(c("elevated"), 0.55), strong, 13.0, 5.0)
	var hover: StyleBoxFlat = _flat(Color(accent, 0.14), accent, 13.0, 5.0)
	var down: StyleBoxFlat = _flat(Color(accent, 0.26), high, 13.0, 5.0)
	var off: StyleBoxFlat = _flat(Color.TRANSPARENT, hair, 13.0, 5.0)
	_btn(t, &"Button", [plain, hover, down, off], [primary, high, high, dim], mid, 13)
	var fill: StyleBoxFlat = _flat(accent, Color.TRANSPARENT, 14.0, 6.0)
	_btn(t, &"RfPrimary", [fill, _flat(high, Color.TRANSPARENT, 14.0, 6.0), _flat(accent.darkened(0.12), Color.TRANSPARENT, 14.0, 6.0), off], [c("on_accent"), c("on_accent"), c("on_accent"), dim], bold, 13)
	var tab: StyleBoxFlat = _under(Color.TRANSPARENT, 2, 10.0, 7.0, 6.0)
	_btn(t, &"RfTab", [tab, tab, _under(accent, 2, 10.0, 7.0, 6.0), tab], [muted, second, primary, dim], mid, 13)
	# One of several choices, side by side.
	_btn(t, &"RfSeg", [_flat(Color.TRANSPARENT, hair, 9.0, 4.0), _flat(Color(accent, 0.1), Color(accent, 0.6), 9.0, 4.0), _flat(Color(accent, 0.2), accent, 9.0, 4.0), _flat(Color.TRANSPARENT, hair, 9.0, 4.0)], [muted, second, primary, dim], mid, 12)
	var bare: StyleBoxFlat = _flat(Color.TRANSPARENT, Color.TRANSPARENT, 4.0, 4.0)
	_btn(t, &"RfIcon", [bare, _flat(Color(accent, 0.16), Color.TRANSPARENT, 4.0, 4.0), _under(accent, 2, 4.0, 4.0, 4.0, Color(accent, 0.1)), bare], [second, high, high, dim], mid, 13)
	var small: StyleBoxFlat = _flat(Color(abyss, 0.8), hair, 3.0, 3.0)
	_btn(t, &"RfMini", [small, _flat(Color(abyss, 0.8), accent, 3.0, 3.0), _flat(Color(abyss, 0.8), accent, 3.0, 3.0), small], [muted, high, high, dim], mid, 12)
	t.set_type_variation(&"RfSlot", &"Button")
	for state: StringName in [&"normal", &"hover", &"pressed", &"disabled", &"hover_pressed", &"focus"]:
		t.set_stylebox(state, &"RfSlot", StyleBoxEmpty.new())

	var field: StyleBoxFlat = _flat(Color(abyss, 0.82), hair, 9.0, 5.0)
	var field_on: StyleBoxFlat = _flat(Color(abyss, 0.9), accent, 9.0, 5.0)
	for id: StringName in [&"LineEdit", &"TextEdit"]:
		t.set_stylebox(&"normal", id, field)
		t.set_stylebox(&"focus", id, field_on)
		t.set_stylebox(&"read_only", id, field)
		t.set_color(&"font_color", id, primary)
		t.set_color(&"font_placeholder_color", id, muted)
		t.set_color(&"caret_color", id, high)
		t.set_color(&"selection_color", id, Color(accent, 0.35))
	t.set_color(&"background_color", &"TextEdit", Color.TRANSPARENT)

	var rail: StyleBoxFlat = _flat(Color(muted, 0.45), Color.TRANSPARENT, 0.0, 1.5)
	var rail_on: StyleBoxFlat = _flat(Color(accent, 0.75), Color.TRANSPARENT, 0.0, 1.5)
	t.set_stylebox(&"slider", &"HSlider", rail)
	t.set_stylebox(&"grabber_area", &"HSlider", rail_on)
	t.set_stylebox(&"grabber_area_highlight", &"HSlider", rail_on)
	t.set_icon(&"grabber", &"HSlider", _block(Vector2i(10, 18), accent))
	t.set_icon(&"grabber_highlight", &"HSlider", _block(Vector2i(10, 18), high))
	t.set_icon(&"grabber_disabled", &"HSlider", _block(Vector2i(10, 18), dim))
	for id: StringName in [&"VScrollBar", &"HScrollBar"]:
		t.set_stylebox(&"scroll", id, _flat(Color(abyss, 0.35), Color.TRANSPARENT, 3.0, 3.0))
		t.set_stylebox(&"scroll_focus", id, StyleBoxEmpty.new())
		t.set_stylebox(&"grabber", id, _flat(Color(muted, 0.5), Color.TRANSPARENT, 3.0, 3.0))
		t.set_stylebox(&"grabber_highlight", id, _flat(accent, Color.TRANSPARENT, 3.0, 3.0))
		t.set_stylebox(&"grabber_pressed", id, _flat(high, Color.TRANSPARENT, 3.0, 3.0))
	t.set_stylebox(&"panel", &"ScrollContainer", StyleBoxEmpty.new())
	t.set_stylebox(&"focus", &"ScrollContainer", StyleBoxEmpty.new())
	var rule: StyleBoxLine = StyleBoxLine.new()
	rule.color = hair
	t.set_stylebox(&"separator", &"HSeparator", rule)
	t.set_constant(&"separation", &"HSeparator", 1)

	t.set_type_variation(&"RfWindow", &"PanelContainer")
	t.set_stylebox(&"panel", &"RfWindow", ThemeManager.make_panel_stylebox("window"))
	t.set_type_variation(&"RfHud", &"PanelContainer")
	t.set_stylebox(&"panel", &"RfHud", ThemeManager.make_panel_stylebox("hud"))
	t.set_type_variation(&"RfWell", &"PanelContainer")
	t.set_stylebox(&"panel", &"RfWell", _flat(Color(abyss, 0.6), hair, 12.0, 10.0))
	t.set_type_variation(&"RfWellOn", &"PanelContainer")
	t.set_stylebox(&"panel", &"RfWellOn", _flat(Color(accent, 0.12), accent, 12.0, 10.0))
	t.set_type_variation(&"RfRow", &"PanelContainer")
	t.set_stylebox(&"panel", &"RfRow", _under(hair, 1, 8.0, 7.0, 7.0))
	t.set_type_variation(&"RfRowHover", &"PanelContainer")
	t.set_stylebox(&"panel", &"RfRowHover", _under(hair, 1, 8.0, 7.0, 7.0, Color(accent, 0.09)))
	var on: StyleBoxFlat = _flat(Color(accent, 0.15), Color.TRANSPARENT, 8.0, 7.0)
	on.set_corner_radius_all(0)
	on.border_width_left = 2
	on.border_color = accent
	t.set_type_variation(&"RfRowOn", &"PanelContainer")
	t.set_stylebox(&"panel", &"RfRowOn", on)
	var note: StyleBoxFlat = _flat(Color(c("surface"), 0.8), Color.TRANSPARENT, 11.0, 8.0)
	note.set_corner_radius_all(0)
	note.border_width_right = 2
	note.border_color = accent
	t.set_type_variation(&"RfNote", &"PanelContainer")
	t.set_stylebox(&"panel", &"RfNote", note)
	t.set_stylebox(&"panel", &"TooltipPanel", _flat(Color(abyss, 0.96), strong, 11.0, 8.0))
	t.set_font(&"font", &"TooltipLabel", body)
	t.set_font_size(&"font_size", &"TooltipLabel", 13)
	t.set_color(&"font_color", &"TooltipLabel", primary)

	t.set_font(&"normal_font", &"RichTextLabel", body)
	t.set_font_size(&"normal_font_size", &"RichTextLabel", 13)
	t.set_font(&"mono_font", &"RichTextLabel", num)
	t.set_font_size(&"mono_font_size", &"RichTextLabel", 12)
	t.set_color(&"default_color", &"RichTextLabel", second)
	t.set_constant(&"line_separation", &"RichTextLabel", 3)
	return t

# --- Builders ----------------------------------------------------------------

static func col(parent: Node = null, gap: int = 8) -> VBoxContainer:
	var box: VBoxContainer = VBoxContainer.new()
	box.add_theme_constant_override("separation", gap)
	if parent != null:
		parent.add_child(box)
	return box

static func row(parent: Node = null, gap: int = 8) -> HBoxContainer:
	var box: HBoxContainer = HBoxContainer.new()
	box.add_theme_constant_override("separation", gap)
	if parent != null:
		parent.add_child(box)
	return box

static func flow(parent: Node, gap: int = 6) -> HFlowContainer:
	var box: HFlowContainer = HFlowContainer.new()
	box.add_theme_constant_override("h_separation", gap)
	box.add_theme_constant_override("v_separation", gap)
	parent.add_child(box)
	return box

static func grid(parent: Node, columns: int, gap: int = 3) -> GridContainer:
	var box: GridContainer = GridContainer.new()
	box.columns = columns
	box.add_theme_constant_override("h_separation", gap)
	box.add_theme_constant_override("v_separation", gap)
	parent.add_child(box)
	return box

static func wide(node: Control) -> Control:
	node.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	return node

static func gap(parent: Node) -> void:
	var space: Control = Control.new()
	space.mouse_filter = Control.MOUSE_FILTER_IGNORE
	space.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	parent.add_child(space)

static func label(parent: Node, text: String, look: StringName = &"", wrap: bool = false) -> Label:
	var lbl: Label = Label.new()
	lbl.text = text
	lbl.theme_type_variation = look
	if look in [&"RfKey", &"RfChip", &"RfLevel"]:
		lbl.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	if wrap:
		lbl.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
		lbl.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	if parent != null:
		parent.add_child(lbl)
	return lbl

## Buttons never take the keyboard, so Space and the walking keys keep working after a click.
static func button(parent: Node, text: String, pressed: Callable, look: StringName = &"", line: String = "") -> Button:
	var b: Button = Button.new()
	b.text = text
	b.focus_mode = Control.FOCUS_NONE
	b.theme_type_variation = look
	if look == &"" or look == &"RfPrimary":
		b.custom_minimum_size.y = 30.0
	b.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	if not line.is_empty():
		b.icon = line_icon(line)
		b.expand_icon = false
	b.pressed.connect(func() -> void:
		AudioDirector.play_ui_click()
		pressed.call()
	)
	if parent != null:
		parent.add_child(b)
	return b

static func icon_button(parent: Node, line: String, tip: String, pressed: Callable, side: Vector2 = Vector2(28.0, 28.0), px: int = 18, look: StringName = &"RfIcon") -> Button:
	var b: Button = button(parent, "", pressed, look, line)
	b.custom_minimum_size = side
	b.icon_alignment = HORIZONTAL_ALIGNMENT_CENTER
	b.add_theme_constant_override("icon_max_width", px)
	b.tooltip_text = tip
	return b

static func picture(parent: Node, tex: Texture2D, px: float, look: String = "") -> TextureRect:
	var rect: TextureRect = TextureRect.new()
	rect.texture = tex
	rect.expand_mode = TextureRect.EXPAND_IGNORE_SIZE
	rect.stretch_mode = TextureRect.STRETCH_KEEP_ASPECT_CENTERED
	rect.custom_minimum_size = Vector2(px, px)
	rect.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	rect.texture_filter = CanvasItem.TEXTURE_FILTER_LINEAR_WITH_MIPMAPS
	rect.mouse_filter = Control.MOUSE_FILTER_IGNORE
	if not look.is_empty():
		tint(rect, look)
	parent.add_child(rect)
	return rect

## Colours a line icon with a theme role, also after F10.
static func tint(item: CanvasItem, role: String) -> void:
	item.set_meta(&"tint", role)
	item.self_modulate = c(role)
	if item is Control and not item.has_meta(&"tint_on"):
		item.set_meta(&"tint_on", true)
		(item as Control).theme_changed.connect(func() -> void:
			if item.has_meta(&"tint"):
				item.self_modulate = c(str(item.get_meta(&"tint")))
		)

static func slot(parent: Node, px: float, art: Texture2D = null, tip: String = "") -> Button:
	var s: Button = Slot.new()
	s.custom_minimum_size = Vector2(px, px)
	s.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	s.size_flags_horizontal = Control.SIZE_SHRINK_BEGIN
	s.texture_filter = CanvasItem.TEXTURE_FILTER_LINEAR_WITH_MIPMAPS
	s.set("art", art)
	s.tooltip_text = tip
	parent.add_child(s)
	return s

static func bar(parent: Node, role: String, height: float) -> Control:
	var b: Control = Bar.new()
	b.set("role", role)
	b.custom_minimum_size = Vector2(20.0, height)
	b.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	b.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	parent.add_child(b)
	return b

static func toggle(parent: Node, on: bool, changed: Callable) -> Button:
	var s: Button = Switch.new()
	s.button_pressed = on
	s.toggled.connect(changed)
	parent.add_child(s)
	return s

static func rule(parent: Node) -> void:
	parent.add_child(HSeparator.new())

static func search(parent: Node, text: String, changed: Callable) -> LineEdit:
	var e: LineEdit = LineEdit.new()
	e.placeholder_text = text
	e.clear_button_enabled = false
	e.custom_minimum_size.y = 30.0
	e.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	e.text_changed.connect(changed)
	parent.add_child(e)
	return e

static func slider(parent: Node, low: float, high: float, step: float, changed: Callable) -> HSlider:
	var s: HSlider = HSlider.new()
	s.min_value = low
	s.max_value = high
	s.step = step
	s.focus_mode = Control.FOCUS_NONE
	s.scrollable = false
	s.custom_minimum_size.y = 18.0
	s.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	s.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	s.value_changed.connect(changed)
	parent.add_child(s)
	return s

static func scroll(parent: Node, height: float) -> VBoxContainer:
	var s: ScrollContainer = ScrollContainer.new()
	s.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	s.custom_minimum_size.y = height
	s.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	parent.add_child(s)
	var box: VBoxContainer = col(s, 0)
	box.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	return box

## A row of tabs with the line below. `defs`: [[id, text], ...]. Returns id -> Button.
static func tabs(parent: Node, defs: Array, chosen: Callable, look: StringName = &"RfTab") -> Dictionary:
	var seg: bool = look == &"RfSeg"
	var line: Control = flow(parent, 5) if seg else null
	if not seg:
		var holder: VBoxContainer = col(parent, 0)
		line = row(holder, 0)
		rule(holder)
	var out: Dictionary = {}
	for def: Array in defs:
		var id: Variant = def[0]
		var b: Button = button(line, str(def[1]), func() -> void: chosen.call(id), look)
		b.toggle_mode = true
		out[id] = b
	return out

## Marks one tab. The buttons are toggles, so a click must not switch the active one off.
static func pick(buttons: Dictionary, id: Variant) -> void:
	for key: Variant in buttons:
		(buttons[key] as Button).set_pressed_no_signal(key == id)

## A list row. With `clicked` it reacts to the mouse.
static func item(parent: Node, selected: bool = false, clicked: Callable = Callable()) -> HBoxContainer:
	var panel: PanelContainer = PanelContainer.new()
	panel.theme_type_variation = &"RfRowOn" if selected else &"RfRow"
	panel.mouse_filter = Control.MOUSE_FILTER_PASS
	parent.add_child(panel)
	if clicked.is_valid():
		if not selected:
			panel.mouse_entered.connect(func() -> void: panel.theme_type_variation = &"RfRowHover")
			panel.mouse_exited.connect(func() -> void: panel.theme_type_variation = &"RfRow")
		panel.gui_input.connect(func(ev: InputEvent) -> void:
			var mb: InputEventMouseButton = ev as InputEventMouseButton
			if mb != null and mb.pressed and mb.button_index == MOUSE_BUTTON_LEFT:
				AudioDirector.play_ui_click()
				clicked.call()
		)
	return row(panel, 10)

## Bold name with a muted line below it.
static func name_block(parent: Node, title: String, sub: String) -> VBoxContainer:
	var box: VBoxContainer = col(parent, 1)
	box.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	box.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	var top: Label = label(box, title, &"RfStrong")
	top.text_overrun_behavior = TextServer.OVERRUN_TRIM_ELLIPSIS
	if not sub.is_empty():
		var low: Label = label(box, sub, &"RfMuted")
		low.text_overrun_behavior = TextServer.OVERRUN_TRIM_ELLIPSIS
	return box

## One setting: text on the left, the control on the right.
static func option(parent: Node, text: String, note: String = "") -> HBoxContainer:
	var line: HBoxContainer = row(parent, 12)
	line.custom_minimum_size.y = 32.0
	var box: VBoxContainer = col(line, 0)
	box.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	box.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	label(box, text)
	if not note.is_empty():
		label(box, note, &"RfMuted")
	rule(parent)
	return line

## Small interface choices of this computer: radar size, chat on or off, folded quest list.
static func pref(key: String, fallback: Variant) -> Variant:
	var cfg: ConfigFile = ConfigFile.new()
	return cfg.get_value("ui", key, fallback) if cfg.load(ThemeManager.FX_CONFIG_PATH) == OK else fallback

static func set_pref(key: String, value: Variant) -> void:
	var cfg: ConfigFile = ConfigFile.new()
	cfg.load(ThemeManager.FX_CONFIG_PATH) # Keeps the other choices.
	cfg.set_value("ui", key, value)
	cfg.save(ThemeManager.FX_CONFIG_PATH)

static func clear(box: Node) -> void:
	for ch: Node in box.get_children():
		box.remove_child(ch)
		ch.queue_free()

static func hud_panel(parent: Node, node_name: String, width: float) -> PanelContainer:
	var panel: PanelContainer = PanelContainer.new()
	panel.name = node_name
	panel.theme_type_variation = &"RfHud"
	panel.custom_minimum_size.x = width
	panel.mouse_force_pass_scroll_events = false
	parent.add_child(panel)
	return panel

static func pad(parent: Node, left: int, top: int, right: int, bottom: int) -> MarginContainer:
	var m: MarginContainer = MarginContainer.new()
	m.add_theme_constant_override("margin_left", left)
	m.add_theme_constant_override("margin_top", top)
	m.add_theme_constant_override("margin_right", right)
	m.add_theme_constant_override("margin_bottom", bottom)
	parent.add_child(m)
	return m

## A window as in the mockup: header with icon, title, key and close button, then a body and an optional footer.
## Result: panel, title (Label), key (Label), body (VBoxContainer), foot (HBoxContainer), close (Button).
## `home` is the first place on screen: positive from the left/top, negative from the right/bottom, 0 = centre.
static func window(parent: Node, node_name: String, line: String, title: String, width: float, home: Vector2 = Vector2.ZERO, footer: bool = true) -> Dictionary:
	var panel: PanelContainer = PanelContainer.new()
	panel.name = node_name
	panel.theme_type_variation = &"RfWindow"
	panel.custom_minimum_size.x = width
	panel.mouse_force_pass_scroll_events = false
	panel.visible = false
	panel.set_meta(&"home", home)
	parent.add_child(panel)
	var stack: VBoxContainer = col(panel, 0)
	var head: MarginContainer = pad(stack, 15, 0, 8, 0)
	head.name = "WindowHeader"
	head.custom_minimum_size.y = HEAD
	head.draw.connect(func() -> void:
		var tone: Color = c("accent_active", 0.17)
		var none: Color = c("accent_active", 0.0)
		var s: Vector2 = head.size
		head.draw_polygon(PackedVector2Array([Vector2(10.0, 1.0), Vector2(s.x * 0.6, 1.0), Vector2(s.x * 0.6, s.y), Vector2(1.0, s.y), Vector2(1.0, 10.0)]), PackedColorArray([tone, none, none, tone, tone]))
		head.draw_rect(Rect2(1.0, s.y - 1.0, s.x - 2.0, 1.0), c("border_hairline"))
		head.draw_rect(Rect2(15.0, 12.0, 3.0, 18.0), c("accent_active"))
	)
	var bar_row: HBoxContainer = row(head, 10)
	var space: Control = Control.new()
	space.custom_minimum_size.x = 3.0
	space.mouse_filter = Control.MOUSE_FILTER_IGNORE
	bar_row.add_child(space)
	symbol(bar_row, line, 19.0)
	var title_lbl: Label = label(bar_row, title, &"RfTitle")
	var key_lbl: Label = label(bar_row, "", &"RfKey")
	key_lbl.visible = false
	gap(bar_row)
	var extra: HBoxContainer = row(bar_row, 8)
	var close: Button = icon_button(bar_row, "x", "Close", func() -> void: panel.visible = false)
	var body: VBoxContainer = col(pad(stack, 14, 12, 14, 12), 10)
	var out: Dictionary = {"panel": panel, "title": title_lbl, "key": key_lbl, "extra": extra, "close": close, "body": body}
	if footer:
		rule(stack)
		out["foot"] = row(pad(stack, 14, 9, 14, 9), 10)
	# World names are not drawn behind a window (world_text.gd).
	panel.add_to_group(&"rf_window")
	return out

static func set_key(win: Dictionary, text: String) -> void:
	var lbl: Label = win["key"]
	lbl.text = text
	lbl.visible = not text.is_empty()

## Height follows the content again after a list was rebuilt. Wrapped text knows its height only a frame later, so twice.
static func fit(panel: Control) -> void:
	if panel == null or not panel.is_inside_tree():
		return
	panel.reset_size.call_deferred()
	if not panel.get_tree().process_frame.is_connected(panel.reset_size):
		panel.get_tree().process_frame.connect(panel.reset_size, CONNECT_ONE_SHOT)

## A window stays at its first place until the player drags it (`moved`), and it never leaves the screen.
static func place(panel: Control, room: Vector2) -> void:
	if not panel.has_meta(&"moved"):
		var home: Vector2 = panel.get_meta(&"home", Vector2.ZERO)
		var free: Vector2 = room - panel.size
		panel.position = Vector2(
			free.x * 0.5 if home.x == 0.0 else (home.x if home.x > 0.0 else free.x + home.x),
			free.y * 0.42 if home.y == 0.0 else (home.y if home.y > 0.0 else free.y + home.y)
		).round()
	panel.position = keep_inside(panel, panel.position, room)

static func keep_inside(panel: Control, at: Vector2, room: Vector2) -> Vector2:
	return Vector2(clampf(at.x, 8.0, maxf(8.0, room.x - panel.size.x - 8.0)), clampf(at.y, 8.0, maxf(8.0, room.y - panel.size.y - 8.0)))

## Header drag for the windows that live on their own layer (settings, sky, session, travel).
static func draggable(panel: Control) -> void:
	var grip: Array[Vector2] = []
	panel.gui_input.connect(func(ev: InputEvent) -> void:
		var room: Vector2 = (panel.get_parent() as Control).size
		if ev is InputEventMouseButton and (ev as InputEventMouseButton).button_index == MOUSE_BUTTON_LEFT:
			grip.clear()
			if (ev as InputEventMouseButton).pressed and (ev as InputEventMouseButton).position.y <= HEAD:
				grip.append((ev as InputEventMouseButton).position)
		elif ev is InputEventMouseMotion and not grip.is_empty():
			panel.set_meta(&"moved", true)
			panel.position = keep_inside(panel, panel.position + (ev as InputEventMouseMotion).position - grip[0], room)
	)
	var settle: Callable = func() -> void:
		if panel.visible:
			place(panel, (panel.get_parent() as Control).size)
	panel.resized.connect(settle)
	panel.visibility_changed.connect(func() -> void:
		settle.call()
		fit(panel)
	)

static func root(layer: CanvasLayer, node_name: String) -> Control:
	var r: Control = Control.new()
	r.name = node_name
	r.mouse_filter = Control.MOUSE_FILTER_IGNORE
	r.theme = theme()
	layer.add_child(r)
	ThemeManager.theme_changed.connect(func(_id: String, _tok: Dictionary) -> void: r.theme = theme())
	ThemeManager.race_changed.connect(func(_id: String) -> void: r.theme = theme())
	r.get_viewport().size_changed.connect(func() -> void: fill(r))
	fill(r)
	return r

## Fills the window and follows the interface scale.
static func fill(r: Control) -> void:
	var view: Vector2 = r.get_viewport().get_visible_rect().size
	if view.x <= 0.0 or view.y <= 0.0:
		return
	var s: float = ThemeManager.compute_hud_scale(view)
	r.scale = Vector2(s, s)
	r.size = view / s
