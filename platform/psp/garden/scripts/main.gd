class_name Garden
extends Node3D
## Runs the game: areas, camera, what the buttons do, and the trips between areas.

enum Mode { PLAY, MENU, TRAVEL }

const MIN_CHARGE := 1.6 # Seconds a trip takes, even if everything is in memory already.
const COINS := 6
const LOW_MEMORY := 4 * 1024 * 1024 # Not enough for two areas at once, as on a PSP-1000.

var mode := Mode.TRAVEL
var area: GardenArea
var player := GardenPlayer.new()
var teleporter: Teleporter
var effects := GardenEffects.new()
var hud := GardenHud.new()
var pets: Array[Puddling] = []
var foods: Array[Node3D] = []
var ball: Node3D
var last_trip := {} # How the last one went, for the curious.

var _camera := Camera3D.new()
var _camera_yaw := 0.0
var _camera_at := Vector3.ZERO
var _shake := Vector3.ZERO
var _ball_speed := Vector3.ZERO
var _coins: Array[Node3D] = []
var _coin_timer := 0.0
var _keeper: Node3D
var _wares: Array[Node3D] = []
var _clock := 0.0
var _save_timer := 60.0


var _common: Array[Resource] = []


static func add_mesh(parent: Node, model: String, at := Vector3.ZERO) -> MeshInstance3D:
	var node := MeshInstance3D.new()
	node.mesh = load("res://models/%s.res" % model)
	node.position = at
	node.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	parent.add_child(node)
	return node


func _ready() -> void:
	player.main = self
	add_child(player)
	add_child(effects)
	add_child(hud)
	_camera.fov = 58.0
	_camera.near = 0.25
	_camera.far = 90.0
	add_child(_camera)
	_camera.make_current()
	hud.fade = 1.0
	# Pets, eggs and things to eat can appear at any time. On a PSP-1000 there may be no gap in memory for them later.
	for model: String in ["pet_body", "pet_head", "pet_face", "pet_leaf", "pet_arm", "pet_foot", "egg", "shadow", "float_ring",
			"hat", "crown", "ball", "berry", "melon", "cake", "soap", "coin"]:
		_common.append(load("res://models/%s.res" % model))
	for material: String in ["skin", "faces"]:
		_common.append(load("res://materials/%s.tres" % material))
	# The first area loads behind a white screen.
	var loader := GardenLoader.new("res://areas/%s.tscn" % Game.area)
	var scene: PackedScene = null
	while not scene and not loader.failed:
		scene = loader.step()
		hud.loading = loader.progress()
		await get_tree().process_frame
	hud.loading = -1.0
	_enter(scene, false)
	await _arrive()
	hud.toast("Welcome! Press Start for help.")


func _notification(what: int) -> void:
	if what == NOTIFICATION_WM_CLOSE_REQUEST or what == NOTIFICATION_APPLICATION_PAUSED:
		Game.save_game()


#region Trips


## Teleports the player, and the pet in their arms, to another area.
func travel(to: String) -> void:
	mode = Mode.TRAVEL
	hud.hint = ""
	var started := Time.get_ticks_msec()
	Game.save_game()
	Game.play("teleport")
	hud.toast("To the %s..." % Game.AREA_NAMES[to])
	var from := player.position
	var center := area.pad + Vector3.UP * 0.17
	var kept_before: Dictionary = ResourceLoader.get_kept_assets_info()
	var loader := GardenLoader.new("res://areas/%s.tscn" % to)
	var scene: PackedScene = null
	var time := 0.0
	var next_sound := 1.1
	var low: bool = OS.get_memory_info().available < LOW_MEMORY
	# One resource per frame, so the pad can shake as long as it takes.
	while not scene or time < MIN_CHARGE:
		if low:
			if time > 1.2:
				break
		elif not scene and time > 0.25:
			scene = loader.step()
			if loader.failed:
				break
			low = not scene and OS.get_memory_info().available < LOW_MEMORY
		var delta := minf(get_process_delta_time(), 0.1)
		time += delta
		player.position = from.lerp(center, minf(time * 2.5, 1.0))
		# Approaches, but only reaches full power when the area is there.
		var goal := minf(time / MIN_CHARGE, 0.75) if not scene else 1.0
		teleporter.power = move_toward(teleporter.power, goal, delta * 1.1)
		var shake := teleporter.shake()
		player.position += shake + Vector3.UP * teleporter.power * 0.25
		player.turn_to(player.rotation.y + delta * teleporter.power * 14.0)
		if player.held:
			player.held.position = player.position + player.forward() * 0.36 + Vector3.UP * 0.42
			player.held.turn_to(player.rotation.y)
		_shake = shake
		if fmod(time, 0.12) < delta:
			effects.emit("sparkle", center, 1 + int(teleporter.power * 2.0), 0.8, Vector3.UP * (1.0 + teleporter.power * 2.0), 0.9, 0.22)
		if time > next_sound:
			next_sound += 1.1
			Game.play("teleport", 1.0 + minf(time * 0.05, 0.4), -3.0)
		await get_tree().process_frame
	# Into the light.
	while hud.fade < 1.0:
		var delta := minf(get_process_delta_time(), 0.1)
		teleporter.power = 1.0
		_shake = teleporter.shake()
		hud.fade = minf(hud.fade + delta * 3.5, 1.0)
		player.position.y += delta * 2.5
		if player.held:
			player.held.position.y += delta * 2.5
		await get_tree().process_frame
	_shake = Vector3.ZERO
	var tight := not scene
	Game.area = to
	_leave()
	if tight:
		# Without the old area there is room for the rest, behind the light.
		# Freeing everything first gives large gaps for the next pictures.
		await get_tree().process_frame
		ResourceLoader.free_unused_assets()
		for i in 2: # The GE still uses some of it for a frame.
			await get_tree().process_frame
		if loader.failed:
			loader = GardenLoader.new(loader.path)
		while not scene and not loader.failed:
			scene = loader.step()
			hud.glow = loader.progress()
			await get_tree().process_frame
		hud.glow = -1.0
		if not scene:
			OS.alert("There is not enough memory for the %s." % Game.AREA_NAMES[to])
			get_tree().quit(1)
			return
	var kept: Dictionary = ResourceLoader.get_kept_assets_info()
	last_trip = {
		"to": to, "loaded": loader.loaded, "reused": loader.reused, "slowest_msec": loader.slowest_msec,
		"msec": Time.get_ticks_msec() - started, "kept": kept.count, "evicted": kept.evictions - kept_before.evictions, "tight": tight,
	}
	_enter(scene, true)
	await _arrive()


func _leave() -> void:
	if ball:
		Game.add_item("ball", 1)
		ball.free()
		ball = null
	for food in foods:
		Game.add_item(food.get_meta("item"), 1)
		food.free()
	foods.clear()
	for list: Array in [_coins, _wares]:
		for node: Node3D in list:
			node.free()
		list.clear()
	if _keeper:
		_keeper.free()
		_keeper = null
	for pet in pets:
		if pet != player.held:
			pet.free()
	pets.clear()
	teleporter.free()
	effects.clear()
	area.free()
	area = null


func _enter(scene: PackedScene, on_pad: bool) -> void:
	area = scene.instantiate()
	add_child(area)
	move_child(area, 0)
	teleporter = Teleporter.new()
	teleporter.position = area.pad
	add_child(teleporter)
	var at := area.pad if on_pad else area.spawn
	var inwards := -at if at.length() > 1.0 else Vector3.FORWARD
	player.place(area, at, atan2(inwards.x, inwards.z))
	_camera_yaw = atan2(-inwards.x, -inwards.z)
	if player.held:
		player.held.area = area
		player.held.data.area = Game.area
		pets.append(player.held)
	for data in Game.pets_in(Game.area):
		if not player.held or player.held.data != data:
			add_pet(data, area.free_point(0.7))
	if area.keeper.is_finite():
		_keeper = add_mesh(self, "keeper", area.keeper)
		_keeper.material_override = null
		var wares := ["melon", "ball", "cake", "float_ring", "hat", "egg"]
		for i in area.stands.size():
			_wares.append(add_mesh(self, wares[i], area.stands[i] + Vector3.UP * 0.12))
	else:
		for i in 3:
			_add_coin()
	_follow(1.0, true)
	Game.play_music(area.music)


func _arrive() -> void:
	Game.play("arrive")
	teleporter.power = 1.0
	# The first frames prepare meshes for the GE. Nobody sees that behind the white screen.
	for i in 3:
		await get_tree().process_frame
	while hud.fade > 0.0:
		var delta := minf(get_process_delta_time(), 0.05)
		hud.fade = maxf(hud.fade - delta * 1.6, 0.0)
		teleporter.power = hud.fade
		player.move(Vector2.ZERO, _camera_yaw, delta)
		_follow(delta, true)
		await get_tree().process_frame
	teleporter.power = 0.0
	hud.toast(area.title)
	mode = Mode.PLAY


#endregion


func add_pet(data: Dictionary, at: Vector3) -> Puddling:
	var pet := Puddling.new()
	add_child(pet)
	pet.setup(self, area, data, at)
	pets.append(pet)
	return pet


func _process(delta: float) -> void:
	delta = minf(delta, 0.1)
	_clock += delta
	if not area:
		return
	if mode == Mode.PLAY:
		_play(delta)
	elif mode == Mode.MENU:
		player.move(Vector2.ZERO, _camera_yaw, delta)
	_follow(delta)
	_animate(delta)
	_save_timer -= delta
	if _save_timer < 0.0 and mode == Mode.PLAY:
		# In a quiet moment, the Memory Stick is slow.
		_save_timer = 60.0
		Game.save_game()


func _play(delta: float) -> void:
	var input := Vector2.ZERO
	if not player.riding:
		input = Input.get_vector("left", "right", "up", "down")
	player.move(input, _camera_yaw, delta)
	var turn := Input.get_axis("turn_left", "turn_right")
	_camera_yaw -= turn * delta * 2.2
	if turn == 0.0 and input.length_squared() > 0.1:
		# Slowly gets behind the player.
		_camera_yaw -= input.x * delta * 0.7
	_collect()
	if player.riding:
		hud.hint = ""
		return
	hud.hint = hint()
	if Input.is_action_just_pressed("act"):
		act()
	elif Input.is_action_just_pressed("stroke"):
		stroke()
	elif Input.is_action_just_pressed("bag"):
		open_bag()
	elif Input.is_action_just_pressed("status"):
		open_status()
	elif Input.is_action_just_pressed("help"):
		open_help()


#region Actions


func _on_pad() -> bool:
	return Vector2(player.position.x - area.pad.x, player.position.z - area.pad.z).length() < 1.15


func _at_ladder() -> bool:
	return area.ladder.is_finite() and Vector2(player.position.x - area.ladder.x, player.position.z - area.ladder.z).length() < 1.3


func _at_keeper() -> bool:
	return area.keeper.is_finite() and player.position.distance_to(area.keeper) < 3.4


func nearest_pet(reach := 1.35) -> Puddling:
	var best: Puddling = null
	for pet in pets:
		if pet.is_free() or pet.state == Puddling.State.EGG:
			var distance := pet.position.distance_to(player.position + player.forward() * 0.3)
			if distance < reach:
				reach = distance
				best = pet
	return best


## The water in front of the player, for the pet in their arms.
func _pool_ahead() -> int:
	return area.pool_at(player.position + player.forward() * 1.1)


func hint() -> String:
	if player.held:
		if _on_pad():
			return "X: Teleport with %s   O: Cuddle" % player.held.data.name
		if _at_ladder():
			return "X: Slide with %s" % player.held.data.name
		if _pool_ahead() >= 0:
			return "X: Into the water   O: Cuddle"
		return "X: Put down   O: Cuddle"
	if _on_pad():
		return "X: Teleport"
	if _at_ladder():
		return "X: Climb up to the slide"
	if _at_keeper():
		return "X: Shop"
	var pet := nearest_pet()
	if pet:
		if pet.state == Puddling.State.EGG:
			return "O: Warm the egg"
		return "X: Pick up %s   O: Stroke" % pet.data.name
	return ""


func act() -> void:
	if _on_pad():
		open_teleporter()
	elif _at_ladder():
		player.start_ride()
	elif player.held:
		put_down()
	elif _at_keeper():
		open_shop()
	else:
		var pet := nearest_pet()
		if pet and pet.is_free():
			player.held = pet
			pet.hold()


func put_down() -> void:
	var pet := player.held
	player.held = null
	var to := player.position + player.forward() * (1.3 if _pool_ahead() >= 0 else 0.75)
	pet.jump_to(area.push_out(to, 0.22))


func stroke() -> void:
	var pet := player.held if player.held else nearest_pet()
	if pet:
		pet.cuddle()


func finish_ride() -> void:
	if player.held:
		var pet := player.held
		player.held = null
		pet.finish_slide(5)
		hud.toast("%s loved the slide!  +5 coins" % pet.data.name)


func use(item: String) -> void:
	var info: Dictionary = Game.ITEMS[item]
	var pet := player.held if player.held else nearest_pet(2.2)
	if pet and pet.state == Puddling.State.EGG:
		pet = null
	if info.has("food"):
		if player.held:
			player.held.feed(item)
			Game.play("munch")
		elif area.pool_at(player.position) >= 0 or _pool_ahead() >= 0:
			hud.toast("Not into the water!")
			return
		else:
			var food := add_mesh(self, item, area.push_out(player.position + player.forward() * 0.8, 0.2))
			food.position.y = area.height_at(food.position)
			food.set_meta("item", item)
			foods.append(food)
	elif item == "ball":
		if ball:
			hud.toast("There is a ball already.")
			return
		ball = add_mesh(self, "ball", player.position + player.forward() * 0.6)
		_ball_speed = player.forward() * 2.5
	elif item == "egg":
		if Game.pets.size() >= Game.MAX_PETS:
			hud.toast("Your garden is full.")
			return
		if not area.stands.is_empty():
			hud.toast("Take it to a garden first.")
			return
		var data := Game.new_pet(Game.pets.size())
		data.egg = 1.0
		Game.pets.append(data)
		add_pet(data, area.keep_dry(area.push_out(player.position + player.forward() * 0.9, 0.3)))
	elif not pet:
		hud.toast("Nobody is close enough.")
		return
	elif item == "soap":
		pet.wash()
	else:
		var slot: String = info.wear
		if pet.data[slot]:
			Game.add_item(pet.data[slot], 1)
		if pet.data[slot] == item:
			# A second one takes it off.
			pet.data[slot] = ""
			pet.dress()
			hud.toast("Back into the bag.")
			return
		pet.data[slot] = item
		pet.dress()
		Game.play("chirp")
		pet.data.mood = minf(pet.data.mood + 10.0, 100.0)
	Game.add_item(item, -1)


#endregion
#region Menus


func _open(title: String, entries: Array, chosen: Callable) -> void:
	mode = Mode.MENU
	hud.hint = ""
	hud.open_menu(title, entries, func(index: int) -> void:
		mode = Mode.PLAY
		if index >= 0:
			chosen.call(entries[index]))


func open_teleporter() -> void:
	var entries := []
	for name: String in Game.AREAS:
		if name != Game.area:
			var count := Game.pets_in(name).size()
			entries.append({ "id": name, "text": Game.AREA_NAMES[name], "note": Game.AREA_NOTES[name], "right": "%d pet%s" % [count, "" if count == 1 else "s"] if count else "" })
	hud.selected = 0
	_open("Where to?", entries, func(entry: Dictionary) -> void: travel(entry.id))


func open_shop(selected := 0) -> void:
	var entries := []
	for item: String in Game.ITEMS:
		var info: Dictionary = Game.ITEMS[item]
		entries.append({ "id": item, "text": info.name, "note": info.note, "icon": info.icon, "right": "%d" % info.price, "coin": true, "off": Game.coins < info.price })
	hud.selected = selected
	_open("Bubble Shop", entries, func(entry: Dictionary) -> void:
		if Game.buy(entry.id):
			hud.toast("Bought: " + entry.text)
		open_shop(hud.selected))


func open_bag() -> void:
	var entries := []
	for item: String in Game.bag:
		var info: Dictionary = Game.ITEMS[item]
		entries.append({ "id": item, "text": info.name, "note": info.note, "icon": info.icon, "right": "x%d" % Game.bag[item] })
	if entries.is_empty():
		hud.toast("Your bag is empty. Visit the shop!")
		return
	hud.selected = 0
	_open("Bag", entries, func(entry: Dictionary) -> void: use(entry.id))


func open_status() -> void:
	mode = Mode.MENU
	hud.hint = ""
	var pet := player.held if player.held else nearest_pet(3.0)
	hud.open_status(Game.pets, Game.pets.find(pet.data) if pet else 0, func(_index: int) -> void: mode = Mode.PLAY)


func open_help() -> void:
	mode = Mode.MENU
	hud.hint = ""
	hud.open_text("How to play", [
		"D-pad or nub: walk     L / R: turn the camera",
		"X: pick up, put down, use     O: stroke",
		"Square: bag     Triangle: your pets",
		"",
		"Put pets into a pool to bathe them. They learn to",
		"swim in there, faster with you next to them.",
		"Good swimmers go for the great slide.",
		"The glowing pad takes you and a pet elsewhere.",
	], func(_index: int) -> void: mode = Mode.PLAY)


#endregion
#region Small things


func nearest_food(at: Vector3) -> Node3D:
	var best: Node3D = null
	var reach := 9.0
	for food in foods:
		var distance := food.position.distance_to(at)
		if distance < reach:
			reach = distance
			best = food
	return best


func kick_ball(speed: Vector3) -> void:
	_ball_speed = Vector3(speed.x, 0, speed.z)


func _add_coin() -> void:
	var at := area.free_point()
	at.y = area.height_at(at) + 0.35
	_coins.append(add_mesh(self, "coin", at))


func _collect() -> void:
	for coin in _coins:
		var way := coin.position - player.position
		if way.x * way.x + way.z * way.z < 0.35:
			effects.emit("sparkle", coin.position, 5, 0.15, Vector3.UP * 0.8, 0.7, 0.2)
			_coins.erase(coin)
			coin.queue_free()
			Game.add_coins(2)
			Game.play("coin")
			return


func _animate(delta: float) -> void:
	for coin in _coins:
		coin.rotation.y = _clock * 2.5
	if _keeper:
		_keeper.position.y = absf(sin(_clock * 2.0)) * 0.05
		_keeper.rotation.z = sin(_clock * 2.0) * 0.03
		for i in _wares.size():
			_wares[i].rotation.y = _clock * 0.8 + i
	else:
		_coin_timer -= delta
		if _coin_timer < 0.0:
			_coin_timer = 12.0
			if _coins.size() < COINS:
				_add_coin()
	if ball:
		if _ball_speed.length_squared() > 0.01:
			var next := area.push_out(ball.position + _ball_speed * delta, 0.2)
			ball.rotate(Vector3(_ball_speed.z, 0, -_ball_speed.x).normalized(), _ball_speed.length() * delta / 0.16)
			ball.position = next
			_ball_speed *= maxf(1.0 - delta * 1.1, 0.0)
		var pool := area.pool_at(ball.position)
		ball.position.y = area.water_level(pool) - 0.05 + sin(_clock * 2.0) * 0.03 if pool >= 0 else area.height_at(ball.position)
		if mode == Mode.PLAY and ball.position.distance_to(player.position) < 0.5:
			kick_ball((ball.position - player.position).normalized() * 3.5)
	if area.splash.is_finite() and randf() < delta * 7.0:
		effects.emit("drop", area.splash, 1, 0.9, Vector3.UP * 1.6, 0.6, 0.14)
	if randf() < delta * (3.0 if area.steam else 1.2):
		if area.steam and randf() < 0.6:
			effects.emit("bubble", area.splash, 1, 1.2, Vector3.UP * 0.35, 3.0, 0.24)
		else:
			# Bubbles float through the air everywhere.
			effects.emit("bubble", player.position + Vector3(randf_range(-4, 4), randf_range(0.3, 1.5), randf_range(-4, 4)), 1, 0.3, Vector3(0.1, 0.25, 0.05), 4.0, 0.32)


func _follow(delta: float, now := false) -> void:
	var small := area.limit < 6.0
	var distance := 3.3 if small else 4.6
	var height := 1.9 if small else 2.5
	if player.riding:
		distance = 3.4
		height = 1.7
		_camera_yaw = lerp_angle(_camera_yaw, player.rotation.y + PI, delta * 2.5)
	var focus := player.position + Vector3.UP * 0.75
	_camera_at = focus if now else _camera_at.lerp(focus, minf(delta * 8.0, 1.0))
	var at := _camera_at + Vector3(sin(_camera_yaw), 0, cos(_camera_yaw)) * distance + Vector3.UP * (height - 0.75)
	at.y = maxf(at.y, area.height_at(at) + 0.5)
	if small:
		var flat := Vector2(at.x, at.z).limit_length(5.2)
		at = Vector3(flat.x, at.y, flat.y)
	if Vector2(at.x - _camera_at.x, at.z - _camera_at.z).length() < 0.2:
		# Not straight from above, it would turn wildly.
		at += Vector3(sin(_camera_yaw), 0, cos(_camera_yaw)) * 0.4
	_camera.look_at_from_position(at + _shake * 1.5, _camera_at + Vector3.UP * 0.15 + _shake * 0.5)


#endregion
