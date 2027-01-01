class_name Puddling
extends Node3D
## A baby made of a drop of water. Decides what to do by itself, and learns to swim.

enum State { IDLE, WALK, SIT, SLEEP, EAT, HELD, JUMP, SWIM, SLIDE, CUDDLE, EGG, DO, LISTEN }
enum Face { NORMAL, BLINK, HAPPY, SAD, ASLEEP, WOW, CHEW, EFFORT }

const SWIM_NAMES := ["Can't swim", "Splasher", "Paddler", "Swimmer", "Glider", "Champion"]
const HATCH_SECONDS := 40.0

var data: Dictionary
var state := State.IDLE
var main: Garden
var area: GardenArea
var pool := -1

var _timer := 1.0
var _clock := randf() * 10.0
var _tick := 0.0
var _target := Vector3.ZERO
var _then := Callable()
var _jump_from := Vector3.ZERO
var _jump_to := Vector3.ZERO
var _jump_time := 0.0
var _slid := 0.0
var _food: Node3D
var _yaw := 0.0
var _face := -1

var _figure := Node3D.new()
var _body := MeshInstance3D.new()
var _head := Node3D.new()
var _leaf: MeshInstance3D
var _arms: Array[MeshInstance3D] = []
var _feet: Array[MeshInstance3D] = []
var _shadow: MeshInstance3D
var _egg: MeshInstance3D
var _wear := {}
var _mood_icon: MeshInstance3D
var _mood_material: StandardMaterial3D
var _doing := ""
var _tile := -1
var _friend: Puddling
var _wet := 0.0 # Seconds until the water gun counts again.
var _answer := "" # To being sprayed.
var _skin: StandardMaterial3D
var _face_material: StandardMaterial3D


func setup(p_main: Garden, p_area: GardenArea, p_data: Dictionary, at: Vector3) -> void:
	main = p_main
	area = p_area
	data = p_data
	_skin = load("res://materials/skin.tres").duplicate()
	_skin.albedo_color = Color(data.color)
	_face_material = load("res://materials/faces.tres").duplicate()
	add_child(_figure)
	_body.mesh = load("res://models/pet_body.res")
	_body.material_override = _skin
	_figure.add_child(_body)
	_head.position = Vector3(0, 0.24, 0)
	_figure.add_child(_head)
	Garden.add_mesh(_head, "pet_head").material_override = _skin
	Garden.add_mesh(_head, "pet_face").material_override = _face_material
	_leaf = Garden.add_mesh(_head, "pet_leaf", Vector3(0, 0.4, -0.05))
	for side: float in [-1.0, 1.0]:
		var arm := Garden.add_mesh(_figure, "pet_arm", Vector3(side * 0.12, 0.235, 0))
		arm.material_override = _skin
		_arms.append(arm)
		var foot := Garden.add_mesh(_figure, "pet_foot", Vector3(side * 0.075, 0.05, 0.02))
		foot.material_override = _skin
		_feet.append(foot)
	_shadow = Garden.add_mesh(self, "shadow", Vector3(0, 0.03, 0))
	_shadow.scale = Vector3(0.62, 1, 0.62)
	_mood_icon = Garden.add_mesh(self, "quad", Vector3(0, 1.2, 0))
	_mood_material = load("res://materials/moods.tres").duplicate()
	_mood_material.uv1_scale = Vector3(0.25, 0.5, 1)
	_mood_icon.material_override = _mood_material
	_mood_icon.scale = Vector3.ONE * 0.34
	_mood_icon.visible = false
	dress()
	_set_face(Face.NORMAL)
	position = at
	position.y = area.height_at(at)
	turn_to(randf() * TAU)
	if data.egg > 0.0:
		state = State.EGG
		_figure.visible = false
		_egg = Garden.add_mesh(self, "egg")
		_egg.material_override = null


func dress() -> void:
	for slot: String in ["ring", "hat"]:
		if _wear.has(slot):
			_wear[slot].queue_free()
			_wear.erase(slot)
		if data[slot]:
			if slot == "ring":
				_wear[slot] = Garden.add_mesh(_figure, data[slot], Vector3(0, 0.16, 0))
			else:
				_wear[slot] = Garden.add_mesh(_head, data[slot], Vector3(0, 0.34, 0.0))
	_leaf.visible = data.hat == ""


func is_free() -> bool:
	return state not in [State.HELD, State.JUMP, State.SLIDE, State.EGG]


func turn_to(yaw: float) -> void:
	_yaw = yaw
	rotation.y = yaw


func _look(direction: Vector3, delta: float) -> void:
	if direction.x * direction.x + direction.z * direction.z > 0.0001:
		_yaw = lerp_angle(_yaw, atan2(direction.x, direction.z), minf(delta * 7.0, 1.0))
		rotation.y = _yaw


func _set_face(face: int) -> void:
	if face != _face:
		_face = face
		_face_material.uv1_offset = Vector3((face % 4) * 0.25, (face / 4) * 0.5, 0)


func _rest_face() -> int:
	if fmod(_clock, 3.7) < 0.14:
		return Face.BLINK
	return Face.SAD if data.food < 20.0 or data.mood < 25.0 else (Face.HAPPY if data.mood > 85.0 else Face.NORMAL)


func _process(delta: float) -> void:
	_clock += delta
	_timer -= delta
	_tick += delta
	if _tick >= 0.5:
		_live(_tick)
		_tick = 0.0
	match state:
		State.IDLE:
			_pose_stand()
			if _timer <= 0.0:
				decide()
		State.WALK:
			_walk(delta)
		State.SIT:
			_pose_sit()
			_set_face(_rest_face())
			if _timer <= 0.0:
				rest(0.5)
		State.SLEEP:
			_pose_sit()
			_head.rotation.x = 0.35 + sin(_clock * 1.6) * 0.06
			_set_face(Face.ASLEEP)
			if _timer <= 0.0:
				rest(1.0)
		State.EAT:
			_pose_sit()
			_head.rotation.x = 0.2 + sin(_clock * 13.0) * 0.12
			_set_face(Face.CHEW)
			if _timer <= 0.0:
				_finish_meal()
		State.HELD:
			_figure.rotation = Vector3(-0.15, 0, sin(_clock * 3.0) * 0.05)
			for i in 2:
				_arms[i].rotation = Vector3(0, 0, (0.9 + sin(_clock * 6.0) * 0.2) * (i * 2 - 1))
				_feet[i].rotation.x = sin(_clock * 5.0 + i * PI) * 0.4
			_set_face(Face.BLINK if fmod(_clock, 3.7) < 0.14 else Face.HAPPY)
		State.JUMP:
			_jump(delta)
		State.SWIM:
			_swim(delta)
		State.SLIDE:
			_slide(delta)
		State.CUDDLE:
			_pose_stand()
			_figure.rotation.z = sin(_clock * 9.0) * 0.14
			_set_face(Face.HAPPY)
			if _timer <= 0.0:
				rest(1.5)
		State.DO:
			_do(delta)
		State.LISTEN:
			_pose_stand()
			_look(main.player.position - position, delta)
			_set_face(_rest_face())
		State.EGG:
			var wobble := data.egg / HATCH_SECONDS as float
			_egg.rotation.z = sin(_clock * (3.0 + wobble * 14.0)) * wobble * wobble * 0.3


## Needs change slowly, no need to look at them in every frame.
func _live(seconds: float) -> void:
	if state == State.EGG:
		var close := main.player.position.distance_squared_to(position) < 9.0
		warm(seconds * (1.5 if close else 0.5))
		return
	# Needs, moods and age are part of the village's life. Here is what shows.
	_wet = maxf(_wet - seconds, 0.0)
	_show_mood()
	_figure.scale = Vector3.ONE * data.size
	# Dirt shows.
	_skin.albedo_color = Color(data.color).lerp(Color(0.5, 0.42, 0.33), clampf((45.0 - data.clean) / 70.0, 0.0, 0.6))


func warm(seconds: float) -> void:
	data.egg += seconds
	if data.egg < HATCH_SECONDS:
		return
	data.egg = 0.0
	_egg.queue_free()
	_figure.visible = true
	main.effects.emit("sparkle", position + Vector3.UP * 0.3, 14, 0.3, Vector3.UP * 0.8, 1.2, 0.3)
	Game.play("levelup")
	main.hud.toast("%s hatched!" % data.name)
	rest(2.0)


func rest(seconds: float) -> void:
	state = State.IDLE
	_timer = seconds * randf_range(0.7, 1.4)
	_figure.rotation = Vector3.ZERO
	_figure.position = Vector3.ZERO
	_head.rotation = Vector3.ZERO
	_shadow.visible = true


## The weather above their heads, for whoever comes close. Strong feelings show from further away.
func _show_mood() -> void:
	var near := main.player.position.distance_squared_to(position)
	var icon := -1
	if state == State.SLEEP or (state == State.DO and _doing in ["sleep", "alone"]):
		icon = 6
	elif state == State.DO and _doing == "hobby" and data.hobby == "music":
		icon = 7
	elif data.crush and near < 16.0 and fmod(_clock, 6.0) < 2.0:
		icon = 5
	elif near < 12.0 or data.mood < 25.0 or data.stress > 80.0:
		var inside: float = data.mood - data.stress * 0.25
		icon = 0 if inside > 72.0 else (1 if inside > 52.0 else (2 if inside > 36.0 else (3 if inside > 20.0 else 4)))
	_mood_icon.visible = icon >= 0 and near < 150.0 and state != State.HELD
	if icon >= 0:
		_mood_material.uv1_offset = Vector3(icon % 4 * 0.25, icon / 4 * 0.5, 0)
		_mood_icon.position.y = 0.72 * data.size + 0.35


## Life on the island: the village knows what somebody wants, this is how it looks.
func _live_village() -> void:
	var life := Game.life
	_doing = life.choose(data)
	_tile = life.spot(data, _doing)
	_friend = null
	var isle: IsleArea = area
	match _doing:
		"chat", "watch":
			_friend = main.company_for(self)
			if not _friend:
				go(area.free_point(), rest.bind(1.0))
				return
			_friend.wait_for(self)
			go(_friend.position + (position - _friend.position).normalized() * 0.55, _begin)
		"bathe":
			if area.pools.is_empty():
				go(isle.beside(_tile, position) if _tile >= 0 else area.free_point(), _begin)
			else:
				go(area.pool_center(0), _dive)
		"wander", "play":
			if _doing == "play" and main.ball:
				go(main.ball.position, _kick)
			else:
				go(area.free_point(), _begin)
		"tantrum":
			_begin()
		_:
			go(isle.beside(_tile, position) if _tile >= 0 else area.free_point(), _begin)


func uses_pool_at(at: Vector3) -> bool:
	var spot := _jump_to if state == State.JUMP else position
	return pool >= 0 and Vector2(spot.x - at.x, spot.z - at.z).length() < 1.0


## After pools were added or taken away: the numbers of the others may have changed.
func find_pool() -> void:
	if pool >= 0:
		pool = area.pool_at(_jump_to if state == State.JUMP else position)


## What they were on their way to, or busy with, is gone.
func forget_tile(tile: int) -> void:
	if _tile == tile and state in [State.WALK, State.DO]:
		rest(0.5)
		_tile = -1


func wait_for(_other: Puddling) -> void:
	if state in [State.IDLE, State.SIT, State.WALK]:
		rest(5.0)


func _begin() -> void:
	rest(0.0)
	state = State.DO
	_timer = Game.life.seconds_for(data, _doing)
	if _tile >= 0:
		_look(Game.life.place_of(_tile) - position, 1.0)
	elif _friend and is_instance_valid(_friend):
		_look(_friend.position - position, 1.0)
		if _doing == "chat" and main.player.position.distance_squared_to(position) < 30.0:
			main.hud.whisper(data, GardenTalk.gossip(Game.life, data))
		if _friend.state == State.IDLE:
			_friend._look(position - _friend.position, 1.0)
			_friend._timer = _timer + 0.5
	if _doing == "tantrum":
		Game.play("sad", 0.8, -4.0)


func _do(delta: float) -> void:
	var beat := sin(_clock * 9.0)
	match _doing:
		"work", "explore", "bathe":
			_figure.rotation = Vector3(0.18 + beat * 0.1, 0, 0)
			_arms[0].rotation = Vector3(-1.4 + beat * 0.8, 0, -0.2)
			_arms[1].rotation = Vector3(-1.4 - beat * 0.8, 0, 0.2)
			_set_face(Face.EFFORT if data.mood > 30.0 else Face.SAD)
			if fmod(_clock, 0.9) < delta:
				var front := position + Vector3(sin(_yaw), 0, cos(_yaw)) * 0.4
				main.effects.emit("drop" if _doing != "work" else "sparkle", front + Vector3.UP * 0.2, 2, 0.2, Vector3.UP * 1.1, 0.6, 0.12)
		"hobby":
			match data.hobby:
				"stargazing":
					_pose_stand()
					_head.rotation = Vector3(-0.6, sin(_clock * 0.5) * 0.3, 0)
				"music":
					_figure.rotation.z = sin(_clock * 3.0) * 0.12
					_arms[0].rotation = Vector3(-1.5 + sin(_clock * 13.0) * 0.25, 0, -0.1)
					_arms[1].rotation = Vector3(-1.5 + sin(_clock * 11.0) * 0.25, 0, 0.1)
					if fmod(_clock, 0.55) < delta and main.player.position.distance_squared_to(position) < 90.0:
						Game.play("coin", [0.5, 0.56, 0.63, 0.75, 0.84, 1.0].pick_random(), -15.0)
				_:
					_figure.rotation.x = 0.12
					_arms[0].rotation = Vector3(-1.5 + beat * 0.5, 0, -0.1)
					_arms[1].rotation = Vector3(-1.3, 0, 0.1)
			_set_face(Face.HAPPY if fmod(_clock, 4.0) < 2.5 else Face.NORMAL)
		"sleep", "alone":
			_pose_sit()
			_head.rotation.x = 0.35 + sin(_clock * 1.6) * 0.06
			_set_face(Face.ASLEEP if _doing == "sleep" else Face.SAD)
		"grave":
			_pose_stand()
			_head.rotation = Vector3(0.45, 0, 0)
			_set_face(Face.SAD)
		"tantrum":
			_figure.position.y = absf(sin(_clock * 12.0)) * 0.12
			_figure.rotation.z = sin(_clock * 17.0) * 0.2
			for i in 2:
				_arms[i].rotation = Vector3(0, 0, (2.0 + sin(_clock * 15.0 + i) * 0.7) * (i * 2 - 1))
			_set_face(Face.WOW)
			if fmod(_clock, 0.4) < delta:
				main.effects.emit("drop", position + Vector3.UP * 0.6, 2, 0.2, Vector3.UP * 2.0, 0.6, 0.12)
		"splash":
			_look(main.player.position - position, delta * 2.0)
			for i in 2:
				_arms[i].rotation = Vector3(-1.6 + sin(_clock * 16.0) * 1.1, 0, 0.3 * (i * 2 - 1))
			_set_face(Face.HAPPY if _answer == "giggle" else (Face.WOW if _answer == "startled" else Face.EFFORT))
			if _timer < 1.6 and fmod(_clock, 0.12) < delta:
				var way := main.player.position + Vector3.UP * 0.5 - position
				main.effects.emit("drop", position + Vector3.UP * 0.5, 2, 0.08, way * 1.5 + Vector3.UP * 2.0, 0.7, 0.18 if _answer == "giggle" else 0.28)
		"flee":
			_set_face(Face.WOW)
		_:
			_pose_stand()
			_arms[1].rotation.z = 0.8 + sin(_clock * 7.0) * 0.5
			_set_face(Face.HAPPY if data.mood > 45.0 else _rest_face())
	if _timer <= 0.0:
		_finish_doing()


func _finish_doing() -> void:
	var life := Game.life
	if _doing == "splash":
		main.splashed_back(self, _answer)
	elif _doing == "chat" and _friend and is_instance_valid(_friend):
		var luck := life.chat(data, _friend.data)
		if luck > 2.0:
			main.effects.emit("heart", (position + _friend.position) * 0.5 + Vector3.UP * 0.7, 2, 0.1, Vector3.UP * 0.5, 1.1, 0.18)
	elif _doing == "wander":
		pass
	else:
		life.finish(data, _doing)
		if _doing == "eat":
			Game.play("munch", 1.0, -10.0)
	rest(1.2)


func listen(on: bool) -> void:
	if on:
		rest(0.0)
		state = State.LISTEN
	else:
		rest(1.5)


## Hit by the water gun.
func spray() -> void:
	if _wet > 0.0 or not is_free():
		return
	_wet = 4.5
	_answer = Game.life.sprayed(data)
	main.effects.emit("drop", position + Vector3.UP * 0.5, 10, 0.25, Vector3.UP * 1.8, 0.7, 0.14)
	main.hud.whisper(data, GardenTalk.reaction(_answer))
	Game.play("chirp" if _answer == "giggle" else "sad", 1.3 if _answer == "giggle" else 0.9)
	if state == State.SWIM:
		return
	if _answer == "startled":
		var away := (position - main.player.position).normalized() * 4.0
		_doing = "flee"
		go(area.push_out(position + away, 0.3), rest.bind(3.0))
		return
	rest(0.0)
	_doing = "splash"
	_tile = -1
	state = State.DO
	_timer = 2.2


func stand_at(at: Vector3, towards: Vector3) -> void:
	rest(0.0)
	state = State.LISTEN
	pool = -1
	position = at
	position.y = area.height_at(at)
	turn_to(atan2(towards.x - at.x, towards.z - at.z))
	_set_face(Face.SAD)


## What to do next.
func decide() -> void:
	if data.food < 92.0:
		var food := main.nearest_food(position)
		if food:
			_food = food
			go(food.position, _eat)
			return
	if area is IsleArea:
		_live_village()
		return
	if Game.life.is_anxious(data) or data.mood < 20.0:
		state = State.SIT
		_timer = randf_range(3.0, 6.0)
		if randf() < 0.3:
			Game.play("sad", 1.0, -8.0)
		return
	var level := Game.swim_level(data)
	var dice := randf()
	if main.ball and dice < 0.35:
		go(main.ball.position, _kick)
	elif not area.slide.is_empty() and level >= 2 and dice < 0.55:
		go(area.ladder, _climb)
	elif not area.pools.is_empty() and (data.clean < 35.0 or randf() < 0.12 + level * 0.09):
		var wanted := randi() % (area.pools.size() / 6) * 6
		go(area.pool_center(wanted), _dive)
	elif data.bond > 25.0 and randf() < 0.35:
		go(main.player.position + Vector3(randf() - 0.5, 0, randf() - 0.5) * 2.0, _greet)
	elif randf() < (0.3 if area.steam else 0.12):
		state = State.SLEEP
		_timer = randf_range(6.0, 14.0)
	elif randf() < 0.25:
		state = State.SIT
		_timer = randf_range(2.0, 5.0)
	else:
		go(area.free_point(), rest.bind(1.5))


func go(to: Vector3, then: Callable) -> void:
	_target = to
	_then = then
	state = State.WALK
	_timer = 14.0


func _walk(delta: float) -> void:
	var way := _target - position
	way.y = 0.0
	var diving := _then == Callable(_dive)
	var distance := way.length()
	if diving:
		pool = area.pool_at(position + way / maxf(distance, 0.01) * 0.5)
	if distance < (0.55 if _then == Callable(_eat) or _then == Callable(_kick) else 0.25) or (diving and pool >= 0):
		_then.call()
		return
	if _timer <= 0.0 or (_then == Callable(_eat) and not is_instance_valid(_food)):
		rest(1.0)
		return
	way /= distance
	var hurry := _then == Callable(_eat) or _then == Callable(_kick)
	var next := area.push_out(position + way * delta * (1.25 if hurry else 0.75), 0.22)
	if not diving:
		var dry := area.keep_dry(next)
		if dry != next:
			# Go around the water.
			var side := signf(way.cross(area.pool_center(maxi(area.pool_at(next), 0)) - position).y)
			next = area.keep_dry(dry + Vector3(way.z, 0, -way.x) * -side * delta * 0.8)
	next.y = area.height_at(next)
	_look(next - position, delta)
	position = next
	var speed := 15.0 if hurry else 10.0
	var swing := sin(_clock * speed)
	_figure.position.y = absf(swing) * 0.03
	_figure.rotation = Vector3(0.05, 0, swing * 0.09)
	_feet[0].rotation.x = swing * 0.8
	_feet[1].rotation.x = -swing * 0.8
	_arms[0].rotation = Vector3(-swing * 0.7, 0, -0.35)
	_arms[1].rotation = Vector3(swing * 0.7, 0, 0.35)
	_set_face(Face.WOW if hurry else _rest_face())


func _pose_stand() -> void:
	var breath := sin(_clock * 2.4)
	_figure.position.y = 0.0
	_head.rotation = Vector3(breath * 0.04, sin(_clock * 0.7) * 0.35, 0)
	_leaf.rotation.z = breath * 0.15
	for i in 2:
		_feet[i].rotation.x = 0.0
		_arms[i].rotation = Vector3(0, 0, (0.3 + breath * 0.06) * (i * 2 - 1))
	if state == State.IDLE:
		_set_face(_rest_face())


func _pose_sit() -> void:
	_figure.position.y = -0.05
	_figure.rotation = Vector3.ZERO
	for i in 2:
		_feet[i].rotation.x = -1.1
		_arms[i].rotation = Vector3(-0.5, 0, 0.25 * (i * 2 - 1))


func _eat() -> void:
	if not is_instance_valid(_food) or not main.foods.has(_food):
		rest(0.5)
		return
	main.foods.erase(_food)
	_look(_food.position - position, 1.0)
	_food.position = position + Vector3(sin(_yaw), 0, cos(_yaw)) * 0.3 + Vector3.UP * 0.08
	state = State.EAT
	_timer = 2.4
	Game.play("munch")


func _finish_meal() -> void:
	if is_instance_valid(_food):
		feed(_food.get_meta("item"))
		_food.queue_free()
	_food = null
	rest(1.0)


func feed(item: String) -> void:
	Game.life.fed(data, item)
	data.mood = minf(data.mood + (25.0 if item == "cake" else 8.0), 100.0)
	data.bond = minf(data.bond + 3.0, 100.0)
	data.warm += 0.5
	if item == "melon":
		learn(4.0)
	main.effects.emit("heart", position + Vector3.UP * 0.8, 3, 0.15, Vector3.UP * 0.5, 1.2, 0.2)
	Game.play("chirp", randf_range(0.95, 1.15))


func _kick() -> void:
	if main.ball:
		main.kick_ball((main.ball.position - position).normalized() * randf_range(2.0, 3.5))
		data.mood = minf(data.mood + 3.0, 100.0)
		Game.play("chirp", 1.2, -4.0)
	state = State.CUDDLE
	_timer = 0.8


func _greet() -> void:
	_look(main.player.position - position, 1.0)
	state = State.CUDDLE
	_timer = 1.5
	Game.play("chirp", 1.1, -6.0)


func cuddle() -> void:
	if state == State.EGG:
		warm(2.0)
		main.effects.emit("heart", position + Vector3.UP * 0.5, 1, 0.1, Vector3.UP * 0.5, 1.0, 0.2)
		return
	data.mood = minf(data.mood + 4.0, 100.0)
	data.bond = minf(data.bond + 1.0, 100.0)
	data.stress = maxf(data.stress - 3.0, 0.0)
	data.warm += 0.2
	main.effects.emit("heart", global_position + Vector3.UP * 0.75, 2, 0.12, Vector3.UP * 0.5, 1.1, 0.2)
	Game.play("chirp", randf_range(1.0, 1.25))
	if state not in [State.HELD, State.SWIM]:
		_look(main.player.position - position, 1.0)
		rest(0.0)
		state = State.CUDDLE
		_timer = 1.3


func wash() -> void:
	data.clean = 100.0
	data.mood = minf(data.mood + 8.0, 100.0)
	main.effects.emit("bubble", position + Vector3.UP * 0.35, 16, 0.3, Vector3.UP * 0.3, 1.6, 0.2)
	Game.play("splash", 1.4)


func hold() -> void:
	rest(0.0)
	state = State.HELD
	pool = -1
	_shadow.visible = false
	Game.play("chirp", 1.15)


func _dive() -> void:
	if pool < 0:
		rest(0.5)
		return
	if area is IsleArea:
		Game.life.finish(data, "bathe")
	jump_to(position.lerp(area.pool_center(pool), 0.35))


## Also when it is put down or thrown.
func jump_to(to: Vector3) -> void:
	rest(0.0)
	state = State.JUMP
	_jump_from = position
	_jump_to = to
	pool = area.pool_at(to)
	_jump_to.y = area.water_level(pool) if pool >= 0 else area.height_at(to)
	_jump_time = 0.0
	_shadow.visible = false
	_look(to - position, 1.0)


func _jump(delta: float) -> void:
	_jump_time = minf(_jump_time + delta * 2.0, 1.0)
	position = _jump_from.lerp(_jump_to, _jump_time) + Vector3.UP * sin(_jump_time * PI) * 0.6
	for i in 2:
		_arms[i].rotation = Vector3(0, 0, 2.2 * (i * 2 - 1))
	_set_face(Face.WOW)
	if _jump_time >= 1.0:
		if pool >= 0:
			enter_water()
		else:
			rest(1.0)


func enter_water() -> void:
	state = State.SWIM
	_shadow.visible = false
	_timer = (14.0 + Game.swim_level(data) * 6.0) * (0.6 if area is IsleArea else 1.0)
	_target = area.pool_point(pool, 0.6)
	Game.play("splash", randf_range(1.1, 1.3), -2.0)
	main.effects.emit("drop", position + Vector3.UP * 0.1, 8, 0.2, Vector3.UP * 1.8, 0.7, 0.12)


## Points for the swimming skill. 20 make a level.
func learn(points: float) -> void:
	var before := Game.swim_level(data)
	data.swim = minf(data.swim + points, 100.0)
	var level := Game.swim_level(data)
	if level > before:
		Game.play("levelup")
		Game.add_coins(level * 10)
		main.effects.emit("sparkle", global_position + Vector3.UP * 0.4, 12, 0.4, Vector3.UP * 0.8, 1.3, 0.3)
		main.hud.toast("%s is a %s now!  +%d coins" % [data.name, SWIM_NAMES[level], level * 10])
		Game.save_game()


func _swim(delta: float) -> void:
	var level := Game.swim_level(data)
	var helped: bool = main.player.position.distance_squared_to(position) < 3.3 and main.player.in_water
	learn(delta * 0.4 * (1.6 if data.ring else 1.0) * (1.6 if helped else 1.0))
	data.clean = minf(data.clean + delta * 7.0, 100.0)
	if data.fear == "water":
		data.stress = minf(data.stress + delta * (0.6 if helped else 1.6), 100.0)
	if level == 0 and not helped and not data.ring:
		data.mood = maxf(data.mood - delta * 0.8, 0.0)
	else:
		data.mood = minf(data.mood + delta * 0.8, 100.0)

	var way := _target - position
	way.y = 0.0
	if way.length_squared() < 0.09:
		_target = area.pool_point(pool, 0.4 + 0.08 * level)
	var next := position + way.normalized() * delta * (0.14 + level * 0.24)
	# Beginners hang low in the water, a ring keeps anyone up.
	var low := 0.34 if data.ring else lerpf(0.4, 0.24, level / 5.0)
	next.y = area.water_level(pool) - low * data.size + sin(_clock * (5.0 if level == 0 else 2.2)) * (0.05 if level == 0 else 0.025)
	_look(way, delta * 0.5)
	position = next

	var stroke := _clock * (14.0 if level == 0 else 5.0 + level)
	if level == 0:
		# Flails.
		_figure.rotation = Vector3(-0.1, 0, sin(_clock * 6.0) * 0.2)
		_head.rotation = Vector3(-0.35, 0, 0)
		for i in 2:
			_arms[i].rotation = Vector3(0, 0, (1.9 + sin(stroke + i * PI) * 0.8) * (i * 2 - 1))
			_feet[i].rotation.x = sin(stroke + i * PI)
	else:
		# Lies down more and more.
		var lean := minf(0.35 + level * 0.25, 1.25) if not data.ring else 0.3
		_figure.rotation = Vector3(lean, 0, sin(stroke * 0.5) * 0.1)
		_head.rotation = Vector3(-lean * 0.85, 0, 0)
		for i in 2:
			var a := stroke + i * PI
			_arms[i].rotation = Vector3(-1.6 + sin(a) * 0.9, 0, 0.35 * (i * 2 - 1)) if level < 3 else Vector3(-a, 0, 0.2 * (i * 2 - 1))
			_feet[i].rotation.x = sin(a * 2.0) * 0.7
	_set_face(Face.EFFORT if level == 0 or (level < 3 and fmod(_clock, 2.0) < 0.8) else Face.HAPPY)

	if fmod(_clock, 0.4 if level == 0 else 0.8) < delta:
		var surface := Vector3(position.x, area.water_level(pool), position.z)
		main.effects.emit("drop", surface, 2 if level == 0 else 1, 0.2, Vector3.UP * 1.2, 0.5, 0.09)
		if data.clean < 99.0:
			main.effects.emit("bubble", surface + Vector3.UP * 0.2, 1, 0.25, Vector3.UP * 0.25, 1.4, 0.15)
	if _timer <= 0.0:
		jump_to(area.shore_point(pool, position))


func _climb() -> void:
	start_slide()


func start_slide() -> void:
	rest(0.0)
	state = State.SLIDE
	_slid = -4.0 # The ladder.
	_shadow.visible = false


func _slide(delta: float) -> void:
	if _slid < 0.0:
		_slid = minf(_slid + delta * 1.6, 0.0)
		position = area.ladder.lerp(area.ladder_top, 1.0 + _slid / 4.0)
		turn_to(PI)
		var swing := sin(_clock * 9.0)
		for i in 2:
			_arms[i].rotation = Vector3(-2.2 + swing * 0.6 * (i * 2 - 1), 0, 0)
			_feet[i].rotation.x = -swing * 0.6 * (i * 2 - 1)
		return
	_slid += delta * (2.0 + _slid * 0.28)
	if _slid >= area.slide_length():
		finish_slide(1)
		return
	var at := area.slide_point(_slid)
	_look(area.slide_point(_slid + 0.4) - at, delta * 3.0)
	position = at + Vector3.UP * 0.02
	_figure.rotation.x = -0.45
	for i in 2:
		_arms[i].rotation = Vector3(0, 0, 2.5 * (i * 2 - 1))
		_feet[i].rotation.x = -1.2
	_set_face(Face.WOW)


func finish_slide(coins: int) -> void:
	data.slides += 1
	data.mood = minf(data.mood + 15.0, 100.0)
	pool = 0
	position = area.slide_point(area.slide_length())
	enter_water()
	learn(2.0)
	Game.add_coins(coins)
