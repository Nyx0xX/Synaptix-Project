extends TextureRect
## The turning character of the character screen: idle body of the race, with the chosen look on its skeleton.
## Drag to turn it. It has its own small world and only draws while it is seen.

const Facts: GDScript = preload("res://scripts/ui/lobby/lobby_facts.gd")
const PART_PATH: String = "res://assets/generated/player_parts/plr_%s_default_%s_%03d.glb"
const BODY_PATH: String = "res://assets/generated/characters/%s_default.glb"

var _view: SubViewport = null
var _turn: Node3D = null
var _camera: Camera3D = null
var _rim: DirectionalLight3D = null
var _disc: MeshInstance3D = null
var _body: Node3D = null
var _skeleton: Skeleton3D = null
var _race_sex: int = -1
var _parts: Dictionary = {}
var _worn: Dictionary = {}

func _init() -> void:
	expand_mode = TextureRect.EXPAND_IGNORE_SIZE
	mouse_default_cursor_shape = Control.CURSOR_DRAG

func _ready() -> void:
	_view = SubViewport.new()
	_view.own_world_3d = true
	_view.transparent_bg = true
	_view.msaa_3d = Viewport.MSAA_4X # The only smoothing here, as graphics_settings.gd wants it.
	add_child(_view)
	texture = _view.get_texture()
	var env: Environment = Environment.new()
	env.background_mode = Environment.BG_CLEAR_COLOR
	env.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	env.ambient_light_color = Color(0.72, 0.78, 0.9)
	env.ambient_light_energy = 0.55
	env.tonemap_mode = Environment.TONE_MAPPER_FILMIC
	var holder: WorldEnvironment = WorldEnvironment.new()
	holder.environment = env
	_view.add_child(holder)
	var sun: DirectionalLight3D = _light(Vector3(-32.0, 28.0, 0.0), Color(1.0, 0.96, 0.9), 1.5)
	sun.shadow_enabled = true
	sun.directional_shadow_mode = DirectionalLight3D.SHADOW_ORTHOGONAL
	sun.directional_shadow_max_distance = 12.0
	sun.shadow_normal_bias = 2.5
	_rim = _light(Vector3(-18.0, 205.0, 0.0), Color.WHITE, 1.3)
	_camera = Camera3D.new()
	_camera.fov = 26.0
	_view.add_child(_camera)
	_turn = Node3D.new()
	_view.add_child(_turn)
	_disc = MeshInstance3D.new()
	var mesh: CylinderMesh = CylinderMesh.new()
	mesh.top_radius = 0.62
	mesh.bottom_radius = 0.66
	mesh.height = 0.05
	mesh.radial_segments = 72
	var stone: StandardMaterial3D = StandardMaterial3D.new()
	stone.albedo_color = Color(0.13, 0.15, 0.19)
	stone.roughness = 0.6
	mesh.material = stone
	_disc.mesh = mesh
	_disc.position.y = -0.026
	_view.add_child(_disc)
	resized.connect(_match_pixels)
	visibility_changed.connect(_match_pixels)
	get_viewport().size_changed.connect(_match_pixels)
	_match_pixels()

func _light(turned: Vector3, tone: Color, energy: float) -> DirectionalLight3D:
	var lamp: DirectionalLight3D = DirectionalLight3D.new()
	lamp.rotation_degrees = turned
	lamp.light_color = tone
	lamp.light_energy = energy
	_view.add_child(lamp)
	return lamp

## One pixel of the small world is one pixel of the screen, also at 4K.
func _match_pixels() -> void:
	var on: bool = is_visible_in_tree()
	_view.render_target_update_mode = SubViewport.UPDATE_ALWAYS if on else SubViewport.UPDATE_DISABLED
	if not on:
		return
	var scale_now: Vector2 = (get_viewport().get_screen_transform() * get_global_transform_with_canvas()).get_scale()
	_view.size = Vector2i((size * scale_now).round()).clamp(Vector2i(64, 64), Vector2i(3840, 2400))

func _gui_input(event: InputEvent) -> void:
	var move: InputEventMouseMotion = event as InputEventMouseMotion
	if move != null and move.button_mask & MOUSE_BUTTON_MASK_LEFT:
		_turn.rotation.y += move.relative.x * 0.012

func set_rim(tone: Color) -> void:
	_rim.light_color = tone

## Shows nothing for a negative `race_sex`.
func show_character(race_sex: int, base_shape: int) -> void:
	if race_sex != _race_sex:
		_race_sex = race_sex
		_parts.clear()
		_worn.clear()
		_skeleton = null
		if _body != null:
			_body.queue_free()
			_body = null
		if race_sex >= 0:
			_load_body()
	if _skeleton == null:
		return
	for def: Array in Facts.PARTS:
		var look: int = Facts.part_look(base_shape, int(def[2]))
		if _worn.get(def[0], -1) != look:
			_wear(str(def[0]), look)

func _load_body() -> void:
	var packed: PackedScene = load(BODY_PATH % Facts.BODIES[_race_sex]) as PackedScene
	if packed == null:
		return
	_body = packed.instantiate() as Node3D
	_turn.add_child(_body)
	_turn.rotation.y = PI # The bodies look away from the camera.
	var found: Array[Node] = _body.find_children("*", "Skeleton3D", true, false)
	if found.is_empty():
		return
	_skeleton = found[0] as Skeleton3D
	for node: Node in _body.find_children("*", "MeshInstance3D", true, false):
		(node as MeshInstance3D).visible = false # The chosen parts take its place.
	var head: int = _skeleton.find_bone("Bip01 Head")
	var tall: float = 1.8
	if head >= 0:
		tall = clampf((_skeleton.global_transform * _skeleton.get_bone_global_rest(head)).origin.y + 0.32, 1.2, 3.0)
	_camera.position = Vector3(0.0, tall * 0.56, tall * 2.75)
	_disc.scale = Vector3(tall * 0.62, 1.0, tall * 0.62)
	_camera.look_at(Vector3(0.0, tall * 0.48, 0.0))
	for node: Node in _body.find_children("*", "AnimationPlayer", true, false):
		var player: AnimationPlayer = node as AnimationPlayer
		if player.has_animation(&"Idle"):
			player.get_animation(&"Idle").loop_mode = Animation.LOOP_LINEAR
			player.play(&"Idle")

func _wear(part: String, look: int) -> void:
	if _parts.has(part):
		(_parts[part] as Node).queue_free()
		_parts.erase(part)
	_worn[part] = look
	var packed: PackedScene = load(PART_PATH % [Facts.BODIES[_race_sex], part, look]) as PackedScene
	if packed == null:
		return
	var donor: Node = packed.instantiate()
	for node: Node in donor.find_children("*", "MeshInstance3D", true, false):
		var from: MeshInstance3D = node as MeshInstance3D
		var worn: MeshInstance3D = MeshInstance3D.new()
		worn.mesh = from.mesh
		worn.skin = from.skin
		_skeleton.add_child(worn)
		worn.skeleton = worn.get_path_to(_skeleton)
		_parts[part] = worn
	donor.free()
