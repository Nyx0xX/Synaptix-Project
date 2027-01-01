extends "res://scripts/core/layers/session_layer.gd"
## Friends (contract Addition 6) and the server's block switches (Addition 7).

signal friends_updated(list: Array)
signal friend_requested(info: Dictionary)
signal friend_notice(code: String, info: Dictionary)
signal blocks_updated()

const FriendStore = preload("res://scripts/core/stores/friend_store.gd")
const BlockStore = preload("res://scripts/core/stores/block_store.gd")

var friends: Array[Dictionary] = []
var friends_max: int = 50
var blocks: Dictionary = {}
var _friends: FriendStore = FriendStore.new(friends)
var _blocks: BlockStore = BlockStore.new(blocks)

func _setup_layer() -> void:
	super._setup_layer()
	_friends.updated.connect(func() -> void: friends_updated.emit(friends))
	_friends.requested.connect(func(i: Dictionary) -> void: friend_requested.emit(i))
	_friends.notice.connect(func(c: String, i: Dictionary) -> void: friend_notice.emit(c, i))
	_blocks.updated.connect(func() -> void: blocks_updated.emit())

func _apply_event(ev: Dictionary) -> bool:
	if ev.has("System") and str(ev["System"].get("name", "")) == "friends":
		_friends.apply(ev["System"].get("data", null), _own_serial())
		return true
	return super._apply_event(ev)

func _entered_world() -> void:
	super._entered_world()
	# The server answers the list once for each time in the world and drops a second request.
	system_request("friends", {"op": "download"})
	for block: Array in _blocks.load_for(_own_name()):
		_call_bridge("set_block_flag", block)

func _left_world() -> void:
	super._left_world()
	_friends.reset()

## True when the request left the client. The name must match letter case; the server answers only a refusal.
func add_friend(friend_name: String) -> bool:
	var who: String = friend_name.strip_edges()
	if who.is_empty() or who.to_utf8_buffer().size() > 16 or not is_in_world():
		return false
	return system_request("friends", {"op": "add", "name": who})

## 0: the newest open request.
func answer_friend_request(accept: bool, serial: int = 0) -> void:
	var r: Dictionary = _friends.take(serial)
	if not r.is_empty():
		system_request("friends", {"op": "answer", "asker_index": r["index"], "asker_serial": r["serial"], "accept": accept})

func remove_friend(serial: int) -> bool:
	return is_in_world() and system_request("friends", {"op": "remove", "serial": serial})

## Blocks a whole kind: "whisper", "party", "trade" or "guild_battle". The server confirms nothing.
func set_block(kind: String, on: bool) -> void:
	if BlockStore.KINDS.has(kind) and is_in_world() and _call_bridge("set_block_flag", [BlockStore.KINDS[kind], on]):
		_blocks.keep(_own_name(), kind, on)
