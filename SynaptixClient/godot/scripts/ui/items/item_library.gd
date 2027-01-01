extends RefCounted
## What the client knows about an item, by server table and row: name, icon, tooltip facts. All from the
## original files (`_claude_ui_lobby_drop/wave6/data`, `items/resolve.py`). Loaded once, at first use.

## A test points this at the data in its own folder.
static var dir: String = "res://assets/generated/sprites/items_data/"
const NAMES: String = "res://assets/generated/item_names_server.json"
const SHEETS: String = "res://assets/generated/"
const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")
const Text: GDScript = preload("res://scripts/ui/text.gd")

static var _data: Dictionary = {}
static var _names: Dictionary = {}
static var _icons: Dictionary = {}
static var _texts: Array = []
static var _labels: Dictionary = {}
static var _columns: Array = []
static var _frames: Dictionary = {}
static var _cache: Dictionary = {}

static func _read(path: String) -> Dictionary:
	var parsed: Variant = JSON.parse_string(FileAccess.get_file_as_string(path))
	return parsed as Dictionary if parsed is Dictionary else {}

static var _extra: Dictionary = {}
static var _task: int = -1

## Reads the data in the background, so that the first tooltip does not stop the picture. Call it early.
static func warm() -> void:
	if _data.is_empty() and _task < 0:
		_task = WorkerThreadPool.add_task(_load)

static func ensure() -> bool:
	if _task >= 0:
		WorkerThreadPool.wait_for_task_completion(_task)
		_task = -1
	if _data.is_empty():
		_load()
	return not _data.is_empty()

static func _load() -> void:
	var data: Dictionary = _read(dir + "item_data.json")
	var texts: Dictionary = _read(dir + "item_texts.json")
	_names = _read(NAMES).get("tables", {})
	_icons = _read(dir + "item_icons.json").get("tables", {})
	_texts = texts.get("strings", [])
	_labels = texts.get("labels", {})
	_columns = data.get("columns", [])
	_extra = _read(dir + "item_extra.json")
	var tables: Dictionary = data.get("tables", {})
	for entry: Dictionary in _read(SHEETS + "sprites/sprite_catalog.json").get("items", []):
		if str(entry.get("id", "")) in ["en_ph_item"]:
			for frame: Dictionary in entry.get("frames", []):
				_frames["%s:%d:%d" % [entry["id"], int(frame["action"]), int(frame["frame"])]] = frame
	_data = tables # Last: everything else is in place when this is seen.

## A part of an original sprite sheet. `part` is inside the frame; empty = the whole frame.
static func sprite(sheet: String, action: int, frame: int, part: Rect2 = Rect2()) -> Texture2D:
	if not ensure():
		return null
	var key: String = "%s:%d:%d:%s" % [sheet, action, frame, part]
	if _cache.has(key):
		return _cache[key]
	var f: Dictionary = _frames.get("%s:%d:%d" % [sheet, action, frame], {})
	if f.is_empty():
		return null
	var tex: AtlasTexture = AtlasTexture.new()
	tex.atlas = load(SHEETS + str(f["sheet_rel"]))
	var whole: Rect2 = Rect2(float(f["x"]), float(f["y"]), float(f["w"]), float(f["h"]))
	tex.region = whole if part.size == Vector2.ZERO else Rect2(whole.position + part.position, part.size)
	tex.filter_clip = true
	_cache[key] = tex
	return tex

static func label(id: String) -> String:
	ensure()
	return str(_labels.get(id, id))

static func exists(table: int, row: int) -> bool:
	return ensure() and _data.has(str(table)) and row >= 0 and row < (_data[str(table)] as Array).size()

static func name_of(table: int, row: int) -> String:
	ensure()
	var list: Array = _names.get(str(table), [])
	var text: String = str(list[row]) if row >= 0 and row < list.size() else ""
	return text if not text.is_empty() else Text.t("item.unknown", {"table": table, "row": row})

## The original picture, or null: a few items have none (default body parts, some coupons).
static func icon(table: int, row: int) -> Texture2D:
	ensure()
	var rows: Array = _icons.get(str(table), [])
	if row < 0 or row >= rows.size() or rows[row] == null:
		return null
	var page: int = int(rows[row][0])
	var index: int = int(rows[row][1])
	var f: Dictionary = _frames.get("en_ph_item:0:%d" % page, {})
	if f.is_empty():
		return null
	var cols: int = int(f["w"]) / 64
	return sprite("en_ph_item", 0, page, Rect2(float(index % cols) * 64.0, float(index / cols) * 64.0, 64.0, 64.0))

## Column name to value; texts already resolved.
static func facts(table: int, row: int) -> Dictionary:
	if not exists(table, row):
		return {}
	var values: Array = _data[str(table)][row]
	var out: Dictionary = {}
	for i: int in range(_columns.size()):
		var key: String = str(_columns[i])
		if key in ["type", "race", "hand", "mastery_a", "mastery_b", "desc"]:
			out[key] = str(_texts[int(values[i])])
		else:
			out[key] = int(values[i])
	return out

## Name colour of the original: by the grade of weapons and armour.
static func colour(table: int, row: int) -> Color:
	return Kit.grade(int(facts(table, row).get("grade", 0)))

## Talics are the resources `Keen Talic` (row 20) to `Restoration Talic` (row 33), in socket value order.
static func talic_row(talic: int) -> int:
	return 20 + talic

static func sockets(upgrade: int) -> int:
	return mini((upgrade >> 28) & 0x0F, 7)

## The talics in the item, by the rule of the server (`GetItemUpgedLv`): up to the first empty socket; 0 = none.
static func talics(upgrade: int) -> PackedInt32Array:
	var out: PackedInt32Array = []
	if upgrade == 0:
		return out
	for i: int in range(7):
		var t: int = (upgrade >> (4 * i)) & 0x0F
		if t == 0x0F:
			break
		out.append(t)
	return out

## What the talics add, as a share of the base value: Keen raises attack, Favor raises defence.
static func bonus(table: int, upgrade: int) -> Dictionary:
	ensure()
	var out: Dictionary = {"attack": 0.0, "defence": 0.0}
	if table > 7:
		return out
	var set_in: PackedInt32Array = talics(upgrade)
	for pair: Array in [["attack", 0], ["defence", 5]]:
		var count: int = set_in.count(int(pair[1]))
		var steps: Array = _extra.get(pair[0], [])
		if count > 0 and count <= steps.size():
			out[pair[0]] = float(steps[count - 1])
	return out

## Facts with attack, force attack and defence as they are with the talics.
static func upgraded_facts(table: int, row: int, upgrade: int) -> Dictionary:
	var f: Dictionary = facts(table, row)
	if f.is_empty():
		return f
	var add: Dictionary = bonus(table, upgrade)
	for key: String in ["atk_min", "atk_max", "force_min", "force_max"]:
		f[key] = int(float(f[key]) * (1.0 + float(add["attack"])) + 0.001)
	f["def"] = int(float(f["def"]) * (1.0 + float(add["defence"])) + 0.001)
	return f

## How the original writes an effect value (`sub_622D00`): factor, decimals, percent sign.
const EFFECT_FORM: Dictionary = {1: [100.0, 0, true], 2: [100.0, 0, true], 3: [1.0, 0, false], 4: [1.0, 0, false], 5: [100.0, 0, true], 6: [100.0, 0, true], 7: [100.0, 0, true], 8: [1.0, 0, false], 12: [1.0, 1, false], 14: [0.5, 0, true], 15: [100.0, 0, true], 16: [100.0, 0, true], 17: [100.0, 1, false], 18: [100.0, 1, false], 19: [1.0, 1, false], 20: [1.0, 0, false], 21: [100.0, 0, true], 22: [100.0, 0, true], 23: [100.0, 0, true], 24: [1.0, 0, false], 25: [0.001, 1, false], 26: [1.0, 0, false], 27: [-1.0, 0, true], 28: [1.0, 1, true], 29: [1.0, 0, false], 30: [100.0, 0, true], 31: [100.0, 0, true], 32: [1.0, 0, true], 33: [0.001, 1, false], 34: [0.001, 1, false], 35: [0.001, 1, false]}

## One effect as the player reads it; "" for a code without a known text.
static func effect_text(code: int, value: float) -> String:
	var key: String = "effect.%d" % code
	if not Text.has(key):
		return ""
	var form: Array = EFFECT_FORM.get(code, [])
	if form.is_empty():
		return Text.t(key) # Stealth, Detect and the like carry no number.
	var shown: float = value * float(form[0])
	# The two "exchange" lines take the bare number.
	if code == 17 or code == 18:
		return Text.t(key, {"value": "%.1f" % shown})
	var number: String = "%.1f" % absf(shown) if int(form[1]) == 1 else str(int(absf(shown) + 0.001))
	return Text.t(key, {"value": "%s%s%s" % ["+" if shown > 0.0 else "-", number.trim_suffix(".0"), "%" if bool(form[2]) else ""]})

## The special effects of an item as `[code, value]`.
static func effects(table: int, row: int) -> Array:
	ensure()
	return (_extra.get("effects", {}).get(str(table), {}) as Dictionary).get(str(row), [])

## The sets an item belongs to: `{parts: [[table, row]], steps: [[pieces, effects]], effects: [[code, value]]}`.
static func sets(table: int, row: int) -> Array:
	ensure()
	var all: Array = _extra.get("sets", [])
	return (_extra.get("set_of", {}).get("%d:%d" % [table, row], []) as Array).map(func(i: Variant) -> Dictionary: return all[int(i)])

## How many pieces of a set are among `worn` items; each worn item counts once.
static func worn_pieces(set_entry: Dictionary, worn: Array) -> int:
	var pool: Array = worn.map(func(item: Dictionary) -> String: return "%d:%d" % [int(item["table_code"]), int(item["item_index"])])
	var count: int = 0
	for part: Array in set_entry["parts"]:
		var at: int = pool.find("%d:%d" % [int(str(part[0])), int(part[1])])
		if at >= 0:
			pool.remove_at(at)
			count += 1
	return count

## 1 can be traded, 0 cannot, -1 the data does not say.
static func tradable(table: int, row: int) -> int:
	ensure()
	var key: String = str(table)
	if not (_extra.get("trade_known", []) as Array).has(key):
		return -1
	return 0 if (_extra["no_trade"][key] as Array).has(float(row)) else 1
