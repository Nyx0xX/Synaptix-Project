extends RefCounted
## Meshes and materials shared by the gate and death effects. One ground decal and one air mesh per effect.

const GROUND: Shader = preload("res://shaders/vfx/rf_world_ground.gdshader")
const AIR: Shader = preload("res://shaders/vfx/rf_world_air.gdshader")

static var _meshes: Dictionary = {}
static var _mats: Dictionary = {}

static func material(shader: Shader, death: bool) -> ShaderMaterial:
	var key: String = "%s%s" % [shader.resource_path, death]
	if not _mats.has(key):
		var m: ShaderMaterial = ShaderMaterial.new()
		m.shader = shader
		m.set_shader_parameter("death", death)
		_mats[key] = m
	return _mats[key]

static func ground(radius: float, death: bool) -> MeshInstance3D:
	var key: String = "g%.2f" % radius
	if not _meshes.has(key):
		var box: BoxMesh = BoxMesh.new()
		box.size = Vector3(radius * 2.0, radius * 1.4, radius * 2.0)
		_meshes[key] = box
	var mi: MeshInstance3D = _instance(_meshes[key], material(GROUND, death), 90.0)
	mi.set_instance_shader_parameter("radius", radius)
	return mi

## Parts of the air mesh. Counts: threads, veils, motes, wisps.
static func air(death: bool, motes: int) -> MeshInstance3D:
	var key: String = "a%s%d" % [death, motes]
	if not _meshes.has(key):
		var v: PackedVector3Array = PackedVector3Array()
		var uv: PackedVector2Array = PackedVector2Array()
		var uv2: PackedVector2Array = PackedVector2Array()
		var col: PackedColorArray = PackedColorArray()
		var idx: PackedInt32Array = PackedInt32Array()
		var rng: RandomNumberGenerator = RandomNumberGenerator.new()
		rng.seed = 415
		var quads: Array = []      # [part, four points, four uvs, seeds]
		var flat_uv: Array = [Vector2(0, 0), Vector2(1, 0), Vector2(1, 1), Vector2(0, 1)]
		if not death:
			quads.append([0.0, [Vector3(-0.5, 0, 0), Vector3(0.5, 0, 0), Vector3(0.5, 7.0, 0), Vector3(-0.5, 7.0, 0)], flat_uv, Color.WHITE])
			for i: int in range(32):
				var p: Array = []
				var t: Array = []
				for q: Vector2 in flat_uv:
					var a: float = TAU * (float(i) + q.x) / 32.0
					p.append(Vector3(cos(a) * 1.3, q.y * 3.0, sin(a) * 1.3))
					t.append(Vector2((float(i) + q.x) / 32.0, q.y))
				quads.append([1.0, p, t, Color.WHITE])
		else:
			for i: int in range(3):
				for k: int in range(8):
					var y0: float = float(k) / 8.0
					var y1: float = float(k + 1) / 8.0
					quads.append([3.0, [Vector3(-0.5, 0, 0), Vector3(0.5, 0, 0), Vector3(0.5, 0, 0), Vector3(-0.5, 0, 0)],
						[Vector2(0, y0), Vector2(1, y0), Vector2(1, y1), Vector2(0, y1)], Color(float(i) / 2.0, 0, 0, 0)])
		for i: int in range(motes):
			quads.append([2.0, [Vector3(-0.5, -0.5, 0), Vector3(0.5, -0.5, 0), Vector3(0.5, 0.5, 0), Vector3(-0.5, 0.5, 0)], flat_uv,
				Color(rng.randf(), rng.randf(), rng.randf(), rng.randf())])
		for quad: Array in quads:
			var at: int = v.size()
			for k: int in range(4):
				v.append((quad[1] as Array)[k])
				uv.append((quad[2] as Array)[k])
				uv2.append(Vector2(float(quad[0]), 0.0))
				col.append(quad[3])
			for k: int in [0, 1, 2, 0, 2, 3]:
				idx.append(at + k)
		var arrays: Array = []
		arrays.resize(Mesh.ARRAY_MAX)
		arrays[Mesh.ARRAY_VERTEX] = v
		arrays[Mesh.ARRAY_TEX_UV] = uv
		arrays[Mesh.ARRAY_TEX_UV2] = uv2
		arrays[Mesh.ARRAY_COLOR] = col
		arrays[Mesh.ARRAY_INDEX] = idx
		var mesh: ArrayMesh = ArrayMesh.new()
		mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays)
		# The shader moves the vertices: the box must hold the whole effect.
		mesh.custom_aabb = AABB(Vector3(-3, -0.5, -3), Vector3(6, 8.0, 6))
		_meshes[key] = mesh
	return _instance(_meshes[key], material(AIR, death), 220.0)

static func _instance(mesh: Mesh, mat: ShaderMaterial, far: float) -> MeshInstance3D:
	var mi: MeshInstance3D = MeshInstance3D.new()
	mi.mesh = mesh
	mi.material_override = mat
	mi.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	mi.gi_mode = GeometryInstance3D.GI_MODE_DISABLED
	mi.visibility_range_end = far
	return mi
