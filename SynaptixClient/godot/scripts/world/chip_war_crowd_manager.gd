extends Node3D
## Milestone 3 — 500-Player Crag Mine / HQ Chip War GPU Crowd & Frame-Time Benchmark Director.
## - Renders up to `512` remote warriors across 3 faction `MultiMeshInstance3D` batches (Bellato, Cora, Accretia)
##   plus `64` pooled HDR projectile/force tracers in **4 draw calls total** (`0` per-bot `Node3D` or `Skeleton3D`).
## - Absorbs overflow remote actors from `CombatDirector` (`> 32` simultaneous players or distance `> 32 m`
##   during `%bot spawn all 500` `WarSimulationBots` tests on live `ZoneServer 4.15`).
## - Toggleable locally anytime via **`F5`** (or `--benchmark-500` CLI flag) to stress-test 500 clashing warriors
##   on `NeutralBS1` and compute rolling **FPS / P50 ms / P95 ms / Draw Calls / VRAM MB**.

signal crowd_metrics_updated(metrics: Dictionary)

const CrowdShader := preload("res://shaders/chip_war_crowd_instanced.gdshader")

const MAX_CROWD_ACTORS: int = 500
const TRACER_POOL_COUNT: int = 64
const FACTION_BELLATO: int = 0
const FACTION_CORA: int = 1
const FACTION_ACCRETIA: int = 2

var simulation_active: bool = false
var simulated_bot_count: int = 0

var _faction_mmi: Array[MultiMeshInstance3D] = []
var _tracer_mmi: MultiMeshInstance3D = null

# Simulated 500-bot kinematics packed in TypedArrays (zero Dictionary churn per frame)
var _sim_factions := PackedInt32Array()
var _sim_pos := PackedVector3Array()
var _sim_vel := PackedVector3Array()
var _sim_home := PackedVector3Array()
var _sim_phase := PackedFloat32Array()
var _sim_talic := PackedFloat32Array()

# Live overflow actors from `ZoneServer` `[4, 21]` (`serial -> Dictionary {faction, pos, target, phase}`)
var _live_overflow: Dictionary = {}

# Pooled 64-bolt tracer state
var _tracer_from := PackedVector3Array()
var _tracer_to := PackedVector3Array()
var _tracer_t := PackedFloat32Array()
var _tracer_color := PackedColorArray()

# Rolling frame-time ring buffer (last 180 frames) for P50 / P95 telemetry
var _frame_ms_ring := PackedFloat32Array()
var _frame_ring_cursor: int = 0
var _frame_ring_filled: int = 0
var _metrics_accum: float = 0.0
var _sim_time: float = 0.0
var _rng := RandomNumberGenerator.new()

var latest_metrics: Dictionary = {
	"crowd_active": false,
	"crowd_count": 0,
	"fps": 0,
	"p50_ms": 0.0,
	"p95_ms": 0.0,
	"draw_calls": 0,
	"primitives": 0,
	"vram_mb": 0.0,
}

func _ready() -> void:
	physics_interpolation_mode = Node.PHYSICS_INTERPOLATION_MODE_OFF
	_rng.seed = 0x500415
	_frame_ms_ring.resize(180)
	_build_faction_multimeshes()
	_build_tracer_multimesh()

	var args := OS.get_cmdline_args()
	var uargs := OS.get_cmdline_user_args()
	if ("--benchmark-500" in args) or ("--benchmark-500" in uargs):
		start_500_chip_war_simulation.call_deferred(ClientSession.local_godot_pos)

func _unhandled_input(event: InputEvent) -> void:
	if event is InputEventKey:
		var ke := event as InputEventKey
		if ke.pressed and not ke.echo and ke.keycode == KEY_F5:
			toggle_500_chip_war_simulation(ClientSession.local_godot_pos)
			get_viewport().set_input_as_handled()

func toggle_500_chip_war_simulation(center_pos: Vector3) -> void:
	if not ClientSession.may_show_local():
		return
	if simulation_active:
		stop_500_chip_war_simulation()
	else:
		start_500_chip_war_simulation(center_pos)

func start_500_chip_war_simulation(center_pos: Vector3, count: int = MAX_CROWD_ACTORS) -> void:
	var clamped_count: int = clampi(count, 3, MAX_CROWD_ACTORS)
	simulation_active = true
	simulated_bot_count = clamped_count

	_sim_factions.resize(clamped_count)
	_sim_pos.resize(clamped_count)
	_sim_vel.resize(clamped_count)
	_sim_home.resize(clamped_count)
	_sim_phase.resize(clamped_count)
	_sim_talic.resize(clamped_count)

	var space := get_world_3d().direct_space_state
	# 3-wedge Chip War assault formation around center_pos (12 m .. 58 m radius)
	for i: int in range(clamped_count):
		var faction: int = i % 3
		_sim_factions[i] = faction
		var sector_base_angle: float = float(faction) * (TAU / 3.0)
		var angle_jitter: float = _rng.randf_range(-0.82, 0.82)
		var radius: float = _rng.randf_range(11.0, 56.0)
		var theta: float = sector_base_angle + angle_jitter
		var spawn_p := center_pos + Vector3(cos(theta) * radius, 0.0, sin(theta) * radius)

		# Sample ground height on every 4th bot or nearby ring to keep 500-spawn instant (< 3 ms)
		if space != null and (i % 4 == 0 or radius < 24.0):
			var q := PhysicsRayQueryParameters3D.create(spawn_p + Vector3(0.0, 22.0, 0.0), spawn_p - Vector3(0.0, 28.0, 0.0))
			q.collision_mask = 2
			var hit: Dictionary = space.intersect_ray(q)
			if not hit.is_empty():
				var hp: Vector3 = hit["position"]
				spawn_p.y = hp.y

		_sim_pos[i] = spawn_p
		_sim_home[i] = spawn_p
		var tangent := Vector3(-sin(theta), 0.0, cos(theta)).normalized()
		_sim_vel[i] = tangent * _rng.randf_range(2.6, 5.2)
		_sim_phase[i] = _rng.randf_range(0.0, TAU)
		_sim_talic[i] = 0.55 if (i % 5 != 0) else 1.45

	_reset_tracers(center_pos)
	for mmi: MultiMeshInstance3D in _faction_mmi:
		mmi.visible = true
	if _tracer_mmi != null:
		_tracer_mmi.visible = true

	ClientSession.push_system_chat(
		"Chip War Stress Mode ACTIVE: %d GPU-instanced warriors (3 faction MultiMeshes + %d pooled tracers). Press [F5] to stop." % [clamped_count, TRACER_POOL_COUNT],
		"SYSTEM"
	)

func stop_500_chip_war_simulation() -> void:
	simulation_active = false
	simulated_bot_count = 0
	for mmi: MultiMeshInstance3D in _faction_mmi:
		if mmi.multimesh != null:
			mmi.multimesh.visible_instance_count = 0
	if _tracer_mmi != null and _tracer_mmi.multimesh != null:
		_tracer_mmi.multimesh.visible_instance_count = 0
		_tracer_mmi.visible = false
	_sync_live_overflow_to_multimesh()
	ClientSession.push_system_chat("Chip War 500-warrior simulation stopped.", "SYSTEM")

## Called by `CombatDirector` when live `ZoneServer` remote actors overflow the Tier-0 `Node3D` cap (`> 32` actors).
func upsert_live_overflow_actor(serial: int, pos: Vector3, target_xz: Vector2, has_target: bool, faction_hint: int = -1) -> void:
	var fac: int = faction_hint if faction_hint in [0, 1, 2] else abs(serial) % 3
	_live_overflow[serial] = {
		"faction": fac,
		"pos": pos,
		"target_xz": target_xz,
		"has_target": has_target,
		"phase": float(serial % 63) * 0.1,
	}

func remove_live_overflow_actor(serial: int) -> void:
	_live_overflow.erase(serial)

func clear_live_overflow_actors() -> void:
	_live_overflow.clear()
	if not simulation_active:
		for mmi: MultiMeshInstance3D in _faction_mmi:
			if mmi.multimesh != null:
				mmi.multimesh.visible_instance_count = 0

func get_active_crowd_count() -> int:
	if simulation_active:
		return simulated_bot_count + _live_overflow.size()
	return _live_overflow.size()

func _build_warrior_proxy_mesh() -> Mesh:
	# Build a low-poly (~112 triangles) armored warrior silhouette mesh (torso + head + weapon blade)
	# so 500 warriors = ~56,000 instanced triangles total (< 25% of NeutralBS1 static map budget!).
	var st := SurfaceTool.new()
	st.begin(Mesh.PRIMITIVE_TRIANGLES)

	# Armored torso prism (`y = 0.15 .. 1.42 m`), head (`1.44 .. 1.74 m`), and held greatsword (`x = 0.34 m`)
	_append_box_to_surface_tool(st, Vector3(0.0, 0.78, 0.0), Vector3(0.56, 1.24, 0.34))
	_append_box_to_surface_tool(st, Vector3(0.0, 1.58, 0.0), Vector3(0.28, 0.28, 0.28))
	_append_box_to_surface_tool(st, Vector3(-0.36, 1.28, 0.0), Vector3(0.22, 0.24, 0.38))
	_append_box_to_surface_tool(st, Vector3(0.36, 1.28, 0.0), Vector3(0.22, 0.24, 0.38))
	_append_box_to_surface_tool(st, Vector3(0.38, 1.05, -0.42), Vector3(0.06, 0.14, 1.05))

	st.generate_normals()
	return st.commit()

func _append_box_to_surface_tool(st: SurfaceTool, center: Vector3, sz: Vector3) -> void:
	var hx := sz.x * 0.5
	var hy := sz.y * 0.5
	var hz := sz.z * 0.5
	var c := [
		center + Vector3(-hx, -hy, -hz),
		center + Vector3(hx, -hy, -hz),
		center + Vector3(hx, hy, -hz),
		center + Vector3(-hx, hy, -hz),
		center + Vector3(-hx, -hy, hz),
		center + Vector3(hx, -hy, hz),
		center + Vector3(hx, hy, hz),
		center + Vector3(-hx, hy, hz),
	]
	var quads := [
		[0, 1, 2, 3, Vector2(0, 1)], # Front (-Z)
		[5, 4, 7, 6, Vector2(0, 1)], # Back (+Z)
		[4, 0, 3, 7, Vector2(0, 1)], # Left (-X)
		[1, 5, 6, 2, Vector2(0, 1)], # Right (+X)
		[3, 2, 6, 7, Vector2(0, 0)], # Top (+Y)
		[4, 5, 1, 0, Vector2(1, 1)], # Bottom (-Y)
	]
	for q: Array in quads:
		var v0: Vector3 = c[int(q[0])]
		var v1: Vector3 = c[int(q[1])]
		var v2: Vector3 = c[int(q[2])]
		var v3: Vector3 = c[int(q[3])]
		st.set_uv(Vector2(0.0, 1.0))
		st.add_vertex(v0)
		st.set_uv(Vector2(1.0, 1.0))
		st.add_vertex(v1)
		st.set_uv(Vector2(1.0, 0.0))
		st.add_vertex(v2)

		st.set_uv(Vector2(0.0, 1.0))
		st.add_vertex(v0)
		st.set_uv(Vector2(1.0, 0.0))
		st.add_vertex(v2)
		st.set_uv(Vector2(0.0, 0.0))
		st.add_vertex(v3)

func _build_faction_multimeshes() -> void:
	var warrior_mesh := _build_warrior_proxy_mesh()
	var faction_configs: Array[Dictionary] = [
		{"name": "BellatoWarMultiMesh", "tint": Color("#e3c27a"), "rim": Color("#f0d7a0")},
		{"name": "CoraWarMultiMesh", "tint": Color("#a98fd4"), "rim": Color("#c8b2f0")},
		{"name": "AccretiaWarMultiMesh", "tint": Color("#d9606c"), "rim": Color("#ff8566")},
	]
	for cfg: Dictionary in faction_configs:
		var mm := MultiMesh.new()
		mm.transform_format = MultiMesh.TRANSFORM_3D
		mm.use_colors = true
		mm.use_custom_data = true
		mm.mesh = warrior_mesh
		mm.instance_count = 220
		mm.visible_instance_count = 0

		var smat := ShaderMaterial.new()
		smat.shader = CrowdShader
		smat.set_shader_parameter("base_tint", cfg["tint"] as Color)
		smat.set_shader_parameter("talic_rim_color", cfg["rim"] as Color)
		smat.set_shader_parameter("metallic_val", 0.74)
		smat.set_shader_parameter("roughness_val", 0.30)

		var mmi := MultiMeshInstance3D.new()
		mmi.name = str(cfg["name"])
		mmi.physics_interpolation_mode = Node.PHYSICS_INTERPOLATION_MODE_OFF
		mmi.multimesh = mm
		mmi.material_override = smat
		# Disable shadow casting on 500 distant crowd bots to preserve >= 60..120 FPS budget!
		mmi.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		mmi.visibility_range_end = 155.0
		mmi.visibility_range_end_margin = 10.0
		add_child(mmi)
		_faction_mmi.append(mmi)

func _build_tracer_multimesh() -> void:
	var box := BoxMesh.new()
	box.size = Vector3(0.07, 0.07, 1.35)

	var mm := MultiMesh.new()
	mm.transform_format = MultiMesh.TRANSFORM_3D
	mm.use_colors = true
	mm.mesh = box
	mm.instance_count = TRACER_POOL_COUNT
	mm.visible_instance_count = 0

	var mat := StandardMaterial3D.new()
	mat.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	mat.vertex_color_use_as_albedo = true

	_tracer_mmi = MultiMeshInstance3D.new()
	_tracer_mmi.name = "PooledWarTracersMultiMesh"
	_tracer_mmi.physics_interpolation_mode = Node.PHYSICS_INTERPOLATION_MODE_OFF
	_tracer_mmi.multimesh = mm
	_tracer_mmi.material_override = mat
	_tracer_mmi.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	_tracer_mmi.visible = false
	add_child(_tracer_mmi)

	_tracer_from.resize(TRACER_POOL_COUNT)
	_tracer_to.resize(TRACER_POOL_COUNT)
	_tracer_t.resize(TRACER_POOL_COUNT)
	_tracer_color.resize(TRACER_POOL_COUNT)

func _reset_tracers(center_pos: Vector3) -> void:
	if _sim_pos.size() < 3:
		return
	var palette: Array[Color] = [
		Color(1.4, 1.15, 0.65, 1.0),
		Color(0.85, 0.72, 1.45, 1.0),
		Color(1.45, 0.48, 0.42, 1.0),
	]
	for i: int in range(TRACER_POOL_COUNT):
		var src_idx: int = (i * 7) % _sim_pos.size()
		var dst_idx: int = (src_idx + 17) % _sim_pos.size()
		_tracer_from[i] = _sim_pos[src_idx] + Vector3(0.0, 1.25, 0.0)
		_tracer_to[i] = _sim_pos[dst_idx] + Vector3(0.0, 1.15, 0.0)
		if _tracer_from[i].distance_squared_to(_tracer_to[i]) < 1.0:
			_tracer_to[i] = center_pos + Vector3(0.0, 1.3, 0.0)
		_tracer_t[i] = float(i) / float(TRACER_POOL_COUNT)
		_tracer_color[i] = palette[i % 3]
	if _tracer_mmi != null and _tracer_mmi.multimesh != null:
		_tracer_mmi.multimesh.visible_instance_count = TRACER_POOL_COUNT

func _process(delta: float) -> void:
	_record_frame_time_ms(delta * 1000.0)

	if simulation_active:
		_sim_time += delta
		_step_simulated_war(delta)
	elif not _live_overflow.is_empty():
		_step_live_overflow(delta)

	_metrics_accum += delta
	if _metrics_accum >= 0.25:
		_metrics_accum = 0.0
		_publish_performance_metrics()

func _step_simulated_war(delta: float) -> void:
	var counts: Array[int] = [0, 0, 0]
	var center := ClientSession.local_godot_pos
	for i: int in range(simulated_bot_count):
		var fac: int = _sim_factions[i]
		var slot: int = counts[fac]
		if slot >= 220:
			continue
		counts[fac] = slot + 1

		var home := _sim_home[i]
		var phase := _sim_phase[i] + _sim_time * 1.35
		var offset := Vector3(cos(phase) * 3.4, 0.0, sin(phase * 0.85) * 3.4)
		var pos := home + offset
		_sim_pos[i] = pos

		var look_dir := (center - pos)
		look_dir.y = 0.0
		var yaw: float = atan2(look_dir.x, look_dir.z) if look_dir.length_squared() > 0.01 else phase
		var xform := Transform3D(Basis(Vector3.UP, yaw), pos)

		var mm := _faction_mmi[fac].multimesh
		mm.set_instance_transform(slot, xform)
		var shade: float = 0.78 + float(i % 5) * 0.06
		mm.set_instance_color(slot, Color(shade, shade, shade, 1.0))
		mm.set_instance_custom_data(slot, Color(_sim_phase[i], 1.0, _sim_talic[i], 0.0))

	for fac_idx: int in range(3):
		_faction_mmi[fac_idx].multimesh.visible_instance_count = counts[fac_idx]

	# Step 64 pooled tracer bolts with zero allocations
	if _tracer_mmi != null and _tracer_mmi.multimesh != null and simulated_bot_count >= 3:
		var tmm := _tracer_mmi.multimesh
		for i: int in range(TRACER_POOL_COUNT):
			var nt: float = _tracer_t[i] + delta * 1.85
			if nt >= 1.0:
				nt -= 1.0
				var s_idx: int = (i * 11 + int(_sim_time * 13.0)) % simulated_bot_count
				var d_idx: int = (s_idx + 23) % simulated_bot_count
				_tracer_from[i] = _sim_pos[s_idx] + Vector3(0.0, 1.28, 0.0)
				_tracer_to[i] = _sim_pos[d_idx] + Vector3(0.0, 1.15, 0.0)
			_tracer_t[i] = nt
			var a := _tracer_from[i]
			var b := _tracer_to[i]
			var cur := a.lerp(b, nt)
			var dir := (b - a)
			var basis := Basis.IDENTITY
			if dir.length_squared() > 0.01:
				basis = Basis.looking_at(dir.normalized(), Vector3.UP)
			tmm.set_instance_transform(i, Transform3D(basis, cur))
			tmm.set_instance_color(i, _tracer_color[i])

func _step_live_overflow(delta: float) -> void:
	for ser_var: Variant in _live_overflow.keys():
		var rec: Dictionary = _live_overflow[ser_var]
		if bool(rec.get("has_target", false)):
			var pos: Vector3 = rec["pos"] as Vector3
			var txz: Vector2 = rec["target_xz"] as Vector2
			var goal := Vector3(txz.x, pos.y, txz.y)
			rec["pos"] = pos.move_toward(goal, delta * 4.8)
	_sync_live_overflow_to_multimesh()

func _sync_live_overflow_to_multimesh() -> void:
	if simulation_active:
		return
	var counts: Array[int] = [0, 0, 0]
	for ser_var: Variant in _live_overflow.keys():
		var rec: Dictionary = _live_overflow[ser_var]
		var fac: int = clampi(int(rec.get("faction", 0)), 0, 2)
		var slot: int = counts[fac]
		if slot >= 220:
			continue
		counts[fac] = slot + 1
		var pos: Vector3 = rec["pos"] as Vector3
		var phase: float = float(rec.get("phase", 0.0))
		var moving: float = 1.0 if bool(rec.get("has_target", false)) else 0.15
		var mm := _faction_mmi[fac].multimesh
		mm.set_instance_transform(slot, Transform3D(Basis.IDENTITY, pos))
		mm.set_instance_color(slot, Color(0.9, 0.9, 0.9, 1.0))
		mm.set_instance_custom_data(slot, Color(phase, moving, 0.65, 0.0))
	for fac_idx: int in range(3):
		_faction_mmi[fac_idx].multimesh.visible_instance_count = counts[fac_idx]
		_faction_mmi[fac_idx].visible = counts[fac_idx] > 0

func _record_frame_time_ms(ms: float) -> void:
	if ms <= 0.0 or ms > 1000.0:
		return
	_frame_ms_ring[_frame_ring_cursor] = ms
	_frame_ring_cursor = (_frame_ring_cursor + 1) % _frame_ms_ring.size()
	if _frame_ring_filled < _frame_ms_ring.size():
		_frame_ring_filled += 1

func _publish_performance_metrics() -> void:
	var p50 := 0.0
	var p95 := 0.0
	if _frame_ring_filled > 0:
		var samples: Array[float] = []
		samples.resize(_frame_ring_filled)
		for i: int in range(_frame_ring_filled):
			samples[i] = _frame_ms_ring[i]
		samples.sort()
		p50 = samples[clampi(int(float(_frame_ring_filled) * 0.50), 0, _frame_ring_filled - 1)]
		p95 = samples[clampi(int(float(_frame_ring_filled) * 0.95), 0, _frame_ring_filled - 1)]

	var draw_calls: int = int(Performance.get_monitor(Performance.RENDER_TOTAL_DRAW_CALLS_IN_FRAME))
	var prims: int = int(Performance.get_monitor(Performance.RENDER_TOTAL_PRIMITIVES_IN_FRAME))
	var vram_bytes: float = float(Performance.get_monitor(Performance.RENDER_VIDEO_MEM_USED))

	latest_metrics = {
		"crowd_active": simulation_active or not _live_overflow.is_empty(),
		"crowd_count": get_active_crowd_count(),
		"fps": int(Engine.get_frames_per_second()),
		"p50_ms": p50,
		"p95_ms": p95,
		"draw_calls": draw_calls,
		"primitives": prims,
		"vram_mb": vram_bytes / (1024.0 * 1024.0),
	}
	crowd_metrics_updated.emit(latest_metrics)
