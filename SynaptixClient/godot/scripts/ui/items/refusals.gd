extends RefCounted
## What the player reads when the server says no: the key `refusal.<operation>.<code>`, codes as the server sends
## them. A code without a text is shown as a number, not guessed.

const Text: GDScript = preload("res://scripts/ui/text.gd")

static func text(operation: String, code: int) -> String:
	var key: String = "refusal.%s.%d" % [operation, code]
	return Text.t(key) if Text.has(key) else Text.t("refusal.unknown", {"code": code})
