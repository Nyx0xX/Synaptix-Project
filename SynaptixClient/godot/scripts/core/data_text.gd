extends RefCounted
## Names and descriptions from the SynaptixData text tables (data/text, copied from SynaptixData/dist/client).
## A table is read on its first use. Everything that is missing gives "" or -1, so the UI can fall back.
## Rows are keyed by RecordId; the numbers the server sends are the tables' legacy_index.

const DIR: String = "res://data/text"
## Interface locale -> the folder of its tables. English uses the en-ph tables as its source.
const LOCALE_DIRS: Dictionary = {"en": "en-ph"}
const HEADER_SIZE: int = 23
const MAX_UNPACKED: int = 64 * 1024 * 1024
## The server's item table codes, in order.
const ITEM_TABLES: Array[String] = [
	"UpperItem", "LowerItem", "GauntletItem", "ShoeItem", "HelmetItem", "ShieldItem", "WeaponItem", "CloakItem",
	"RingItem", "AmuletItem", "BulletItem", "MakeToolItem", "BagItem", "PotionItem", "FaceItem", "ForceItem",
	"BatteryItem", "OreItem", "ResourceItem", "AnimusItem", "UnitKeyItem", "BootyItem", "MapItem", "TownItem",
	"BattleDungeonItem", "GuardTowerItem", "TrapItem", "SiegeKitItem", "TicketItem", "EventItem", "RecoveryItem",
	"BoxItem", "FireCracker", "UnmannedMiner", "RadarItem", "NPCLinkItem", "CouponItem"]

static var _lock: Mutex = Mutex.new()  # both caches below are filled under it
static var _task: int = -1
static var _strings: Dictionary = {}  # "folder/table" -> {record_id: {field: text}}
static var _index: Dictionary = {}  # table -> {str(legacy_index): record_id}, from data/text/index.json


static func text(table: String, record_id: int, field: String, locale: String = "en") -> String:
	var rows: Dictionary = _table(str(LOCALE_DIRS.get(locale, locale)) + "/" + table)
	return str(rows.get(record_id, {}).get(field, ""))


static func record_id(table: String, legacy_index: int) -> int:
	_lock.lock()
	if _index.is_empty():
		var parsed: Variant = JSON.parse_string(FileAccess.get_file_as_string(DIR + "/index.json"))
		_index = parsed if parsed is Dictionary else {"": {}}
	var index: Dictionary = _index
	_lock.unlock()
	return int((index.get(table, {}) as Dictionary).get(str(legacy_index), -1))


## Reads the item tables on a worker thread, so that the first tooltip does not stop the game.
static func preload_tables(locale: String = "en") -> void:
	if _task != -1 and not WorkerThreadPool.is_task_completed(_task):
		return
	wait_for_preload()
	var folder: String = str(LOCALE_DIRS.get(locale, locale))
	_task = WorkerThreadPool.add_task(func() -> void:
		record_id("", 0)
		for table: String in ITEM_TABLES:
			_table(folder + "/" + table))


static func wait_for_preload() -> void:
	if _task != -1:
		WorkerThreadPool.wait_for_task_completion(_task)
		_task = -1


## A finished table never changes. The file is read outside the lock, so a cached name never waits for it.
static func _table(key: String) -> Dictionary:
	_lock.lock()
	var known: Variant = _strings.get(key)
	_lock.unlock()
	if known != null:
		return known
	var rows: Dictionary = {}
	for e: Variant in _load(key + ".msgpack.zst").get("entries", []):
		var id: int = int((e as Dictionary).get("id", -1))
		if not rows.has(id):
			rows[id] = {}
		rows[id][str(e.get("field_path", ""))] = str(e.get("text", ""))
	_lock.lock()
	if not _strings.has(key):
		_strings[key] = rows
	rows = _strings[key]
	_lock.unlock()
	return rows


static func item_table(table_code: int) -> String:
	return ITEM_TABLES[table_code] if table_code >= 0 and table_code < ITEM_TABLES.size() else ""


## The name (or another field) of an item as the server numbers it.
static func item_text(table_code: int, item_index: int, field: String = "name", locale: String = "en") -> String:
	var table: String = item_table(table_code)
	if table.is_empty():
		return ""
	var id: int = record_id(table, item_index)
	return "" if id < 0 else text(table, id, field, locale)


static func _load(rel: String) -> Dictionary:
	var path: String = "%s/%s" % [DIR, rel]
	if not FileAccess.file_exists(path):
		return {}
	var bytes: PackedByteArray = FileAccess.get_file_as_bytes(path)
	if bytes.size() < HEADER_SIZE or bytes.slice(0, 4).get_string_from_ascii() != "SYXD" or bytes.decode_u16(4) != 1:
		push_warning("DataText: %s is not a table" % rel)
		return {}
	var unpacked: int = bytes.decode_u64(7)
	if unpacked <= 0 or unpacked > MAX_UNPACKED or bytes.decode_u64(15) != bytes.size() - HEADER_SIZE:
		push_warning("DataText: %s has a wrong size" % rel)
		return {}
	var raw: PackedByteArray = bytes.slice(HEADER_SIZE).decompress(unpacked, FileAccess.COMPRESSION_ZSTD)
	if raw.size() != unpacked:
		push_warning("DataText: %s cannot be unpacked" % rel)
		return {}
	var at: Array[int] = [0]
	var out: Variant = _value(raw, at)
	return out if out is Dictionary else {}


# ---- MessagePack, only what the tables use. Numbers are big-endian. ----

static func _uint(raw: PackedByteArray, at: Array[int], size: int) -> int:
	var v: int = 0
	for i: int in range(size):
		v = (v << 8) | raw[at[0] + i]
	at[0] += size
	return v


static func _str(raw: PackedByteArray, at: Array[int], size: int) -> String:
	var s: String = raw.slice(at[0], at[0] + size).get_string_from_utf8()
	at[0] += size
	return s


static func _array(raw: PackedByteArray, at: Array[int], size: int) -> Array:
	var out: Array = []
	out.resize(size)
	for i: int in range(size):
		out[i] = _value(raw, at)
	return out


static func _map(raw: PackedByteArray, at: Array[int], size: int) -> Dictionary:
	var out: Dictionary = {}
	for i: int in range(size):
		var k: Variant = _value(raw, at)
		out[k] = _value(raw, at)
	return out


static func _value(raw: PackedByteArray, at: Array[int]) -> Variant:
	if at[0] >= raw.size():
		return null
	var t: int = raw[at[0]]
	at[0] += 1
	if t < 0x80:
		return t
	if t >= 0xE0:
		return t - 0x100
	if t <= 0x8F:
		return _map(raw, at, t & 0x0F)
	if t <= 0x9F:
		return _array(raw, at, t & 0x0F)
	if t <= 0xBF:
		return _str(raw, at, t & 0x1F)
	match t:
		0xC2:
			return false
		0xC3:
			return true
		0xC4, 0xC5, 0xC6:
			var size: int = _uint(raw, at, 1 << (t - 0xC4))
			at[0] += size
			return raw.slice(at[0] - size, at[0])
		0xCA:
			var f: PackedByteArray = raw.slice(at[0], at[0] + 4)
			at[0] += 4
			f.reverse()
			return f.decode_float(0)
		0xCB:
			var d: PackedByteArray = raw.slice(at[0], at[0] + 8)
			at[0] += 8
			d.reverse()
			return d.decode_double(0)
		0xCC, 0xCD, 0xCE, 0xCF:
			return _uint(raw, at, 1 << (t - 0xCC))
		0xD0, 0xD1, 0xD2, 0xD3:
			var n: int = 1 << (t - 0xD0)
			var v: int = _uint(raw, at, n)
			return v if n == 8 or v < (1 << (n * 8 - 1)) else v - (1 << (n * 8))
		0xD9, 0xDA, 0xDB:
			return _str(raw, at, _uint(raw, at, 1 << (t - 0xD9)))
		0xDC, 0xDD:
			return _array(raw, at, _uint(raw, at, 2 if t == 0xDC else 4))
		0xDE, 0xDF:
			return _map(raw, at, _uint(raw, at, 2 if t == 0xDE else 4))
	return null
