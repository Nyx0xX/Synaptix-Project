class_name JournalWindow
extends RefCounted
## Quest journal (`ui/windows/journal_window.gd`): list on the left, details on the right.
## The four quests live in the client and move on from ClientSession and CombatDirector events.

const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")

var panel: PanelContainer = null
var show_on_hud: bool = false
var _win: Dictionary = {}
var _tabs: Dictionary = {}
var _tab: String = "ACTIVE"
var _list: VBoxContainer = null
var _detail: VBoxContainer = null
var _claim_btn: Button = null
var _picked: String = "defeat_plaza_monsters"
var _changed: Callable = Callable()

var _quests: Array[Dictionary] = [
	{"id": "defeat_plaza_monsters", "title": "HQ perimeter sweep", "place": "Headquarters", "desc": "Defeat monsters around the HQ plaza.", "progress": 0, "goal": 3, "dalant": 25000, "gold": 25, "claimed": false},
	{"id": "equip_t1_armor", "title": "Armour check", "place": "Anywhere", "desc": "Wear any armour of tier 1 or higher. Open the character window [%s] and click an armour slot.", "action": ["AVATAR_INFO_WINDOW", "C"], "progress": 0, "goal": 1, "dalant": 15000, "gold": 15, "claimed": false},
	{"id": "travel_sette", "title": "Sette desert frontier", "place": "Sette", "desc": "Travel to the Sette desert by the HQ portal.", "progress": 0, "goal": 1, "dalant": 35000, "gold": 40, "claimed": false},
	{"id": "inspect_skill_force", "title": "Know your skills", "place": "Anywhere", "desc": "Open the skill window [%s] or the force window [%s].", "action": ["SKILL_WINDOW", "L", "FORCE_WINDOW", "F"], "progress": 0, "goal": 1, "dalant": 10000, "gold": 10, "claimed": false},
]

func _format_quest_desc(q: Dictionary) -> String:
	var act: Array = q.get("action", [])
	var keys: Array = []
	for i: int in range(0, act.size(), 2):
		keys.append(Kit.hint(str(act[i]), str(act[i + 1])))
	return str(q["desc"]) if keys.is_empty() else str(q["desc"]) % keys

## `changed` runs after every change, for the tracker on the HUD.
func build(parent_root: Control, changed: Callable) -> void:
	_changed = changed
	_win = Kit.window(parent_root, "JournalWindowPanel", "quest", "Quest Journal", 620.0, Vector2(400.0, 130.0))
	panel = _win["panel"]
	var body: VBoxContainer = _win["body"]
	_tabs = Kit.tabs(body, [["ACTIVE", "Active"], ["DONE", "Done"]], func(id: String) -> void:
		_tab = id
		refresh_ui()
	)
	Kit.label(body, (load("res://scripts/ui/text.gd") as GDScript).t("quest.samples"), &"RfMuted", true)
	var line: HBoxContainer = Kit.row(body, 16)
	line.custom_minimum_size.y = 218.0
	_list = Kit.col(line, 0)
	_list.custom_minimum_size.x = 230.0
	_detail = Kit.col(line, 8)
	Kit.wide(_detail)
	var foot: HBoxContainer = _win["foot"]
	Kit.label(foot, "Show on HUD", &"RfMuted")
	Kit.toggle(foot, show_on_hud, func(on: bool) -> void:
		show_on_hud = on
		_changed.call()
	)
	Kit.gap(foot)
	_claim_btn = Kit.button(foot, "Claim reward", func() -> void: _claim_quest(_picked), &"RfPrimary")
	refresh_ui()

func set_key(key: String) -> void:
	Kit.set_key(_win, key)
	refresh_ui()

func record_monster_defeated(_monster_name: String) -> void:
	_advance_quest("defeat_plaza_monsters", 1)

func record_armor_equipped(tier_id: String) -> void:
	if tier_id != "t0_recruit" and not tier_id.is_empty():
		_advance_quest("equip_t1_armor", 1)

func record_map_travel(map_name: String) -> void:
	if map_name.to_lower().contains("sette"):
		_advance_quest("travel_sette", 1)

func record_skill_force_inspected() -> void:
	_advance_quest("inspect_skill_force", 1)

static func _is_done(q: Dictionary) -> bool:
	return int(q["progress"]) >= int(q["goal"])

func get_completed_count() -> int:
	return _quests.filter(_is_done).size()

func get_claimable_count() -> int:
	return _quests.filter(func(q: Dictionary) -> bool: return _is_done(q) and not bool(q["claimed"])).size()

func get_open_quests() -> Array[Dictionary]:
	var out: Array[Dictionary] = []
	for q: Dictionary in _quests:
		if not bool(q["claimed"]):
			out.append({"title": q["title"], "text": _format_quest_desc(q), "progress": q["progress"], "goal": q["goal"]})
	return out

func _advance_quest(quest_id: String, delta_amount: int) -> void:
	# The quests are samples: a player gets no progress and no message from them.
	if not (load("res://scripts/ui/window_register.gd") as GDScript).call("allowed", "JOURNAL_WINDOW"):
		return
	for q: Dictionary in _quests:
		if str(q["id"]) != quest_id:
			continue
		if _is_done(q):
			return
		q["progress"] = mini(int(q["goal"]), int(q["progress"]) + delta_amount)
		if _is_done(q):
			ClientSession.push_system_chat("Quest done: %s. Claim the reward in the journal [%s]." % [q["title"], Kit.hint("JOURNAL_WINDOW", "J")], "SYSTEM")
		refresh_ui()
		return

func _claim_quest(quest_id: String) -> void:
	for q: Dictionary in _quests:
		if str(q["id"]) != quest_id:
			continue
		if bool(q["claimed"]) or not _is_done(q):
			return
		q["claimed"] = true
		ClientSession.add_currency(int(q["dalant"]), int(q["gold"]))
		ClientSession.push_system_chat("Reward for %s: %s Dalant and %d Gold." % [q["title"], Kit.money(int(q["dalant"])), int(q["gold"])], "SYSTEM")
		refresh_ui()
		return

func refresh_ui() -> void:
	if panel == null or _list == null:
		return
	var shown: Array[Dictionary] = _quests.filter(func(q: Dictionary) -> bool: return bool(q["claimed"]) == (_tab == "DONE"))
	(_tabs["ACTIVE"] as Button).text = "Active %d" % _quests.filter(func(q: Dictionary) -> bool: return not bool(q["claimed"])).size()
	(_tabs["DONE"] as Button).text = "Done %d" % _quests.filter(func(q: Dictionary) -> bool: return bool(q["claimed"])).size()
	Kit.pick(_tabs, _tab)
	Kit.clear(_list)
	Kit.clear(_detail)
	var picked: Dictionary = {}
	for q: Dictionary in shown:
		if str(q["id"]) == _picked:
			picked = q
	if picked.is_empty() and not shown.is_empty():
		picked = shown[0]
		_picked = str(picked["id"])
	for q: Dictionary in shown:
		var id: String = q["id"]
		var line: HBoxContainer = Kit.item(_list, id == _picked, func() -> void:
			_picked = id
			refresh_ui.call_deferred()
		)
		Kit.name_block(line, str(q["title"]), str(q["place"]))
		if _is_done(q) and not bool(q["claimed"]):
			Kit.label(line, "Done", &"RfOk")
	_claim_btn.disabled = picked.is_empty() or bool(picked["claimed"]) or not _is_done(picked)
	if picked.is_empty():
		Kit.label(_detail, "Nothing here yet.", &"RfMuted")
	else:
		Kit.label(_detail, str(picked["title"]), &"RfName")
		Kit.label(_detail, _format_quest_desc(picked), &"", true)
		var line: HBoxContainer = Kit.row(_detail, 8)
		Kit.wide(Kit.label(line, "Progress"))
		Kit.label(line, "%d / %d" % [int(picked["progress"]), int(picked["goal"])], &"RfNum")
		Kit.bar(_detail, "accent_active", 10.0).call("put", int(picked["progress"]), int(picked["goal"]))
		Kit.label(_detail, "Reward claimed" if bool(picked["claimed"]) else "Rewards", &"RfHead")
		for pair: Array in [["Dalant", "dalant"], ["Gold", "gold"]]:
			var r: HBoxContainer = Kit.row(_detail, 8)
			Kit.wide(Kit.label(r, str(pair[0]), &"RfMuted"))
			Kit.label(r, Kit.money(int(picked[pair[1]])), &"RfGold")
	if _changed.is_valid():
		_changed.call()
