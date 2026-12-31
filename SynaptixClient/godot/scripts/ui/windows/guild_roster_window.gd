class_name GuildRosterWindow
extends RefCounted
## Party, guild and buddies (`ui/windows/guild_roster_window.gd`).
## The party is live. Guild and buddies are sample lists until the server sends them.

const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")
const TITLES: Dictionary = {"PARTY": "Party", "GUILD": "Guild", "BUDDY": "Buddies"}
const CLASS_CELL: int = 249

const GUILD_ROSTER: Array[Dictionary] = [
	{"name": "ArchonVael", "rank": "Archon", "class_name": "Holy Chandra", "level": 65, "map": "NeutralBS1", "online": true},
	{"name": "IronKael", "rank": "Council", "class_name": "Armor Rider", "level": 63, "map": "Sette", "online": true},
	{"name": "LyraSable", "rank": "Officer", "class_name": "Hidden Soldier", "level": 61, "map": "NeutralBS1", "online": true},
	{"name": "DravenHex", "rank": "Vanguard", "class_name": "Berserker", "level": 58, "map": "CragMine", "online": false},
	{"name": "SeraVex", "rank": "Member", "class_name": "Astral Force", "level": 56, "map": "NeutralCS1", "online": true},
]

const BUDDY_ROSTER: Array[Dictionary] = [
	{"name": "NyxPrime", "rank": "Ally", "class_name": "Striker", "level": 65, "map": "NeutralBS1", "online": true},
	{"name": "KiraSolis", "rank": "Squad", "class_name": "Grazier", "level": 62, "map": "Sette", "online": true},
	{"name": "ValkenZero", "rank": "Scout", "class_name": "Infiltrator", "level": 59, "map": "NeutralAS1", "online": false},
	{"name": "AegisRook", "rank": "Craft", "class_name": "Armsman", "level": 60, "map": "NeutralBS1", "online": true},
]

var panel: PanelContainer = null
var active_tab: String = "GUILD"
var _win: Dictionary = {}
var _tabs: Dictionary = {}
var _list: VBoxContainer = null
var _note: Label = null
var _leave: Button = null
var _invite: Button = null
var _whisper_cb: Callable = Callable()

func build(parent_root: Control, whisper_cb: Callable) -> void:
	_whisper_cb = whisper_cb
	_win = Kit.window(parent_root, "GuildRosterWindowPanel", "social", "Party, Guild & Buddies", 560.0, Vector2(400.0, 0.0))
	panel = _win["panel"]
	_tabs = Kit.tabs(_win["body"], [["PARTY", "Party"], ["GUILD", "Guild"], ["BUDDY", "Buddies"]], func(id: String) -> void:
		active_tab = id
		refresh_ui()
	)
	_list = Kit.col(_win["body"], 0)
	var foot: HBoxContainer = _win["foot"]
	_note = Kit.label(foot, "", &"RfMuted")
	Kit.gap(foot)
	_leave = Kit.button(foot, "Leave party", func() -> void: ClientSession.send_party_leave())
	_invite = Kit.button(foot, "Invite target", func() -> void: ClientSession.send_party_invite(int(ClientSession.active_target.get("net_index", 0))), &"RfPrimary")
	refresh_ui()

func toggle_tab(tab_name: String) -> void:
	if panel == null:
		return
	var target: String = tab_name.to_upper()
	if panel.visible and active_tab == target:
		panel.visible = false
		return
	active_tab = target
	refresh_ui()
	panel.visible = true

func refresh_ui() -> void:
	if panel == null:
		return
	Kit.set_key(_win, Kit.hint("BUDDY_WINDOW", "B") if active_tab == "BUDDY" else Kit.hint("GUILD_WINDOW", "G"))
	var sizes: Dictionary = {"PARTY": ClientSession.party_members.size(), "GUILD": GUILD_ROSTER.size(), "BUDDY": BUDDY_ROSTER.size()}
	for id: String in _tabs:
		(_tabs[id] as Button).text = "%s %d" % [TITLES[id], int(sizes[id])]
	Kit.pick(_tabs, active_tab)
	_leave.visible = active_tab == "PARTY"
	_invite.visible = active_tab == "PARTY"
	Kit.clear(_list)
	if active_tab == "PARTY":
		_fill_party()
	else:
		_fill_roster(GUILD_ROSTER if active_tab == "GUILD" else BUDDY_ROSTER)
	Kit.fit(panel)

func _fill_party() -> void:
	_note.text = ""
	if ClientSession.party_members.is_empty():
		Kit.label(_list, "You are not in a party. Target a player, then invite them.", &"RfMuted", true)
	for m: Dictionary in ClientSession.party_members:
		var line: HBoxContainer = Kit.item(_list)
		Kit.symbol(line, "leader" if bool(m.get("is_leader", false)) else "char", 28.0, "accent_active")
		Kit.name_block(line, str(m.get("name", "")), "Level %d%s" % [int(m.get("level", 1)), ", leader" if bool(m.get("is_leader", false)) else ""])
		var hp: float = clampf(float(m.get("hp_ratio", 1.0)), 0.0, 1.0)
		var bar: Control = Kit.bar(line, "gauge_hp", 14.0)
		bar.size_flags_horizontal = Control.SIZE_SHRINK_END
		bar.custom_minimum_size.x = 130.0
		bar.call("put", hp, 1.0, "", "%.0f%%" % (hp * 100.0))

func _fill_roster(source: Array[Dictionary]) -> void:
	_note.text = "Sample list, not from the server yet"
	if active_tab == "GUILD":
		var well: PanelContainer = PanelContainer.new()
		well.theme_type_variation = &"RfWell"
		_list.add_child(well)
		var head: HBoxContainer = Kit.row(well, 12)
		Kit.picture(head, Kit.icon(253), 44.0)
		var online: int = source.filter(func(r: Dictionary) -> bool: return bool(r["online"])).size()
		Kit.name_block(head, "Synaptix Vanguard", "%d members, %d online" % [source.size(), online])
		Kit.label(head, "Rank", &"RfMuted")
		Kit.label(head, "4", &"RfNum")
	for i: int in range(source.size()):
		var rec: Dictionary = source[i]
		var on: bool = bool(rec["online"])
		var who: String = str(rec["name"])
		var line: HBoxContainer = Kit.item(_list)
		Kit.slot(line, 36.0, Kit.icon(CLASS_CELL + i % 4)).set("dim", not on)
		Kit.name_block(line, who, "%s, level %d %s" % [rec["rank"], int(rec["level"]), rec["class_name"]])
		Kit.label(line, str(MapCatalog.get_display_name(str(rec["map"]))) if on else "Offline", &"RfOk" if on else &"RfMuted")
		var b: Button = Kit.button(line, "Whisper", func() -> void: _whisper_cb.call(who))
		b.disabled = not on
