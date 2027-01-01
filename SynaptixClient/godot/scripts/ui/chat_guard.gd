extends RefCounted
## One rule for every chat sender of the UI: nothing reads "/" commands, so such a line would go out as text that
## others read, a whisper included. It is never passed to `send_chat_message`.

## True when the line must not be sent as chat.
static func is_slash(line: String) -> bool:
	return line.strip_edges().begins_with("/")

## Handles a "/" line. "/w Name text" and "/whisper Name text" go through
## `ClientSession.send_whisper(name, text) -> bool` once the core has it. Returns "" when the whisper was really
## sent, else the text key that says why the line was held.
static func handle(line: String) -> String:
	var parts: PackedStringArray = line.strip_edges().split(" ", false, 2)
	if not parts[0].to_lower() in ["/w", "/whisper"]:
		return "chat.no_command"
	if not ClientSession.has_method("send_whisper"):
		return "chat.no_whisper"
	if parts.size() < 3:
		return "chat.whisper_form"
	return "" if bool(ClientSession.call("send_whisper", parts[1], parts[2])) else "chat.whisper_unsent"
