extends Node3D
## A player falls: a ring runs over the floor, and a pale light leaves the body and rises. 1.8 seconds.

const WorldFx: GDScript = preload("res://scripts/vfx/rf_world_fx.gd")
const DURATION: float = 1.8
const TINT: Vector3 = Vector3(0.30, 0.55, 1.0)

var brightness: float = 1.0      # set before the node enters the tree
var _parts: Array[MeshInstance3D] = []
var _age: float = 0.0

func _ready() -> void:
	_parts = [WorldFx.ground(1.9, true), WorldFx.air(true, 28)]
	for mi: MeshInstance3D in _parts:
		mi.set_instance_shader_parameter("tint", TINT)
		add_child(mi)
	_apply()

func _process(delta: float) -> void:
	_age += delta / DURATION
	if _age >= 1.0:
		queue_free()
		return
	_apply()

func _apply() -> void:
	for mi: MeshInstance3D in _parts:
		mi.set_instance_shader_parameter("state", Vector4(_age, brightness, 0.0, 0.0))
