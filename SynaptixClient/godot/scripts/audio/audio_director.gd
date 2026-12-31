extends Node
## Spatial 3D Audio & Authentic RF Online 4.15 BGM / Combat / Surface SFX Engine (`AudioDirector` Autoload):
## - Sounds come from `res://assets/audio/` (the original samples as Godot resources, lower-case names).
##   Debug builds may still read a sound that is not packed yet from `RFO_AoP_415/Client/Snd/`.
## - Dual-deck `1.5 s` zone BGM crossfader (`NeutralBS1`, `NeutralCS1`, `NeutralAS1`, `Sette`).
## - Zero-allocation ring-buffered Spatial 3D SFX pool (`16` `AudioStreamPlayer3D` slots) + `6` 2D UI SFX slots.

signal bgm_changed(map_name: String, track_path: String)
signal sfx_3d_played(rel_path: String, world_pos: Vector3, pitch_scale: float, gain_offset_db: float)

const StockWave: Script = preload("res://scripts/audio/rf_wave.gd")
const PACK_DIR: String = "res://assets/audio/"
const SFX_3D_POOL_SIZE: int = 16
const SFX_UI_POOL_SIZE: int = 6
const BGM_CROSSFADE_SEC: float = 1.5

# Legacy defaults, NOT per-map lookups into the event-only BGMList.spt.
# EtherfallEXT.spt:5-13 and Etherfall.ebp:53392 agree on the one arena cue.
# Elan has multiple local cues, not an unconditional Etherfall assignment.
const MAP_BGM_TRACKS: Dictionary = {
	"NeutralBS1": "BGM/Belato_Base_00.mp3",
	"NeutralCS1": "BGM/Cora_Base_00.mp3",
	"NeutralAS1": "BGM/Accretia_Base_00.mp3",
	"Sette": "BGM/Sette_Field.mp3",
	"resources": "BGM/Battle_00.mp3",
	"Platform01": "BGM/Platform01.mp3",
	"Etherfall": "BGM/Etherfall_00.mp3",
	"Cauldron01": "BGM/Cauldron_Field_00.mp3",
	"neutralBS2": "BGM/NeutralBS2_00.mp3",
	"neutralCS2": "BGM/NeutralCS2_00.mp3",
	"neutralAS2": "BGM/NeutralAS2_00.mp3",
	"Mountain_Beast": "BGM/Quest_Field_00.mp3",
	"Exile_Land": "BGM/Battle_Dungeon_Field_00.mp3",
}

const COMBAT_SFX_MAP: Dictionary = {
	"melee_swing": "Character/Attack/B_M/BELMALE_attack_00.wav",
	"hit_impact": "Damage/cloth/Axecloth_00.wav",
	"crit_impact": "Critical/CRITICAL_00.wav",
	"force_nova": "Force/AirBlast/airblast_00.wav",
	"skill_cast": "Force/AirBlast/airblast_00.wav",
}

const TITLE_BGM: String = "BGM/Title.mp3"
const TARGET_LOCK_SFX: String = "Interface/Trackthing_00.wav"  # waveList.spt:10260 (277110)
var _target_serial: int = 0
var _zone_name: String = ""
var _in_lobby: bool = false
var _snd_root_abs: String = ""
var _stream_cache: Dictionary = {}

var _bgm_decks: Array[AudioStreamPlayer] = []
var _active_deck_idx: int = 0
var _crossfade_t: float = 1.0
var _sfx_3d_pool: Array[AudioStreamPlayer3D] = []
var _sfx_3d_cursor: int = 0
var _sfx_ui_pool: Array[AudioStreamPlayer] = []
var _sfx_ui_cursor: int = 0

var active_bgm_map: String = ""
var active_bgm_path: String = ""
var bgm_crossfade_count: int = 0
var sfx_3d_play_count: int = 0
var sfx_ui_play_count: int = 0

func _ready() -> void:
	_resolve_snd_root()
	_build_audio_pools()
	if GraphicsSettings != null and GraphicsSettings.has_signal("audio_settings_changed"):
		GraphicsSettings.audio_settings_changed.connect(_on_audio_settings_changed)
	_apply_volume_levels()
	# AudioDirector precedes ClientSession in project.godot. Bind after startup.
	_bind_session.call_deferred()

func _bind_session() -> void:
	var session: Node = get_node_or_null("/root/ClientSession")
	if session != null and session.has_signal("target_changed"):
		session.connect("target_changed", _on_target_changed)
	var scene: Node = get_tree().current_scene
	if scene == null:
		return
	# Observe actual visibility (F2, close button, Escape and field entry).
	var backdrop: Control = scene.get_node_or_null("LoginLobbyOverlay/SessionBackdrop") as Control
	if backdrop != null:
		backdrop.visibility_changed.connect(_on_lobby_visibility.bind(backdrop))
		_on_lobby_visibility(backdrop)

func _on_lobby_visibility(backdrop: Control) -> void:
	var opened: bool = backdrop.is_visible_in_tree()
	if opened == _in_lobby:
		return
	_in_lobby = opened
	if opened:
		_crossfade_track("lobby", TITLE_BGM)
	else:
		crossfade_zone_bgm(_zone_name)

func _on_target_changed(info: Dictionary) -> void:
	# HP and distance updates republish the same serial. Only sound a new lock.
	var serial: int = int(info.get("serial", 0))
	if serial == _target_serial:
		return
	_target_serial = serial
	if serial != 0:
		_play_ui_rel(TARGET_LOCK_SFX)

func _resolve_snd_root() -> void:
	if not OS.is_debug_build():
		return
	var exe_dir: String = OS.get_executable_path().get_base_dir()
	var candidates: Array[String] = [
		ProjectSettings.globalize_path("res://../../RFO_AoP_415/Client/Snd"),
		exe_dir.path_join("Snd"),
		ProjectSettings.globalize_path("res://../../../RFO_AoP_415/Client/Snd"),  # nested drop
	]
	for p: String in candidates:
		if DirAccess.dir_exists_absolute(p):
			_snd_root_abs = p
			return

func _build_audio_pools() -> void:
	for i: int in range(2):
		var deck: AudioStreamPlayer = AudioStreamPlayer.new()
		deck.name = "BgmDeck_%d" % i
		deck.volume_db = -80.0
		add_child(deck)
		_bgm_decks.append(deck)

	for i: int in range(SFX_3D_POOL_SIZE):
		var p3: AudioStreamPlayer3D = AudioStreamPlayer3D.new()
		p3.name = "SpatialSfx3D_%02d" % i
		p3.max_distance = 58.0
		p3.unit_size = 6.0
		p3.attenuation_model = AudioStreamPlayer3D.ATTENUATION_INVERSE_DISTANCE
		add_child(p3)
		_sfx_3d_pool.append(p3)

	for i: int in range(SFX_UI_POOL_SIZE):
		var p2: AudioStreamPlayer = AudioStreamPlayer.new()
		p2.name = "UiSfx2D_%02d" % i
		add_child(p2)
		_sfx_ui_pool.append(p2)

func _get_effective_bgm_linear() -> float:
	if GraphicsSettings == null:
		return 0.60
	if GraphicsSettings.audio_muted:
		return 0.0
	return clampf(GraphicsSettings.master_volume * GraphicsSettings.bgm_volume, 0.0, 1.0)

func _get_effective_sfx_linear() -> float:
	if GraphicsSettings == null:
		return 0.75
	if GraphicsSettings.audio_muted:
		return 0.0
	return clampf(GraphicsSettings.master_volume * GraphicsSettings.sfx_volume, 0.0, 1.0)

func _linear_to_safe_db(lin: float) -> float:
	if lin <= 0.0005:
		return -80.0
	return linear_to_db(lin)

func _on_audio_settings_changed(_master: float, _bgm: float, _sfx: float, _muted: bool) -> void:
	_apply_volume_levels()

func _apply_volume_levels() -> void:
	var bgm_lin: float = _get_effective_bgm_linear()
	if _bgm_decks.size() >= 2:
		var other_idx: int = 1 - _active_deck_idx
		_bgm_decks[_active_deck_idx].volume_db = _linear_to_safe_db(bgm_lin * _crossfade_t)
		_bgm_decks[other_idx].volume_db = _linear_to_safe_db(bgm_lin * (1.0 - _crossfade_t))

	var sfx_db: float = _linear_to_safe_db(_get_effective_sfx_linear())
	for p3: AudioStreamPlayer3D in _sfx_3d_pool:
		p3.volume_db = sfx_db
	for p2: AudioStreamPlayer in _sfx_ui_pool:
		p2.volume_db = sfx_db

func _process(delta: float) -> void:
	if _crossfade_t < 1.0 and _bgm_decks.size() >= 2:
		_crossfade_t = minf(1.0, _crossfade_t + (delta / BGM_CROSSFADE_SEC))
		var bgm_lin: float = _get_effective_bgm_linear()
		var other_idx: int = 1 - _active_deck_idx
		_bgm_decks[_active_deck_idx].volume_db = _linear_to_safe_db(bgm_lin * _crossfade_t)
		_bgm_decks[other_idx].volume_db = _linear_to_safe_db(bgm_lin * (1.0 - _crossfade_t))
		if _crossfade_t >= 1.0 and _bgm_decks[other_idx].playing:
			_bgm_decks[other_idx].stop()

func crossfade_zone_bgm(map_name: String) -> void:
	_zone_name = map_name
	if _in_lobby:
		return
	var rel_track: String = MapCatalog.get_bgm_track(map_name)
	if rel_track.is_empty():
		for key: String in MAP_BGM_TRACKS:
			if key.nocasecmp_to(map_name) == 0:
				rel_track = str(MAP_BGM_TRACKS[key])
				break
	_crossfade_track(map_name, rel_track)

func _crossfade_track(map_name: String, rel_track: String) -> void:
	if map_name.nocasecmp_to(active_bgm_map) == 0 and rel_track == active_bgm_path:
		return
	# No guessed Bellato music or procedural beep for unresolved zones. Fade
	# the outgoing deck to silence; an empty active path means no source.
	var stream: AudioStream = null
	if not rel_track.is_empty():
		stream = _load_mp3_stream(rel_track)

	var next_idx: int = 1 - _active_deck_idx
	var next_deck: AudioStreamPlayer = _bgm_decks[next_idx]
	next_deck.stop()
	next_deck.stream = stream
	next_deck.volume_db = -80.0
	if stream != null and DisplayServer.get_name() != "headless":
		next_deck.play()

	_active_deck_idx = next_idx
	_crossfade_t = 0.0
	active_bgm_map = map_name
	active_bgm_path = rel_track if stream != null else ""
	bgm_crossfade_count += 1
	bgm_changed.emit(active_bgm_map, active_bgm_path)

func play_footstep_3d(surface_type: String, is_running: bool, world_pos: Vector3) -> void:
	var surf: String = surface_type.to_upper()
	var rel: String = ""
	if surf == "WATER":
		rel = "Character/Move/WaterRun_00.wav" if is_running else "Character/Move/WaterWalk_00.wav"
	elif surf == "STONE" or surf == "METAL":
		rel = "Character/Move/AWalk_00.wav" if surf == "METAL" else "Character/Move/BWalk_00.wav"
	else:
		rel = "Character/Move/GravelRun_00.wav" if is_running else "Character/Move/GravelWalk_00.wav"
	_play_3d_rel(rel, world_pos, 0.92 if not is_running else 1.08, -5.0)

func play_traversal_3d(kind: String, surface_type: String, world_pos: Vector3) -> void:
	var surf: String = surface_type.to_upper()
	match kind:
		"jump_takeoff", "double_jump", "vault":
			var pitch: float = 1.24 if kind == "double_jump" else 1.02
			_play_3d_rel("Force/AirBlast/airblast_00.wav", world_pos, pitch, -7.0)
		"ledge_grab", "ledge_slip":
			_play_3d_rel("Character/Move/GravelWalk_00.wav", world_pos, 1.15 if kind == "ledge_slip" else 0.85, -4.0)
		"landing_soft", "landing_heavy", "landing_roll", "soft_land", "heavy_land", "land_roll", "hero_land":
			if surf == "WATER":
				_play_3d_rel("Character/Move/WaterRun_00.wav", world_pos, 0.90, -2.0)
			else:
				var heavy: bool = kind in ["landing_heavy", "heavy_land", "hero_land"]
				_play_3d_rel("Character/Move/GravelRun_00.wav", world_pos, 0.72 if heavy else 0.96, 0.0 if heavy else -4.0)
		"portal_warp":
			_play_3d_rel("Force/AirBlast/airblast_00.wav", world_pos, 1.32, -2.0)
		_:
			return

func play_combat_3d(event_id: String, world_pos: Vector3) -> void:
	if COMBAT_SFX_MAP.has(event_id):
		_play_3d_rel(str(COMBAT_SFX_MAP[event_id]), world_pos, 1.0, -1.5)

func play_ui_click() -> void:
	_play_ui_rel("Interface/Button_00.wav")  # waveList.spt:10202 (273002)

func _play_ui_rel(rel_path: String) -> void:
	if _sfx_ui_pool.is_empty():
		return
	var stream: AudioStream = _load_wav_stream(rel_path)
	if stream == null:
		return
	var p2: AudioStreamPlayer = _sfx_ui_pool[_sfx_ui_cursor]
	_sfx_ui_cursor = (_sfx_ui_cursor + 1) % _sfx_ui_pool.size()
	p2.stream = stream
	p2.volume_db = _linear_to_safe_db(_get_effective_sfx_linear() * 0.75)
	if DisplayServer.get_name() != "headless":
		p2.play()
	sfx_ui_play_count += 1

func _play_3d_rel(
	rel_path: String,
	world_pos: Vector3,
	pitch_scale: float,
	gain_offset_db: float
) -> void:
	sfx_3d_played.emit(rel_path, world_pos, pitch_scale, gain_offset_db)
	if _sfx_3d_pool.is_empty():
		return
	var stream: AudioStream = _load_wav_stream(rel_path)
	if stream == null:
		return
	var p3: AudioStreamPlayer3D = _sfx_3d_pool[_sfx_3d_cursor]
	_sfx_3d_cursor = (_sfx_3d_cursor + 1) % _sfx_3d_pool.size()
	p3.global_position = world_pos
	p3.stream = stream
	p3.pitch_scale = clampf(pitch_scale, 0.5, 2.0)
	var sfx_lin: float = _get_effective_sfx_linear()
	p3.volume_db = -80.0 if sfx_lin <= 0.0005 else (linear_to_db(sfx_lin) + gain_offset_db)
	if DisplayServer.get_name() != "headless":
		p3.play()
	sfx_3d_play_count += 1

## The packed copy, or null. Lower case, because names inside an exported package are case-sensitive.
func _load_packed(rel_path: String) -> AudioStream:
	var path: String = PACK_DIR + rel_path.to_lower().get_basename() + ".res"
	return load(path) as AudioStream if ResourceLoader.exists(path) else null

func _load_mp3_stream(rel_path: String) -> AudioStream:
	var cache_key: String = "mp3:" + rel_path.to_lower()
	if _stream_cache.has(cache_key):
		return _stream_cache[cache_key] as AudioStream
	var packed: AudioStream = _load_packed(rel_path)
	if packed != null:
		_stream_cache[cache_key] = packed
		return packed
	var abs_p: String = _snd_root_abs.path_join(rel_path)
	if _snd_root_abs.is_empty() or not FileAccess.file_exists(abs_p):
		push_warning("Missing music: " + rel_path)
		_stream_cache[cache_key] = null
		return null
	var bytes: PackedByteArray = FileAccess.get_file_as_bytes(abs_p)
	if bytes.is_empty():
		return null
	var mp3: AudioStreamMP3 = AudioStreamMP3.new()
	mp3.data = bytes
	if mp3.get_length() <= 0.0:
		return null
	mp3.loop = true
	_stream_cache[cache_key] = mp3
	return mp3

## Read-only access to a stock WAV for other audio nodes. Returns null when it is missing.
func load_stock_wav(rel_path: String) -> AudioStream:
	return _load_wav_stream(rel_path)

func _load_wav_stream(rel_path: String) -> AudioStream:
	var cache_key: String = "wav:" + rel_path.to_lower()
	if _stream_cache.has(cache_key):
		return _stream_cache[cache_key] as AudioStream
	var packed: AudioStream = _load_packed(rel_path)
	if packed != null:
		_stream_cache[cache_key] = packed
		return packed
	if not _snd_root_abs.is_empty():
		var abs_p: String = _snd_root_abs.path_join(rel_path)
		if FileAccess.file_exists(abs_p):
			var loaded: AudioStreamWAV = StockWave.load_stream(abs_p)
			if loaded != null and not loaded.data.is_empty():
				_stream_cache[cache_key] = loaded
				return loaded
	push_warning("Missing or unreadable stock WAV: " + rel_path)
	_stream_cache[cache_key] = null
	return null
