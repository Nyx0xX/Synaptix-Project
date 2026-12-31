class_name AtmosphereSyncBridge
extends Node
## Thin Server Atmosphere / Time / Weather / Chip War Sync Adapter (`core/atmosphere_sync_bridge.gd`).
## - Strictly typed for Godot 4.8 (`inferred_declaration = 2`): ZERO `:=` anywhere.
## - Bridges `SynaptixNetworkBridge` (`gdext`) atmosphere signals and decoded JSON events
##   into `atmosphere_director.gd` via `get_tree().call_group("atmosphere", "apply_server_snapshot", snapshot)`.
## - Complete safe offline no-op when disconnected or when `gdext` is unavailable so local
##   `%sky`, `%time`, `%tod`, and `%weather` commands continue working undisturbed.
## - Zero edits required to `main_client.gd`, `client_session.gd`, or `atmosphere_director.gd`.

const CONTRACT_VERSION: int = 1

@export var network_bridge_path: NodePath = NodePath("")
@export var auto_request_on_map_change: bool = true

var _bound_bridge: Node = null
var _last_snapshot: Dictionary = {}
var _snapshots_applied: int = 0
var _signals_bound: bool = false


func _ready() -> void:
	_try_bind_network_bridge()
	if ClientSession != null and ClientSession.has_signal("map_portal_moved"):
		if not ClientSession.map_portal_moved.is_connected(_on_map_portal_moved):
			ClientSession.map_portal_moved.connect(_on_map_portal_moved)


func _exit_tree() -> void:
	_unbind_network_bridge()


func is_bridge_bound() -> bool:
	return _bound_bridge != null and _signals_bound


func get_applied_count() -> int:
	return _snapshots_applied


func get_last_snapshot() -> Dictionary:
	return _last_snapshot.duplicate(true)


func _try_bind_network_bridge() -> void:
	var candidate: Node = null
	if not network_bridge_path.is_empty():
		candidate = get_node_or_null(network_bridge_path)
	if candidate == null and ClientSession != null:
		var raw_bridge: Variant = ClientSession.get("_net_bridge")
		if raw_bridge is Node:
			candidate = raw_bridge as Node
	if candidate == null:
		return
	bind_network_bridge(candidate)


func bind_network_bridge(bridge: Node) -> bool:
	if bridge == null:
		return false
	if _bound_bridge == bridge and _signals_bound:
		return true
	_unbind_network_bridge()
	_bound_bridge = bridge
	var bound_any: bool = false
	if bridge.has_signal("atmosphere_snapshot_received"):
		bridge.connect("atmosphere_snapshot_received", _on_atmosphere_snapshot_json)
		bound_any = true
	if bridge.has_signal("world_time_synced"):
		bridge.connect("world_time_synced", _on_world_time_synced)
		bound_any = true
	if bridge.has_signal("weather_state_synced"):
		bridge.connect("weather_state_synced", _on_weather_state_synced)
		bound_any = true
	if bridge.has_signal("chip_war_phase_synced"):
		bridge.connect("chip_war_phase_synced", _on_chip_war_phase_synced)
		bound_any = true
	_signals_bound = bound_any
	return bound_any


func _unbind_network_bridge() -> void:
	if _bound_bridge == null or not is_instance_valid(_bound_bridge):
		_bound_bridge = null
		_signals_bound = false
		return
	if _bound_bridge.has_signal("atmosphere_snapshot_received") and _bound_bridge.is_connected("atmosphere_snapshot_received", _on_atmosphere_snapshot_json):
		_bound_bridge.disconnect("atmosphere_snapshot_received", _on_atmosphere_snapshot_json)
	if _bound_bridge.has_signal("world_time_synced") and _bound_bridge.is_connected("world_time_synced", _on_world_time_synced):
		_bound_bridge.disconnect("world_time_synced", _on_world_time_synced)
	if _bound_bridge.has_signal("weather_state_synced") and _bound_bridge.is_connected("weather_state_synced", _on_weather_state_synced):
		_bound_bridge.disconnect("weather_state_synced", _on_weather_state_synced)
	if _bound_bridge.has_signal("chip_war_phase_synced") and _bound_bridge.is_connected("chip_war_phase_synced", _on_chip_war_phase_synced):
		_bound_bridge.disconnect("chip_war_phase_synced", _on_chip_war_phase_synced)
	_bound_bridge = null
	_signals_bound = false


func _is_online_session() -> bool:
	if ClientSession == null:
		return false
	var phase: String = str(ClientSession.active_phase).to_lower()
	return phase == "in_world_active" or phase == "zone_field_downloading"


func _on_map_portal_moved(res: Dictionary) -> void:
	if not auto_request_on_map_change or not _is_online_session():
		return
	var map_name: String = str(res.get("map_name", "")).strip_edges()
	request_server_sync(map_name)


func request_server_sync(map_id: String = "") -> bool:
	if _bound_bridge == null:
		_try_bind_network_bridge()
	if _bound_bridge == null or not _is_online_session():
		return false
	if _bound_bridge.has_method("request_atmosphere_sync"):
		var ok_var: Variant = _bound_bridge.call("request_atmosphere_sync", map_id)
		return bool(ok_var)
	return false


func _on_atmosphere_snapshot_json(snapshot_json: String) -> void:
	if snapshot_json.strip_edges().is_empty():
		return
	var parsed: Variant = JSON.parse_string(snapshot_json)
	if typeof(parsed) != TYPE_DICTIONARY:
		return
	apply_decoded_snapshot(parsed as Dictionary)


func _on_world_time_synced(day_fraction: float, day_length_sec: float, slew: bool) -> void:
	var frac: float = clampf(day_fraction, 0.0, 1.0)
	var day_len: float = clampf(day_length_sec, 60.0, 864000.0)
	var snap: Dictionary = {
		"version": CONTRACT_VERSION,
		"day_fraction": frac,
		"day_length_s": day_len,
	}
	_last_snapshot = snap
	_snapshots_applied += 1
	var tree: SceneTree = get_tree()
	if tree != null:
		tree.call_group("atmosphere", "set_world_time", frac, day_len, slew)


func _on_weather_state_synced(state_id: String, intensity: float, transition_sec: float) -> void:
	var clean_id: String = state_id.strip_edges().to_lower()
	if clean_id.is_empty():
		return
	var clamped_int: float = clampf(intensity, 0.0, 1.0)
	var clamped_trans: float = clampf(transition_sec, 0.0, 600.0)
	var snap: Dictionary = {
		"version": CONTRACT_VERSION,
		"weather_id": clean_id,
		"intensity": clamped_int,
		"transition_s": clamped_trans,
	}
	_last_snapshot = snap
	_snapshots_applied += 1
	var tree: SceneTree = get_tree()
	if tree != null:
		tree.call_group("atmosphere", "apply_server_snapshot", snap)


func _on_chip_war_phase_synced(phase: int, progress: float, winner_faction: int) -> void:
	var clamped_phase: int = clampi(phase, 0, 4)
	var clamped_prog: float = clampf(progress, 0.0, 1.0)
	var clamped_winner: int = clampi(winner_faction, -1, 2)
	var snap: Dictionary = {
		"version": CONTRACT_VERSION,
		"war_phase": clamped_phase,
		"war_progress": clamped_prog,
		"war_winner": clamped_winner,
	}
	_last_snapshot = snap
	_snapshots_applied += 1
	var tree: SceneTree = get_tree()
	if tree != null:
		tree.call_group("atmosphere", "apply_server_snapshot", snap)


## Pure normalizer: converts any decoded `synaptix-protocol` atmosphere payload into the exact
## `version: 1` Dictionary schema expected by `atmosphere_director.gd::apply_server_snapshot()`.
static func build_director_snapshot(raw: Dictionary) -> Dictionary:
	var out: Dictionary = {"version": CONTRACT_VERSION}
	if raw.has("version"):
		var ver: int = int(raw.get("version", CONTRACT_VERSION))
		if ver != CONTRACT_VERSION:
			return {}
		out["version"] = ver

	if raw.has("server_unix_ms") and raw["server_unix_ms"] != null:
		var unix_ms: int = int(raw["server_unix_ms"])
		if unix_ms > 0:
			out["server_unix_ms"] = unix_ms

	if raw.has("day_fraction") and raw["day_fraction"] != null:
		var frac: float = float(raw["day_fraction"])
		if is_finite(frac) and frac >= 0.0 and frac <= 1.0:
			out["day_fraction"] = frac

	var raw_day_len: Variant = raw.get("day_length_s", raw.get("day_length_sec", null))
	if raw_day_len != null:
		var dlen: float = float(raw_day_len)
		if is_finite(dlen):
			out["day_length_s"] = clampf(dlen, 60.0, 864000.0)

	if raw.has("map_id") and raw["map_id"] != null:
		var mid: String = str(raw["map_id"]).strip_edges()
		if not mid.is_empty():
			out["map_id"] = mid

	var raw_wid: Variant = raw.get("weather_id", raw.get("state_id", null))
	if raw_wid != null:
		var wid: String = str(raw_wid).strip_edges().to_lower()
		if not wid.is_empty():
			out["weather_id"] = wid

	if raw.has("intensity") and raw["intensity"] != null:
		var inten: float = float(raw["intensity"])
		if is_finite(inten):
			out["intensity"] = clampf(inten, 0.0, 1.0)

	var raw_trans: Variant = raw.get("transition_s", raw.get("transition_sec", null))
	if raw_trans != null:
		var trans: float = float(raw_trans)
		if is_finite(trans):
			out["transition_s"] = clampf(trans, 0.0, 600.0)

	if raw.has("seed") and raw["seed"] != null:
		out["seed"] = int(raw["seed"]) & 0xFFFFFFFF

	var raw_phase: Variant = raw.get("war_phase", raw.get("phase", null))
	if raw_phase != null:
		out["war_phase"] = clampi(int(raw_phase), 0, 4)

	var raw_prog: Variant = raw.get("war_progress", raw.get("progress", null))
	if raw_prog != null:
		var prog: float = float(raw_prog)
		if is_finite(prog):
			out["war_progress"] = clampf(prog, 0.0, 1.0)

	var raw_win: Variant = raw.get("war_winner", raw.get("winner_faction", null))
	if raw_win != null:
		out["war_winner"] = clampi(int(raw_win), -1, 2)

	return out


## Dispatches a normalized snapshot dictionary into the `"atmosphere"` scene-tree group.
func apply_decoded_snapshot(raw_snapshot: Dictionary) -> bool:
	var snap: Dictionary = build_director_snapshot(raw_snapshot)
	if snap.is_empty() or snap.size() <= 1:
		return false
	_last_snapshot = snap
	_snapshots_applied += 1
	var tree: SceneTree = get_tree()
	if tree != null:
		tree.call_group("atmosphere", "apply_server_snapshot", snap)
	return true


## Directly consumes a serialized `synaptix-protocol::NetworkEvent` dictionary from `poll_events_json()`.
func apply_network_event(ev: Dictionary) -> bool:
	if ev.has("AtmosphereSnapshotReceived"):
		var wrap: Variant = ev["AtmosphereSnapshotReceived"]
		if typeof(wrap) == TYPE_DICTIONARY:
			var snap_var: Variant = (wrap as Dictionary).get("snapshot", {})
			if typeof(snap_var) == TYPE_DICTIONARY:
				return apply_decoded_snapshot(snap_var as Dictionary)
	elif ev.has("WorldTimeSynced"):
		var wrap: Variant = ev["WorldTimeSynced"]
		if typeof(wrap) == TYPE_DICTIONARY:
			var sync_var: Variant = (wrap as Dictionary).get("sync", {})
			if typeof(sync_var) == TYPE_DICTIONARY:
				var sd: Dictionary = sync_var as Dictionary
				_on_world_time_synced(
					float(sd.get("day_fraction", 0.5)),
					float(sd.get("day_length_sec", 6000.0)),
					bool(sd.get("slew", true))
				)
				return true
	elif ev.has("WeatherStateSynced"):
		var wrap: Variant = ev["WeatherStateSynced"]
		if typeof(wrap) == TYPE_DICTIONARY:
			var sync_var: Variant = (wrap as Dictionary).get("sync", {})
			if typeof(sync_var) == TYPE_DICTIONARY:
				return apply_decoded_snapshot(sync_var as Dictionary)
	elif ev.has("ChipWarPhaseSynced"):
		var wrap: Variant = ev["ChipWarPhaseSynced"]
		if typeof(wrap) == TYPE_DICTIONARY:
			var sync_var: Variant = (wrap as Dictionary).get("sync", {})
			if typeof(sync_var) == TYPE_DICTIONARY:
				return apply_decoded_snapshot(sync_var as Dictionary)
	return false
