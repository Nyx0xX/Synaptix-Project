extends "res://scripts/ui/kit/rf_slot.gd"
## The one item slot: give it an item and it draws picture, grade border, amount, upgrade level, lock, cooldown,
## "not for you", link and in-use marks from the theme tokens, and handles drag, drop and right click. Bag,
## equipment, shop, bank, trade, mail, auction, collection and hotbar use it.
##
## Rules of the original: grades 1 to 11 have a border, 10 and 11 a moving one (`GradeVisuals`). How it looks
## and moves is ours.

const Items: GDScript = preload("res://scripts/ui/items/item_library.gd")
const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")
const EdgeShader: Shader = preload("res://shaders/ui_grade_edge.gdshader")
## Seconds for one turn of the moving border, by grade.
const MOVING: Dictionary = {10: 1.5, 11: 1.35}

signal item_dropped(data: Dictionary)
signal right_clicked(screen_position: Vector2)

static var _edges: Dictionary = {}

var item: Dictionary = {}
## Makes the tooltip of this slot: `func() -> Control`. Without it the plain text is shown.
var tip: Callable = Callable()
var locked: bool = false: set = set_locked
var linked: bool = false: set = set_linked
var running: bool = false: set = set_running
## Says if a dragged item may go here: `func(data: Dictionary) -> bool`. Without it nothing drops.
var accepts: Callable = Callable()

var _drop_ok: bool = false
var _run_at: float = 0.0
var _level_of_grade: int = 0
var _moving: ColorRect = null

func _init() -> void:
	super()
	set_process(false)
	mouse_exited.connect(func() -> void:
		_drop_ok = false
		queue_redraw())
	theme_changed.connect(_retint)
	if not ThemeManager.theme_changed.is_connected(_on_theme):
		ThemeManager.theme_changed.connect(_on_theme)

## `{table_code, item_index, upgrade, amount, serial}`; empty clears the slot.
func set_item(value: Dictionary) -> void:
	item = value
	art = null
	line_art = false
	count_text = ""
	plus_text = ""
	_level_of_grade = 0
	if item.is_empty():
		_retint()
		return
	var table: int = int(item["table_code"])
	var row: int = int(item["item_index"])
	var picture: Texture2D = Items.icon(table, row)
	# A few items have no original picture: a plain sign, never an empty slot.
	line_art = picture == null
	art = picture if picture != null else Kit.line_icon("relic" if table <= 10 else "coin")
	var amount: int = int(item.get("amount", 1))
	# Equipment carries its durability in `amount`: a number on it would be read as a count.
	if amount > 1 and table > 9:
		count_text = str(amount)
	var level: int = Items.talics(int(item.get("upgrade", 0x0FFFFFFF))).size() if table <= 7 else 0
	if level > 0:
		plus_text = "+%d" % level
	_level_of_grade = int(Items.facts(table, row).get("grade", 0))
	_retint()

## One shared material per grade. The colour follows the theme.
static func _edge_material(g: int) -> ShaderMaterial:
	if not _edges.has(g):
		var mat: ShaderMaterial = ShaderMaterial.new()
		mat.shader = EdgeShader
		mat.set_shader_parameter("period", float(MOVING[g]))
		_edges[g] = mat
	var shared: ShaderMaterial = _edges[g]
	shared.set_shader_parameter("tone", Kit.grade(g))
	shared.set_shader_parameter("motion", 0.0 if ThemeManager.reduced_motion else 1.0)
	return shared

static func _on_theme(_id: String, _tokens: Dictionary) -> void:
	for g: int in _edges:
		_edge_material(g)

func _retint() -> void:
	grade = Kit.grade(_level_of_grade) if _level_of_grade > 0 else Color.TRANSPARENT
	var moving: bool = MOVING.has(_level_of_grade)
	if moving and _moving == null:
		_moving = ColorRect.new()
		_moving.mouse_filter = Control.MOUSE_FILTER_IGNORE
		_moving.set_anchors_preset(Control.PRESET_FULL_RECT)
		add_child(_moving)
	if _moving != null:
		_moving.visible = moving
		if moving:
			_moving.material = _edge_material(_level_of_grade)
	queue_redraw()

func set_linked(value: bool) -> void:
	linked = value
	queue_redraw()

func set_locked(value: bool) -> void:
	locked = value
	queue_redraw()

func set_running(value: bool) -> void:
	running = value
	set_process(value)
	queue_redraw()

func _process(delta: float) -> void:
	if not is_visible_in_tree():
		return
	_run_at = fmod(_run_at + (0.0 if ThemeManager.reduced_motion else delta * 0.8), 1.0)
	queue_redraw()

func _draw() -> void:
	super()
	var box: Rect2 = Rect2(Vector2.ZERO, size)
	var inner: Rect2 = box.grow(-2.0)
	if _level_of_grade == 8: # Same green as grade 7: a second line tells them apart.
		draw_rect(box.grow(-3.5), grade, false, 1.0)
	if locked:
		draw_rect(inner, Color(Kit.c("item_locked"), 0.30))
		draw_rect(inner, Kit.c("item_locked"), false, 1.0)
		# A slash as well, so that the colour is not the only sign.
		draw_line(inner.position, inner.end, Color(Kit.c("item_locked"), 0.9), 1.5, true)
	if _drop_ok:
		draw_rect(inner, Color(Kit.c("item_drop"), 0.28))
		draw_rect(inner, Kit.c("item_drop"), false, 2.0)
	if running:
		# A short run that circles the slot.
		var corners: PackedVector2Array = [inner.position, Vector2(inner.end.x, inner.position.y), inner.end, Vector2(inner.position.x, inner.end.y)]
		for i: int in range(6):
			var at: float = fmod(_run_at - float(i) * 0.03 + 1.0, 1.0) * 4.0
			var from: Vector2 = corners[int(at) % 4]
			var point: Vector2 = from.lerp(corners[(int(at) + 1) % 4], at - floorf(at))
			draw_rect(Rect2(point - Vector2(2.0, 2.0), Vector2(4.0, 4.0)), Color(Kit.c("item_running"), 1.0 - float(i) * 0.15))
		draw_rect(inner, Color(Kit.c("item_running"), 0.55), false, 1.0)
	if linked:
		var at: Vector2 = Vector2(size.x - 13.0, 2.0)
		draw_rect(Rect2(at, Vector2(11.0, 11.0)), Kit.c("accent_active"))
		draw_polyline([at + Vector2(3.0, 8.0), at + Vector2(8.0, 3.0), at + Vector2(4.0, 3.0), at + Vector2(8.0, 3.0), at + Vector2(8.0, 7.0)], Kit.c("on_accent"), 1.5)

## The item card for `rf_tip.gd`, which shows every hover text (the engine's own tooltips are switched off).
func rich_tip() -> Control:
	return tip.call() as Control if tip.is_valid() and not item.is_empty() else null

func _gui_input(event: InputEvent) -> void:
	var click: InputEventMouseButton = event as InputEventMouseButton
	if click != null and click.pressed and click.button_index == MOUSE_BUTTON_RIGHT and not item.is_empty():
		right_clicked.emit(get_global_mouse_position())
		accept_event()

func _get_drag_data(_at: Vector2) -> Variant:
	if item.is_empty() or locked:
		return null
	var ghost: TextureRect = TextureRect.new()
	ghost.texture = art
	ghost.expand_mode = TextureRect.EXPAND_IGNORE_SIZE
	ghost.size = size
	# The original centres the dragged icon on the pointer.
	var holder: Control = Control.new()
	holder.add_child(ghost)
	ghost.position = -size * 0.5
	set_drag_preview(holder)
	return {"t": "item", "item": item, "from": self}

func _can_drop_data(_at: Vector2, data: Variant) -> bool:
	var ok: bool = data is Dictionary and str((data as Dictionary).get("t", "")) == "item" and (data as Dictionary).get("from") != self and accepts.is_valid() and bool(accepts.call(data))
	if ok != _drop_ok:
		_drop_ok = ok
		queue_redraw()
	return ok

func _drop_data(_at: Vector2, data: Variant) -> void:
	_drop_ok = false
	queue_redraw()
	item_dropped.emit(data)

func _notification(what: int) -> void:
	if what == NOTIFICATION_DRAG_END and _drop_ok:
		_drop_ok = false
		queue_redraw()
