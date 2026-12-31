class_name AnimusWindow
extends RefCounted
## Animus deck (`ui/windows/animus_window.gd`): a list of cards with a filter, stance, call and recall. The animus itself lives in CombatDirector.
## A new animus is one more line in `ANIMUS_CATALOG`. A new `kind` gets its own filter tab by itself.

const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")
const KINDS: Dictionary = {"normal": "Normal", "sealed": "Sealed", "custom": "Custom"}
const CARD_COLS: int = 4
const CARD_H: float = 122.0
## The server keeps four animus per character.
const SERVER_SLOTS: int = 4
## Values of level 65 from the original tables PaimonCharacter.dat to IsisCharacter_S.dat: MaxHP, AttFcStd, StdDefFc, AttExt, UseFP.
const ANIMUS_CATALOG: Array[Dictionary] = [
	{"slug": "paimon", "kind": "normal", "name": "Paimon", "role": "Melee guardian", "cell": 81, "level": 65, "hp": 60000, "attack": 3553, "defense": 66000, "reach": 45, "fp_cost": 134, "desc": "Stands in front, draws attacks and hits several enemies."},
	{"slug": "hecate", "kind": "normal", "name": "Hecate", "role": "Ranged caster", "cell": 82, "level": 65, "hp": 59710, "attack": 1559, "defense": 5813, "reach": 230, "fp_cost": 134, "desc": "Fast shots from far away that can stun."},
	{"slug": "inanna", "kind": "normal", "name": "Inanna", "role": "Healer", "cell": 83, "level": 65, "hp": 60000, "attack": 3339, "defense": 5813, "reach": 225, "fp_cost": 134, "desc": "Restores HP of its summoner again and again."},
	{"slug": "isis", "kind": "normal", "name": "Isis", "role": "Area destroyer", "cell": 84, "level": 65, "hp": 59710, "attack": 49411, "defense": 3779, "reach": 300, "fp_cost": 134, "desc": "Strong element attacks with a long reach."},
	{"slug": "sealed_paimon", "kind": "sealed", "name": "Sealed Paimon", "role": "Melee guardian", "pic": "sealed_paimon", "level": 65, "hp": 60000, "attack": 3553, "defense": 60000, "reach": 45, "fp_cost": 134, "desc": "The sealed Paimon. Same attack, lower defence."},
	{"slug": "sealed_hecate", "kind": "sealed", "name": "Sealed Hecate", "role": "Ranged caster", "pic": "sealed_hecate", "level": 65, "hp": 59710, "attack": 1559, "defense": 5813, "reach": 225, "fp_cost": 134, "desc": "The sealed Hecate. A slightly shorter reach."},
	{"slug": "sealed_inanna", "kind": "sealed", "name": "Sealed Inanna", "role": "Healer", "pic": "sealed_inanna", "level": 65, "hp": 59710, "attack": 3338, "defense": 5813, "reach": 225, "fp_cost": 134, "desc": "The sealed Inanna. Almost the same as the normal one."},
	{"slug": "sealed_isis", "kind": "sealed", "name": "Sealed Isis", "role": "Area destroyer", "pic": "sealed_isis", "level": 65, "hp": 59710, "attack": 44919, "defense": 3779, "reach": 300, "fp_cost": 134, "desc": "The sealed Isis. Lower attack."},
]

var panel: PanelContainer = null
var active_slug: String = ""
var active_stance: String = "FOLLOW"
## The server does not send the player's own animus yet. Until then the four normal ones count as owned, as before.
var owned: Array[String] = ["paimon", "hecate", "inanna", "isis"]
var _win: Dictionary = {}
var _filter: String = "ALL"
var _tabs: Dictionary = {}
var _picked: String = "paimon"
var _scroll: ScrollContainer = null
var _cards: GridContainer = null
var _detail: VBoxContainer = null
var _own_note: Label = null
var _stances: Dictionary = {}
var _recall_btn: Button = null
var _call_btn: Button = null
var _summon_cb: Callable = Callable()

func build(parent_root: Control, summon_cb: Callable, recall_cb: Callable, stance_cb: Callable) -> void:
	_summon_cb = summon_cb
	_win = Kit.window(parent_root, "AnimusWindowPanel", "animus", "Animus Deck", 452.0, Vector2(-234.0, 130.0))
	panel = _win["panel"]
	var body: VBoxContainer = _win["body"]
	var defs: Array = [["ALL", "All %d" % ANIMUS_CATALOG.size()]]
	for kind: String in KINDS:
		var count: int = _of_kind(kind).size()
		if count > 0:
			defs.append([kind, "%s %d" % [KINDS[kind], count]])
	_tabs = Kit.tabs(body, defs, func(id: String) -> void:
		_filter = id
		_scroll.scroll_vertical = 0
		refresh_ui()
	)
	# Two rows of cards fit. More animus scroll with the wheel.
	_scroll = ScrollContainer.new()
	_scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	_scroll.custom_minimum_size.y = CARD_H * 2.0 + 6.0
	body.add_child(_scroll)
	_cards = Kit.grid(_scroll, CARD_COLS, 6)
	Kit.wide(_cards)
	_detail = Kit.col(body, 5)
	var line: HBoxContainer = Kit.row(body, 10)
	Kit.wide(Kit.label(line, "Stance"))
	_stances = Kit.tabs(line, [["ATTK", "Attack"], ["HOLD", "Hold"], ["FOLLOW", "Follow"]], func(id: String) -> void:
		active_stance = id
		stance_cb.call(id)
		refresh_ui()
	, &"RfSeg")
	var seg: Control = (_stances["ATTK"] as Button).get_parent() as Control
	seg.custom_minimum_size.x = 210.0
	var foot: HBoxContainer = _win["foot"]
	_own_note = Kit.label(foot, "", &"RfMuted")
	_own_note.mouse_filter = Control.MOUSE_FILTER_STOP
	_own_note.tooltip_text = "The server keeps %d animus for each character.\nIt does not send your own list yet, so the four normal ones count as yours." % SERVER_SLOTS
	Kit.gap(foot)
	_recall_btn = Kit.button(foot, "Recall", func() -> void:
		active_slug = ""
		recall_cb.call()
		refresh_ui()
	)
	_call_btn = Kit.button(foot, "Call", _call_picked, &"RfPrimary")
	refresh_ui()

func set_key(key: String) -> void:
	Kit.set_key(_win, key)

static func art(rec: Dictionary) -> Texture2D:
	return Kit.line_icon(str(rec["pic"])) if rec.has("pic") else Kit.icon(int(rec["cell"]))

func _of_kind(kind: String) -> Array[Dictionary]:
	return ANIMUS_CATALOG.filter(func(rec: Dictionary) -> bool: return kind == "ALL" or str(rec["kind"]) == kind)

func get_entry(slug: String) -> Dictionary:
	for rec: Dictionary in ANIMUS_CATALOG:
		if str(rec["slug"]) == slug:
			var out: Dictionary = rec.duplicate()
			out["art"] = art(rec)
			return out
	return {}

func sync_runtime_state(state: Dictionary) -> void:
	var slug: String = str(state.get("slug", active_slug))
	var stance: String = str(state.get("stance", active_stance))
	if slug == active_slug and stance == active_stance:
		return
	active_slug = slug
	active_stance = stance
	refresh_ui()

func _call_picked() -> void:
	if not owned.has(_picked):
		return
	var rec: Dictionary = get_entry(_picked)
	active_slug = _picked
	ClientSession.adjust_local_vitals(0, -int(rec["fp_cost"]), 0, 0)
	_summon_cb.call(_picked, active_stance)
	refresh_ui()

func _add_card(rec: Dictionary) -> void:
	var slug: String = rec["slug"]
	var mine: bool = owned.has(slug)
	var called: bool = slug == active_slug
	var card: PanelContainer = PanelContainer.new()
	card.theme_type_variation = &"RfWellOn" if slug == _picked else &"RfWell"
	card.custom_minimum_size.y = CARD_H
	card.mouse_filter = Control.MOUSE_FILTER_PASS
	card.tooltip_text = "%s\n%s\n%s" % [rec["name"], rec["role"], "Yours" if mine else "You do not have this animus"]
	Kit.wide(card)
	card.gui_input.connect(func(ev: InputEvent) -> void:
		var mb: InputEventMouseButton = ev as InputEventMouseButton
		if mb != null and mb.pressed and mb.button_index == MOUSE_BUTTON_LEFT:
			_picked = slug
			refresh_ui.call_deferred()
	)
	_cards.add_child(card)
	var box: VBoxContainer = Kit.col(card, 1)
	box.alignment = BoxContainer.ALIGNMENT_CENTER
	var face: TextureRect = Kit.picture(box, art(rec), 58.0)
	face.modulate.a = 1.0 if mine else 0.45
	for part: Array in [[str(rec["name"]).trim_prefix("Sealed "), &"RfStrong" if mine else &"RfMuted"], ["Called" if called else ("Level %d" % int(rec["level"]) if mine else "Not yours"), &"RfOk" if called else &"RfNumMuted"]]:
		var lbl: Label = Kit.label(box, part[0], part[1])
		lbl.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER

func refresh_ui() -> void:
	if panel == null:
		return
	var shown: Array[Dictionary] = _of_kind(_filter)
	if not shown.any(func(rec: Dictionary) -> bool: return str(rec["slug"]) == _picked):
		_picked = str(shown[0]["slug"])
	Kit.pick(_tabs, _filter)
	Kit.clear(_cards)
	Kit.clear(_detail)
	for rec: Dictionary in shown:
		_add_card(rec)
	_scroll.custom_minimum_size.y = CARD_H * minf(2.0, ceilf(shown.size() / float(CARD_COLS))) + (6.0 if shown.size() > CARD_COLS else 0.0)
	var sel: Dictionary = get_entry(_picked)
	var top: HBoxContainer = Kit.row(_detail, 8)
	Kit.label(top, str(sel["name"]), &"RfName")
	Kit.wide(Kit.label(top, str(sel["role"]), &"RfMuted"))
	Kit.label(_detail, str(sel["desc"]), &"", true)
	var line: HBoxContainer = Kit.row(_detail, 14)
	for pair: Array in [["HP", "hp"], ["Attack", "attack"], ["Defence", "defense"], ["Reach", "reach"], ["FP", "fp_cost"]]:
		var cell: HBoxContainer = Kit.row(line, 5)
		Kit.label(cell, str(pair[0]), &"RfMuted")
		Kit.label(cell, Kit.money(int(sel[pair[1]])), &"RfNum")
	Kit.rule(_detail)
	Kit.pick(_stances, active_stance)
	_own_note.text = "Yours %d of %d" % [owned.size(), SERVER_SLOTS]
	_recall_btn.disabled = active_slug.is_empty()
	_call_btn.disabled = active_slug == _picked or not owned.has(_picked)
	_call_btn.tooltip_text = "" if owned.has(_picked) else "You do not have this animus"
	Kit.fit(panel)
