extends Node2D
## Draws the specks once. `ui_motes.gdshader` moves them.

const MotesShader: Shader = preload("res://shaders/ui_motes.gdshader")

var count: int = 0

func _ready() -> void:
	var mat: ShaderMaterial = ShaderMaterial.new()
	mat.shader = MotesShader
	material = mat
	get_viewport().size_changed.connect(_fit)
	_fit()

func setup(amount: int, embers: bool) -> void:
	(material as ShaderMaterial).set_shader_parameter("rise", 1.0 if embers else 0.0)
	(material as ShaderMaterial).set_shader_parameter("speck", Color("#f5a15c") if embers else Color("#eef5fd"))
	visible = amount > 0
	if amount != count:
		count = amount
		queue_redraw()

func _fit() -> void:
	var area: Vector2 = get_viewport_rect().size
	(material as ShaderMaterial).set_shader_parameter("area", area)
	RenderingServer.canvas_item_set_custom_rect(get_canvas_item(), true, Rect2(Vector2.ZERO, area))

func _draw() -> void:
	if count == 0:
		return
	var rng: RandomNumberGenerator = RandomNumberGenerator.new()
	rng.seed = 415
	var idx: PackedInt32Array = []
	var pts: PackedVector2Array = []
	var cols: PackedColorArray = []
	var uvs: PackedVector2Array = []
	for i: int in range(count):
		var seed_col: Color = Color(rng.randf(), rng.randf(), rng.randf(), rng.randf())
		pts.append_array([Vector2(-1.0, -1.0), Vector2(1.0, -1.0), Vector2(1.0, 1.0), Vector2(-1.0, 1.0)])
		uvs.append_array([Vector2.ZERO, Vector2(1.0, 0.0), Vector2.ONE, Vector2(0.0, 1.0)])
		cols.append_array([seed_col, seed_col, seed_col, seed_col])
		idx.append_array([i * 4, i * 4 + 1, i * 4 + 2, i * 4, i * 4 + 2, i * 4 + 3])
	RenderingServer.canvas_item_add_triangle_array(get_canvas_item(), idx, pts, cols, uvs)
