class_name Teleporter
extends Node3D
## The pad between the areas. Shakes and glows for as long as loading takes.

signal arrived

var power := 0.0 # 0: off, 1: about to go.

var _pad: MeshInstance3D
var _beam: MeshInstance3D
var _beam_material: StandardMaterial3D
var _halo: Array[MeshInstance3D] = []
var _clock := 0.0


func _ready() -> void:
	_pad = Garden.add_mesh(self, "pad")
	_beam = Garden.add_mesh(self, "beam", Vector3(0, 0.17, 0))
	_beam_material = load("res://materials/beam.tres")
	for i in 3:
		var ring := Garden.add_mesh(self, "quad")
		ring.material_override = load("res://materials/glow.tres")
		_halo.append(ring)


## Moves everything that vibrates by the same amount.
func shake() -> Vector3:
	var strength := power * power * 0.045
	return Vector3(sin(_clock * 71.0), absf(sin(_clock * 53.0)) * 0.8, cos(_clock * 63.0)) * strength


func _process(delta: float) -> void:
	_clock += delta
	_pad.position = shake()
	_pad.rotation.y = _clock * 0.15
	# The beam always shows a little, to be found from far away.
	var width := lerpf(0.75, 1.0, power) + sin(_clock * 23.0) * 0.04 * power
	_beam.scale = Vector3(width, lerpf(1.0, 5.5, power * power), width)
	_beam.rotation.y = -_clock * (0.4 + power * 5.0)
	_beam_material.albedo_color = Color(0.35, 0.75, 1.0).lerp(Color(1, 1, 1), power) * (0.45 + 0.55 * power)
	for i in 3:
		var t := fposmod(_clock * (0.25 + power * 0.9) + i / 3.0, 1.0)
		var size := (0.5 + power * 1.8) * sin(t * PI)
		_halo[i].scale = Vector3.ONE * maxf(size, 0.01)
		_halo[i].position = Vector3(sin(_clock * 3.0 + i * 2.1) * 0.5, 0.2 + t * (0.8 + power * 2.6), cos(_clock * 3.0 + i * 2.1) * 0.5)
