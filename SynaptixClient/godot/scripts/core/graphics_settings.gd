extends Node
## Autoload Graphics Settings Manager (`Low` / `Medium` / `High` / `Ultra` / `Extreme` + `Custom`
## + `Chip War Smart Mode` + persistent `user://graphics_settings.cfg`).
##
## Core Design Invariants:
## 1. Zero-Quality-Loss Single-AA Guarantee: `MSAA`, `FXAA`, and `TAA` are strictly mutually exclusive
##    (`OFF | FXAA | TAA | MSAA_2X | MSAA_4X`) — triple-AA stacking can never occur in any preset or Custom mode.
## 2. Uncompromised 4K PBR Scalability: `High` (default) preserves full 4K PBR visual fidelity without triple-AA
##    waste; `Ultra` and `Extreme` unlock 4096 shadow atlases, 4-split PSSM up to 260m, `SSIL`, `SSR`, `SDFGI`,
##    small-prop shadow casting, and `MSAA 4x` for flagship GPUs; `Low` and `Medium` guarantee smooth 120+ FPS
##    on mainstream laptops and iGPUs.
## 3. `Chip War Smart Mode`: Non-destructively scales heavy GI/shadow/MSAA passes during massive 80..500+ warrior
##    Crag Mine clashes (with hysteresis so settings never flicker) and restores full saved quality afterwards.

signal settings_changed(effective_cfg: Dictionary, saved_cfg: Dictionary, smart_war_active: bool)
signal audio_settings_changed(master_vol: float, bgm_vol: float, sfx_vol: float, muted: bool)
signal panel_toggle_requested()

const CONFIG_PATH: String = "user://graphics_settings.cfg"
const CONFIG_SECTION: String = "graphics_v1"

const PRESET_ORDER: Array[String] = ["low", "medium", "high", "ultra", "extreme"]
const AA_MODES: Array[String] = ["OFF", "FXAA", "TAA", "MSAA_2X", "MSAA_4X"]
const RENDER_SCALES: Array[float] = [0.67, 0.75, 0.85, 1.0]
const FAR_CLIP_STEPS: Array[float] = [500.0, 800.0, 1400.0, 2000.0, 2500.0]
const FPS_CAP_STEPS: Array[int] = [60, 120, 165, 240, 0]

const PRESET_DEFS: Dictionary = {
	"low": {
		"preset_id": "low",
		"label": "LOW",
		"aa_mode": "OFF",
		"render_scale": 0.75,
		"shadows_enabled": false,
		"shadow_splits": 1,
		"shadow_distance": 50.0,
		"shadow_atlas_size": 1024,
		"small_prop_shadows": false,
		"ssao_enabled": false,
		"ssao_half_size": true,
		"ssil_enabled": false,
		"ssr_enabled": false,
		"sdfgi_enabled": false,
		"glow_enabled": false,
		"camera_far": 500.0,
		"prop_cull_distance": 120.0,
		"occlusion_culling": true,
		"atmo_tier": 0,
		"vfx_tier": 0,
	},
	"medium": {
		"preset_id": "medium",
		"label": "MEDIUM",
		"aa_mode": "FXAA",
		"render_scale": 1.0,
		"shadows_enabled": true,
		"shadow_splits": 2,
		"shadow_distance": 85.0,
		"shadow_atlas_size": 2048,
		"small_prop_shadows": false,
		"ssao_enabled": false,
		"ssao_half_size": true,
		"ssil_enabled": false,
		"ssr_enabled": false,
		"sdfgi_enabled": false,
		"glow_enabled": true,
		"camera_far": 800.0,
		"prop_cull_distance": 180.0,
		"occlusion_culling": true,
		"atmo_tier": 1,
		"vfx_tier": 1,
	},
	"high": {
		"preset_id": "high",
		"label": "HIGH",
		"aa_mode": "TAA",
		"render_scale": 1.0,
		"shadows_enabled": true,
		"shadow_splits": 2,
		"shadow_distance": 100.0,
		"shadow_atlas_size": 2048,
		"small_prop_shadows": false,
		"ssao_enabled": true,
		"ssao_half_size": true,
		"ssil_enabled": false,
		"ssr_enabled": false,
		"sdfgi_enabled": false,
		"glow_enabled": true,
		"camera_far": 1400.0,
		"prop_cull_distance": 280.0,
		"occlusion_culling": true,
		"atmo_tier": 2,
		"vfx_tier": 2,
	},
	"ultra": {
		"preset_id": "ultra",
		"label": "ULTRA",
		"aa_mode": "TAA",
		"render_scale": 1.0,
		"shadows_enabled": true,
		"shadow_splits": 4,
		"shadow_distance": 200.0,
		"shadow_atlas_size": 4096,
		"small_prop_shadows": true,
		"ssao_enabled": true,
		"ssao_half_size": false,
		"ssil_enabled": true,
		"ssr_enabled": true,
		"sdfgi_enabled": false,
		"glow_enabled": true,
		"camera_far": 2000.0,
		"prop_cull_distance": 450.0,
		"occlusion_culling": true,
		"atmo_tier": 3,
		"vfx_tier": 3,
	},
	"extreme": {
		"preset_id": "extreme",
		"label": "EXTREME",
		"aa_mode": "MSAA_4X",
		"render_scale": 1.0,
		"shadows_enabled": true,
		"shadow_splits": 4,
		"shadow_distance": 260.0,
		"shadow_atlas_size": 4096,
		"small_prop_shadows": true,
		"ssao_enabled": true,
		"ssao_half_size": false,
		"ssil_enabled": true,
		"ssr_enabled": true,
		"sdfgi_enabled": true,
		"glow_enabled": true,
		"camera_far": 2500.0,
		"prop_cull_distance": 0.0,
		"occlusion_culling": true,
		"atmo_tier": 4,
		"vfx_tier": 4,
	},
}

var chip_war_smart_mode: bool = true
var master_volume: float = 0.85
var bgm_volume: float = 0.70
var sfx_volume: float = 0.90
var audio_muted: bool = false
var smart_war_override_active: bool = false
## True while a remastered map is shown. Set by MapRemaster.
var remastered_map: bool = false
var vsync_enabled: bool = false
var max_fps: int = 240

var _saved_config: Dictionary = {}
var _cli_override_active: bool = false
var _war_pressure_timer: float = 0.0
var _war_calm_timer: float = 0.0

func _ready() -> void:
	_saved_config = (PRESET_DEFS["high"] as Dictionary).duplicate(true)
	load_from_disk()
	_apply_cli_override_if_any()
	_apply_display_and_engine_caps()

func get_saved_config() -> Dictionary:
	return _saved_config.duplicate(true)

func get_active_preset_id() -> String:
	return str(_saved_config.get("preset_id", "high"))

func get_active_preset_label() -> String:
	var pid: String = get_active_preset_id()
	if pid == "custom":
		return "CUSTOM"
	if PRESET_DEFS.has(pid):
		var p: Dictionary = PRESET_DEFS[pid]
		return str(p.get("label", pid.to_upper()))
	return pid.to_upper()

func get_hud_badge_text() -> String:
	var base_lbl := get_active_preset_label()
	var aa_lbl := str(get_effective_config().get("aa_mode", "TAA"))
	if smart_war_override_active:
		return "%s [WAR-SMART · %s]" % [base_lbl, aa_lbl]
	return "%s · %s" % [base_lbl, aa_lbl]

## Computes the live effective configuration (applying non-destructive `Chip War Smart Mode` overrides when active).
func get_effective_config() -> Dictionary:
	var eff: Dictionary = _saved_config.duplicate(true)
	eff["vsync_enabled"] = vsync_enabled
	eff["max_fps"] = max_fps
	eff["chip_war_smart_mode"] = chip_war_smart_mode
	eff["smart_war_override_active"] = smart_war_override_active

	# Remastered textures carry their own AO. On HIGH that replaces the costly screen-space effect.
	if remastered_map and str(eff.get("preset_id", "")) == "high":
		eff["ssao_enabled"] = false

	if smart_war_override_active:
		eff["sdfgi_enabled"] = false
		eff["ssr_enabled"] = false
		eff["ssil_enabled"] = false
		eff["ssao_half_size"] = true
		eff["ssao_enabled"] = false
		eff["small_prop_shadows"] = false
		if int(eff.get("shadow_splits", 2)) > 2:
			eff["shadow_splits"] = 2
		eff["shadow_distance"] = minf(float(eff.get("shadow_distance", 95.0)), 95.0)
		var cur_cull: float = float(eff.get("prop_cull_distance", 180.0))
		if cur_cull <= 0.0 or cur_cull > 180.0:
			eff["prop_cull_distance"] = 180.0
		var cur_aa: String = str(eff.get("aa_mode", "TAA"))
		if cur_aa in ["MSAA_4X", "MSAA_2X"]:
			eff["aa_mode"] = "FXAA"
	return eff

func set_remastered_map(on: bool) -> void:
	if remastered_map == on:
		return
	remastered_map = on
	settings_changed.emit(get_effective_config(), get_saved_config(), smart_war_override_active)

## Maps `aa_mode` string to strictly mutually exclusive Godot 4.8 `Viewport` AA enums (zero triple-AA stacking).
static func resolve_single_aa_flags(aa_mode: String) -> Dictionary:
	match aa_mode.to_upper():
		"OFF":
			return {
				"msaa_3d": Viewport.MSAA_DISABLED,
				"screen_space_aa": Viewport.SCREEN_SPACE_AA_DISABLED,
				"use_taa": false,
			}
		"FXAA":
			return {
				"msaa_3d": Viewport.MSAA_DISABLED,
				"screen_space_aa": Viewport.SCREEN_SPACE_AA_FXAA,
				"use_taa": false,
			}
		"MSAA_2X":
			return {
				"msaa_3d": Viewport.MSAA_2X,
				"screen_space_aa": Viewport.SCREEN_SPACE_AA_DISABLED,
				"use_taa": false,
			}
		"MSAA_4X":
			return {
				"msaa_3d": Viewport.MSAA_4X,
				"screen_space_aa": Viewport.SCREEN_SPACE_AA_DISABLED,
				"use_taa": false,
			}
		_: # "TAA"
			return {
				"msaa_3d": Viewport.MSAA_DISABLED,
				"screen_space_aa": Viewport.SCREEN_SPACE_AA_DISABLED,
				"use_taa": true,
			}

static func shadow_splits_to_godot_mode(splits: int) -> DirectionalLight3D.ShadowMode:
	if splits <= 1:
		return DirectionalLight3D.SHADOW_ORTHOGONAL
	elif splits == 2:
		return DirectionalLight3D.SHADOW_PARALLEL_2_SPLITS
	return DirectionalLight3D.SHADOW_PARALLEL_4_SPLITS

func request_toggle_panel() -> void:
	panel_toggle_requested.emit()

func apply_preset(preset_id: String, persist: bool = true) -> void:
	var key := preset_id.strip_edges().to_lower()
	if not PRESET_DEFS.has(key):
		return
	var template_cfg: Dictionary = PRESET_DEFS[key]
	_saved_config = template_cfg.duplicate(true)
	_apply_display_and_engine_caps()
	if persist and not _cli_override_active:
		save_to_disk()
	settings_changed.emit(get_effective_config(), get_saved_config(), smart_war_override_active)

func cycle_named_preset() -> void:
	var cur := get_active_preset_id()
	var idx: int = PRESET_ORDER.find(cur)
	var next_idx: int = (idx + 1) % PRESET_ORDER.size() if idx >= 0 else 2
	apply_preset(PRESET_ORDER[next_idx], true)

func set_custom_setting(field: String, value: Variant, persist: bool = true) -> void:
	if field == "vsync_enabled":
		vsync_enabled = bool(value)
	elif field == "max_fps":
		max_fps = int(value)
	elif field == "aa_mode":
		var mode_str := str(value).to_upper()
		if mode_str in AA_MODES:
			_saved_config["aa_mode"] = mode_str
			_saved_config["preset_id"] = "custom"
			_saved_config["label"] = "CUSTOM"
	else:
		_saved_config[field] = value
		_saved_config["preset_id"] = "custom"
		_saved_config["label"] = "CUSTOM"

	_apply_display_and_engine_caps()
	if persist:
		save_to_disk()
	settings_changed.emit(get_effective_config(), get_saved_config(), smart_war_override_active)

func set_chip_war_smart_mode(enabled: bool, persist: bool = true) -> void:
	if chip_war_smart_mode == enabled:
		return
	chip_war_smart_mode = enabled
	_war_pressure_timer = 0.0
	_war_calm_timer = 0.0
	if not chip_war_smart_mode and smart_war_override_active:
		smart_war_override_active = false
	if persist:
		save_to_disk()
	settings_changed.emit(get_effective_config(), get_saved_config(), smart_war_override_active)

## Evaluates live Chip War crowd density & P95 frame time with hysteresis so quality never flickers.
func evaluate_chip_war_smart_mode(total_war_actors: int, current_fps: int, p95_ms: float, delta: float) -> void:
	if not chip_war_smart_mode:
		if smart_war_override_active:
			smart_war_override_active = false
			settings_changed.emit(get_effective_config(), get_saved_config(), false)
		return

	var fps_cap_target: int = 60 if (vsync_enabled and (max_fps == 0 or max_fps > 60)) else max_fps
	var low_fps_threshold: int = maxi(30, fps_cap_target - 8) if (fps_cap_target > 0 and fps_cap_target <= 65) else 56
	var recovery_fps_floor: int = maxi(35, fps_cap_target - 3) if (fps_cap_target > 0 and fps_cap_target <= 65) else 62

	var high_crowd_pressure: bool = total_war_actors >= 80 or (
		total_war_actors >= 28 and current_fps > 0 and current_fps < low_fps_threshold and p95_ms > 19.0
	)
	var calm_recovery: bool = (total_war_actors < 28) or (
		total_war_actors < 50 and (current_fps == 0 or current_fps >= recovery_fps_floor or (p95_ms > 0.0 and p95_ms <= 17.5))
	)

	if not smart_war_override_active:
		if high_crowd_pressure:
			_war_pressure_timer += delta
			if _war_pressure_timer >= 0.85:
				_war_pressure_timer = 0.0
				_war_calm_timer = 0.0
				smart_war_override_active = true
				settings_changed.emit(get_effective_config(), get_saved_config(), true)
		else:
			_war_pressure_timer = maxf(0.0, _war_pressure_timer - delta)
	else:
		if calm_recovery:
			_war_calm_timer += delta
			if _war_calm_timer >= 3.5:
				_war_calm_timer = 0.0
				_war_pressure_timer = 0.0
				smart_war_override_active = false
				settings_changed.emit(get_effective_config(), get_saved_config(), false)
		else:
			_war_calm_timer = 0.0

func _apply_display_and_engine_caps() -> void:
	Engine.max_fps = max_fps
	if DisplayServer.get_name() != "headless":
		var mode := DisplayServer.VSYNC_ENABLED if vsync_enabled else DisplayServer.VSYNC_DISABLED
		DisplayServer.window_set_vsync_mode(mode)
	var eff := get_effective_config()
	var atlas_sz: int = clampi(int(eff.get("shadow_atlas_size", 2048)), 1024, 4096)
	RenderingServer.directional_shadow_atlas_set_size(atlas_sz, true)

	var half_ssao: bool = bool(eff.get("ssao_half_size", true))
	var pid: String = str(eff.get("preset_id", "high"))
	var ssao_qual := RenderingServer.ENV_SSAO_QUALITY_MEDIUM
	if not half_ssao:
		ssao_qual = RenderingServer.ENV_SSAO_QUALITY_ULTRA if pid == "extreme" else RenderingServer.ENV_SSAO_QUALITY_HIGH
	RenderingServer.environment_set_ssao_quality(ssao_qual, half_ssao, 0.5, 2, 50.0, 300.0)

func save_to_disk() -> bool:
	var cfg := ConfigFile.new()
	for k_var: Variant in _saved_config.keys():
		var k: String = str(k_var)
		cfg.set_value(CONFIG_SECTION, k, _saved_config[k])
	cfg.set_value(CONFIG_SECTION, "chip_war_smart_mode", chip_war_smart_mode)
	cfg.set_value(CONFIG_SECTION, "vsync_enabled", vsync_enabled)
	cfg.set_value(CONFIG_SECTION, "max_fps", max_fps)
	cfg.set_value(CONFIG_SECTION, "master_volume", master_volume)
	cfg.set_value(CONFIG_SECTION, "bgm_volume", bgm_volume)
	cfg.set_value(CONFIG_SECTION, "sfx_volume", sfx_volume)
	cfg.set_value(CONFIG_SECTION, "audio_muted", audio_muted)
	return cfg.save(CONFIG_PATH) == OK

func set_audio_settings(p_master: float, p_bgm: float, p_sfx: float, p_muted: bool, persist: bool = true) -> void:
	master_volume = clampf(p_master, 0.0, 1.0)
	bgm_volume = clampf(p_bgm, 0.0, 1.0)
	sfx_volume = clampf(p_sfx, 0.0, 1.0)
	audio_muted = p_muted
	if persist:
		save_to_disk()
	audio_settings_changed.emit(master_volume, bgm_volume, sfx_volume, audio_muted)

func load_from_disk() -> bool:
	if not FileAccess.file_exists(CONFIG_PATH):
		return false
	var cfg := ConfigFile.new()
	if cfg.load(CONFIG_PATH) != OK or not cfg.has_section(CONFIG_SECTION):
		return false

	var pid := str(cfg.get_value(CONFIG_SECTION, "preset_id", "high")).to_lower()
	if PRESET_DEFS.has(pid):
		# Named presets always hydrate from canonical `PRESET_DEFS` so tuned cascade/SSAO defaults apply cleanly.
		_saved_config = (PRESET_DEFS[pid] as Dictionary).duplicate(true)
	else:
		_saved_config = (PRESET_DEFS["high"] as Dictionary).duplicate(true)
		_saved_config["preset_id"] = "custom"
		_saved_config["label"] = "CUSTOM"
		for key: String in [
			"aa_mode", "render_scale", "shadows_enabled", "shadow_splits",
			"shadow_distance", "shadow_atlas_size", "small_prop_shadows",
			"ssao_enabled", "ssao_half_size", "ssil_enabled", "ssr_enabled", "sdfgi_enabled",
			"glow_enabled", "camera_far", "prop_cull_distance", "occlusion_culling", "atmo_tier", "vfx_tier",
		]:
			if cfg.has_section_key(CONFIG_SECTION, key):
				_saved_config[key] = cfg.get_value(CONFIG_SECTION, key)

	var loaded_aa := str(_saved_config.get("aa_mode", "TAA")).to_upper()
	_saved_config["aa_mode"] = loaded_aa if (loaded_aa in AA_MODES) else "TAA"

	chip_war_smart_mode = bool(cfg.get_value(CONFIG_SECTION, "chip_war_smart_mode", true))
	vsync_enabled = bool(cfg.get_value(CONFIG_SECTION, "vsync_enabled", false))
	max_fps = int(cfg.get_value(CONFIG_SECTION, "max_fps", 240))
	master_volume = clampf(float(cfg.get_value(CONFIG_SECTION, "master_volume", 0.85)), 0.0, 1.0)
	bgm_volume = clampf(float(cfg.get_value(CONFIG_SECTION, "bgm_volume", 0.70)), 0.0, 1.0)
	sfx_volume = clampf(float(cfg.get_value(CONFIG_SECTION, "sfx_volume", 0.90)), 0.0, 1.0)
	audio_muted = bool(cfg.get_value(CONFIG_SECTION, "audio_muted", false))
	audio_settings_changed.emit(master_volume, bgm_volume, sfx_volume, audio_muted)
	return true

func _apply_cli_override_if_any() -> void:
	var combined := OS.get_cmdline_args() + OS.get_cmdline_user_args()
	for arg: String in combined:
		if arg.begins_with("--gfx-preset="):
			var val := arg.trim_prefix("--gfx-preset=").strip_edges().to_lower()
			if PRESET_DEFS.has(val):
				_cli_override_active = true
				apply_preset(val, false)
				break
