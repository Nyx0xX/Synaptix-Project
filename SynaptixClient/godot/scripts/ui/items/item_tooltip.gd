extends HBoxContainer
## The item tooltip, in the order of the original builder (`sub_62D650` and its siblings) with its own labels
## (`NDLanguage.edf`). Up to three panes: the item, then the worn item(s) it compares with.
##
## `ctx` says who is looking, so unmet requirements turn red: `{level, usable_bit, mastery: {name: value}}`,
## and `prices: {name: value}` only where a shop knows them. Missing keys are not judged.

const Items: GDScript = preload("res://scripts/ui/items/item_library.gd")
const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")
const Text: GDScript = preload("res://scripts/ui/text.gd")
const WIDTH: float = 250.0

func _init() -> void:
	name = "ItemTooltip"
	mouse_filter = Control.MOUSE_FILTER_IGNORE
	add_theme_constant_override(&"separation", 8)

func show_item(item: Dictionary, worn: Array = [], ctx: Dictionary = {}) -> void:
	for child: Node in get_children():
		remove_child(child)
		child.queue_free()
	# The item itself says how it differs from what is worn in its place (base values of the table).
	var versus: Dictionary = {}
	if not worn.is_empty() and int(worn[0]["table_code"]) == int(item["table_code"]):
		versus = Items.upgraded_facts(int(worn[0]["table_code"]), int(worn[0]["item_index"]), int(worn[0].get("upgrade", 0x0FFFFFFF)))
	_pane(item, ctx, "", versus)
	for other: Dictionary in worn.slice(0, 2):
		_pane(other, ctx, Text.t("item.worn_now"))
	reset_size()

func _pane(item: Dictionary, ctx: Dictionary, head: String, versus: Dictionary = {}) -> void:
	var table: int = int(item["table_code"])
	var row: int = int(item["item_index"])
	var f: Dictionary = Items.upgraded_facts(table, row, int(item.get("upgrade", 0x0FFFFFFF)))
	var panel: PanelContainer = PanelContainer.new()
	panel.mouse_filter = Control.MOUSE_FILTER_IGNORE
	var back: StyleBoxFlat = StyleBoxFlat.new()
	back.bg_color = Color(Kit.c("surface"), 0.97)
	back.border_color = Kit.c("border_accent")
	back.set_border_width_all(1)
	back.set_content_margin_all(10.0)
	panel.add_theme_stylebox_override(&"panel", back)
	panel.custom_minimum_size.x = WIDTH
	panel.size_flags_vertical = Control.SIZE_SHRINK_BEGIN
	add_child(panel)
	var body: VBoxContainer = Kit.col(panel, 3)
	if not head.is_empty():
		Kit.label(body, head, &"RfMuted")

	var top: HBoxContainer = Kit.row(body, 9)
	var picture: TextureRect = TextureRect.new()
	picture.texture = Items.icon(table, row)
	if picture.texture == null:
		Kit.show_pic(picture, "relic" if table <= 10 else "coin")
	picture.expand_mode = TextureRect.EXPAND_IGNORE_SIZE
	picture.custom_minimum_size = Vector2(48.0, 48.0)
	top.add_child(picture)
	var names: VBoxContainer = Kit.col(top, 1)
	names.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	var upgrade: int = int(item.get("upgrade", 0x0FFFFFFF))
	var equipment: bool = table <= 7
	var level_up: int = Items.talics(upgrade).size() if equipment else 0
	var title: Label = Kit.label(names, ("+%d " % level_up if level_up > 0 else "") + Items.name_of(table, row), &"", true)
	title.add_theme_color_override(&"font_color", Items.colour(table, row))
	title.custom_minimum_size.x = WIDTH - 80.0
	if f.is_empty():
		Kit.label(body, Text.t("item.no_data"), &"RfMuted")
		return
	if not str(f["type"]).is_empty():
		_line(body, "type", str(f["type"]))

	var level: int = int(f["level"])
	if level > 0:
		var top_level: int = int(f["level_max"])
		var mine: int = int(ctx.get("level", -1))
		var short: bool = mine >= 0 and (mine < level or (top_level > 0 and mine > top_level))
		_line(body, "level", str(level) if top_level < 0 else "%d - %d" % [level, top_level], short)
	if not str(f["hand"]).is_empty():
		_line(body, "hand", str(f["hand"]))
	if not str(f["race"]).is_empty():
		var bit: int = int(ctx.get("usable_bit", -1))
		_line(body, "race", str(f["race"]), bit >= 0 and int(f["usable"]) & (1 << bit) == 0)

	var add: Dictionary = Items.bonus(table, upgrade)
	var grade: int = int(f["grade"])
	if grade > 0: # Grades 7 and 8 share their green: the number tells them apart.
		_row(body, Text.t("item.grade"), str(grade), false)
	# Worn and bag equipment carry their durability (or ammunition) in `amount`.
	if int(f["dur"]) > 0:
		_line(body, "ammo" if table == 10 else "durability", "%d / %d" % [int(item.get("amount", f["dur"])), int(f["dur"])])
	if int(f["atk_max"]) > 0:
		_delta(_raised(_line(body, "attack", "%d - %d" % [f["atk_min"], f["atk_max"]]), add["attack"]), f, versus, "atk_max")
	if int(f["force_max"]) > 0:
		_delta(_raised(_line(body, "force_attack", "%d - %d" % [f["force_min"], f["force_max"]]), add["attack"]), f, versus, "force_max")
	if int(f["def"]) > 0:
		_delta(_raised(_line(body, "defence", str(f["def"])), add["defence"]), f, versus, "def")
	var resists: PackedStringArray = []
	for pair: Array in [["res_f", "fire"], ["res_w", "water"], ["res_t", "terra"], ["res_a", "wind"]]:
		if int(f[pair[0]]) != 0:
			resists.append("%s %+d" % [Text.t("element." + pair[1]), f[pair[0]]])
	if not resists.is_empty():
		_row(body, Text.t("item.resistance"), " ".join(resists), false)
	var element: int = int(f["element"])
	if element >= 0 and element < 4:
		_line(body, "element", Text.t("element." + ["fire", "water", "terra", "wind"][element]))

	var masteries: Dictionary = ctx.get("mastery", {})
	for slot: Array in [["mastery_a", "value_a"], ["mastery_b", "value_b"]]:
		var need: String = str(f[slot[0]])
		if not need.is_empty():
			var short: bool = masteries.has(need) and int(masteries[need]) < int(f[slot[1]])
			_row(body, Text.t("item.skill_needed", {"label": Items.label("required_skill"), "skill": need}), str(f[slot[1]]), short)

	if equipment and Items.sockets(upgrade) > 0:
		_sockets(body, upgrade)

	for pair: Array in [["attack", "item.effect_attack"], ["defence", "item.effect_defence"]]:
		if float(add[pair[0]]) > 0.0:
			var effect: Label = Kit.label(body, Text.t(pair[1], {"percent": roundi(float(add[pair[0]]) * 100.0)}))
			effect.add_theme_color_override(&"font_color", Kit.c("status_ok"))
	var lines: PackedStringArray = []
	for pair: Array in Items.effects(table, row):
		var line: String = Items.effect_text(int(pair[0]), float(pair[1]))
		if not line.is_empty():
			lines.append(line)
	if not lines.is_empty():
		Kit.rule(body)
		Kit.label(body, Text.t("item.effects"), &"RfMuted")
		for line: String in lines:
			var effect_line: Label = Kit.label(body, line, &"", true)
			effect_line.name = "Effect"
			effect_line.custom_minimum_size.x = WIDTH - 22.0
			effect_line.add_theme_color_override(&"font_color", Kit.c("status_ok"))
	_set_bonus(body, table, row, ctx)
	var trade: int = Items.tradable(table, row)
	if trade >= 0:
		_row(body, Text.t("item.trade"), Text.t("item.trade_yes" if trade == 1 else "item.trade_no"), trade == 0)

	var prices: Dictionary = ctx.get("prices", {})
	for key: String in prices:
		_row(body, key, Kit.money(int(prices[key])), false)

	if not str(f["desc"]).is_empty():
		Kit.rule(body)
		var text: Label = Kit.label(body, str(f["desc"]), &"RfMuted", true)
		text.custom_minimum_size.x = WIDTH - 22.0

## Sockets as the talic pictures, then each talic with how often it sits in the item.
func _sockets(body: VBoxContainer, upgrade: int) -> void:
	Kit.rule(body)
	var set_in: PackedInt32Array = Items.talics(upgrade)
	Kit.label(body, "%s %d / %d" % [Items.label("upgrade"), set_in.size(), Items.sockets(upgrade)], &"RfMuted")
	var line: HBoxContainer = Kit.row(body, 3)
	for i: int in range(Items.sockets(upgrade)):
		var cell: TextureRect = TextureRect.new()
		cell.expand_mode = TextureRect.EXPAND_IGNORE_SIZE
		cell.custom_minimum_size = Vector2(24.0, 24.0)
		if i < set_in.size():
			cell.texture = Items.icon(18, Items.talic_row(set_in[i]))
		else:
			cell.draw.connect(func() -> void: cell.draw_rect(Rect2(Vector2.ZERO, cell.size), Kit.c("border_strong"), false, 1.0))
		line.add_child(cell)
	var counts: Dictionary = {}
	for t: int in set_in:
		counts[t] = int(counts.get(t, 0)) + 1
	for t: int in counts:
		_row(body, Items.name_of(18, Items.talic_row(t)), Text.t("item.times", {"count": counts[t]}), false)

## The set of this item: pieces (worn ones bright) and what each number of pieces gives (reached ones green).
## An item can be in several sets; the one with most worn pieces is shown.
func _set_bonus(body: VBoxContainer, table: int, row: int, ctx: Dictionary) -> void:
	var worn: Array = ctx.get("worn", [])
	var best: Dictionary = {}
	for entry: Dictionary in Items.sets(table, row):
		if best.is_empty() or Items.worn_pieces(entry, worn) > Items.worn_pieces(best, worn):
			best = entry
	if best.is_empty():
		return
	var have: int = Items.worn_pieces(best, worn)
	Kit.rule(body)
	Kit.label(body, "%s  %d / %d" % [Text.t("item.set"), have, (best["parts"] as Array).size()], &"RfMuted")
	var left: Array = worn.map(func(item: Dictionary) -> String: return "%d:%d" % [int(item["table_code"]), int(item["item_index"])])
	for part: Array in best["parts"]:
		var piece: Label = Kit.label(body, Items.name_of(int(str(part[0])), int(part[1])), &"RfMuted", true)
		piece.custom_minimum_size.x = WIDTH - 22.0
		var at: int = left.find("%d:%d" % [int(str(part[0])), int(part[1])])
		if at >= 0:
			left.remove_at(at)
			piece.add_theme_color_override(&"font_color", Kit.c("status_ok"))
	var shown: int = 0
	for step: Array in best["steps"]:
		var upto: int = mini(int(step[1]), (best["effects"] as Array).size())
		if upto <= shown:
			continue
		var head: Label = Kit.label(body, Text.t("item.set_pieces", {"count": int(step[0])}), &"RfStrong")
		head.name = "SetStep"
		for i: int in range(shown, upto):
			var pair: Array = best["effects"][i]
			var text: String = Items.effect_text(int(pair[0]), float(pair[1]))
			if text.is_empty():
				continue
			var bonus_line: Label = Kit.label(body, text, &"RfMuted", true)
			bonus_line.custom_minimum_size.x = WIDTH - 22.0
			if have >= int(step[0]):
				bonus_line.add_theme_color_override(&"font_color", Kit.c("status_ok"))
		shown = upto

## A value that the talics raised is green, as in the original.
func _raised(line: HBoxContainer, share: float) -> HBoxContainer:
	if share > 0.0:
		(line.get_child(1) as Label).add_theme_color_override(&"font_color", Kit.c("status_ok"))
	return line

## Better or worse than the worn item, with sign and colour.
func _delta(line: HBoxContainer, f: Dictionary, versus: Dictionary, key: String) -> void:
	if versus.is_empty() or int(f[key]) == int(versus[key]):
		return
	var change: int = int(f[key]) - int(versus[key])
	var mark: Label = Kit.label(line, "%+d" % change, &"RfNum")
	mark.name = "Delta"
	mark.add_theme_color_override(&"font_color", Kit.c("status_ok" if change > 0 else "status_danger"))

func _line(body: VBoxContainer, key: String, value: String, bad: bool = false) -> HBoxContainer:
	return _row(body, Items.label(key).trim_suffix(":"), value, bad)

func _row(body: VBoxContainer, key: String, value: String, bad: bool) -> HBoxContainer:
	var line: HBoxContainer = Kit.row(body, 10)
	var left: Label = Kit.label(line, key, &"RfMuted")
	left.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	var right: Label = Kit.label(line, value)
	if bad:
		left.add_theme_color_override(&"font_color", Kit.c("status_danger"))
		right.add_theme_color_override(&"font_color", Kit.c("status_danger"))
	return line
