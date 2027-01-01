class_name SkyController
extends Node3D
## RF sky passes, camera-relative R3X effects and F8 variant selection.
## Default to noon until a caller supplies a synchronized day fraction.

const SkyDomeShader: Shader = preload("res://shaders/rf_sky_dome.gdshader")
const SkyDomeAddShader: Shader = preload("res://shaders/rf_sky_dome_add.gdshader")
const RF_SCALE: float = 0.1

var sky_dome_loaded: bool = false
var sky_scroll_material_count: int = 0
var sky_far_plane_shader_count: int = 0
var active_sky_index: int = 0
var weather_enabled: bool = true
var inside_interior: bool = false
## False while the Procedural sky is shown. Domes hide, R3X particles keep running.
var classic_active: bool = true

var _sky_dome_root: Node3D = null
var _sky_dome_nodes: Array[Node3D] = []
var _sky_scroll_entries: Array[Dictionary] = []
var _phase_materials: Array[ShaderMaterial] = []
var _emitters: Array[Dictionary] = []
var _day_fraction: float = 0.5
var _masked_background: Environment = null
var _masked_sun: ProceduralSkyMaterial = null
var _previous_sun_angle: float = 0.0

func clear_sky() -> void:
	sky_dome_loaded = false
	sky_scroll_material_count = 0
	sky_far_plane_shader_count = 0
	active_sky_index = 0
	_sky_dome_nodes.clear()
	_sky_scroll_entries.clear()
	_phase_materials.clear()
	_emitters.clear()
	inside_interior = false
	if _masked_background != null and _masked_background.background_mode == Environment.BG_COLOR:
		_masked_background.background_mode = Environment.BG_SKY
	_masked_background = null
	if _masked_sun != null and is_zero_approx(_masked_sun.sun_angle_max):
		_masked_sun.sun_angle_max = _previous_sun_angle
	_masked_sun = null
	if _sky_dome_root != null and is_instance_valid(_sky_dome_root):
		_sky_dome_root.hide()
		_sky_dome_root.queue_free()
	_sky_dome_root = null

## The dome files of a map, for reading them before `load_sky_domes` asks for them.
func files_of(dir_res: String, dir_abs: String, env_data: Dictionary) -> PackedStringArray:
	var out: PackedStringArray = PackedStringArray()
	for rec_v: Variant in env_data.get("sky_domes", []) as Array:
		var rel: String = str((rec_v as Dictionary).get("glb_rel", "")) if rec_v is Dictionary else ""
		if rel.is_empty() or dir_res.is_empty():
			continue
		var path: String = dir_res.path_join(MapCatalog.resolve_exact_rel_path(dir_abs, rel))
		if ResourceLoader.exists(path) and not out.has(path):
			out.append(path)
	return out

func load_sky_domes(dir_res: String, dir_abs: String, env_data: Dictionary, camera_ref: Camera3D) -> void:
	clear_sky()
	var sky_domes_var: Variant = env_data.get("sky_domes", [])
	if typeof(sky_domes_var) != TYPE_ARRAY or (sky_domes_var as Array).is_empty():
		return

	_sky_dome_root = Node3D.new()
	_sky_dome_root.name = "AuthenticSkyDomeRoot"
	_sky_dome_root.physics_interpolation_mode = Node.PHYSICS_INTERPOLATION_MODE_OFF
	add_child(_sky_dome_root)

	var sky_arr: Array = sky_domes_var as Array
	for s_idx: int in range(sky_arr.size()):
		var rec_var: Variant = sky_arr[s_idx]
		if typeof(rec_var) != TYPE_DICTIONARY:
			continue
		var rec: Dictionary = rec_var as Dictionary
		var weather: Array = rec.get("weather_emitters", []) as Array
		for emitter: Dictionary in weather:
			_mount_emitter(dir_res, dir_abs, emitter)
		var glb_rel_raw: String = str(rec.get("glb_rel", ""))
		if glb_rel_raw.is_empty():
			continue
		var glb_rel: String = MapCatalog.resolve_exact_rel_path(dir_abs, glb_rel_raw)
		var s_res: String = dir_res.path_join(glb_rel) if not dir_res.is_empty() else ""
		var s_abs: String = dir_abs.path_join(glb_rel)
		var dome: Node3D = MapLoader.load_glb_scene_static(s_res, s_abs)
		if dome == null:
			continue
		dome.name = "SkyDome_" + str(rec.get("kind", str(s_idx)))
		dome.physics_interpolation_mode = Node.PHYSICS_INTERPOLATION_MODE_OFF
		_configure_sky_dome_materials_recursive(dome, rec.get("uv_tracks", {}) as Dictionary)
		dome.visible = (_sky_dome_nodes.is_empty())
		_sky_dome_root.add_child(dome)
		_sky_dome_nodes.append(dome)

	sky_dome_loaded = not _sky_dome_nodes.is_empty()
	set_day_fraction(_day_fraction)
	if camera_ref != null:
		var env: Environment = camera_ref.environment
		if env == null:
			env = camera_ref.get_world_3d().environment
		if classic_active:
			apply_backdrop_mask(env, int(env_data.get("r3x_ex_flags", 0)))
		update_sky(0.0, camera_ref)

func apply_backdrop_mask(env: Environment, mask: int) -> void:
	# sub_899DD0: the mask applies to the procedural backdrop, NOT R3E.
	if env != null and env.background_mode == Environment.BG_SKY:
		if (mask & 4) != 0:
			_masked_background = env
			env.background_mode = Environment.BG_COLOR
		elif (mask & 1) != 0 and env.sky != null and env.sky.sky_material is ProceduralSkyMaterial:
			_masked_sun = env.sky.sky_material as ProceduralSkyMaterial
			_previous_sun_angle = _masked_sun.sun_angle_max
			_masked_sun.sun_angle_max = 0.0

func set_classic_visible(shown: bool) -> void:
	classic_active = shown
	for i: int in range(_sky_dome_nodes.size()):
		if is_instance_valid(_sky_dome_nodes[i]):
			_sky_dome_nodes[i].visible = shown and i == active_sky_index
	if shown:
		set_day_fraction(0.5)

func get_variant_count() -> int:
	return _sky_dome_nodes.size()

func set_day_fraction(value: float) -> void:
	_day_fraction = fposmod(value, 1.0)
	var hour: float = _day_fraction * 24.0
	var night: float = clampf((8.0 - hour) / 3.0, 0.0, 1.0) + clampf((hour - 19.0) / 1.5, 0.0, 1.0)
	for mat: ShaderMaterial in _phase_materials:
		var day_layer: bool = mat.resource_name.to_upper().contains("__DAY")
		mat.set_shader_parameter("layer_alpha", 1.0 - night if day_layer else night)

func update_sky(delta: float, camera_ref: Camera3D) -> void:
	if _sky_dome_root != null and is_instance_valid(_sky_dome_root) and camera_ref != null:
		_sky_dome_root.global_position = camera_ref.global_position
		_update_weather(camera_ref)

	if not classic_active:
		return
	for entry: Dictionary in _sky_scroll_entries:
		var smat: ShaderMaterial = entry["mat"] as ShaderMaterial
		var vel: Vector2 = entry["vel"] as Vector2
		var elapsed: float = float(entry["time"]) + delta
		entry["time"] = elapsed
		var angle: float = float(entry["rot"])
		if angle != 0.0:
			smat.set_shader_parameter("uv_angle", fposmod(elapsed * angle, TAU))
		var frames: int = int(entry["frames"])
		var offset: Vector2 = Vector2(fposmod(elapsed * vel.x, 1.0), fposmod(elapsed * vel.y, 1.0))
		if frames > 1:
			var frame: int = int(elapsed * float(entry["fps"])) % frames
			var columns: int = int(entry["cols"])
			offset = Vector2(frame % columns, floorf(float(frame) / float(columns)))
		smat.set_shader_parameter("uv_manual_offset", offset)

func cycle_sky_dome_variant() -> String:
	if _sky_dome_nodes.is_empty():
		return ""
	active_sky_index = (active_sky_index + 1) % _sky_dome_nodes.size()
	for i: int in range(_sky_dome_nodes.size()):
		if is_instance_valid(_sky_dome_nodes[i]):
			_sky_dome_nodes[i].visible = classic_active and i == active_sky_index
	return _sky_dome_nodes[active_sky_index].name

func _tag(label: String, token: String, fallback: int = 0) -> int:
	var index: int = label.rfind(token)
	if index < 0:
		return fallback
	var raw: String = label.substr(index + token.length()).get_slice("__", 0).get_slice(".", 0)
	return int(raw) if raw.is_valid_int() else fallback

func _configure_motion(mat: ShaderMaterial, label: String, tracks: Dictionary) -> void:
	var key: String = "%d_%d" % [_tag(label, "__MID", -1), _tag(label, "__L")]
	var track: Dictionary = tracks.get(key, {}) as Dictionary
	var vel: Vector2 = Vector2(_tag(label, "__SU"), _tag(label, "__SV")) / 1024.0
	var rot: float = float(_tag(label, "__ROT")) / 256.0
	var frames: int = int(track.get("frames", 1))
	var columns: int = 2 if frames <= 4 else (4 if frames <= 16 else (8 if frames <= 64 else 16))
	if frames > 1:
		var rows: int = 1 if frames <= 2 else (2 if frames <= 8 else (4 if frames <= 32 else 8))
		mat.set_shader_parameter("atlas_grid", Vector2(columns, rows))
	# Every shipped scale track has identical start/end.
	mat.set_shader_parameter("uv_scale", float(track.get("scale", 1.0)))
	if vel != Vector2.ZERO:
		sky_scroll_material_count += 1
	if vel != Vector2.ZERO or rot != 0.0 or frames > 1:
		_sky_scroll_entries.append({"mat": mat, "vel": vel, "rot": rot, "time": 0.0,
			"frames": frames, "cols": columns, "fps": float(track.get("fps", 0.0))})

func _configure_sky_dome_materials_recursive(node: Node, tracks: Dictionary) -> void:
	node.physics_interpolation_mode = Node.PHYSICS_INTERPOLATION_MODE_OFF
	if node is MeshInstance3D:
		var mi: MeshInstance3D = node as MeshInstance3D
		mi.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		mi.gi_mode = GeometryInstance3D.GI_MODE_DISABLED
		mi.extra_cull_margin = 16000.0
		if mi.mesh != null:
			var sc: int = mi.mesh.get_surface_count()
			for s_idx: int in range(sc):
				var orig: Material = mi.get_active_material(s_idx)
				if orig is BaseMaterial3D:
					var bm: BaseMaterial3D = orig as BaseMaterial3D
					var mname: String = bm.resource_name.to_upper()
					# Mode 2 (SRCALPHA, INVSRCCOLOR) approximated by add.
					var is_add: bool = mname.contains("__ADD") or mname.contains("__BRIGHT")
					var smat: ShaderMaterial = ShaderMaterial.new()
					smat.shader = SkyDomeAddShader if is_add else SkyDomeShader
					smat.resource_name = bm.resource_name
					var alb_tex: Texture2D = bm.albedo_texture
					smat.set_shader_parameter("has_albedo_tex", alb_tex != null)
					if alb_tex != null:
						smat.set_shader_parameter("albedo_tex", alb_tex)
					smat.set_shader_parameter("albedo_tint", bm.albedo_color)
					if not is_add:
						smat.set_shader_parameter("force_opaque", mname.contains("__OPAQUE"))
					if mname.contains("__NIGHT") or mname.contains("__DAY"):
						_phase_materials.append(smat)
					smat.render_priority = -128 + clampi(_tag(mname, "__ORD", s_idx), 0, 127)
					_configure_motion(smat, mname, tracks)
					mi.set_surface_override_material(s_idx, smat)
					sky_far_plane_shader_count += 1
	for child: Node in node.get_children():
		_configure_sky_dome_materials_recursive(child, tracks)

func _rf_vector(values: Array) -> Vector3:
	return Vector3(float(values[0]), float(values[1]), -float(values[2])) * RF_SCALE

func _particle_ramp(rec: Dictionary) -> Gradient:
	var rgb: Array = rec["color"] as Array
	var tint: Color = Color8(int(rgb[0]), int(rgb[1]), int(rgb[2]), int(rec["alpha"]))
	var ramp: Gradient = Gradient.new()
	ramp.set_color(0, tint)
	var keys: Array = rec["keys"] as Array
	for key: Dictionary in keys:
		if not key.has("alpha") and not key.has("color"):
			continue
		if key.has("alpha"):
			tint.a = float(key["alpha"][0]) / 255.0
		if key.has("color"):
			var cols: Array = key["color"] as Array
			tint = Color(float(cols[0]) / 255.0, float(cols[1]) / 255.0, float(cols[2]) / 255.0, tint.a)
		var phase: float = float(key["time"]) / float(rec["lifetime"])
		if phase > 0.0 and phase < 1.0:
			ramp.add_point(phase, tint)
	ramp.set_color(ramp.get_point_count() - 1, tint)
	return ramp

func _mount_emitter(dir_res: String, dir_abs: String, rec: Dictionary) -> void:
	if rec.get("status", "") != "ready":
		push_warning("Unresolved R3X emitter: %s (%s)" % [rec.get("path", ""), rec.get("status", "")])
		return
	var rel: String = str(rec["texture_rel"])
	var res: String = dir_res.path_join(rel) if not dir_res.is_empty() else ""
	var texture: Texture2D = MapLoader.load_texture_with_fallback(res, dir_abs.path_join(rel))
	if texture == null:
		push_warning("Missing weather texture: " + rel)
		return
	var material: StandardMaterial3D = StandardMaterial3D.new()
	material.albedo_texture = texture
	material.vertex_color_use_as_albedo = true
	material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	material.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	material.billboard_mode = BaseMaterial3D.BILLBOARD_PARTICLES
	material.billboard_keep_scale = true
	if int(rec["blend"]) in [2, 3]:
		material.blend_mode = BaseMaterial3D.BLEND_MODE_ADD
	var quad: QuadMesh = QuadMesh.new()
	quad.size = Vector2(float(rec["size_m"][0]), float(rec["size_m"][1]))
	quad.material = material
	var fx: CPUParticles3D = CPUParticles3D.new()
	fx.name = "R3X_" + str(rec["slot"])
	fx.mesh = quad
	fx.emitting = false
	fx.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	fx.amount = clampi(int(rec["amount"]), 1, 4096)
	fx.lifetime = float(rec["lifetime"])
	fx.speed_scale = float(rec["speed"])
	fx.scale_amount_min = float(rec["scale"][0])
	fx.scale_amount_max = float(rec["scale"][1])
	fx.gravity = _rf_vector(rec["gravity"] as Array)
	fx.color_ramp = _particle_ramp(rec)
	fx.emission_shape = CPUParticles3D.EMISSION_SHAPE_BOX
	var box: Array = rec["box"] as Array
	var power: Array = rec["power"] as Array
	var center: Vector3 = Vector3.ZERO
	var extent: Vector3 = Vector3.ZERO
	var velocity: Vector3 = Vector3.ZERO
	var variation: Vector3 = Vector3.ZERO
	for axis: int in range(3):
		var unit: float = -RF_SCALE if axis == 2 else RF_SCALE
		center[axis] = (float(box[axis][0]) + float(box[axis][1])) * 0.5 * unit
		extent[axis] = (float(box[axis][1]) - float(box[axis][0])) * 0.5 * RF_SCALE
		velocity[axis] = (float(power[axis][0]) + float(power[axis][1])) * 0.5 * unit
		variation[axis] = (float(power[axis][1]) - float(power[axis][0])) * 0.5 * RF_SCALE
	fx.emission_box_extents = extent
	# Approximate the SPT's Cartesian power ranges with the CPU particle cone.
	if velocity.length_squared() > 0.0:
		fx.direction = velocity.normalized()
		fx.spread = rad_to_deg(atan2(variation.length(), velocity.length()))
		fx.initial_velocity_max = velocity.length() + variation.length()
		fx.initial_velocity_min = maxf(0.0, velocity.length() - variation.length())
	_sky_dome_root.add_child(fx)
	_emitters.append({"node": fx, "center": center, "mode": int(rec["id"]), "night": bool(rec["night"])})

func _update_weather(camera: Camera3D) -> void:
	for entry: Dictionary in _emitters:
		var fx: CPUParticles3D = entry["node"] as CPUParticles3D
		var center: Vector3 = entry["center"] as Vector3
		var enabled: bool = weather_enabled
		if int(entry["mode"]) == 1:
			center -= camera.global_basis.z.normalized() * (50.0 * RF_SCALE)
			var daytime: bool = _day_fraction > 0.24 and _day_fraction < 0.83
			enabled = enabled and not inside_interior and not (bool(entry["night"]) and daytime)
		else:
			# sub_8B3270:730499-506, RF Z reversed and bounds swapped.
			var p: Vector3 = camera.global_position / RF_SCALE
			enabled = enabled and not (p.x >= -4256.0 and p.x <= 4385.0 and p.y >= -5779.0 and p.y <= 3139.0 and p.z >= -4943.0 and p.z <= 4591.0)
		fx.position = center
		fx.visible = enabled
		if fx.emitting != enabled:
			fx.emitting = enabled
