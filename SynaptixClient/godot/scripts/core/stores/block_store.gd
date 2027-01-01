extends RefCounted
## The server's four block switches. The server keeps them with the character but does not tell them, so the client
## keeps its own copy for each character and sends it again on entering the world.

signal updated

const PATH: String = "user://blocks.cfg"
## Kind -> the request's sub type `[13, x]`.
const KINDS: Dictionary = {"party": 30, "whisper": 31, "trade": 32, "guild_battle": 35}

## The session's dictionary: kind -> bool.
var state: Dictionary
var path: String = PATH

func _init(shared: Dictionary) -> void:
	state = shared
	_clear()

func _clear() -> void:
	for kind: String in KINDS:
		state[kind] = false

## The saved switches of this character: `[sub type, on]` to send, empty when none were ever set here.
func load_for(character: String) -> Array:
	_clear()
	var file: ConfigFile = ConfigFile.new()
	var out: Array = []
	if file.load(path) == OK and file.has_section(character):
		for kind: String in KINDS:
			state[kind] = bool(file.get_value(character, kind, false))
			out.append([KINDS[kind], state[kind]])
	updated.emit()
	return out

func keep(character: String, kind: String, on: bool) -> void:
	state[kind] = on
	var file: ConfigFile = ConfigFile.new()
	file.load(path)  # a missing file is an empty one
	for each: String in KINDS:
		file.set_value(character, each, state[each])
	file.save(path)
	updated.emit()
