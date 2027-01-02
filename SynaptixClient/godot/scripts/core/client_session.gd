extends "res://scripts/core/layers/tower_trap_layer.gd"
## Autoload session orchestrator bridging Godot 4.8 scenes to Rust `gdext` (`SynaptixNetworkBridge`
## & `SynaptixDataTableBridge`) across Milestones 1, 2 & 3.
##
## Coordinate & Scale Contract (`ARCHITECTURE.md`, `gltf_writer.py`, `rf_camera_rig.gd`):
## - RF Online 4.15 wire space: DirectX9 Left-Handed Y-Up (`+X` Right, `+Y` Up, `+Z` Forward),
##   `10.0` RF units = `1.0` meter (`_EYE_POINT = 16` -> `1.6 m`, `belmale.bbx` `16.5` -> `1.65 m`).
## - Godot 4.8 world space: Right-Handed Y-Up (`+X` Right, `+Y` Up, `-Z` Forward) in physical meters.

const DataText = preload("res://scripts/core/data_text.gd")

signal phase_changed(phase: String, detail: String)
signal world_list_received(account_serial: int, worlds: Array)
signal character_list_received(characters: Array)
signal character_created(ret_code: int, slot: int)
signal character_deleted(ret_code: int, slot: int)
signal returned_to_lobby(ret_code: int)
signal exp_changed(fraction: float)
signal level_changed(level: int)
signal bag_changed(bag_count: int, items: Array)
signal equipment_changed(items: Array)
signal forces_changed(forces: Array)
signal item_request_result(op: String, code: int)
signal loot_appeared(info: Dictionary)
signal loot_gone(box_index: int)
signal loot_result(code: int, item: Dictionary)
signal attack_failed(code: int)
signal local_died()
# --- [T7-4] wave 1c (contract: wave1c/EVENTS_FOR_UI.md) ---
signal revive_refused(ret_code: int)
signal actor_died(serial: int)
signal actor_stood_up(serial: int)
## The character left the world for the character screen.
signal left_field()
signal gm_state_changed(is_gm: bool)
signal revived_on_map(map_index: int, pos: Vector3, map_changed: bool)
signal local_revived(pos: Vector3, level: int, map_changed: bool)
signal vitals_changed(hp: int, max_hp: int, fp: int, max_fp: int, sp: int, max_sp: int, dp: int, max_dp: int)
signal identity_changed(char_name: String, level: int, faction: String, preset_code: String)
signal entered_field(world_serial: int, map_index: int, spawn_pos: Vector3)
signal rubberband_received(err_code: int, server_pos: Vector3)
signal remote_actor_moved(serial: int, net_index: int, pos: Vector3, has_target: bool, target_xz: Vector2, is_monster: bool)
signal actor_appeared(info: Dictionary) # monster or NPC, positions already in Godot space
signal actor_gone(info: Dictionary)
signal combat_resolved(result: Dictionary)
signal buff_updated(buff: Dictionary)
## Comes just before the matching `chat_received`. `outgoing`: the own line, `peer` is then the receiver.
signal whisper_received(peer: String, text: String, outgoing: bool)
## 0 nobody of that name is in the game, 1 they do not take whispers.
signal whisper_refused(code: int)
signal chat_received(channel: String, sender: String, text: String, is_system: bool)
signal party_updated(members: Array)
signal party_invited(info: Dictionary)
signal party_applied(info: Dictionary)
signal party_notice(code: String, info: Dictionary)
## Other players (contract section 6). `players` is serial -> player.
signal player_seen(player: Dictionary)
signal player_changed(player: Dictionary)
signal player_gone(serial: int, reason: int)
## Buffs and character (contract sections 2, 3 and 4).
signal buffs_changed(buffs: Array)
signal buff_added(target_serial: int, buff: Dictionary)
signal buff_removed(target_serial: int, code: int)
signal leveled_up(serial: int, level: int)
signal class_changed(serial: int, class_index: int)
signal class_change_offered(current_class_index: int)
signal stats_changed(stats: Dictionary)
signal potion_delays_changed(delays: Dictionary)
signal item_gained(item: Dictionary, reason: int)
signal target_changed(target_info: Dictionary)
signal talic_resonance_changed(talic_level: int, talic_name: String, talic_color: Color)
signal weapon_changed(weapon_id: String, weapon_name: String, glb_file: String)
signal license_gate_checked(license_info: Dictionary)
signal hud_visibility_changed(is_visible: bool)
signal telemetry_updated(telemetry: Dictionary)
signal protocol_warning_received(message: String)
signal lobby_overlay_requested()
signal armor_slot_changed(slot_name: String, tier_id: String)
signal pt_masteries_changed(pt_masteries: Dictionary)
signal map_portal_moved(result: Dictionary)
signal map_switch_requested(map_name: String)
signal skill_force_catalog_loaded(skill_count: int, force_count: int)
signal collection_bonuses_changed(bonuses: Dictionary)
signal currency_changed(dalant: int, gold: int)
signal boss_spawn_requested(slug: String)
signal mau_command_requested(arg: String)
signal tower_command_requested(arg: String)
signal ai_sandbox_toggled(enabled: bool)
signal corpus_spawn_requested(domain: String, query: String)
signal corpus_equip_requested(domain: String, code: String)
signal corpus_vfx_requested(code: String)
signal map_corpus_preview_toggled(enabled: bool)
signal atmosphere_command_requested(command: String, arg: String)

const RF_TO_GODOT_SCALE: float = 0.1
const GODOT_TO_RF_SCALE: float = 10.0
const PRESET_CYCLE: Array[String] = ["BM", "BF", "CM", "CF", "AA"]
const TALIC_TIERS: Array[Dictionary] = [
	{"level": 0, "name": "+0 Standard Alloy", "color": Color("#8fc9ea")},
	{"level": 4, "name": "+4 Ignis Resonance", "color": Color("#e86a48")},
	{"level": 5, "name": "+5 Favor Resonance", "color": Color("#8fc9ea")},
	{"level": 6, "name": "+6 Keen Golden Aura", "color": Color("#d8b065")},
	{"level": 7, "name": "+7 Sovereign Ether", "color": Color("#f0d7a0")},
]
const WEAPON_PRESETS: Array[Dictionary] = [
	{"id": "HORA_VULCAN", "short": "HORA", "name": "Hora Vulcan Blade", "glb": "hora_vulcan_blade.glb"},
	{"id": "PATRON_RELIC", "short": "RELIC", "name": "Patron Relic Greatsword", "glb": "patron_relic_greatsword.glb"},
	{"id": "PVP_SOVEREIGN", "short": "PVP", "name": "PvP Sovereign Blade", "glb": "pvp_sovereign_blade.glb"},
	{"id": "UNARMED", "short": "NONE", "name": "Unarmed (No Weapon)", "glb": ""},
]
const ARMOR_TIER_ORDER: Array[String] = ["t0_recruit", "t1_warrior", "t2_ranger", "t3_mystic"]

var gdext_available: bool = false
var active_phase: String = "offline_preview"
var combat_ai_enabled: bool = false
var status_detail: String = "Offline 4K PBR HQ Stage (open Login in the menu)"
var hud_chrome_visible: bool = true

var license_info: Dictionary = {
	"allowed": true,
	"outcome": "offline_preview",
	"customer_id": "",
	"revision": 0,
	"message": "Offline 4K PBR Preview",
}

var auto_select_first_character: bool = false
## True from a `start` handoff of the launcher until the character list arrives.
var _awaiting_launcher: bool = false
var _launcher_waited: float = 0.0
## True while the launcher's message on standard input is still arriving.
var _pipe_waiting: bool = false
const LAUNCHER_WAIT: float = 15.0
var cached_account_serial: int = 0
var cached_worlds: Array = []
var cached_characters: Array = []

var local_world_serial: int = 10001
var local_char_name: String = "Nyx"
var local_hp: int = 18420
var local_max_hp: int = 21500
var local_fp: int = 9640
var local_max_fp: int = 11200
var local_sp: int = 6800
var local_max_sp: int = 7200
var local_dp: int = 3400
var local_max_dp: int = 5000
var local_level: int = 65
var local_faction: String = "BELLATO UNION"
var local_preset_code: String = "BM"
var local_dalant: int = 48250000
var local_gold: int = 128400
var local_godot_pos: Vector3 = Vector3.ZERO
var local_yaw_rad: float = 0.0
var speed_buff_multiplier: float = 1.0

var active_talic_tier_idx: int = 0 # Default +0: weapons keep their original RF look until upgraded
var active_talic_level: int = 0
var active_talic_name: String = "+0 Standard Alloy"
var active_talic_color: Color = Color("#8fc9ea")

var active_weapon_idx: int = 0
var active_weapon_id: String = "HORA_VULCAN"
var active_weapon_name: String = "Hora Vulcan Blade"
var active_weapon_glb: String = "hora_vulcan_blade.glb"

var active_map_name: String = "NeutralBS1"
var armor_slot_tiers: Dictionary = {
	"helmet": "t0_recruit",
	"upper": "t0_recruit",
	"lower": "t0_recruit",
	"gauntlet": "t0_recruit",
	"shoe": "t0_recruit",
}
var pt_masteries: Dictionary = {
	"melee": 62,
	"range": 28,
	"force": 54,
	"defense": 60,
}
var practice_bypass_prereqs: bool = false
var skill_force_loaded: bool = false
var edf_skill_count: int = 0
var edf_force_count: int = 0
var skill_catalog: Array[Dictionary] = []
var force_catalog: Array[Dictionary] = []
var collection_bonuses: Dictionary = {"atk": 0, "def": 0, "hp": 0, "fp": 0, "unlocked": 0, "total": 8}

var active_target: Dictionary = {}
var active_buffs: Array[Dictionary] = []
var party_members: Array[Dictionary] = []
const PartyStore: GDScript = preload("res://scripts/core/stores/party_store.gd")
var _party: PartyStore = PartyStore.new(party_members,
	func(serial: int) -> String: return str(players.get(serial, {}).get("name", "")),
	func(x: float, y: float, z: float) -> Vector3: return rf_to_godot_pos(x, y, z))
var party_loot_mode: int:
	get: return _party.loot_mode
var party_locked: bool:
	get: return _party.locked
var party_max: int:
	get: return _party.max_members

var telemetry_snapshot: Dictionary = {
	"rx_packets": 0,
	"tx_packets": 0,
	"rx_bytes": 0,
	"tx_bytes": 0,
	"pending_speed_challenges": 0,
}

var _net_bridge: Node = null
const PlayersStore: GDScript = preload("res://scripts/core/stores/players_store.gd")
var _players: PlayersStore = PlayersStore.new(
	func(net_index: int, kind: int) -> void: _call_bridge("request_player_shape", [net_index, kind]),
	func(x: float, y: float, z: float) -> Vector3: return rf_to_godot_pos(x, y, z))
## The store's dictionary: serial -> player.
var players: Dictionary = _players.players

func _init() -> void:
	_setup_layer()
	returned_to_lobby.connect(func(_code: int) -> void: _left_world())
	left_field.connect(_left_world)
	_party.updated.connect(func() -> void: party_updated.emit(party_members))
	_party.invited.connect(func(i: Dictionary) -> void: party_invited.emit(i))
	_party.applied.connect(func(i: Dictionary) -> void: party_applied.emit(i))
	_party.notice.connect(func(c: String, i: Dictionary) -> void: party_notice.emit(c, i))
	_party.buff_added.connect(func(s: int, b: Dictionary) -> void: buff_added.emit(s, b))
	_party.buff_removed.connect(func(s: int, c: int) -> void: buff_removed.emit(s, c))
	vitals_changed.connect(func(hp: int, max_hp: int, fp: int, max_fp: int, sp: int, max_sp: int, _dp: int, _max_dp: int) -> void:
		_party.set_own({"hp_ratio": float(hp) / float(maxi(1, max_hp)), "fp_ratio": float(fp) / float(maxi(1, max_fp)),
			"sp_ratio": float(sp) / float(maxi(1, max_sp))}))
	leveled_up.connect(func(serial: int, level: int) -> void:
		if serial == local_world_serial:
			_party.set_own({"level": level}))
	returned_to_lobby.connect(func(_code: int) -> void: _party.reset())
	left_field.connect(_party.reset)
	entered_field.connect(func(serial: int, map: int, _pos: Vector3) -> void:
		_party.set_own({"serial": serial, "name": local_char_name, "level": local_level, "map_index": map}))
	_character.buffs_changed.connect(func(list: Array) -> void: buffs_changed.emit(list))
	_character.buff_added.connect(func(b: Dictionary) -> void: buff_added.emit(local_world_serial, b))
	_character.buff_removed.connect(func(code: int) -> void: buff_removed.emit(local_world_serial, code))
	_character.stats_changed.connect(func(s: Dictionary) -> void: stats_changed.emit(s))
	_character.potion_delays_changed.connect(func(d: Dictionary) -> void: potion_delays_changed.emit(d))
	_players.player_seen.connect(func(p: Dictionary) -> void: player_seen.emit(p))
	_players.player_changed.connect(func(p: Dictionary) -> void: player_changed.emit(p))
	_players.player_gone.connect(func(s: int, r: int) -> void: player_gone.emit(s, r))
const CharacterStore: GDScript = preload("res://scripts/core/stores/character_store.gd")
var _character: CharacterStore = CharacterStore.new()
## The store's containers: effects, stats, potion waits of the own character.
var buffs: Array = _character.buffs
var stats: Dictionary = _character.stats
var potion_delays: Dictionary = _character.potion_delays
var _data_bridge: Node = null
var _buff_tick_accum: float = 0.0

static func rf_to_godot_pos(rx: float, ry: float, rz: float) -> Vector3:
	return Vector3(rx * RF_TO_GODOT_SCALE, ry * RF_TO_GODOT_SCALE, -rz * RF_TO_GODOT_SCALE)

static func godot_to_rf_pos(pos: Vector3) -> Vector3:
	return Vector3(pos.x * GODOT_TO_RF_SCALE, pos.y * GODOT_TO_RF_SCALE, -pos.z * GODOT_TO_RF_SCALE)

static func race_sex_to_faction_and_preset(race_sex: int) -> Dictionary:
	match race_sex:
		0:
			return {"faction": "BELLATO UNION", "preset": "BM"}
		1:
			return {"faction": "BELLATO UNION", "preset": "BF"}
		2:
			return {"faction": "HOLY ALLIANCE CORA", "preset": "CM"}
		3:
			return {"faction": "HOLY ALLIANCE CORA", "preset": "CF"}
		4:
			return {"faction": "ACCRETIA EMPIRE", "preset": "AA"}
		_:
			return {"faction": "BELLATO UNION", "preset": "BM"}

static func preset_to_faction(preset_code: String) -> String:
	match preset_code:
		"BM", "BF":
			return "BELLATO UNION"
		"CM", "CF":
			return "HOLY ALLIANCE CORA"
		"AA":
			return "ACCRETIA EMPIRE"
		_:
			return "BELLATO UNION"

func _ready() -> void:
	entered_field.connect(_on_entered_field_reset)
	phase_changed.connect(func(phase: String, _detail: String) -> void:
		if phase == "disconnected" or phase == "error":
			is_dead = false
	)
	_init_gdext_bridges()
	_run_startup_license_gate()
	_try_autoload_nd_language()
	_load_skill_force_table()
	_check_launcher_handoff_args()

func _init_gdext_bridges() -> void:
	if ClassDB.class_exists(&"SynaptixNetworkBridge"):
		_net_bridge = ClassDB.instantiate(&"SynaptixNetworkBridge")
		_net_bridge.name = "SynaptixNetworkBridge"
		add_child(_net_bridge)
		gdext_available = true
		active_phase = "disconnected"
		status_detail = "Synaptix ready"
		_start_net_log()
	if ClassDB.class_exists(&"SynaptixDataTableBridge"):
		_data_bridge = ClassDB.instantiate(&"SynaptixDataTableBridge")
		_data_bridge.name = "SynaptixDataTableBridge"
		add_child(_data_bridge)

## Verifies offline Ed25519 `SynaptixLicense v1` `SignedCache` (`launcher-license.{json,sig,meta,rev}`)
## with ZERO outbound HTTP requests (`synaptix-license-core` `default-features = false`).
func _run_startup_license_gate() -> void:
	if not gdext_available or _net_bridge == null or not _net_bridge.has_method("check_startup_license_gate"):
		return
	var args := OS.get_cmdline_args()
	var user_args := OS.get_cmdline_user_args()
	var enforce_strict: bool = ("--enforce-license" in args) or ("--enforce-license" in user_args)
	var customer_id: String = OS.get_environment("SYNAPTIX_CUSTOMER_ID").strip_edges()
	var exe_dir: String = OS.get_executable_path().get_base_dir()
	var gate_res: Dictionary = _net_bridge.call("check_startup_license_gate", customer_id, exe_dir, enforce_strict)
	license_info = gate_res
	license_gate_checked.emit(license_info)

	if not bool(license_info.get("allowed", true)):
		status_detail = "License Gate Blocked: " + str(license_info.get("message", "missing SignedCache"))
		phase_changed.emit("license_blocked", status_detail)

func get_license_badge_text() -> String:
	if not bool(license_info.get("allowed", true)):
		return "LIC BLOCKED"
	var outcome: String = str(license_info.get("outcome", "offline_preview"))
	match outcome:
		"valid_cached", "valid_online":
			return "LIC v1 OK (REV %d)" % int(license_info.get("revision", 0))
		"unconfigured_dev":
			return "LIC DEV-OPEN"
		_:
			return "LIC PREVIEW"

## The original game folder next to the project; a released client never looks there.
func _editor_only_paths(res_paths: Array[String]) -> PackedStringArray:
	var out := PackedStringArray()
	if OS.has_feature("editor"):
		for path: String in res_paths:
			out.append(ProjectSettings.globalize_path(path))
	return out

func _try_autoload_nd_language() -> void:
	if _data_bridge == null:
		return
	var candidates := _editor_only_paths([
		"res://../../RFO_AoP_415/Client/DataTable/en-gb/NDLanguage.edf",
		"res://../../RFO_AoP_415/Client/DataTable/NDLanguage.edf",
	])
	for cand: String in candidates:
		if FileAccess.file_exists(cand):
			_data_bridge.call("load_nd_language", cand)
			break

## The skill and force table the client ships (made by `tools/build_skill_force_data.py`).
const SKILL_FORCE_TABLE: String = "res://data/skill_force.json"

func _load_skill_force_table() -> void:
	if _data_bridge == null or not _data_bridge.has_method("load_skill_force_json"):
		return
	var res: Dictionary = _data_bridge.call("load_skill_force_json", FileAccess.get_file_as_string(SKILL_FORCE_TABLE)) as Dictionary
	if not bool(res.get("ok", false)):
		push_warning("Skill and force table: %s" % str(res.get("error", "unreadable")))
		return
	skill_force_loaded = true
	edf_skill_count = int(res.get("skill_count", 0))
	edf_force_count = int(res.get("force_count", 0))
	skill_catalog = _parse_catalog_json(str(_data_bridge.call("get_skill_catalog_json")))
	force_catalog = _parse_catalog_json(str(_data_bridge.call("get_force_catalog_json")))
	skill_force_catalog_loaded.emit(edf_skill_count, edf_force_count)

func _parse_catalog_json(raw: String) -> Array[Dictionary]:
	var out: Array[Dictionary] = []
	if raw.is_empty():
		return out
	var parsed: Variant = JSON.parse_string(raw)
	if typeof(parsed) != TYPE_ARRAY:
		return out
	for item: Variant in (parsed as Array):
		if typeof(item) == TYPE_DICTIONARY:
			out.append(item as Dictionary)
	return out

func get_equipped_weapon_family() -> String:
	if active_weapon_id == "UNARMED" or active_weapon_glb.is_empty():
		return "UNARMED"
	return "MELEE"

func validate_skill_prerequisites(record_index: int, is_force: bool) -> Dictionary:
	if _data_bridge != null and skill_force_loaded and _data_bridge.has_method("validate_skill_prerequisites"):
		var res: Dictionary = _data_bridge.call(
			"validate_skill_prerequisites",
			record_index,
			is_force,
			get_equipped_weapon_family(),
			int(pt_masteries.get("melee", 62)),
			int(pt_masteries.get("range", 28)),
			int(pt_masteries.get("force", 54)),
			practice_bypass_prereqs
		) as Dictionary
		return res
	if practice_bypass_prereqs:
		return {"allowed": true, "reason": "Practice Bypass"}
	if not is_force and get_equipped_weapon_family() == "UNARMED":
		return {"allowed": false, "reason": "Requires MELEE weapon (currently UNARMED)"}
	return {"allowed": true, "reason": "OK"}

func set_practice_bypass_prereqs(enabled: bool) -> void:
	if practice_bypass_prereqs == enabled:
		return
	practice_bypass_prereqs = enabled
	pt_masteries_changed.emit(pt_masteries)
	push_system_chat("Skill/Force Practice Bypass -> %s" % ["ON" if enabled else "OFF"], "SYSTEM")

func adjust_pt_mastery(mastery_key: String, delta_pt: int) -> void:
	var k: String = mastery_key.to_lower()
	if not pt_masteries.has(k):
		return
	var next_val: int = clampi(int(pt_masteries[k]) + delta_pt, 1, 99)
	pt_masteries[k] = next_val
	pt_masteries_changed.emit(pt_masteries)

func set_armor_slot_tier(slot_name: String, tier_id: String) -> void:
	var s: String = slot_name.to_lower()
	if not armor_slot_tiers.has(s):
		return
	if not (tier_id in ARMOR_TIER_ORDER):
		return
	armor_slot_tiers[s] = tier_id
	armor_slot_changed.emit(s, tier_id)

func cycle_armor_slot_tier(slot_name: String) -> String:
	var s: String = slot_name.to_lower()
	if not armor_slot_tiers.has(s):
		return "t0_recruit"
	var cur_tier: String = str(armor_slot_tiers[s])
	var idx: int = ARMOR_TIER_ORDER.find(cur_tier)
	var next_tier: String = ARMOR_TIER_ORDER[(idx + 1) % ARMOR_TIER_ORDER.size()]
	set_armor_slot_tier(s, next_tier)
	push_system_chat("Armor Slot [%s] -> %s" % [s.to_upper(), next_tier], "SYSTEM")
	return next_tier

# --- [T7-4] wave 1c: death, GM, leaving (contract: wave1c/EVENTS_FOR_UI.md) ---

const GmCommands: GDScript = preload("res://scripts/core/gm_commands.gd")
const ATTACK_FAILURES: Dictionary = {
	-3: "Too far.", -5: "Too fast.", -6: "No good target.", -9: "Wrong weapon.", -14: "Your mastery is too low.",
	-15: "Your class does not know this skill.", -16: "No such force.", -17: "No ammunition.", -21: "Not while riding.",
	-24: "Wrong class.", -25: "Not enough HP, FP or SP.", -31: "Not in a town.", -36: "Outside the map.",
	-37: "Not possible now.", -38: "You are hidden.", -41: "Not while flying.", -50: "This target cannot be attacked.",
}

## True from the server's death notice until the server revives the character.
var is_dead: bool = false
## Set by the death window when it exists; without it the R key revives.
var death_window_present: bool = false
var gm_grade: int = 0
var login_name: String = ""

## The only test for "is this a game master" the interface should use. It only shows or hides things:
## the server refuses a GM command from an account without the grade.
func is_gm_account() -> bool:
	return gm_grade > 0

## Things that only this computer shows: for a game master (the server's own sign) and offline.
func may_show_local() -> bool:
	return not is_in_world() or is_gm_account()

func is_in_world() -> bool:
	return active_phase == "in_world_active"

func can_preview_identity() -> bool:
	return not (is_in_world() or active_phase == "zone_field_downloading") or is_gm_account()

func attack_failure_text(code: int) -> String:
	return str(ATTACK_FAILURES.get(code, "Attack refused (code %d)." % code))

## `cmd` without `%`, from `GmCommands.LIST`; `args` as one line. The server answers in the chat.
func send_gm_command(cmd: String, args: String = "") -> bool:
	if not is_in_world() or not is_gm_account() or GmCommands.find(cmd).is_empty():
		return false
	var line: String = "%" + cmd
	var rest: String = args.replace("\n", " ").strip_edges()
	if not rest.is_empty():
		line += " " + rest
	if rest.contains("%") or line.to_utf8_buffer().size() > 250:
		return false
	if not _call_bridge("send_chat", [7, line]):
		return false
	chat_received.emit("GM", local_char_name, line, false)
	return true

## Native "Logout": `[1, 6]`. The server saves the character and keeps the connection,
## `[1, 7]` answers, and the character list comes again. No new login.
func return_to_character_select() -> bool:
	if not is_in_world():
		return false
	_net_note("back to the character screen")
	return _call_bridge("return_to_lobby")

## Leaves the world in order (`[3, 41]`, the server saves) and closes the game.
func quit_game() -> void:
	if is_in_world():
		_net_note("quit game")
		_call_bridge("logout_world")
		await get_tree().create_timer(0.5).timeout
	get_tree().quit()

func _on_entered_field_reset(world_serial: int, _map_index: int, _spawn_pos: Vector3) -> void:
	is_dead = false
	_net_note("own world serial %d" % world_serial)

func _unhandled_input(event: InputEvent) -> void:
	var key: InputEventKey = event as InputEventKey
	if not is_dead or death_window_present or key == null or not key.pressed or key.echo or key.keycode != KEY_R:
		return
	var focus: Control = get_viewport().gui_get_focus_owner()
	if focus is LineEdit or focus is TextEdit:
		return
	revive_player()
	get_viewport().set_input_as_handled()

# --- [T7-4] wave 1: lobby, items, loot, forces (contract: EVENTS_FOR_UI.md) ---

const ServerForces: GDScript = preload("res://scripts/core/server_forces.gd")

## Own place in the server's player list, needed by requests that name a player.
var local_slot_index: int = 0
var bag_items: Array = []
var equipment_items: Array = []
var force_items: Array = []

func _call_bridge(method: String, args: Array = []) -> bool:
	if not gdext_available or _net_bridge == null or not _net_bridge.has_method(method):
		return false
	return bool(_net_bridge.callv(method, args))

func create_character(slot: int, char_name: String, race_sex_code: int, class_code: String, base_shape: int) -> bool:
	return _call_bridge("create_character", [slot, char_name, race_sex_code, class_code, base_shape])

func delete_character(slot: int) -> bool:
	return _call_bridge("delete_character", [slot])

## The map is loaded: the server may now show what is around the character.
func map_ready() -> bool:
	_net_note("map ready sent")
	var sent: bool = _call_bridge("send_map_ready")
	if sent:
		_entered_world()
	return sent

## Every way to wear a bag item comes through here. Armour and weapons use "equip part" [7,9];
## jewels and ammunition (tables 8, 9, 10) use [7,11]. A mount is [7,9] too: the server
## puts it in the mount slot (part 15), not on the cloak. `replace_serial` is the worn one that a
## jewel takes the place of; without it, a full kind is refused with a chat message.
func equip_item(serial: int, replace_serial: int = -1) -> bool:
	for item: Dictionary in bag_items:
		if int(item["serial"]) != serial:
			continue
		var table: int = int(item["table_code"])
		if table >= 8 and table <= 10:
			return _wear_jewel(serial, table, replace_serial)
		break
	return _call_bridge("equip_item", [0, serial])

func _wear_jewel(serial: int, table: int, replace_serial: int) -> bool:
	if replace_serial < 0:
		var worn: int = 0
		for item: Dictionary in equipment_items:
			if int(item["part"]) >= 8 and int(item["table_code"]) == table:
				worn += 1
		# The server wears at most two rings, two amulets and three kinds of ammunition.
		if worn >= (3 if table == 10 else 2):
			push_system_chat("Every %s place is taken. Take one off first." % str({8: "ring", 9: "amulet", 10: "ammunition"}[table]))
			return false
	return _call_bridge("embellish_item", [serial, replace_serial])

## A mount sent as "equip part" would push the cloak out.
func unequip_item(serial: int) -> bool:
	for item: Dictionary in equipment_items:
		if int(item["serial"]) == serial:
			return _call_bridge("unequip_item", [2 if int(item["part"]) >= 8 else 1, serial])
	return false

func drop_item(serial: int, amount: int) -> bool:
	return _call_bridge("drop_item", [0, serial, amount])

func use_potion(serial: int) -> bool:
	return _call_bridge("use_potion", [local_slot_index, local_world_serial, serial])

func pickup_loot(box_index: int) -> bool:
	return _call_bridge("pickup_item_box", [box_index, 65535])

func revive_player() -> bool:
	return _call_bridge("revive_player")

## The learned force with this serial, or an empty dictionary.
func force_entry(serial: int) -> Dictionary:
	for entry: Dictionary in force_items:
		if int(entry["serial"]) == serial:
			return entry
	return {}

## Serial of the learned force that is row `edf_index` of Force.dat; -1 when it is not learned.
func force_serial_for(edf_index: int) -> int:
	var code: String = ServerForces.code_of_row(edf_index)
	if code.is_empty():
		return -1
	for entry: Dictionary in force_items:
		if str(entry["force_code"]) == code:
			return int(entry["serial"])
	return -1

func _whole_numbers(raw: Array) -> Array:
	var out: Array = []
	for value: Variant in raw:
		var entry: Dictionary = {}
		for key: Variant in (value as Dictionary):
			entry[key] = int((value as Dictionary)[key])
		out.append(entry)
	return out

## Events added in wave 1. True when the event is done with.
func _dispatch_wave1_event(ev: Dictionary) -> bool:
	if ev.has("ItemsChanged"):
		var d: Dictionary = ev["ItemsChanged"]
		bag_items = _whole_numbers(d.get("bag", []))
		equipment_items = _whole_numbers(d.get("equipment", []))
		force_items = _whole_numbers(d.get("forces", []))
		for entry: Dictionary in force_items:
			entry["force_code"] = ServerForces.code_of(int(entry["force_index"]))
		bag_changed.emit(int(d.get("bag_count", 0)), bag_items)
		equipment_changed.emit(equipment_items)
		forces_changed.emit(force_items)
	elif ev.has("CharacterCreated"):
		var d: Dictionary = ev["CharacterCreated"]
		character_created.emit(int(d.get("ret_code", 0)), int(d.get("slot_index", 0)))
	elif ev.has("CharacterDeleted"):
		var d: Dictionary = ev["CharacterDeleted"]
		character_deleted.emit(int(d.get("ret_code", 0)), int(d.get("slot_index", 0)))
	elif ev.has("ReturnedToLobby"):
		var back_code: int = int(ev["ReturnedToLobby"].get("ret_code", 0))
		if back_code == 0:
			is_dead = false
			clear_players()
			_character.clear_buffs()
			left_field.emit()
		returned_to_lobby.emit(back_code)
	elif ev.has("ExpUpdated"):
		exp_changed.emit(clampf(float(ev["ExpUpdated"].get("exp_rate", 0)) / 100000000.0, 0.0, 1.0))
	elif ev.has("PlayerLevelUp"):
		var d: Dictionary = ev["PlayerLevelUp"].get("level_up", {})
		if int(d.get("serial", -1)) == local_world_serial:
			local_level = int(d.get("level", local_level))
			_party.set_own({"level": local_level})
			level_changed.emit(local_level)
		leveled_up.emit(int(d.get("serial", 0)), int(d.get("level", 0)))
	elif ev.has("HpAltered"):
		local_hp = int(ev["HpAltered"].get("hp", local_hp))
		_emit_vitals()
	elif ev.has("MaxVitalsUpdated"):
		var d: Dictionary = ev["MaxVitalsUpdated"].get("max_vitals", {})
		local_max_hp = maxi(1, int(d.get("max_hp", local_max_hp)))
		local_max_fp = maxi(1, int(d.get("max_fp", local_max_fp)))
		local_max_sp = maxi(1, int(d.get("max_sp", local_max_sp)))
		_emit_vitals()
	elif ev.has("MoneyUpdated"):
		var d: Dictionary = ev["MoneyUpdated"].get("money", {})
		_set_money(int(d.get("dalant", 0)), int(d.get("gold", 0)))
	elif ev.has("ItemOpCompleted"):
		var d: Dictionary = ev["ItemOpCompleted"].get("result", {})
		var op: String = {6: "drop", 8: "potion", 10: "equip", 12: "equip", 14: "unequip", 18: "upgrade", 107: "split", 109: "merge"}.get(int(d.get("sub_type", 0)), "")
		if not op.is_empty():
			item_request_result.emit(op, int(d.get("err_code", 0)))
	elif ev.has("ItemBoxAppeared"):
		var box: Dictionary = ev["ItemBoxAppeared"].get("item_box", {})
		var p: Array = box.get("pos", [0.0, 0.0, 0.0])
		loot_appeared.emit({
			"box_index": int(box.get("box_index", 0)),
			"table_code": int(box.get("item_table_code", 0)),
			"item_index": int(box.get("item_rec_index", 0)),
			"amount": int(box.get("amount", 0)),
			"owner_serial": int(box.get("owner_serial", 0)),
			"pos": rf_to_godot_pos(float(p[0]), float(p[1]), float(p[2])),
		})
	elif ev.has("ItemBoxGone"):
		loot_gone.emit(int(ev["ItemBoxGone"].get("box_index", 0)))
	elif ev.has("ItemBoxPickedUp"):
		var d: Dictionary = ev["ItemBoxPickedUp"].get("pickup", {})
		loot_result.emit(int(d.get("error_code", 0)), {
			"serial": int(d.get("item_serial", 0)),
			"table_code": int(d.get("table_code", 0)),
			"item_index": int(d.get("item_index", 0)),
			"amount": int(d.get("dur_or_amount", 0)),
			"upgrade": int(d.get("upt_info", 0)),
		})
	elif ev.has("AttackError"):
		var fail_code: int = int(ev["AttackError"].get("failure_code", 0))
		attack_failed.emit(fail_code)
		if fail_code != -5:
			push_system_chat(attack_failure_text(fail_code), "COMBAT")
	elif ev.has("PlayerDied"):
		var died_serial: int = int(ev["PlayerDied"].get("died", {}).get("serial", -1))
		if died_serial == local_world_serial:
			is_dead = true
			local_hp = 0
			# The server drops every effect at death and sends no removal for them.
			_character.clear_buffs()
			for b: Dictionary in active_buffs.duplicate():
				upsert_buff(int(b["effect_index"]), str(b["title"]), 0)
			_emit_vitals()
			local_died.emit()
			if not death_window_present:
				push_system_chat("You died. Press R to revive.", "SYSTEM")
		else:
			actor_died.emit(died_serial)
	elif ev.has("PlayerStoodUp"):
		actor_stood_up.emit(int(ev["PlayerStoodUp"].get("serial", -1)))
	elif ev.has("AccountGrade"):
		gm_grade = int(ev["AccountGrade"].get("grade", 0))
		gm_state_changed.emit(is_gm_account())
	elif ev.has("PlayerRevived"):
		var d: Dictionary = ev["PlayerRevived"].get("revived", {})
		if int(d.get("ret_code", 1)) != 0:
			revive_refused.emit(int(d.get("ret_code", 1)))
		if int(d.get("ret_code", 1)) == 0:
			is_dead = false
			local_hp = int(d.get("hp", local_hp))
			local_fp = int(d.get("fp", local_fp))
			local_sp = int(d.get("sp", local_sp))
			_emit_vitals()
			var p: Array = d.get("pos", [0.0, 0.0, 0.0])
			var where: Vector3 = rf_to_godot_pos(float(p[0]), float(p[1]), float(p[2]))
			local_godot_pos = where
			if int(d.get("zone_code", 0)) == 1:
				clear_players()
			local_revived.emit(where, int(d.get("level", 0)), int(d.get("zone_code", 0)) == 1)
			revived_on_map.emit(int(d.get("map_index", 0)), where, int(d.get("zone_code", 0)) == 1)
	else:
		return false
	return true

func _emit_vitals() -> void:
	vitals_changed.emit(local_hp, local_max_hp, local_fp, local_max_fp, local_sp, local_max_sp, local_dp, local_max_dp)

func send_portal_move(portal_index: int) -> bool:
	if gdext_available and _net_bridge != null and active_phase == "in_world_active" and _net_bridge.has_method("send_portal_move"):
		return bool(_net_bridge.call("send_portal_move", portal_index))
	return false

func request_map_switch(map_name: String) -> void:
	if map_name.is_empty():
		return
	map_switch_requested.emit(map_name)

## `SynaptixLauncher` starts the game as `"<exe>" --stdin-handoff start` and sends the session
## through standard input (a pipe). Without that argument it wrote `System/DefaultSet.tmp`.
## The game then stops at the character screen; only `--auto-enter` enters by itself.
func _check_launcher_handoff_args() -> void:
	var args := OS.get_cmdline_args()
	var user_args := OS.get_cmdline_user_args()
	if ("--auto-enter" in args) or ("--auto-enter" in user_args):
		auto_select_first_character = true

	var has_start := ("start" in args) or ("/start" in args) or ("--start" in args) \
		or ("start" in user_args) or ("--start" in user_args)
	if not has_start:
		return
	_net_note("started by the launcher")
	if not gdext_available or _net_bridge == null:
		_launcher_failed("synaptix_gdext.dll did not load. Run the launcher's file check.")
		return
	if not bool(license_info.get("allowed", true)):
		_launcher_failed(str(license_info.get("message", "SynaptixLicense v1 verification failed")))
		return

	if "--stdin-handoff" in args or "--stdin-handoff" in user_args:
		if not _net_bridge.has_method("poll_launcher_pipe"):
			_launcher_failed("synaptix_gdext.dll is older than the launcher. Run the launcher's file check.")
			return
		_pipe_waiting = true
		_poll_launcher_pipe()
		return
	_start_from_default_set_file()

## One look at the pipe; never waits. The bridge gives up on a half message after 3 seconds.
## The file is never used after `--stdin-handoff`: it could be left from an earlier session.
func _poll_launcher_pipe() -> void:
	var res: Dictionary = _net_bridge.call("poll_launcher_pipe")
	var state: String = str(res.get("state", "none"))
	if state == "pending":
		return
	_pipe_waiting = false
	if state == "ok":
		cached_characters.clear()
		gm_grade = 0
		login_name = str(res.get("account_id", ""))
		_awaiting_launcher = true
		_launcher_waited = 0.0
	else:
		_launcher_failed("The sign-in from the launcher could not be used (%s). Close the game and start it again from the launcher." % str(res.get("reason", "nothing was sent")))

func _start_from_default_set_file() -> void:
	for candidate: String in get_default_set_candidates():
		if not FileAccess.file_exists(candidate):
			continue
		var res: Dictionary = connect_from_default_set(candidate)
		if not bool(res.get("ok", false)):
			_launcher_failed("The launcher's file System/DefaultSet.tmp could not be used (%s). Close the game and start it again from the launcher." % str(res.get("error", "unknown error")))
			return
		_net_note("handoff: file")
		_wipe_used_handoff_file(candidate)
		_awaiting_launcher = true
		_launcher_waited = 0.0
		return
	_launcher_failed("The launcher's file System/DefaultSet.tmp is missing. Close the game and start it again from the launcher.")

## The login screen is built after this node, so the message waits for the end of the frame.
func _launcher_failed(message: String) -> void:
	_awaiting_launcher = false
	_net_note("launcher handoff failed")
	_show_launcher_problem.call_deferred(message)

func _show_launcher_problem(message: String) -> void:
	protocol_warning_received.emit(message)
	var overlay: Node = get_tree().root.find_child("LoginLobbyOverlay", true, false)
	if overlay != null and overlay.has_method("is_open") and not bool(overlay.call("is_open")):
		lobby_overlay_requested.emit()

## The file beside an exported game has served its purpose. Files of a development setup stay.
func _wipe_used_handoff_file(path: String) -> void:
	if OS.has_feature("editor") or path != OS.get_executable_path().get_base_dir().path_join("System/DefaultSet.tmp"):
		return
	if _net_bridge.has_method("wipe_handoff_file") and not bool(_net_bridge.call("wipe_handoff_file", path)):
		_net_note("the hand-off file could not be removed")

func get_default_set_candidates() -> PackedStringArray:
	var exe_dir := OS.get_executable_path().get_base_dir()
	var candidates := PackedStringArray([exe_dir.path_join("System/DefaultSet.tmp")])
	candidates.append_array(_editor_only_paths(["res://../../RFO_AoP_415/Client/System/DefaultSet.tmp", "res://../../System/DefaultSet.tmp"]))
	return candidates

func _start_net_log() -> void:
	if _net_bridge.has_method("set_net_log"):
		var path: String = ProjectSettings.globalize_path("user://logs/synaptix_net.log")
		_net_bridge.call("set_net_log", path, "Started " + Time.get_datetime_string_from_system(false, true))

func _net_note(text: String) -> void:
	if _net_bridge != null and _net_bridge.has_method("net_note"):
		_net_bridge.call("net_note", text)

func set_hud_chrome_visible(vis: bool) -> void:
	if hud_chrome_visible == vis:
		return
	hud_chrome_visible = vis
	hud_visibility_changed.emit(hud_chrome_visible)

func cycle_player_preset() -> void:
	var cur_idx: int = PRESET_CYCLE.find(local_preset_code)
	var next_idx: int = (cur_idx + 1) % PRESET_CYCLE.size()
	set_player_preset(PRESET_CYCLE[next_idx])

func set_player_preset(preset_code: String) -> void:
	if not (preset_code in PRESET_CYCLE):
		return
	# Race and sex come from the server. A game master may look at another body on this computer only.
	if not can_preview_identity():
		push_system_chat("Race and sex cannot be changed.", "SYSTEM")
		return
	local_preset_code = preset_code
	local_faction = preset_to_faction(preset_code)
	identity_changed.emit(local_char_name, local_level, local_faction, local_preset_code)
	push_system_chat("Switched active rigged preset to %s (%s)." % [local_preset_code, local_faction])

func cycle_talic_tier() -> void:
	if not may_show_local():
		return
	set_talic_tier_index((active_talic_tier_idx + 1) % TALIC_TIERS.size())

func set_talic_tier_index(tier_idx: int) -> void:
	var clamped: int = clampi(tier_idx, 0, TALIC_TIERS.size() - 1)
	active_talic_tier_idx = clamped
	var entry: Dictionary = TALIC_TIERS[clamped]
	active_talic_level = int(entry["level"])
	active_talic_name = str(entry["name"])
	active_talic_color = entry["color"] as Color
	talic_resonance_changed.emit(active_talic_level, active_talic_name, active_talic_color)

func cycle_weapon_preset() -> void:
	set_weapon_preset_index((active_weapon_idx + 1) % WEAPON_PRESETS.size())

func set_weapon_preset_index(wpn_idx: int) -> void:
	var clamped: int = clampi(wpn_idx, 0, WEAPON_PRESETS.size() - 1)
	active_weapon_idx = clamped
	var entry: Dictionary = WEAPON_PRESETS[clamped]
	active_weapon_id = str(entry["id"])
	active_weapon_name = str(entry["name"])
	active_weapon_glb = str(entry["glb"])
	weapon_changed.emit(active_weapon_id, active_weapon_name, active_weapon_glb)
	push_system_chat("Equipped weapon -> %s." % active_weapon_name)

func equip_corpus_weapon(weapon_id: String, display_name: String, glb_res_path: String) -> void:
	active_weapon_id = weapon_id
	active_weapon_name = display_name
	active_weapon_glb = glb_res_path
	weapon_changed.emit(active_weapon_id, active_weapon_name, active_weapon_glb)
	push_system_chat("Equipped corpus weapon -> %s." % active_weapon_name)

func request_corpus_spawn(domain: String, query: String) -> void:
	corpus_spawn_requested.emit(domain.strip_edges().to_lower(), query.strip_edges().to_lower())

func request_corpus_equip(domain: String, code: String) -> void:
	corpus_equip_requested.emit(domain.strip_edges().to_lower(), code.strip_edges().to_lower())

func request_corpus_vfx(code: String) -> void:
	corpus_vfx_requested.emit(code.strip_edges().to_lower())

func set_active_target(target_dict: Dictionary) -> void:
	active_target = target_dict
	target_changed.emit(active_target)

func clear_active_target() -> void:
	active_target = {}
	target_changed.emit(active_target)

func upsert_buff(effect_index: int, title: String, left_sec: int, is_speed_buff: bool = false) -> void:
	for i: int in range(active_buffs.size()):
		if int(active_buffs[i].get("effect_index", -1)) == effect_index:
			if left_sec <= 0:
				active_buffs.remove_at(i)
			else:
				active_buffs[i]["title"] = title
				active_buffs[i]["left_sec"] = left_sec
				active_buffs[i]["is_speed"] = is_speed_buff
			_recompute_buff_modifiers()
			buff_updated.emit({"active": left_sec > 0, "effect_index": effect_index, "title": title, "left_sec": left_sec})
			return
	if left_sec > 0:
		var rec: Dictionary = {
			"effect_index": effect_index,
			"title": title,
			"left_sec": left_sec,
			"is_speed": is_speed_buff,
		}
		active_buffs.append(rec)
		_recompute_buff_modifiers()
		buff_updated.emit({"active": true, "effect_index": effect_index, "title": title, "left_sec": left_sec})

func _recompute_buff_modifiers() -> void:
	var has_spd := false
	for b: Dictionary in active_buffs:
		if bool(b.get("is_speed", false)) and int(b.get("left_sec", 0)) > 0:
			has_spd = true
			break
	speed_buff_multiplier = 1.28 if has_spd else 1.0

func adjust_local_vitals(dhp: int, dfp: int, dsp: int, ddp: int) -> void:
	# For a server character only the server changes HP, FP, SP and DP. The local potions, rest and
	# practice damage are for the offline stage.
	if is_in_world():
		return
	local_hp = clampi(local_hp + dhp, 0, local_max_hp)
	local_fp = clampi(local_fp + dfp, 0, local_max_fp)
	local_sp = clampi(local_sp + dsp, 0, local_max_sp)
	local_dp = clampi(local_dp + ddp, 0, local_max_dp)
	vitals_changed.emit(local_hp, local_max_hp, local_fp, local_max_fp, local_sp, local_max_sp, local_dp, local_max_dp)
	party_updated.emit(party_members)

func set_collection_bonuses(bonuses: Dictionary) -> void:
	collection_bonuses = bonuses.duplicate(true)
	collection_bonuses_changed.emit(collection_bonuses)

func add_currency(d_dalant: int, d_gold: int = 0) -> void:
	local_dalant = maxi(0, local_dalant + d_dalant)
	local_gold = maxi(0, local_gold + d_gold)
	currency_changed.emit(local_dalant, local_gold)

func push_system_chat(text: String, channel_tag: String = "SYSTEM") -> void:
	chat_received.emit(channel_tag, "SYSTEM", text, true)

func inspect_default_set(default_set_path: String) -> Dictionary:
	if not gdext_available or _net_bridge == null:
		return {"ok": false, "error": "synaptix_gdext.dll not loaded"}
	var res: Dictionary = _net_bridge.call("inspect_default_set", default_set_path)
	return res

func connect_from_default_set(default_set_path: String) -> Dictionary:
	if not bool(license_info.get("allowed", true)):
		return {"ok": false, "error": str(license_info.get("message", "SynaptixLicense v1 verification failed"))}
	if not gdext_available or _net_bridge == null:
		return {"ok": false, "error": "synaptix_gdext.dll not loaded"}
	cached_characters.clear()
	gm_grade = 0
	var res: Dictionary = _net_bridge.call("connect_zone_from_default_set", default_set_path, false) # false = our own protocol version. The bridge still asks for this second value.
	login_name = str(res.get("account_id", ""))
	return res

func connect_login(host_ip: String, port: int, username: String, password: String) -> bool:
	if not bool(license_info.get("allowed", true)):
		protocol_warning_received.emit(str(license_info.get("message", "SynaptixLicense v1 verification failed")))
		return false
	if not gdext_available or _net_bridge == null:
		return false
	cached_worlds.clear()
	cached_characters.clear()
	gm_grade = 0
	login_name = username
	return bool(_net_bridge.call("connect_login", host_ip, port, username, password))

func select_world(world_index: int) -> bool:
	if not gdext_available or _net_bridge == null:
		return false
	return bool(_net_bridge.call("select_world", world_index))

func _exit_tree() -> void:
	DataText.wait_for_preload()

func select_character(slot_index: int) -> bool:
	if not gdext_available or _net_bridge == null:
		return false
	# The loading screen comes next: read the item names now, off the main thread.
	DataText.preload_tables()
	for entry_var: Variant in cached_characters:
		if typeof(entry_var) == TYPE_DICTIONARY:
			var entry: Dictionary = entry_var
			if int(entry.get("slot_index", -1)) == slot_index:
				_apply_selected_character_meta(entry)
				break
	return bool(_net_bridge.call("select_character", slot_index))

func disconnect_session() -> void:
	_party.reset()
	_left_world()
	if gdext_available and _net_bridge != null:
		_net_bridge.call("shutdown_worker")
	cached_worlds.clear()
	cached_characters.clear()
	active_phase = "disconnected" if gdext_available else "offline_preview"
	status_detail = "Disconnected (Offline 4K HQ Stage)"
	phase_changed.emit(active_phase, status_detail)

func request_lobby_overlay() -> void:
	lobby_overlay_requested.emit()

func send_move(move_type: int, cur_godot_pos: Vector3, tar_godot_pos: Vector3, direct: int = 1, add_speed: float = 0.0) -> void:
	if gdext_available and _net_bridge != null and active_phase == "in_world_active" and not is_dead:
		var rf_cur := godot_to_rf_pos(cur_godot_pos)
		var rf_tar := godot_to_rf_pos(tar_godot_pos)
		_net_bridge.call("send_move", move_type, rf_cur, int(roundf(rf_tar.x)), int(roundf(rf_tar.z)), direct, add_speed)

func send_real_move(cur_godot_pos: Vector3) -> void:
	if gdext_available and _net_bridge != null and active_phase == "in_world_active" and not is_dead:
		_net_bridge.call("send_real_move", godot_to_rf_pos(cur_godot_pos))

func send_stop(cur_godot_pos: Vector3) -> void:
	if gdext_available and _net_bridge != null and active_phase == "in_world_active" and not is_dead:
		_net_bridge.call("send_stop", godot_to_rf_pos(cur_godot_pos))

func send_attack_gen(dst_id: int, dst_index: int, att_part: int = 0, bullet_serial: int = 65535) -> bool:
	if gdext_available and _net_bridge != null and active_phase == "in_world_active" and not is_dead:
		return bool(_net_bridge.call("send_attack_gen", dst_id, dst_index, att_part, bullet_serial))
	return false

func send_attack_skill(dst_id: int, dst_index: int, effect_code: int, skill_index: int, target_godot_pos: Vector3) -> bool:
	if gdext_available and _net_bridge != null and active_phase == "in_world_active" and not is_dead:
		var rf_tar := godot_to_rf_pos(target_godot_pos)
		return bool(_net_bridge.call("send_attack_skill", dst_id, dst_index, effect_code, skill_index, int(roundf(rf_tar.x)), int(roundf(rf_tar.z))))
	return false

func send_attack_force(dst_id: int, dst_index: int, force_serial: int, target_godot_pos: Vector3) -> bool:
	if gdext_available and _net_bridge != null and active_phase == "in_world_active" and not is_dead:
		var rf_tar := godot_to_rf_pos(target_godot_pos)
		return bool(_net_bridge.call("send_attack_force", dst_id, dst_index, force_serial, int(roundf(rf_tar.x)), int(roundf(rf_tar.z))))
	return false

## True when the whisper left the client. The limits are the server's, in bytes.
func send_whisper(target_name: String, text: String) -> bool:
	var who: String = target_name.strip_edges()
	var line: String = text.strip_edges()
	if who.is_empty() or line.is_empty() or who.to_utf8_buffer().size() > 16 or not is_in_world():
		return false
	return _call_bridge("send_whisper", [who, line])

func send_chat_message(channel_name: String, text: String) -> void:
	var trimmed: String = text.strip_edges()
	if trimmed.is_empty():
		return
	# The last guard for every sender: no "/" line reaches a channel, as the server reads no such commands and
	# others would read it, a whisper included. "/w" is parsed by the chat windows (`ui/chat_guard.gd`).
	if trimmed.begins_with("/"):
		push_system_chat("Unknown command: %s" % trimmed.get_slice(" ", 0))
		return
	# A game master's server command goes to the server, not to a local preview with the same name.
	if trimmed.begins_with("%") and active_phase == "in_world_active" and is_gm_account():
		var gm_word: String = trimmed.substr(1).get_slice(" ", 0).to_lower()
		if not GmCommands.find(gm_word).is_empty():
			send_gm_command(gm_word, trimmed.substr(gm_word.length() + 1))
			return
	var sub_type: int = 2
	match channel_name.to_upper():
		"PARTY":
			sub_type = 5
		"GUILD":
			sub_type = 99
		"RACE":
			sub_type = 8
		"MAP":
			sub_type = 11
		"TRADE":
			sub_type = 20
		_:
			sub_type = 2
	# A player's "%" line goes to the server, which checks the grade; nothing happens here.
	if trimmed.begins_with("%") and not may_show_local():
		sub_type = 7
	elif trimmed.begins_with("%"):
		sub_type = 7
		var low: String = trimmed.to_lower()
		if low == "%boss" or low.begins_with("%boss "):
			var arg_s: String = trimmed.substr(5).strip_edges().to_lower()
			chat_received.emit(channel_name.to_upper(), local_char_name, trimmed, false)
			boss_spawn_requested.emit(arg_s)
			return
		elif low == "%spawn" or low.begins_with("%spawn "):
			var sp_arg: String = trimmed.substr(6).strip_edges().to_lower()
			chat_received.emit(channel_name.to_upper(), local_char_name, trimmed, false)
			corpus_spawn_requested.emit("monsters", sp_arg)
			return
		elif low == "%npc" or low.begins_with("%npc "):
			var npc_arg: String = trimmed.substr(4).strip_edges().to_lower()
			chat_received.emit(channel_name.to_upper(), local_char_name, trimmed, false)
			corpus_spawn_requested.emit("npcs", npc_arg)
			return
		elif low == "%animus" or low.begins_with("%animus "):
			var an_arg: String = trimmed.substr(7).strip_edges().to_lower()
			chat_received.emit(channel_name.to_upper(), local_char_name, trimmed, false)
			corpus_spawn_requested.emit("animus", an_arg)
			return
		elif low == "%mau" or low.begins_with("%mau "):
			var mau_arg: String = trimmed.substr(4).strip_edges().to_lower()
			chat_received.emit(channel_name.to_upper(), local_char_name, trimmed, false)
			mau_command_requested.emit(mau_arg)
			return
		elif low == "%tower" or low.begins_with("%tower "):
			var twr_arg: String = trimmed.substr(6).strip_edges().to_lower()
			chat_received.emit(channel_name.to_upper(), local_char_name, trimmed, false)
			tower_command_requested.emit(twr_arg)
			return
		elif low == "%weapon" or low.begins_with("%weapon "):
			var wpn_arg: String = trimmed.substr(7).strip_edges().to_lower()
			chat_received.emit(channel_name.to_upper(), local_char_name, trimmed, false)
			corpus_equip_requested.emit("weapons", wpn_arg)
			return
		elif low == "%shield" or low.begins_with("%shield "):
			var shd_arg: String = trimmed.substr(7).strip_edges().to_lower()
			chat_received.emit(channel_name.to_upper(), local_char_name, trimmed, false)
			corpus_equip_requested.emit("shields", shd_arg)
			return
		elif low == "%booster" or low.begins_with("%booster "):
			var bst_arg: String = trimmed.substr(8).strip_edges().to_lower()
			chat_received.emit(channel_name.to_upper(), local_char_name, trimmed, false)
			corpus_equip_requested.emit("boosters", bst_arg)
			return
		elif low == "%mount" or low.begins_with("%mount "):
			var mnt_arg: String = trimmed.substr(6).strip_edges().to_lower()
			chat_received.emit(channel_name.to_upper(), local_char_name, trimmed, false)
			corpus_equip_requested.emit("mounts", mnt_arg)
			return
		elif low == "%vfx" or low.begins_with("%vfx "):
			var vfx_arg: String = trimmed.substr(4).strip_edges().to_lower()
			chat_received.emit(channel_name.to_upper(), local_char_name, trimmed, false)
			corpus_vfx_requested.emit(vfx_arg)
			return
		elif low == "%map_preview" or low.begins_with("%map_preview "):
			var mp_arg: String = trimmed.substr(12).strip_edges().to_lower()
			chat_received.emit(channel_name.to_upper(), local_char_name, trimmed, false)
			var mp_on: bool = not (mp_arg in ["off", "0", "false", "clear"])
			map_corpus_preview_toggled.emit(mp_on)
			return
		elif low == "%ai" or low.begins_with("%ai "):
			var ai_arg: String = trimmed.substr(3).strip_edges().to_lower()
			chat_received.emit(channel_name.to_upper(), local_char_name, trimmed, false)
			if ai_arg in ["on", "1", "true", "start"]:
				combat_ai_enabled = true
			elif ai_arg in ["off", "0", "false", "stop"]:
				combat_ai_enabled = false
			else:
				combat_ai_enabled = not combat_ai_enabled
			ai_sandbox_toggled.emit(combat_ai_enabled)
			return
		var first_word: String = low.substr(1).get_slice(" ", 0)
		if first_word in ["sky", "time", "tod", "weather"]:
			chat_received.emit(channel_name.to_upper(), local_char_name, trimmed, false)
			atmosphere_command_requested.emit(first_word, low.substr(first_word.length() + 1).strip_edges())
			return

	if gdext_available and _net_bridge != null and active_phase == "in_world_active":
		if sub_type == 99:
			_net_bridge.call("send_guild_chat", 0, trimmed)
		else:
			_net_bridge.call("send_chat", sub_type, trimmed)
		if sub_type != 7:
			return # The server sends the line back to the sender.
	chat_received.emit(channel_name.to_upper(), local_char_name, trimmed, false)

## Party requests. The server answers with its own message; nothing is changed here in advance.
func _party_call(method: String, args: Array = []) -> bool:
	return is_in_world() and _call_bridge(method, args)

func send_party_invite(dst_index: int) -> void:
	_party_call("send_party_invite", [dst_index])

func invite_by_name(char_name: String) -> void:
	_party_call("send_away_party_invite", [char_name])

## Answers an invitation (0: the newest). Refusing is only sent for an invitation by name.
## The server holds one invitation per player, the newest: an older one is dropped by it without an answer.
func answer_party_invite(accept: bool, leader_serial: int = 0) -> void:
	var i: Dictionary = _party.take(_party.invites, leader_serial)
	if i.is_empty():
		return
	if bool(i["by_name"]):
		_party_call("party_away_answer", [accept, i["leader_index"], i["leader_serial"]])
	elif accept:
		_party_call("send_party_invite_answer", [i["leader_index"], i["leader_serial"]])

func apply_to_party(leader_net_index: int) -> void:
	_party_call("party_apply", [leader_net_index])

## Answers an application (0: the newest).
func answer_application(accept: bool, applicant_serial: int = 0) -> void:
	var a: Dictionary = _party.take(_party.applications, applicant_serial)
	if accept and not a.is_empty():
		_party_call("party_accept_applicant", [a["applicant_index"], a["applicant_serial"]])

func send_party_leave() -> void:
	_party_call("send_party_leave")

func kick_member(serial: int) -> void:
	_party_call("send_party_kick", [serial])

func disband_party() -> void:
	_party_call("send_party_disjoint")

func hand_over_party(serial: int) -> void:
	_party_call("send_party_succession", [serial])

func lock_party(locked: bool) -> void:
	_party_call("send_party_lock", [locked])

func set_loot_mode(mode: int) -> void:
	_party_call("send_party_loot_share", [mode])

func _apply_selected_character_meta(slot_dict: Dictionary) -> void:
	local_char_name = str(slot_dict.get("name", local_char_name))
	local_level = int(slot_dict.get("level", local_level))
	var fp_info: Dictionary = race_sex_to_faction_and_preset(int(slot_dict.get("race_sex_code", 0)))
	local_faction = str(fp_info["faction"])
	local_preset_code = str(fp_info["preset"])
	_party.set_own({"name": local_char_name, "level": local_level})
	identity_changed.emit(local_char_name, local_level, local_faction, local_preset_code)
	party_updated.emit(party_members)

func _process(delta: float) -> void:
	_tick_local_buff_timers(delta)
	if _pipe_waiting:
		_poll_launcher_pipe()
	if _awaiting_launcher:
		# Capped, so the frames spent loading the first map do not count as waiting.
		_launcher_waited += minf(delta, 0.1)
		if _launcher_waited > LAUNCHER_WAIT:
			_launcher_failed("The world server does not answer. Close the game and start it again from the launcher.")
	if not gdext_available or _net_bridge == null:
		return
	var raw_json: String = str(_net_bridge.call("poll_events_json", 256))
	if raw_json == "[]" or raw_json.is_empty():
		return
	var parsed: Variant = JSON.parse_string(raw_json)
	if typeof(parsed) != TYPE_ARRAY:
		return
	for item: Variant in (parsed as Array):
		if typeof(item) == TYPE_DICTIONARY:
			_dispatch_event(item as Dictionary)

func _tick_local_buff_timers(delta: float) -> void:
	if active_buffs.is_empty():
		return
	_buff_tick_accum += delta
	if _buff_tick_accum < 1.0:
		return
	var step_sec: int = int(floorf(_buff_tick_accum))
	_buff_tick_accum -= float(step_sec)
	var changed := false
	for i: int in range(active_buffs.size() - 1, -1, -1):
		var rem: int = int(active_buffs[i].get("left_sec", 0)) - step_sec
		if rem <= 0:
			var exp_idx: int = int(active_buffs[i].get("effect_index", 0))
			var exp_title: String = str(active_buffs[i].get("title", "Buff"))
			active_buffs.remove_at(i)
			changed = true
			buff_updated.emit({"active": false, "effect_index": exp_idx, "title": exp_title, "left_sec": 0})
		else:
			active_buffs[i]["left_sec"] = rem
			changed = true
	if changed:
		_recompute_buff_modifiers()
		buff_updated.emit({"active": true})

func split_item(serial: int, amount: int) -> bool:
	return amount > 0 and _call_bridge("split_stack", [serial, amount])

func merge_items(from_serial: int, to_serial: int, amount: int) -> bool:
	return amount > 0 and from_serial != to_serial and _call_bridge("merge_stacks", [from_serial, to_serial, amount])

## Filled sockets of an item's upgrade value, counted from the first: the "+n".
func upgrade_level(upgrade: int) -> int:
	return talics(upgrade).size()

func talics(upgrade: int) -> PackedInt32Array:
	var out: PackedInt32Array = PackedInt32Array()
	if upgrade == 0:
		return out
	for socket: int in range(7):
		var talic: int = (upgrade >> (4 * socket)) & 0x0F
		if talic == 0x0F:
			break
		out.append(talic)
	return out

func _on_character_change(change: Variant) -> void:
	if not change is Dictionary:
		return
	var kind: String = str((change as Dictionary).keys()[0])
	var d: Dictionary = change[kind]
	match kind:
		"Stats":
			_character.set_stats(d.get("values", []))
		"Stat":
			_character.set_stat(int(d.get("index", -1)), int(d.get("value", 0)))
		"PotionDelays":
			_character.set_potion_delays(d.get("delays", []))
		"Class":
			class_changed.emit(int(d.get("serial", 0)), int(d.get("class_index", 0)))
		"ClassOffered":
			class_change_offered.emit(int(d.get("current", 0)))
		"Vital":
			var value: int = int(d.get("value", 0))
			match int(d.get("kind", -1)):
				0:
					local_hp = value
				1:
					local_fp = value
				2:
					local_sp = value
				3:
					local_dp = value
			_emit_vitals()
		"ItemGained":
			for item: Dictionary in bag_items:
				if int(item.get("serial", -1)) == int(d.get("serial", -2)):
					item_gained.emit(item, int(d.get("reason", -1)))
					return

func clear_players() -> void:
	_players.clear()

func _own_serial() -> int:
	return local_world_serial

func _own_name() -> String:
	return local_char_name

func _own_net_index() -> int:
	return local_slot_index

func _player_name(serial: int) -> String:
	return str(players.get(serial, {}).get("name", ""))

func _set_money(dalant: int, gold: int) -> void:
	local_dalant = dalant
	local_gold = gold
	currency_changed.emit(local_dalant, local_gold)

func _dispatch_event(ev: Dictionary) -> void:
	if _apply_event(ev):
		return
	if ev.has("ClassSelected"):
		var picked: Dictionary = ev["ClassSelected"].get("outcome", {})
		if int(picked.get("ret_code", 1)) == 0:
			class_changed.emit(local_world_serial, int(picked.get("class_index", -1)))
		return
	if ev.has("Character"):
		_on_character_change(ev["Character"].get("change", null))
		return
	if ev.has("PlayerSighted"):
		_players.sighted(ev["PlayerSighted"].get("player", {}))
		return
	if ev.has("PlayerShape"):
		_players.shape(ev["PlayerShape"].get("shape", {}))
		return
	if ev.has("PlayerGone"):
		_players.gone(ev["PlayerGone"].get("player", {}))
		return
	if _dispatch_wave1_event(ev):
		return
	if ev.has("PhaseChanged"):
		var d: Dictionary = ev["PhaseChanged"]
		active_phase = str(d.get("phase", active_phase)).to_snake_case()
		status_detail = str(d.get("detail", ""))
		phase_changed.emit(active_phase, status_detail)
		if _awaiting_launcher and (active_phase == "error" or active_phase == "disconnected"):
			_launcher_failed("The world could not be entered with the launcher's login. Close the game and start it again from the launcher. (%s)" % status_detail)
	elif ev.has("WorldListReceived"):
		var d: Dictionary = ev["WorldListReceived"]
		cached_account_serial = int(d.get("account_serial", 0))
		cached_worlds = d.get("worlds", [])
		world_list_received.emit(cached_account_serial, cached_worlds)
		if auto_select_first_character and not cached_worlds.is_empty():
			for idx: int in range(cached_worlds.size()):
				var w: Dictionary = cached_worlds[idx]
				var is_open: bool = bool(w.get("open", w.get("is_open", true)))
				if is_open:
					select_world(idx)
					break
	elif ev.has("CharacterListReceived"):
		var d: Dictionary = ev["CharacterListReceived"]
		cached_characters = d.get("characters", [])
		_awaiting_launcher = false
		character_list_received.emit(cached_characters)
		if auto_select_first_character and not cached_characters.is_empty():
			var first_char: Dictionary = cached_characters[0]
			select_character(int(first_char.get("slot_index", 0)))
	elif ev.has("EnteredField"):
		var d: Dictionary = ev["EnteredField"]
		local_world_serial = int(d.get("world_serial", local_world_serial))
		var base: Dictionary = d.get("base", {})
		local_hp = int(base.get("hp", local_hp))
		local_max_hp = maxi(1, int(base.get("max_hp", local_max_hp)))
		local_fp = int(base.get("fp", local_fp))
		local_max_fp = maxi(1, int(base.get("max_fp", local_max_fp)))
		local_sp = int(base.get("sp", local_sp))
		local_max_sp = maxi(1, int(base.get("max_sp", local_max_sp)))
		local_dp = int(base.get("dp", local_dp))
		local_max_dp = maxi(1, int(base.get("max_dp", local_max_dp)))
		vitals_changed.emit(
			local_hp, local_max_hp,
			local_fp, local_max_fp,
			local_sp, local_max_sp,
			local_dp, local_max_dp
		)
		local_slot_index = int(base.get("zone_index", 0))
		exp_changed.emit(clampf(float(base.get("exp_rate", 0)) / 100000000.0, 0.0, 1.0))
		var pos_arr: Array = base.get("position", [0.0, 0.0, 0.0])
		var spawn := rf_to_godot_pos(float(pos_arr[0]), float(pos_arr[1]), float(pos_arr[2]))
		local_godot_pos = spawn
		entered_field.emit(local_world_serial, int(base.get("map_index", 0)), spawn)
	elif ev.has("VitalsUpdated"):
		var d: Dictionary = ev["VitalsUpdated"]
		local_hp = int(d.get("hp", local_hp))
		local_fp = int(d.get("fp", local_fp))
		local_sp = int(d.get("sp", local_sp))
		local_dp = int(d.get("dp", local_dp))
		vitals_changed.emit(
			local_hp, local_max_hp,
			local_fp, local_max_fp,
			local_sp, local_max_sp,
			local_dp, local_max_dp
		)
	elif ev.has("CombatResolved"):
		var res_dict: Dictionary = ev["CombatResolved"].get("result", {})
		combat_resolved.emit(res_dict)
	elif ev.has("BuffUpdated"):
		var b_dict: Dictionary = ev["BuffUpdated"].get("buff", {})
		_character.track_buff(b_dict)
		var eff_idx: int = int(b_dict.get("effect_index", 0))
		var is_act: bool = bool(b_dict.get("active", false))
		var left_s: int = int(b_dict.get("left_time_sec", 0)) if is_act else 0
		upsert_buff(eff_idx, "FORCE #%d" % eff_idx, left_s, false)
	elif ev.has("ChatReceived"):
		var c_dict: Dictionary = ev["ChatReceived"].get("chat", {})
		var mtype: int = int(c_dict.get("message_type", 0))
		var ch_label := "NORMAL"
		# The server's numbers: [2, 10] CHAT_TYPE_*, [2, 11] ANNOUNCE_TYPE_*, 255 is a notice.
		match mtype:
			0, 255:
				ch_label = "SYSTEM"
			2:
				ch_label = "WHISPER"
			3:
				ch_label = "PARTY"
			4, 10, 13, 14, 18:
				ch_label = "RACE"
			5, 12:
				ch_label = "GM"
			7, 8, 11:
				ch_label = "GUILD"
			9:
				ch_label = "MAP"
			19:
				ch_label = "TRADE"
		var who: String = str(c_dict.get("sender_name", "PLAYER"))
		if mtype == 2 or mtype == 12:
			# The server answers the sender with the same message, under the receiver's name.
			var outgoing: bool = int(c_dict.get("sender_serial", 0)) == local_world_serial
			whisper_received.emit(who, str(c_dict.get("text", "")), outgoing)
			if outgoing:
				who = "→ " + who
		chat_received.emit(
			ch_label,
			who,
			str(c_dict.get("text", "")),
			ch_label == "SYSTEM"
		)
	elif ev.has("WhisperRefused"):
		var blocked: bool = bool(ev["WhisperRefused"].get("blocked", false))
		# A window that listens writes its own words.
		if whisper_refused.get_connections().is_empty():
			push_system_chat("That player does not take your whispers." if blocked else "The whisper did not arrive.")
		whisper_refused.emit(1 if blocked else 0)
	elif ev.has("Party"):
		_party.apply(ev["Party"].get("event", null))
	elif ev.has("ServerCapabilitiesReceived"):
		var caps: Dictionary = ev["ServerCapabilitiesReceived"].get("capabilities", {})
		if int(caps.get("max_party_size", 0)) > 0:
			_party.max_members = int(caps["max_party_size"])
	elif ev.has("LocalRubberband"):
		var d: Dictionary = ev["LocalRubberband"]
		var p: Array = d.get("server_pos", [0.0, 0.0, 0.0])
		var gpos := rf_to_godot_pos(float(p[0]), float(p[1]), float(p[2]))
		local_godot_pos = gpos
		rubberband_received.emit(int(d.get("err_code", 0)), gpos)
	elif ev.has("RemoteActorMoved"):
		var m: Dictionary = ev["RemoteActorMoved"].get("motion", {})
		var c: Array = m.get("cur", [0.0, 0.0, 0.0])
		var gcur := rf_to_godot_pos(float(c[0]), float(c[1]), float(c[2]))
		var net_idx_v: Variant = m.get("net_index", null)
		var net_idx: int = int(net_idx_v) if net_idx_v != null else 0
		var has_tar: bool = m.get("target_xz") != null
		var tar := Vector2.ZERO
		if has_tar:
			var t_arr: Array = m["target_xz"]
			tar = Vector2(float(t_arr[0]) * RF_TO_GODOT_SCALE, -float(t_arr[1]) * RF_TO_GODOT_SCALE)
		remote_actor_moved.emit(
			int(m.get("serial", 0)),
			net_idx,
			gcur,
			has_tar,
			tar,
			bool(m.get("is_monster", false))
		)
	elif ev.has("ActorAppeared"):
		var a: Dictionary = (ev["ActorAppeared"].get("actor", {}) as Dictionary).duplicate()
		var ap: Array = a.get("pos", [0.0, 0.0, 0.0])
		a["pos"] = rf_to_godot_pos(float(ap[0]), float(ap[1]), float(ap[2]))
		if a.get("target_xz", null) != null:
			var at: Array = a["target_xz"]
			a["target_xz"] = Vector2(float(at[0]) * RF_TO_GODOT_SCALE, -float(at[1]) * RF_TO_GODOT_SCALE)
		actor_appeared.emit(a)
	elif ev.has("ActorGone"):
		actor_gone.emit(ev["ActorGone"].get("actor", {}))
	elif ev.has("MapPortalMoved"):
		var pm_dict: Dictionary = ev["MapPortalMoved"].get("portal", {})
		if int(pm_dict.get("err_code", 1)) == 0:
			clear_players()
		map_portal_moved.emit(pm_dict)
	elif ev.has("TelemetrySnapshot"):
		telemetry_snapshot = ev["TelemetrySnapshot"]
		telemetry_updated.emit(telemetry_snapshot)
	elif ev.has("ProtocolWarning"):
		var msg: String = str(ev["ProtocolWarning"].get("message", ""))
		protocol_warning_received.emit(msg)
