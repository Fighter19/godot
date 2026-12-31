class_name GardenEffects
extends Node3D
## Small billboards: bubbles, sparkles, hearts, drops. One MultiMesh for each kind.

const LIMIT := 26

class Kind:
	var node := MultiMeshInstance3D.new()
	var positions := PackedVector3Array()
	var speeds := PackedVector3Array()
	var lives := PackedFloat32Array() # What is left, in seconds.
	var sizes := PackedFloat32Array()
	var gravity := Vector3.ZERO

var _kinds := {}


func _ready() -> void:
	_add_kind("bubble", Vector3(0, 0.15, 0))
	_add_kind("sparkle", Vector3(0, -0.4, 0))
	_add_kind("heart", Vector3(0, 0.3, 0))
	_add_kind("drop", Vector3(0, -6.0, 0), "bubble")


func _add_kind(name: String, gravity: Vector3, material := name) -> void:
	var kind := Kind.new()
	kind.gravity = gravity
	var multimesh := MultiMesh.new()
	multimesh.transform_format = MultiMesh.TRANSFORM_3D
	multimesh.mesh = load("res://models/quad.res")
	multimesh.instance_count = LIMIT
	multimesh.visible_instance_count = 0
	multimesh.custom_aabb = AABB(Vector3.ONE * -20, Vector3.ONE * 40)
	kind.node.multimesh = multimesh
	kind.node.material_override = load("res://materials/%s.tres" % material)
	kind.node.gi_mode = GeometryInstance3D.GI_MODE_DISABLED
	kind.node.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	add_child(kind.node)
	_kinds[name] = kind


func emit(name: String, at: Vector3, count := 1, spread := 0.2, speed := Vector3.UP * 0.5, life := 1.0, size := 0.12) -> void:
	var kind: Kind = _kinds[name]
	for i in count:
		if kind.lives.size() >= LIMIT:
			return
		var offset := Vector3(randf() - 0.5, randf() - 0.5, randf() - 0.5) * 2.0
		kind.positions.append(at + offset * spread)
		kind.speeds.append(speed + offset * speed.length() * 0.7)
		kind.lives.append(life * (0.7 + randf() * 0.6))
		kind.sizes.append(size * (0.6 + randf() * 0.8))


## Exactly along the speed, for jets of water.
func stream(name: String, at: Vector3, speed: Vector3, life: float, size: float) -> void:
	var kind: Kind = _kinds[name]
	if kind.lives.size() < LIMIT:
		kind.positions.append(at)
		kind.speeds.append(speed)
		kind.lives.append(life)
		kind.sizes.append(size)


func clear() -> void:
	for kind: Kind in _kinds.values():
		kind.lives.fill(0.0)


func _process(delta: float) -> void:
	for kind: Kind in _kinds.values():
		var count := kind.lives.size()
		if count == 0:
			continue
		var pull := kind.gravity * delta
		var i := 0
		while i < count:
			kind.lives[i] -= delta
			if kind.lives[i] <= 0.0:
				count -= 1
				kind.positions[i] = kind.positions[count]
				kind.speeds[i] = kind.speeds[count]
				kind.lives[i] = kind.lives[count]
				kind.sizes[i] = kind.sizes[count]
				kind.positions.resize(count)
				kind.speeds.resize(count)
				kind.lives.resize(count)
				kind.sizes.resize(count)
				continue
			kind.speeds[i] += pull
			kind.positions[i] += kind.speeds[i] * delta
			var size := kind.sizes[i] * minf(kind.lives[i] * 3.0, 1.0)
			kind.node.multimesh.set_instance_transform(i, Transform3D(Basis.from_scale(Vector3(size, size, size)), kind.positions[i]))
			i += 1
		kind.node.multimesh.visible_instance_count = count
