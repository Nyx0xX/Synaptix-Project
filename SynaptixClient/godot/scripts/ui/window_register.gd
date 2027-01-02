extends RefCounted
## Every window of the game, one line each. A new window needs a line here and its own file; nothing else.
##
## `id` key action of `KeybindManager`, `title`, `menu` symbol of the menu button ("" = none), `rights`
## "player" or "gm". With `script` the window is built and opened from this line: it needs `build(parent)`,
## a `panel`, and may have `bind(session)` and `refresh_ui()`. Lines without `script` are still built by
## `gameplay_windows.gd`; they move here one at a time.

## Guild, journal, animus deck, collection, mail and the GM ticket show sample data until the server sends real data:
## they are "gm" until then. One word brings a window back.
const WINDOWS: Array[Dictionary] = [
	{"id": "AVATAR_INFO_WINDOW", "title": "Character", "menu": "char", "rights": "player"},
	{"id": "INVENTORY", "title": "Inventory", "menu": "bag", "rights": "player"},
	{"id": "SKILL_WINDOW", "title": "Skills", "menu": "skill", "rights": "player"},
	{"id": "FORCE_WINDOW", "title": "Forces", "menu": "", "rights": "player"},
	{"id": "PARTY_WINDOW", "title": "Party", "menu": "", "rights": "player"},
	{"id": "GUILD_WINDOW", "title": "Guild", "menu": "guild", "rights": "player"},
	{"id": "BUDDY_WINDOW", "title": "Friends", "menu": "", "rights": "player", "script": "res://scripts/ui/windows/friends_window.gd"},
	{"id": "MINIMAP", "title": "Map", "menu": "map", "rights": "player"},
	{"id": "RADAR_WINDOW", "title": "Radar", "menu": "", "rights": "player"},
	{"id": "JOURNAL_WINDOW", "title": "Journal", "menu": "journal", "rights": "player"},
	{"id": "ANIMUS_WINDOW", "title": "Animus", "menu": "animus", "rights": "player"},
	{"id": "COLLECTION_WINDOW", "title": "Collection", "menu": "", "rights": "gm"},
	{"id": "POST_WINDOW", "title": "Mail", "menu": "post", "rights": "player"},
	{"id": "MACRO_WINDOW", "title": "Macros", "menu": "macro", "rights": "player"},
	{"id": "LINK_BOARD", "title": "Link board", "menu": "", "rights": "player"},
	{"id": "CHAT", "title": "Chat", "menu": "chat", "rights": "player"},
	{"id": "OPTION_WINDOW", "title": "Settings", "menu": "gear", "rights": "player"},
	{"id": "GMREQUEST_WINDOW", "title": "Ask a GM", "menu": "", "rights": "gm"},
	{"id": "HELP_WINDOW", "title": "Help", "menu": "?", "rights": "player", "script": "res://scripts/ui/windows/help_window.gd"},
	{"id": "TRADE_WINDOW", "title": "Trade", "menu": "", "rights": "player", "script": "res://scripts/ui/windows/trade_window.gd"},
	{"id": "STORE_WINDOW", "title": "Shop", "menu": "", "rights": "player", "script": "res://scripts/ui/windows/store_window.gd"},
	{"id": "TRUNK_WINDOW", "title": "Bank", "menu": "", "rights": "player", "script": "res://scripts/ui/windows/trunk_window.gd"},
	{"id": "AUCTION_WINDOW", "title": "Auction", "menu": "", "rights": "player", "script": "res://scripts/ui/windows/auction_window.gd"},
	{"id": "MAU_WINDOW", "title": "MAU", "menu": "", "rights": "player", "script": "res://scripts/ui/windows/mau_window.gd"},
	{"id": "MINING_WINDOW", "title": "Mining", "menu": "", "rights": "player", "script": "res://scripts/ui/windows/mining_window.gd"},
	{"id": "TOWER_TRAP_WINDOW", "title": "Towers & Traps", "menu": "", "rights": "player", "script": "res://scripts/ui/windows/tower_trap_window.gd"},
	{"id": "CORPUS_BROWSER", "title": "Asset browser", "menu": "", "rights": "gm"},
]
## Actions with a key that are no window.
const OTHER_KEYS: Array[String] = ["ALL_WINDOW_CLOSE", "CHATING_MODE", "ITEM_LOOTING"]

static func entry(id: String) -> Dictionary:
	for e: Dictionary in WINDOWS:
		if e["id"] == id:
			return e
	return {}

## The one place that decides who may open a window: keys, menu and direct calls all pass it.
static func allowed(id: String) -> bool:
	if str(entry(id).get("rights", "player")) != "gm":
		return true
	return bool((load("res://scripts/ui/gm_gate.gd") as GDScript).call("is_gm"))

static func key_actions() -> Array[String]:
	var out: Array[String] = OTHER_KEYS.duplicate()
	for e: Dictionary in WINDOWS:
		out.append(str(e["id"]))
	return out
