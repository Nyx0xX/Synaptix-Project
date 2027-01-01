extends RefCounted
## Players this character does not want to hear from, kept on this PC only: their chat lines, whispers, party
## invitations, requests to join and friend requests are not shown. The server is not told; it is not "block".

const PATH: String = "user://ignore.cfg"

## Read from disk once for each character; chat lines and menus ask often.
static var _kept: PackedStringArray = PackedStringArray()
static var _kept_for: String = ""
static var _loaded: bool = false

static func names() -> PackedStringArray:
	var owner: String = str(ClientSession.local_char_name)
	if not _loaded or owner != _kept_for:
		_loaded = true
		_kept_for = owner
		var file: ConfigFile = ConfigFile.new()
		_kept = file.get_value("ignore", owner, PackedStringArray()) if file.load(PATH) == OK else PackedStringArray()
	return _kept.duplicate()

static func has(who: String) -> bool:
	var low: String = who.to_lower()
	return not who.is_empty() and Array(names()).any(func(n: String) -> bool: return n.to_lower() == low)

static func add(who: String) -> void:
	if who.is_empty() or who == str(ClientSession.local_char_name) or has(who):
		return
	var list: PackedStringArray = names()
	list.append(who)
	_save(list)

static func remove(who: String) -> void:
	var low: String = who.to_lower()
	_save(PackedStringArray(Array(names()).filter(func(n: String) -> bool: return n.to_lower() != low)))

static func _save(list: PackedStringArray) -> void:
	names()
	_kept = list.duplicate()
	var file: ConfigFile = ConfigFile.new()
	file.load(PATH)
	file.set_value("ignore", str(ClientSession.local_char_name), list)
	file.save(PATH)
