class_name GardenPlayer
extends Node3D

const SPEED := 3.1

var main: Garden
var area: GardenArea
var in_water := false
var riding := false
var held: Puddling

var _clock := 0.0
var _yaw := 0.0
var _slid := 0.0
var _pace := 0.0
var _body := Node3D.new()
var _arms: Array[MeshInstance3D] = []
var _legs: Array[MeshInstance3D] = []
var _shadow: MeshInstance3D


func _ready() -> void:
	add_child(_body)
	Garden.add_mesh(_body, "player_body")
	Garden.add_mesh(_body, "player_head", Vector3(0, 0.78, 0))
	for side: float in [-1.0, 1.0]:
		_arms.append(Garden.add_mesh(_body, "player_arm", Vector3(side * 0.18, 0.72, 0)))
		_legs.append(Garden.add_mesh(_body, "player_leg", Vector3(side * 0.085, 0.38, 0)))
	_shadow = Garden.add_mesh(self, "shadow", Vector3(0, 0.035, 0))
	_shadow.scale = Vector3(0.85, 1, 0.85)


func place(p_area: GardenArea, at: Vector3, yaw: float) -> void:
	area = p_area
	position = at
	position.y = area.height_at(at) + (0.17 if at.distance_to(area.pad) < 1.0 else 0.0)
	turn_to(yaw)


func turn_to(yaw: float) -> void:
	_yaw = yaw
	rotation.y = yaw


func forward() -> Vector3:
	return Vector3(sin(_yaw), 0, cos(_yaw))


## input: in the camera's plane, x to the right and y towards the viewer.
func move(input: Vector2, camera_yaw: float, delta: float) -> void:
	_clock += delta
	if riding:
		_ride(delta)
		return
	var way := Vector3(input.x, 0, input.y).rotated(Vector3.UP, camera_yaw)
	var speed := way.length()
	_pace = lerpf(_pace, speed, minf(delta * 10.0, 1.0))
	if speed > 0.05:
		_yaw = lerp_angle(_yaw, atan2(way.x, way.z), minf(delta * 11.0, 1.0))
		rotation.y = _yaw
		position = area.push_out(position + way * delta * SPEED * (0.55 if in_water else 1.0), 0.28, true)
	var ground := area.height_at(position)
	var pad_way := position - area.pad
	if pad_way.x * pad_way.x + pad_way.z * pad_way.z < 1.5:
		ground = area.pad.y + 0.17
	var pool := area.pool_at(position)
	var was_wet := in_water
	in_water = pool >= 0
	if in_water:
		ground = maxf(ground, area.water_level(pool) - 0.62) + sin(_clock * 2.5) * 0.025
	ground += area.step_at(position)
	if in_water != was_wet:
		Game.play("splash", 1.0, -5.0)
		main.effects.emit("drop", position + Vector3.UP * 0.4, 6, 0.3, Vector3.UP * 1.5, 0.6, 0.12)
	position.y = lerpf(position.y, ground, minf(delta * 14.0, 1.0))
	_shadow.visible = not in_water

	var swing := sin(_clock * 11.0) * _pace
	_body.position.y = absf(swing) * 0.035
	_body.rotation.x = _pace * 0.08
	for i in 2:
		var side := i * 2 - 1
		_legs[i].rotation.x = swing * 0.85 * side
		_arms[i].rotation = Vector3(-1.35, 0, -0.25 * side) if held else Vector3(-swing * 0.8 * side, 0, (0.18 + sin(_clock * 2.0) * 0.03 + (0.9 if in_water else 0.0)) * side)
	if held:
		held.position = position + forward() * 0.36 + Vector3.UP * (0.42 + _body.position.y)
		held.turn_to(_yaw + 0.5)


func start_ride() -> void:
	riding = true
	in_water = false
	_slid = -4.0
	_shadow.visible = false


func _ride(delta: float) -> void:
	var swing := sin(_clock * 9.0)
	if _slid < 0.0:
		_slid = minf(_slid + delta * 2.2, 0.0)
		position = area.ladder.lerp(area.ladder_top, 1.0 + _slid / 4.0)
		turn_to(PI)
		for i in 2:
			_arms[i].rotation = Vector3(-2.2 + swing * 0.5 * (i * 2 - 1), 0, 0) if not held or i else Vector3(-1.3, 0, 0.2)
			_legs[i].rotation.x = -0.4 - swing * 0.5 * (i * 2 - 1)
	else:
		_slid += delta * (2.2 + _slid * 0.3)
		var length := area.slide_length()
		if _slid >= length:
			riding = false
			_body.rotation.x = 0.0
			position = area.slide_point(length)
			in_water = true
			main.effects.emit("drop", position + Vector3.UP * 0.2, 16, 0.4, Vector3.UP * 2.6, 0.9, 0.16)
			Game.play("splash")
			main.finish_ride()
			return
		var at := area.slide_point(_slid)
		var ahead := area.slide_point(_slid + 0.4) - at
		if ahead.length_squared() > 0.001:
			turn_to(lerp_angle(_yaw, atan2(ahead.x, ahead.z), minf(delta * 14.0, 1.0)))
		position = at - Vector3.UP * 0.22
		_body.rotation.x = -0.35
		for i in 2:
			_legs[i].rotation.x = -1.35
			_arms[i].rotation = Vector3(-1.35, 0, -0.25 * (i * 2 - 1)) if held else Vector3(0, 0, 2.6 * (i * 2 - 1))
	if held:
		held.position = position + forward() * 0.38 + Vector3.UP * 0.5
		held.turn_to(_yaw)
