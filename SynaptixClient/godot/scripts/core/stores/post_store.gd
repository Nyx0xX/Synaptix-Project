extends RefCounted
## Post / Mail state (`MSG_TYPE = 58`). Codes and values only; zero player sentences.

signal post_updated()
signal post_result(op: String, code: int)

var post: Dictionary

func _init(shared_post: Dictionary) -> void:
	post = shared_post
	_init_dict()

func _init_dict() -> void:
	post["inbox"] = []
	post["selected_place"] = -1
	post["selected_content"] = {}

func reset() -> void:
	_init_dict()
	post_updated.emit()

func clear_inbox_for_refresh() -> void:
	post["inbox"] = []
	post_updated.emit()

## Returns `[gold]` when server sent authoritative Gold balance, else `[]`.
func apply(event: Variant) -> Array:
	if not (event is Dictionary) or (event as Dictionary).is_empty():
		return []
	var ev: Dictionary = event as Dictionary
	var kind: String = str(ev.keys()[0])
	var d: Dictionary = ev[kind]
	match kind:
		"SendReply":
			var err: int = int(d.get("err", -1))
			post_result.emit("send", err)
			if err == 0:
				return [int(d.get("gold", 0))]
		"Delivery":
			var place: int = int(d.get("place", 0))
			var inbox: Array = post["inbox"]
			var row: Dictionary = {
				"index": int(d.get("index", 0)),
				"place": place,
				"sender": str(d.get("sender", "")),
				"title": str(d.get("title", "")),
				"has_item": bool(d.get("has_item", false)),
				"has_gold": bool(d.get("has_gold", false)),
				"state": int(d.get("state", 0)),
			}
			var replaced: bool = false
			for i: int in range(inbox.size()):
				if inbox[i] is Dictionary and int((inbox[i] as Dictionary).get("place", -1)) == place:
					inbox[i] = row
					replaced = true
					break
			if not replaced:
				inbox.append(row)
			post_updated.emit()
		"Content":
			var err: int = int(d.get("err", -1))
			if err == 0:
				var place: int = int(d.get("place", -1))
				post["selected_place"] = place
				post["selected_content"] = {
					"place": place,
					"content": str(d.get("content", "")),
					"item": d.get("item", null),
					"gold": int(d.get("gold", 0)),
				}
				post_updated.emit()
			post_result.emit("read", err)
		"ClaimResult":
			var err: int = int(d.get("err", -1))
			if err == 0:
				var sel: Dictionary = post.get("selected_content", {})
				if not sel.is_empty():
					sel["item"] = null
					sel["gold"] = 0
				post_updated.emit()
			post_result.emit("claim", err)
		"DeleteResult":
			var err: int = int(d.get("err", -1))
			var place: int = int(d.get("place", -1))
			if err == 0:
				var kept: Array = []
				for entry: Variant in post["inbox"]:
					if entry is Dictionary and int((entry as Dictionary).get("place", -2)) != place:
						kept.append(entry)
				post["inbox"] = kept
				if int(post.get("selected_place", -1)) == place:
					post["selected_place"] = -1
					post["selected_content"] = {}
				post_updated.emit()
			post_result.emit("delete", err)
		"ReturnConfirmResult":
			post_result.emit("return_confirm", int(d.get("err", -1)))
	return []
