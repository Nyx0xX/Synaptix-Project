class_name PortalManager
extends Node3D
## Inter-Map Portal Pad Spawner, `[8, 1..2]` Wire Handshake & `[F11]` Map Travel Matrix
## (`world/map/portal_manager.gd`).
## - Spawns glowing 3D portal pads near the plaza + ALL authentic native `_environment.json["portals"]`
##   coordinates (with real `target_map` and `link_dm`, grouping co-located gates within `<= 1.0 m`).
## - Carries `(from_map, arrival_dm)` across travel so `MapLoader` places and orients the player at
##   the authoritative RF 4.15 arrival dummy (`dpfrom_*`).
## - Provides a compact Native Portal / Arrival Picker inside the `[F11]` Travel Matrix overlay.

signal portal_travel_requested(target_map: String, portal_index: int, from_map: String, arrival_dm: String)

const MapSpots: GDScript = preload("res://scripts/world/map/map_spots.gd")
const ServerPortals: GDScript = preload("res://scripts/core/server_portals.gd")

const CORE_MAP_CATALOG: Array[Dictionary] = [
	{"map": "neutralB", "label": "BELLATO UNION HQ  ·  neutralB", "short": "BELLATO HQ", "portal_idx": 0, "color": Color("#7ac4ea")},
	{"map": "neutralC", "label": "CORA ALLIANCE HQ  ·  neutralC", "short": "CORA HQ", "portal_idx": 1, "color": Color("#b488e8")},
	{"map": "neutralA", "label": "ACCRETIA EMPIRE HQ  ·  neutralA", "short": "ACCRETIA HQ", "portal_idx": 2, "color": Color("#e06868")},
	{"map": "Sette", "label": "SETTE DESERT  ·  Sette", "short": "SETTE DESERT", "portal_idx": 3, "color": Color("#e0b868")},
	{"map": "resources", "label": "CRAG MINE  ·  Chip War Core (resources)", "short": "CRAG MINE", "portal_idx": 4, "color": Color("#e07b42")},
	{"map": "Platform01", "label": "ETHER  ·  Platform01", "short": "ETHER", "portal_idx": 5, "color": Color("#98d6f0")},
	{"map": "Elan", "label": "ELAN PLATEAU  ·  Elan", "short": "ELAN PLATEAU", "portal_idx": 6, "color": Color("#5cd4b8")},
	{"map": "Cauldron01", "label": "VOLCANIC CAULDRON  ·  Cauldron01", "short": "CAULDRON", "portal_idx": 7, "color": Color("#e65245")},
	{"map": "neutralBS1", "label": "SOLUS SETTLEMENT  ·  neutralBS1", "short": "SOLUS", "portal_idx": 8, "color": Color("#6ab0d8")},
	{"map": "neutralBS2", "label": "ANACAADE SETTLEMENT  ·  neutralBS2", "short": "ANACAADE", "portal_idx": 9, "color": Color("#5fa2cc")},
	{"map": "neutralCS1", "label": "HARAM STOCKADE  ·  neutralCS1", "short": "HARAM", "portal_idx": 10, "color": Color("#a37ad8")},
	{"map": "neutralCS2", "label": "NUMERUS CITADEL  ·  neutralCS2", "short": "NUMERUS", "portal_idx": 11, "color": Color("#966cc9")},
	{"map": "neutralAS1", "label": "ARMORY 213  ·  neutralAS1", "short": "ARMORY 213", "portal_idx": 12, "color": Color("#d45a5a")},
	{"map": "neutralAS2", "label": "ARMORY 117  ·  neutralAS2", "short": "ARMORY 117", "portal_idx": 13, "color": Color("#c44e4e")},
	{"map": "Mountain_Beast", "label": "BEAST MOUNTAIN  ·  Mountain_Beast", "short": "BEAST MTN", "portal_idx": 14, "color": Color("#b59862")},
	{"map": "Exile_Land", "label": "OUTCAST LAND  ·  Exile_Land", "short": "OUTCAST LAND", "portal_idx": 15, "color": Color("#9a7888")},
]

var spawned_portal_count: int = 0
var travel_count: int = 0
var active_map_name: String = "neutralBS1"
var _catalog_entries: Array[Dictionary] = []

var _portal_root: Node3D = null
var _portal_rings: Array[MeshInstance3D] = []
var _portal_cooldown: float = 0.0
var _active_env_data: Dictionary = {}

# `[F11]` Map Travel Matrix UI Overlay
const Kit: GDScript = preload("res://scripts/ui/kit/rf_kit.gd")

var _travel_layer: CanvasLayer = null
var _travel_panel: PanelContainer = null
var _travel_sub_lbl: Label = null
var _travel_btns: Dictionary = {}
var _native_picker_box: VBoxContainer = null
# Check places and coordinates, debug builds only
var _travel_view: VBoxContainer = null
var _check_view: VBoxContainer = null
var _check_btn: Button = null
var _spot_box: VBoxContainer = null
var _coord_edit: LineEdit = null
var _last_spot: int = -1

func _ready() -> void:
	_build_travel_matrix_ui()
	ClientSession.map_switch_requested.connect(func(target_map: String) -> void:
		trigger_portal_travel(target_map, -1, active_map_name, "")
	)

func _process(delta: float) -> void:
	if _portal_cooldown > 0.0:
		_portal_cooldown = maxf(0.0, _portal_cooldown - delta)
	for ring: MeshInstance3D in _portal_rings:
		if is_instance_valid(ring):
			ring.rotation.y = wrapf(ring.rotation.y + delta * 1.15, -PI, PI)

func _unhandled_input(event: InputEvent) -> void:
	if event is InputEventKey:
		var ke: InputEventKey = event as InputEventKey
		if not ke.pressed or ke.echo:
			return
		var focus_owner: Control = get_viewport().gui_get_focus_owner()
		var typing: bool = (focus_owner is LineEdit) or (focus_owner is TextEdit)
		if not typing and ke.keycode == KEY_F11 and not ke.ctrl_pressed and not ke.alt_pressed:
			if ke.shift_pressed and _check_view != null:
				warp_to_spot(_last_spot + 1)
			else:
				toggle_travel_matrix()
			get_viewport().set_input_as_handled()
		elif not typing and ke.keycode == KEY_ESCAPE and _travel_panel != null and _travel_panel.visible:
			_travel_panel.visible = false
			get_viewport().set_input_as_handled()

func toggle_travel_matrix() -> bool:
	if _travel_panel == null:
		return false
	_travel_panel.visible = not _travel_panel.visible
	if _travel_panel.visible:
		_refresh_travel_buttons()
		_rebuild_native_picker()
		_rebuild_spot_list()
	if AudioDirector != null:
		AudioDirector.play_ui_click()
	return _travel_panel.visible

func is_travel_matrix_open() -> bool:
	return _travel_panel != null and _travel_panel.visible

func clear_portals() -> void:
	spawned_portal_count = 0
	_portal_rings.clear()
	if _portal_root != null and is_instance_valid(_portal_root):
		_portal_root.queue_free()
	_portal_root = null

func _get_travel_entries() -> Array[Dictionary]:
	if _catalog_entries.is_empty():
		var all_maps: Array[Dictionary] = MapCatalog.get_all_entries()
		if not all_maps.is_empty():
			for idx: int in range(all_maps.size()):
				var m: Dictionary = all_maps[idx]
				var mid: String = str(m.get("id", ""))
				var dname: String = str(m.get("display_name", mid))
				var col_hex: String = str(m.get("color", "#7ac4ea"))
				_catalog_entries.append({
					"map": mid,
					"label": "%s  ·  %s" % [dname.to_upper(), mid],
					"short": dname.to_upper(),
					"portal_idx": idx,
					"color": Color(col_hex),
				})
		else:
			_catalog_entries = CORE_MAP_CATALOG.duplicate()
	return _catalog_entries

func _resolve_canonical_map_name(raw_name: String) -> String:
	var canon: String = MapCatalog.get_canonical_id(raw_name)
	if not canon.is_empty():
		return canon
	var low: String = raw_name.strip_edges().to_lower()
	for entry: Dictionary in _get_travel_entries():
		var m_str: String = str(entry["map"])
		if m_str.to_lower() == low:
			return m_str
	return raw_name.strip_edges()

func spawn_portals_for_map(map_name: String, env_data: Dictionary, player_spawn: Vector3) -> void:
	clear_portals()
	active_map_name = map_name
	_active_env_data = env_data
	_portal_cooldown = 2.5
	_last_spot = -1

	_portal_root = Node3D.new()
	_portal_root.name = "MapPortalsRoot_" + map_name
	add_child(_portal_root)

	# 1. Spawn guaranteed reachable plaza tactical warp pad(s) (`Sette` from any HQ, or HQs from `Sette`)
	var dest_maps: Array[String] = []
	if map_name.to_lower() == "sette":
		dest_maps = ["neutralBS1", "neutralCS1", "neutralAS1"]
	else:
		dest_maps = ["Sette"]

	var offsets: Array[Vector3] = [
		Vector3(-9.5, 0.0, -5.5),
		Vector3(9.5, 0.0, -5.5),
		Vector3(0.0, 0.0, 10.0),
	]
	var space: PhysicsDirectSpaceState3D = get_world_3d().direct_space_state if get_world_3d() != null else null
	for i: int in range(dest_maps.size()):
		var target_m: String = dest_maps[i]
		var desired: Vector3 = player_spawn + offsets[i % offsets.size()]
		desired = _snap_to_ground(space, desired)
		_spawn_portal_pad(
			"TacticalGate_%s" % target_m,
			desired,
			target_m,
			-1,
			_map_name_to_color(target_m),
			""
		)

	# 2. Spawn ALL authentic native `_environment.json["portals"]` gates (no 6-gate cap, co-located <= 1.0 m grouped)
	var portals_var: Variant = env_data.get("portals", [])
	if typeof(portals_var) == TYPE_ARRAY:
		var p_arr: Array = portals_var as Array
		var placed_positions: Array[Vector3] = []
		var spawned_env: int = 0
		for p_var: Variant in p_arr:
			if typeof(p_var) != TYPE_DICTIONARY:
				continue
			var pdict: Dictionary = p_var as Dictionary
			var gp_var: Variant = pdict.get("pos_godot", null)
			if typeof(gp_var) != TYPE_ARRAY or (gp_var as Array).size() != 3:
				continue
			var gp: Array = gp_var as Array
			var pos: Vector3 = Vector3(float(gp[0]), float(gp[1]), float(gp[2]))

			var is_colocated: bool = false
			for prev_p: Vector3 in placed_positions:
				if prev_p.distance_to(pos) <= 1.0:
					is_colocated = true
					break
			if is_colocated:
				continue

			var raw_target: String = str(pdict.get("target_map", "")).strip_edges()
			var target_m: String = _resolve_canonical_map_name(raw_target) if not raw_target.is_empty() else ("Sette" if map_name.to_lower() != "sette" else "NeutralBS1")
			var link_dm: String = str(pdict.get("link_dm", "")).strip_edges()
			# The index of the server, -1 when the server has no such gate
			var p_idx: int = int(ServerPortals.index_of(map_name, str(pdict.get("dm_code", ""))))
			var label_txt: String = str(pdict.get("label", str(pdict.get("dm_code", str(pdict.get("name", "Portal_%d" % spawned_env))))))
			_spawn_portal_pad(
				label_txt,
				pos,
				target_m,
				p_idx,
				_map_name_to_color(target_m),
				link_dm
			)
			placed_positions.append(pos)
			spawned_env += 1

	_refresh_travel_buttons()
	_rebuild_native_picker()

func trigger_portal_travel(target_map: String, portal_index: int = 0, from_map: String = "", arrival_dm: String = "") -> void:
	if target_map.is_empty():
		return
	var canon_target: String = _resolve_canonical_map_name(target_map)
	var src_map: String = from_map if not from_map.is_empty() else active_map_name
	_portal_cooldown = 3.0
	# Refuse before the warp sound: nobody travels.
	if portal_index < 0 and ClientSession.active_phase == "in_world_active":
		ClientSession.push_system_chat("The server has no passage here.", "SYSTEM")
		return
	if _travel_panel != null:
		_travel_panel.visible = false
	if AudioDirector != null:
		AudioDirector.play_traversal_3d("portal_warp", "STONE", ClientSession.local_godot_pos)
	travel_count += 1
	if ClientSession.active_phase == "in_world_active":
		# The server moves the character; the map loads when its answer arrives.
		ClientSession.send_portal_move(portal_index)
		return
	portal_travel_requested.emit(canon_target, portal_index, src_map, arrival_dm)

func _spawn_portal_pad(
	label_name: String,
	world_pos: Vector3,
	target_map: String,
	portal_index: int,
	glow_col: Color,
	link_dm: String = ""
) -> void:
	var pad: Node3D = Node3D.new()
	pad.name = "PortalPad_%02d_%s" % [spawned_portal_count, target_map]
	pad.position = world_pos
	_portal_root.add_child(pad)

	var ring_mi: MeshInstance3D = MeshInstance3D.new()
	var torus: TorusMesh = TorusMesh.new()
	torus.inner_radius = 1.35
	torus.outer_radius = 1.68
	torus.rings = 28
	torus.ring_segments = 12
	ring_mi.mesh = torus
	ring_mi.position = Vector3(0.0, 0.14, 0.0)
	ring_mi.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	var mat: StandardMaterial3D = StandardMaterial3D.new()
	mat.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	mat.albedo_color = glow_col
	ring_mi.material_override = mat
	pad.add_child(ring_mi)
	_portal_rings.append(ring_mi)

	var tag: Label3D = Label3D.new()
	tag.text = "PORTAL -> %s\n[%s]" % [target_map.to_upper(), label_name]
	tag.font_size = 22
	tag.outline_size = 5
	tag.modulate = glow_col.lightened(0.20)
	tag.outline_modulate = Color(0.02, 0.03, 0.06, 0.92)
	tag.billboard = BaseMaterial3D.BILLBOARD_ENABLED
	tag.pixel_size = 0.0046
	tag.position = Vector3(0.0, 2.35, 0.0)
	tag.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	tag.visibility_range_end = 60.0
	pad.add_child(tag)

	var area: Area3D = Area3D.new()
	area.collision_layer = 0
	area.collision_mask = 1
	var cs: CollisionShape3D = CollisionShape3D.new()
	var cyl: CylinderShape3D = CylinderShape3D.new()
	cyl.radius = 1.55
	cyl.height = 2.40
	cs.shape = cyl
	cs.position = Vector3(0.0, 1.20, 0.0)
	area.add_child(cs)

	var cap_target: String = target_map
	var cap_idx: int = portal_index
	var cap_from: String = active_map_name
	var cap_dm: String = link_dm
	area.body_entered.connect(func(body: Node3D) -> void:
		if _portal_cooldown <= 0.0 and body.name == "LocalPlayer":
			trigger_portal_travel(cap_target, cap_idx, cap_from, cap_dm)
	)
	pad.add_child(area)
	spawned_portal_count += 1

func _snap_to_ground(space: PhysicsDirectSpaceState3D, pos: Vector3) -> Vector3:
	if space == null:
		return pos
	var q: PhysicsRayQueryParameters3D = PhysicsRayQueryParameters3D.create(pos + Vector3(0.0, 30.0, 0.0), pos - Vector3(0.0, 45.0, 0.0))
	q.collision_mask = 2
	var hit: Dictionary = space.intersect_ray(q)
	if not hit.is_empty():
		var hp: Vector3 = hit["position"] as Vector3
		return hp + Vector3(0.0, 0.05, 0.0)
	return pos

func _map_name_to_portal_idx(map_name: String) -> int:
	var low: String = map_name.to_lower()
	for entry: Dictionary in _get_travel_entries():
		if str(entry["map"]).to_lower() == low:
			return int(entry["portal_idx"])
	return 0

func _map_name_to_color(map_name: String) -> Color:
	var low: String = map_name.to_lower()
	for entry: Dictionary in _get_travel_entries():
		if str(entry["map"]).to_lower() == low:
			return entry["color"] as Color
	return Color("#7ac4ea")

func _build_travel_matrix_ui() -> void:
	_travel_layer = CanvasLayer.new()
	_travel_layer.name = "MapTravelMatrixLayer"
	_travel_layer.layer = 14
	add_child(_travel_layer)
	var win: Dictionary = Kit.window(Kit.root(_travel_layer, "TravelRoot"), "TravelPanel", "map", "Travel Map", 740.0, Vector2.ZERO, false)
	_travel_panel = win["panel"]
	Kit.set_key(win, "F11")
	Kit.draggable(_travel_panel)
	var vbox: VBoxContainer = win["body"]
	if OS.is_debug_build():
		_check_btn = Kit.button(win["extra"], "Check places", func() -> void: _show_check_view(not _check_view.visible), &"RfSeg")
	_travel_view = Kit.col(vbox, 8)
	if OS.is_debug_build():
		_build_check_view(vbox)

	_travel_sub_lbl = Kit.label(_travel_view, "Choose a map", &"RfHead")
	var grid: GridContainer = Kit.grid(Kit.scroll(_travel_view, 372.0), 2, 0)
	grid.name = "MapCatalogGrid"
	grid.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	grid.add_theme_constant_override("h_separation", 14)
	for entry: Dictionary in _get_travel_entries():
		var m_name: String = str(entry["map"])
		var line: HBoxContainer = Kit.item(grid)
		Kit.wide(line.get_parent() as Control)
		Kit.picture(line, Kit.line_icon("gate"), 20.0, "text_secondary")
		var lbl: Label = Kit.label(line, MapCatalog.get_display_name(m_name), &"RfStrong")
		lbl.text_overrun_behavior = TextServer.OVERRUN_TRIM_ELLIPSIS
		lbl.tooltip_text = m_name
		Kit.wide(lbl)
		_travel_btns[m_name] = Kit.button(line, "Travel", func() -> void: trigger_portal_travel(m_name, -1, active_map_name, ""))
	Kit.label(_travel_view, "Portals and arrival points on this map", &"RfHead")
	_native_picker_box = Kit.scroll(_travel_view, 126.0)

func _rebuild_native_picker() -> void:
	if _native_picker_box == null:
		return
	for c: Node in _native_picker_box.get_children():
		c.queue_free()

	var portals_var: Variant = _active_env_data.get("portals", [])
	if portals_var is Array:
		for p_var: Variant in (portals_var as Array):
			if not (p_var is Dictionary):
				continue
			var pd: Dictionary = p_var as Dictionary
			var raw_t: String = str(pd.get("target_map", "")).strip_edges()
			if raw_t.is_empty():
				continue
			var target_m: String = _resolve_canonical_map_name(raw_t)
			var link_dm: String = str(pd.get("link_dm", "")).strip_edges()
			var dm_code: String = str(pd.get("dm_code", "portal"))
			var btn: Button = Button.new()
			btn.alignment = HORIZONTAL_ALIGNMENT_LEFT
			btn.text = "Portal %s to %s (%s)" % [dm_code, MapCatalog.get_display_name(target_m), link_dm if not link_dm.is_empty() else "default"]
			btn.theme_type_variation = &"RfIcon"
			btn.focus_mode = Control.FOCUS_NONE
			var cap_t: String = target_m
			var cap_dm: String = link_dm
			btn.pressed.connect(func() -> void:
				trigger_portal_travel(cap_t, -1, active_map_name, cap_dm)
			)
			_native_picker_box.add_child(btn)

	var arrivals_var: Variant = _active_env_data.get("arrivals", [])
	if arrivals_var is Array:
		for a_var: Variant in (arrivals_var as Array):
			if not (a_var is Dictionary):
				continue
			var ad: Dictionary = a_var as Dictionary
			var pg_var: Variant = ad.get("pos_godot", [])
			if not (pg_var is Array) or (pg_var as Array).size() != 3:
				continue
			var pa: Array = pg_var as Array
			var pos: Vector3 = Vector3(float(pa[0]), float(pa[1]), float(pa[2]))
			var yaw_deg: float = float(ad.get("yaw_deg", 0.0))
			var dm_code: String = str(ad.get("dm_code", "arrival"))
			var btn_a: Button = Button.new()
			btn_a.alignment = HORIZONTAL_ALIGNMENT_LEFT
			btn_a.theme_type_variation = &"RfIcon"
			btn_a.focus_mode = Control.FOCUS_NONE
			btn_a.text = "Arrival %s  (%.1f, %.1f, %.1f)" % [dm_code, pos.x, pos.y, pos.z]
			var cap_pos: Vector3 = pos
			var cap_yaw: float = yaw_deg
			var cap_code: String = dm_code
			btn_a.pressed.connect(func() -> void:
				_warp_player_to_local_arrival(cap_pos, cap_yaw, cap_code)
			)
			_native_picker_box.add_child(btn_a)

func _warp_player_to_local_arrival(pos_godot: Vector3, yaw_deg: float, dm_code: String) -> void:
	if _travel_panel != null:
		_travel_panel.visible = false
	var player: Node3D = get_tree().root.find_child("LocalPlayer", true, false) as Node3D
	if player != null:
		player.global_position = pos_godot + Vector3(0.0, 1.2, 0.0)
		player.rotation_degrees.y = yaw_deg
		if player is CharacterBody3D:
			(player as CharacterBody3D).velocity = Vector3.ZERO
		ClientSession.local_godot_pos = player.global_position
		ClientSession.push_system_chat("Warped to native arrival -> %s" % dm_code, "SYSTEM")

func _make_check_button(text: String) -> Button:
	return Kit.button(null, text, func() -> void: pass)

func _make_check_label(text: String) -> Label:
	return Kit.label(null, text, &"RfHead")

func _build_check_view(parent: Control) -> void:
	_check_view = VBoxContainer.new()
	_check_view.name = "CheckView"
	_check_view.visible = false
	_check_view.size_flags_vertical = Control.SIZE_EXPAND_FILL
	_check_view.add_theme_constant_override("separation", 8)
	parent.add_child(_check_view)

	_check_view.add_child(_make_check_label("Go to coordinates: x y z, or x z"))
	var row: HBoxContainer = HBoxContainer.new()
	row.add_theme_constant_override("separation", 8)
	_check_view.add_child(row)
	_coord_edit = LineEdit.new()
	_coord_edit.name = "CoordEdit"
	_coord_edit.placeholder_text = "-3970 -1290 -5540"
	_coord_edit.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_coord_edit.text_submitted.connect(func(text: String) -> void: warp_to_coordinates(text, true))
	# Without this the hidden cursor keeps the keyboard after Esc, and F11 stays dead.
	_coord_edit.editing_toggled.connect(func(on: bool) -> void:
		if not on:
			_coord_edit.release_focus()
	)
	row.add_child(_coord_edit)
	var rf_btn: Button = _make_check_button("Go, RF units (radar)")
	rf_btn.pressed.connect(func() -> void: warp_to_coordinates(_coord_edit.text, true))
	row.add_child(rf_btn)
	var report_btn: Button = _make_check_button("Go, metres (reports)")
	report_btn.pressed.connect(func() -> void: warp_to_coordinates(_coord_edit.text, false))
	row.add_child(report_btn)

	_check_view.add_child(_make_check_label("Places to check on this map, Shift+F11 = next place"))
	var scroll: ScrollContainer = ScrollContainer.new()
	scroll.custom_minimum_size = Vector2(700.0, 360.0)
	scroll.size_flags_vertical = Control.SIZE_EXPAND_FILL
	_check_view.add_child(scroll)
	_spot_box = VBoxContainer.new()
	_spot_box.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_spot_box.add_theme_constant_override("separation", 4)
	scroll.add_child(_spot_box)

func _show_check_view(on: bool) -> void:
	_check_view.visible = on
	_travel_view.visible = not on
	_check_btn.text = "Back to the map list" if on else "Check places"

func _get_spots() -> Array:
	for map_id: String in MapSpots.SPOTS:
		if map_id.to_lower() == active_map_name.to_lower():
			return MapSpots.SPOTS[map_id]
	return []

func _rebuild_spot_list() -> void:
	if _spot_box == null:
		return
	for c: Node in _spot_box.get_children():
		c.queue_free()
	var spots: Array = _get_spots()
	if spots.is_empty():
		_spot_box.add_child(_make_check_label("No places are listed for this map. Use the coordinates above."))
	var group: String = ""
	var grid: GridContainer = null
	for i: int in range(spots.size()):
		var spot: Dictionary = spots[i] as Dictionary
		if str(spot["group"]) != group or grid == null:
			group = str(spot["group"])
			_spot_box.add_child(_make_check_label(group))
			grid = GridContainer.new()
			grid.columns = 2
			grid.add_theme_constant_override("h_separation", 8)
			grid.add_theme_constant_override("v_separation", 4)
			_spot_box.add_child(grid)
		var btn: Button = _make_check_button(("> " if i == _last_spot else "") + str(spot["label"]))
		btn.alignment = HORIZONTAL_ALIGNMENT_LEFT
		btn.custom_minimum_size = Vector2(336.0, 26.0)
		var cap_i: int = i
		btn.pressed.connect(func() -> void: warp_to_spot(cap_i))
		grid.add_child(btn)

## Goes to a listed place of this map. After the last one it starts again.
func warp_to_spot(index: int) -> bool:
	var spots: Array = _get_spots()
	if spots.is_empty():
		ClientSession.push_system_chat("No check places are listed for this map.", "SYSTEM")
		return false
	_last_spot = posmod(index, spots.size())
	var spot: Dictionary = spots[_last_spot] as Dictionary
	return _warp_player_to_ground(spot["pos"] as Vector3, float(spot["yaw_deg"]), "%d/%d  %s  ·  %s" % [_last_spot + 1, spots.size(), str(spot["group"]), str(spot["label"])])

## Reads "x y z" or "x z", with spaces, commas or brackets. `is_rf` = RF units as on the HUD, otherwise Godot metres.
func warp_to_coordinates(text: String, is_rf: bool) -> bool:
	var clean: String = text.replace("−", "-")
	for sep: String in [",", ";", "(", ")", "[", "]", "\t"]:
		clean = clean.replace(sep, " ")
	var parts: PackedStringArray = clean.split(" ", false)
	var valid: bool = parts.size() == 2 or parts.size() == 3
	for part: String in parts:
		valid = valid and part.is_valid_float() and absf(part.to_float()) < 1000000.0
	if not valid:
		ClientSession.push_system_chat("Type two or three numbers: x y z or x z.", "SYSTEM")
		return false
	var has_height: bool = parts.size() == 3
	var pos: Vector3 = Vector3(parts[0].to_float(), parts[1].to_float() if has_height else 0.0, parts[parts.size() - 1].to_float())
	if is_rf:
		pos = ClientSession.rf_to_godot_pos(pos.x, pos.y, pos.z)
	return _warp_player_to_ground(pos, NAN, "(%.1f, %.1f, %.1f)" % [pos.x, pos.y, pos.z], has_height)

## Puts the player on the floor at `pos`. Without a height it takes the highest floor there. Stays put when there is none.
func _warp_player_to_ground(pos: Vector3, yaw_deg: float, label: String, has_height: bool = true) -> bool:
	var player: CharacterBody3D = get_tree().root.find_child("LocalPlayer", true, false) as CharacterBody3D
	if player == null or not player.has_method("_on_rubberband"):
		return false
	var top: float = pos.y + 2.0 if has_height else 2000.0
	var bottom: float = pos.y - 12.0 if has_height else -2000.0
	var ray: PhysicsRayQueryParameters3D = PhysicsRayQueryParameters3D.create(Vector3(pos.x, top, pos.z), Vector3(pos.x, bottom, pos.z), 2, [player.get_rid()])
	var hit: Dictionary = get_world_3d().direct_space_state.intersect_ray(ray)
	if hit.is_empty():
		ClientSession.push_system_chat("No floor at %s. You were not moved." % label, "SYSTEM")
		return false
	if _travel_panel != null:
		_travel_panel.visible = false
	_portal_cooldown = maxf(_portal_cooldown, 3.0)
	# The same path as a position sent by the server: it also ends jumps, vaults and click-to-move.
	player.call("_on_rubberband", 0, (hit["position"] as Vector3) + Vector3(0.0, 0.18, 0.0))
	if not is_nan(yaw_deg):
		player.rotation_degrees.y = yaw_deg
		var rig: Node = player.get_parent().get_node_or_null("RfCameraRig")
		if rig != null:
			rig.set("yaw_rad", deg_to_rad(yaw_deg))
			rig.set("pitch_rad", deg_to_rad(-9.0))
	ClientSession.push_system_chat("Moved to %s" % label, "SYSTEM")
	return true

func _refresh_travel_buttons() -> void:
	for m_name: String in _travel_btns:
		var btn: Button = _travel_btns[m_name] as Button
		btn.disabled = m_name.to_lower() == active_map_name.to_lower()
		btn.text = "You are here" if btn.disabled else "Travel"
