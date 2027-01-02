extends "res://scripts/core/layers/auction_layer.gd"
## Post / Mail session layer (`MSG_TYPE = 58`). Server-authoritative.

signal post_updated()
signal post_result(op: String, code: int)

const PostStore: GDScript = preload("res://scripts/core/stores/post_store.gd")
const POST_SEND_FEE_GOLD: int = 5

var post: Dictionary = {}
var _post: RefCounted = PostStore.new(post)

func _setup_layer() -> void:
	super._setup_layer()
	_post.post_updated.connect(func() -> void: post_updated.emit())
	_post.post_result.connect(func(op: String, code: int) -> void: post_result.emit(op, code))

func _apply_event(ev: Dictionary) -> bool:
	if ev.has("System") and str(ev["System"].get("name", "")) == "post":
		var gold_arr: Array = _post.apply(ev["System"].get("data", null))
		if gold_arr.size() == 1:
			_set_money(int(self.get("local_dalant")), int(gold_arr[0]))
		return true
	return super._apply_event(ev)

func _left_world() -> void:
	super._left_world()
	_post.reset()

func _send_post(req: Dictionary) -> bool:
	return is_in_world() and system_request("post", req)

func post_list() -> bool:
	_post.clear_inbox_for_refresh()
	return _send_post({"op": "list"})

func post_send(
	receiver: String,
	title: String,
	content: String,
	item_serial: int = 65535,
	amount: int = 0,
	gold: int = 0,
	storage: int = 0
) -> bool:
	if receiver.strip_edges().is_empty():
		return false
	return _send_post({
		"op": "send",
		"receiver": receiver.strip_edges(),
		"title": title,
		"content": content,
		"storage": storage,
		"item_serial": item_serial,
		"amount": amount,
		"gold": maxi(0, gold),
	})

func post_read(place: int) -> bool:
	return _send_post({"op": "read", "place": place})

func post_claim(place: int) -> bool:
	return _send_post({"op": "claim", "place": place})

func post_delete(place: int) -> bool:
	return _send_post({"op": "delete", "place": place})

func post_return_confirm(serial: int) -> bool:
	return _send_post({"op": "return_confirm", "serial": serial})
