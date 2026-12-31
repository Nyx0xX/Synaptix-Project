extends RefCounted
## Who sees the tools of a game master. This only hides them: the server decides what an account may do.

## Login name typed in this run. A GM account begins with `!`.
static var login_name: String = ""

static func is_gm() -> bool:
	if ClientSession.has_method("is_gm_account"):
		return bool(ClientSession.call("is_gm_account"))
	return login_name.begins_with("!")
