class_name PartyFrameWindow
extends RefCounted
## Party list on the left (`[16, 19]` live ratios) (`ui/windows/party_frame.gd`).

const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")
const FULL_PARTY: int = 8

var panel: PanelContainer = null
var _count: Label = null
var _rows: VBoxContainer = null

func build(parent_root: Control) -> void:
	panel = Kit.hud_panel(parent_root, "PartyFramePanel", 238.0)
	panel.position = Vector2(Kit.GUTTER, 190.0)
	var box: VBoxContainer = Kit.col(panel, 0)
	var head: HBoxContainer = Kit.row(Kit.pad(box, 10, 6, 6, 4), 4)
	Kit.wide(Kit.label(head, "Party", &"RfMuted"))
	_count = Kit.label(head, "", &"RfNumMuted")
	Kit.icon_button(head, "plus", "Invite your target", func() -> void:
		ClientSession.send_party_invite(int(ClientSession.active_target.get("net_index", 0)))
	, Vector2(22.0, 22.0), 14)
	Kit.icon_button(head, "x", "Leave the party", func() -> void: ClientSession.send_party_leave(), Vector2(22.0, 22.0), 14)
	Kit.rule(box)
	_rows = Kit.col(Kit.pad(box, 0, 0, 0, 5), 0)

func refresh_list(members: Array) -> void:
	if _rows == null:
		return
	Kit.clear(_rows)
	var shown: int = 0
	for m_var: Variant in members:
		if typeof(m_var) != TYPE_DICTIONARY:
			continue
		var m: Dictionary = m_var as Dictionary
		var hp: float = clampf(float(m.get("hp_ratio", 1.0)), 0.0, 1.0)
		var line: HBoxContainer = Kit.row(Kit.pad(_rows, 10, 5, 10, 6), 8)
		Kit.symbol(line, "leader" if bool(m.get("is_leader", false)) else "char", 24.0, "accent_active")
		var box: VBoxContainer = Kit.col(line, 3)
		Kit.wide(box)
		var top: HBoxContainer = Kit.row(box, 6)
		var who: Label = Kit.label(top, str(m.get("name", "Member")), &"RfStrong")
		who.tooltip_text = "Level %d" % int(m.get("level", 1))
		who.text_overrun_behavior = TextServer.OVERRUN_TRIM_ELLIPSIS
		Kit.wide(who)
		Kit.label(top, "%.0f%%" % (hp * 100.0), &"RfNumMuted")
		Kit.bar(box, "gauge_hp", 8.0).call("put", hp, 1.0)
		Kit.bar(box, "gauge_fp", 4.0).call("put", float(m.get("fp_ratio", 1.0)), 1.0)
		shown += 1
	_count.text = "%d / %d" % [shown, FULL_PARTY]
	if shown == 0:
		Kit.label(Kit.pad(_rows, 10, 6, 10, 9), "Nobody yet. Target an ally and press +.", &"RfMuted", true)
	Kit.fit(panel)
