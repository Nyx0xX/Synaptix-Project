extends RefCounted
## Casts that wait for the server (contract Addition 11). Nothing is done until it answers.

signal answered(info: Dictionary)
signal seen(info: Dictionary)

## After this long without an answer the same skill may be sent again.
const WAIT_MS: int = 3000

## "source:index" -> the time it was sent.
var pending: Dictionary = {}

func reset() -> void:
	pending.clear()

func waiting(source: String, index: int, now: int) -> bool:
	return now - int(pending.get("%s:%d" % [source, index], -WAIT_MS)) < WAIT_MS

func sent(source: String, index: int, now: int) -> void:
	pending["%s:%d" % [source, index]] = now

static func _ref(r: Dictionary) -> Dictionary:
	return {"kind": int(r["kind"]), "net_index": int(r["net_index"]), "serial": int(r["serial"])}

func apply(data: Variant) -> void:
	var event: Dictionary = data if data is Dictionary else {}
	if event.has("Answered"):
		var a: Dictionary = event["Answered"]
		pending.erase("%s:%d" % [str(a["source"]), int(a["index"])])
		answered.emit({"source": str(a["source"]), "index": int(a["index"]), "err": int(a["err"]),
			"reason": str(a["reason"]), "target": _ref(a["target"])})
	elif event.has("Seen"):
		var s: Dictionary = event["Seen"]
		seen.emit({"source": str(s["source"]), "index": int(s["index"]), "level": int(s["level"]),
			"performer": _ref(s["performer"]), "target": _ref(s["target"]), "ok": bool(s["ok"])})
