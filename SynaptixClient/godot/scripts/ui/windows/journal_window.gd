extends RefCounted
## Quest / Journal window (`MSG_TYPE = 24` + `[3, 12/57]`). Strictly server-authoritative; zero sample data.

const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")
const Text: GDScript = preload("res://scripts/ui/text.gd")
const WIDTH: float = 480.0

var panel: PanelContainer = null
var show_on_hud: bool = true
var _session: Node = null
var _changed_cb: Callable = Callable()
var _active_box: VBoxContainer = null
var _history_box: VBoxContainer = null
var _status_lbl: Label = null

func build(parent: Node, on_changed: Callable = Callable()) -> void:
	_changed_cb = on_changed
	var win: Dictionary = Kit.window(parent, "JournalPanel", "quest", Text.t("quest.title"), WIDTH, Vector2.ZERO, false)
	panel = win["panel"]
	var body: VBoxContainer = win["body"]

	Kit.label(body, Text.t("quest.active"), &"RfHead")
	_active_box = Kit.scroll(body, 170.0)
	Kit.label(body, Text.t("quest.history"), &"RfHead")
	_history_box = Kit.scroll(body, 100.0)
	_status_lbl = Kit.label(body, "", &"RfMuted", true)

	Text.watch(panel, refresh_ui)
	bind(ClientSession)

func set_key(_k: String) -> void:
	pass

func record_monster_defeated(_mname: String) -> void:
	pass

func record_armor_equipped(_tr: String) -> void:
	pass

func record_map_travel(_mname: String) -> void:
	pass

func get_open_quests() -> Array[Dictionary]:
	if _session == null:
		return []
	var out: Array[Dictionary] = []
	for q: Variant in _session.quest.get("active", []):
		if q is Dictionary:
			var d: Dictionary = q as Dictionary
			var counts: Array = d.get("counts", [0, 0, 0])
			out.append({
				"title": "Quest #%d (Slot %d)" % [int(d.get("index", 0)), int(d.get("slot", 0))],
				"progress": str(counts),
			})
	return out

func get_claimable_count() -> int:
	if _session == null:
		return 0
	return 1 if int(_session.quest.get("pending_reward_slot", -1)) >= 0 else 0

func bind(session: Node) -> void:
	if session == null or _session == session:
		return
	_session = session
	_session.quest_updated.connect(refresh_ui)
	_session.quest_result.connect(_on_quest_result)
	refresh_ui()

func refresh_ui() -> void:
	if panel == null or _session == null:
		return
	for c: Node in _active_box.get_children():
		c.queue_free()
	for c: Node in _history_box.get_children():
		c.queue_free()
	var active: Array = _session.quest.get("active", [])
	var pending_slot: int = int(_session.quest.get("pending_reward_slot", -1))
	if active.is_empty():
		Kit.label(_active_box, Text.t("quest.empty_active"), &"RfMuted", true)
	else:
		for q: Variant in active:
			if not (q is Dictionary):
				continue
			var d: Dictionary = q as Dictionary
			var slot: int = int(d.get("slot", 0))
			var qidx: int = int(d.get("index", 0))
			var counts: Array = d.get("counts", [0, 0, 0])
			var row: HBoxContainer = Kit.row(_active_box, 6)
			var lbl: Label = Kit.label(row, "[#%d] Quest %d  %s" % [slot, qidx, str(counts)], &"RfNum")
			lbl.size_flags_horizontal = Control.SIZE_EXPAND_FILL
			if slot == pending_slot:
				Kit.button(row, Text.t("quest.claim_reward"), func() -> void:
					_session.quest_select_reward(slot, 0, 0)
				, &"RfPrimary")
			Kit.button(row, Text.t("quest.give_up"), func() -> void:
				_session.quest_give_up(slot)
			, &"RfSmall")

	var history: Array = _session.quest.get("history", [])
	if history.is_empty():
		Kit.label(_history_box, Text.t("quest.empty_history"), &"RfMuted", true)
	else:
		for h: Variant in history:
			if h is Dictionary:
				var hd: Dictionary = h as Dictionary
				Kit.label(_history_box, "#%d  %s" % [int(hd.get("index", 0)), str(hd.get("code", ""))], &"RfMuted")
	if _changed_cb.is_valid():
		_changed_cb.call()

func _on_quest_result(op: String, code: int) -> void:
	if code == 0:
		_status_lbl.text = Text.t("quest.ok." + op)
		return
	_status_lbl.text = Text.t("quest.err.generic", {"op": op, "code": str(code)})
