class_name Garden
extends Node3D
## Runs the game: areas, camera, what the buttons do, and the trips between areas.

enum Mode { PLAY, MENU, TRAVEL, GUN, MOVE }

const MIN_CHARGE := 1.6 # Seconds a trip takes, even if everything is in memory already.
const COINS := 6
const GUN_AT := Vector3(2.8, 0, 5.0) # The water gun of the splash park.
const PLAYER_BUILD := 0.13 # What one hand adds to a building.
const LOW_MEMORY := 4 * 1024 * 1024 # Not enough for two areas at once, as on a PSP-1000.
const PRELOAD_MEMORY := 12 * 1024 * 1024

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
var _camera_reach := 1.0 # Of the usual distance.
var _preloader: GardenLoader
var _preload_next: Array[String] = ["park", "meadow", "shop", "night", "isle"]
var _moved_from := -1 # A tile.
var _moved_kind := ""
var _preload_timer := 3.0 # Seconds.
var _camera_yaw := 0.0
var _camera_at := Vector3.ZERO
var _shake := Vector3.ZERO
var _ball_speed := Vector3.ZERO
var _coins: Array[Node3D] = []
var _coin_timer := 0.0
var _keeper: Node3D
var _wares: Array[Node3D] = []
var _clock := 0.0
var _save_timer := 120.0
var _news_timer := 0.0
var _today := 0
var _gun: Node3D
var _gun_yaw := 0.0
var _gun_pitch := 0.35
var _look_at := Vector3.INF # The camera's target during a farewell.
var _marker: MeshInstance3D # The tile in front of the player.
var _chosen := 0
var _partner: Puddling # In a conversation.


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
	Game.life.tile_changed.connect(_clear_coins)
	add_child(hud)
	_camera.fov = 58.0
	_camera.near = 0.25
	_camera.far = 90.0
	add_child(_camera)
	_camera.make_current()
	hud.fade = 1.0
	# Pets, eggs and things to eat can appear at any time. On a PSP-1000 there may be no gap in memory for them later.
	for model: String in ["pet_body", "pet_head", "pet_face", "pet_leaf", "pet_arm", "pet_foot", "egg", "shadow", "float_ring",
			"hat", "crown", "ball", "berry", "melon", "cake", "glowcap", "pepper", "soap", "coin", "quad"]:
		_common.append(load("res://models/%s.res" % model))
	for material: String in ["skin", "faces", "moods", "drop"]:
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


## Loads the other areas bit by bit while nothing else happens, so that the first trip is as quick as the next.
## The engine keeps them as long as there is memory. A PSP-1000 has none to spare.
func _preload(delta: float) -> void:
	_preload_timer -= delta
	if _preload_timer > 0.0:
		return
	_preload_timer = 0.25
	if not _preloader:
		if _preload_next.is_empty():
			_preload_timer = 1e9
			return
		var next: String = _preload_next.pop_front()
		if next == Game.area:
			return
		_preloader = GardenLoader.new("res://areas/%s.tscn" % next)
	if OS.get_memory_info().available < PRELOAD_MEMORY:
		_preloader = null
		_preload_next.clear()
		return
	var start := Time.get_ticks_usec()
	if _preloader.step() or _preloader.failed:
		_preloader = null
	# After something large, the game gets some time without hitches.
	_preload_timer += (Time.get_ticks_usec() - start) / 1e6 * 8.0


## Teleports the player, and the pet in their arms, to another area.
func travel(to: String) -> void:
	mode = Mode.TRAVEL
	_preloader = null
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
	if _gun:
		_gun.free()
		_gun = null
	hud.clock = ""
	# Whoever came along goes home.
	for pet in pets:
		if pet.data.id in Game.life.outing and pet != player.held:
			pet.data.area = "isle"
	Game.life.outing.clear()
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
	_invite()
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
	if Game.area == "park":
		area.blockers = area.blockers.duplicate() # The one in the scene stays as it is.
		area.blockers.append_array([GUN_AT.x, GUN_AT.z, 0.4])
		_gun = add_mesh(self, "gunstand", GUN_AT)
		add_mesh(_gun, "watergun", Vector3(0, 0.8, 0))
		_gun_yaw = PI
		_gun.rotation.y = PI
	_show_reflections()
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


## A few of the grown ones come along to where it is empty.
func _invite() -> void:
	if Game.area in ["isle", "shop"]:
		return
	var here := Game.pets_in(Game.area).size()
	var keen := Game.life.here("isle").filter(func(p: Dictionary) -> bool: return p.stage >= 1 and p.mood > 35.0 and not Game.life.is_anxious(p))
	keen.shuffle()
	for p: Dictionary in keen.slice(0, maxi(2 - here, 0)):
		p.area = Game.area
		Game.life.outing.append(p.id)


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
	if mode == Mode.PLAY or mode == Mode.MOVE:
		_play(delta)
		_preload(delta)
	elif mode == Mode.MENU:
		player.move(Vector2.ZERO, _camera_yaw, delta)
	elif mode == Mode.GUN:
		_aim(delta)
	_follow(delta)
	_animate(delta)
	_save_timer -= delta
	if _save_timer < 0.0 and mode == Mode.PLAY:
		# In a quiet moment, the Memory Stick is slow.
		_save_timer = 120.0
		Game.save_game()


## The village's clock only runs while nobody reads a menu.
func _live(delta: float) -> void:
	var life := Game.life
	life.tick(delta, Game.area)
	if life.day() != _today:
		if _today:
			life.new_day()
			# Whoever was left somewhere has found the way home.
			for data in life.people:
				if data.area != Game.area and data.egg <= 0.0:
					data.area = "isle"
		_today = life.day()
	for data in life.people:
		if data.area == Game.area and not player.held and not pets.any(func(p: Puddling) -> bool: return p.data == data):
			add_pet(data, area.free_point())
	for pet in pets:
		if pet.data not in life.people and pet != player.held:
			effects.emit("drop", pet.position + Vector3.UP * 0.4, 16, 0.3, Vector3.UP * 1.2, 1.4, 0.16)
			pets.erase(pet)
			pet.queue_free()
			break
	if area is IsleArea:
		hud.clock = "Day %d  %02d:00" % [life.day(), int(life.hour())]
		if not Game.farewells.is_empty() and not player.held:
			_farewell(Game.farewells.pop_front())
			return
	_news_timer -= delta
	if _news_timer <= 0.0 and not Game.news.is_empty():
		hud.toast(Game.news.pop_front())
		_news_timer = 2.8


func _play(delta: float) -> void:
	_live(delta)
	if mode != Mode.PLAY and mode != Mode.MOVE:
		return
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
	if mode == Mode.MOVE:
		_move_building()
		return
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
	elif Input.is_action_just_pressed("build"):
		if area is not IsleArea:
			hud.toast("Only the island can be built on.")
		elif Game.life.can_move(_tile_ahead()):
			_start_moving(_tile_ahead())
		else:
			open_build()
	elif Input.is_action_just_pressed("status"):
		var near := nearest_pet() if not player.held else player.held
		if near and near.state != Puddling.State.EGG:
			talk_to(near)
		else:
			open_status()
	elif Input.is_action_just_pressed("help"):
		open_start()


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
	if _at_gun():
		return "X: Water gun"
	var pet := nearest_pet()
	if pet:
		if pet.state == Puddling.State.EGG:
			return "O: Warm the egg"
		if pet.data.stage < 2:
			return "X: Pick up %s   O: Stroke   Triangle: Talk" % pet.data.name
		return "X: Talk to %s   O: Stroke" % pet.data.name
	var text := _tile_hint()
	if area is IsleArea and Game.life.can_move(_tile_ahead()):
		text += ("   " if text else "") + "Select: Move"
	return text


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
		var pet := nearest_pet() if not _at_gun() else null
		if pet and pet.is_free():
			if pet.data.stage >= 2:
				talk_to(pet)
			else:
				player.held = pet
				pet.hold()
		elif _at_gun():
			mode = Mode.GUN
			hud.hint = "D-pad: aim   X: spray   O: leave"
		elif area is IsleArea:
			_use_tile()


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
		if Game.pets.size() >= VillageLife.MAX_PEOPLE:
			hud.toast("The village is full.")
			return
		if not area.stands.is_empty():
			hud.toast("Take it to a garden first.")
			return
		var data := Game.life.new_person(Game.pets.size())
		data.area = Game.area
		data.egg = 1.0
		Game.pets.append(data)
		add_pet(data, area.keep_dry(area.push_out(player.position + player.forward() * 0.9, 0.3)))
	elif not pet:
		hud.toast("Nobody is close enough.")
		return
	elif item != "soap" and not info.has("wear"):
		give(pet, item)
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
#region On the island


## The tile in front of the player.
func _tile_ahead() -> int:
	return Game.life.tile_at(player.position + player.forward() * 0.95)


func _tile_hint() -> String:
	if area is not IsleArea:
		return ""
	var tile := _tile_ahead()
	var data := Game.life.thing(tile) if tile >= 0 else {}
	if data.is_empty():
		return ""
	match data.k:
		"plant", "stuff":
			if data.g < 1.0:
				return ""
			var item: String = (VillageLife.LAND_FOOD if data.k == "plant" else VillageLife.LAND_STUFF)[Game.life.land[tile]]
			return "X: Collect " + Game.item_name(item).to_lower()
		"site": return "X: Help to build the %s, %d %%" % [VillageLife.BUILDINGS[data.what].name.to_lower(), int(data.g * 100)]
		"piano": return "X: Play the piano"
		"studio": return "X: Carve"
		"telescope": return "X: Look at the stars"
		"flowerbed": return "X: Tend the flowers"
		"bench": return "X: Sit for a chat"
		"statue", "grave": return "X: Look"
		"kitchen": return "X: Take a look at the supplies"
		"workshop": return "X: Look at the goods"
	return ""


func _use_tile() -> void:
	var life := Game.life
	var tile := _tile_ahead()
	var data := life.thing(tile) if tile >= 0 else {}
	if data.is_empty():
		return
	var at := life.place_of(tile) + Vector3.UP * 0.7
	match data.k:
		"plant", "stuff":
			var item := life.harvest(tile)
			if not item:
				return
			if Game.ITEMS.has(item):
				# Food and pretty things go into the bag, the rest is for building.
				life.store[item] = maxi(life.store[item] - (2 if data.k == "plant" else 0), 0)
				Game.add_item(item, 2 if data.k == "plant" else 1)
			if data.k == "stuff" and randf() < 0.35:
				Game.add_item("pebble", 1)
				hud.toast("A smooth pebble was under it!")
			else:
				hud.toast("+ " + Game.item_name(item))
			effects.emit("sparkle", at, 6, 0.3, Vector3.UP * 0.8, 0.8, 0.2)
			Game.play("coin", 0.8)
		"site":
			effects.emit("sparkle", at, 5, 0.5, Vector3.UP * 1.0, 0.7, 0.2)
			Game.play("select", 0.6)
			for pet in pets:
				# Working side by side.
				if pet.data.role == "builder" and pet.position.distance_to(player.position) < 3.0:
					pet.data.bond = minf(pet.data.bond + 1.0, 100.0)
			if life.work_on(tile, PLAYER_BUILD, {}):
				Game.play("levelup")
		"piano", "studio", "telescope", "flowerbed":
			_do_hobby(data.k, at)
		"bench":
			var friend := nearest_pet(4.0)
			if friend and friend.is_free():
				talk_to(friend)
			else:
				hud.toast("Nobody is around for a chat.")
		"statue":
			hud.toast("\"%s\" by %s, %s" % ["Statue of " + data.about, data.by, "a masterpiece" if data.quality > 66.0 else "made with love"])
		"grave":
			var record := life.find_name(data.about)
			hud.toast(GardenTalk.memory(record) if record.has("loved") else data.about)
		"kitchen", "workshop":
			_show_supplies()


func _show_supplies() -> void:
	mode = Mode.MENU
	hud.hint = ""
	var store := Game.life.store
	var lines := ["Food:", "", "Material:", "", "Goods for trades:", ""]
	lines[1] = "   " + ", ".join(["meal", "berry", "melon", "glowcap", "pepper", "cake"].map(func(i: String) -> String: return "%d %s" % [store.get(i, 0), i]))
	lines[3] = "   " + ", ".join(VillageLife.STUFF.map(func(i: String) -> String: return "%d %s" % [store.get(i, 0), i]))
	lines[5] = "   " + (", ".join(Game.life.wares.map(func(i: String) -> String: return Game.item_name(i).to_lower())) if not Game.life.wares.is_empty() else "none yet, that needs a crafter")
	hud.open_text("The village's supplies", lines, func(_i: int) -> void: mode = Mode.PLAY)


## Whoever sees the Tall One play may want to try as well.
func _do_hobby(building: String, at: Vector3) -> void:
	var hobby := ""
	for name: String in VillageLife.HOBBIES:
		if VillageLife.HOBBIES[name][0] == building:
			hobby = name
	if building == "piano":
		for i in 5:
			Game.play("coin", [0.5, 0.56, 0.63, 0.75, 0.84][randi() % 5] * 1.0, -4.0)
			effects.emit("sparkle", at + Vector3.UP * 0.4, 2, 0.4, Vector3.UP * 0.8, 1.0, 0.2)
			await get_tree().create_timer(0.22).timeout
			if not area:
				return
	else:
		Game.play("select", 0.7)
		effects.emit("sparkle", at, 8, 0.4, Vector3.UP * 0.8, 1.0, 0.2)
	var joined := player.held if player.held else nearest_pet(4.5)
	if not joined or joined.state == Puddling.State.EGG:
		hud.toast("Fun! But more fun with somebody around.")
		return
	if joined.is_free():
		joined.cuddle()
	Game.life.join_in(joined.data, hobby)
	effects.emit("heart", joined.global_position + Vector3.UP * 0.8, 3, 0.15, Vector3.UP * 0.5, 1.2, 0.2)
	hud.whisper(joined.data, ["Together? Together!", "Show this drop again!", "Is that how it goes? Like this?"].pick_random())


func open_build() -> void:
	var life := Game.life
	var tile := _tile_ahead()
	if tile < 0 or not life.land[tile] or not life.thing(tile).is_empty() or life.is_reserved(tile):
		hud.toast("Find an empty piece of land first.")
		return
	var entries := []
	for kind: String in VillageLife.BUILDINGS:
		var info: Dictionary = VillageLife.BUILDINGS[kind]
		var need := ", ".join(info.need.keys().map(func(stuff: String) -> String: return "%d/%d %s" % [life.store.get(stuff, 0), info.need[stuff], stuff]))
		entries.append({ "id": kind, "text": info.name, "note": info.note + ("" if info.has("hand") else " (they build it)"), "right": need, "off": not life.can_pay(kind) })
	hud.selected = _chosen
	_open("Build", entries, func(entry: Dictionary) -> void:
		_chosen = hud.selected
		if not life.can_pay(entry.id):
			hud.toast("The village needs more material for that.")
			Game.play("cancel")
			return
		life.plan(entry.id, tile, "You")
		if VillageLife.BUILDINGS[entry.id].has("hand"):
			life.work_on(tile, 1.0, {})
			effects.emit("sparkle", life.place_of(tile) + Vector3.UP * 0.6, 12, 0.6, Vector3.UP, 1.0, 0.25)
			Game.play("levelup")
		else:
			Game.play("buy"))


func _is_bathing(tile: int) -> bool:
	return Game.life.thing(tile).get("k", "") == "bath" and pets.any(func(p: Puddling) -> bool: return p.uses_pool_at(Game.life.place_of(tile)))


func _start_moving(tile: int) -> void:
	if _is_bathing(tile):
		hud.toast("Somebody is in there. Later!")
		return
	mode = Mode.MOVE
	_moved_from = tile
	_moved_kind = Game.life.thing(tile).k
	(area as IsleArea).start_moving(tile)
	Game.play("select")


## The player carries a see-through preview around. X puts the building there.
func _move_building() -> void:
	var life := Game.life
	var isle: IsleArea = area
	var tile := _tile_ahead()
	var changed: bool = life.thing(_moved_from).get("k", "") != _moved_kind # A building site was finished, for example.
	if changed or Input.is_action_just_pressed("stroke") or Input.is_action_just_pressed("build") or (Input.is_action_just_pressed("act") and tile == _moved_from):
		isle.stop_moving()
		mode = Mode.PLAY
		Game.play("cancel")
		return
	isle.move_ghost(tile)
	var fits := life.is_free(tile)
	hud.hint = "X: Put it here   O: Cancel" if fits or tile == _moved_from else "No room here   O: Cancel"
	if not Input.is_action_just_pressed("act"):
		return
	if not fits:
		Game.play("cancel")
		return
	if _is_bathing(_moved_from):
		Game.play("cancel")
		hud.toast("Somebody is still in there.")
		return
	isle.stop_moving()
	life.move_thing(_moved_from, tile)
	for pet in pets:
		pet.forget_tile(_moved_from)
		pet.find_pool()
		if pet.position.distance_to(life.place_of(tile)) < 1.5:
			pet.position = isle.push_out(pet.position, 0.22)
	mode = Mode.PLAY
	effects.emit("sparkle", isle.place(tile) + Vector3.UP * 0.6, 12, 0.6, Vector3.UP, 1.0, 0.25)
	Game.play("buy")


## Somebody for a chat, preferably a friend, who has time.
func company_for(pet: Puddling) -> Puddling:
	var best: Puddling = null
	var best_score := -1000.0
	for other in pets:
		if other != pet and other.state in [Puddling.State.IDLE, Puddling.State.SIT, Puddling.State.WALK]:
			var score := Game.life.feels(pet.data, other.data) - pet.position.distance_to(other.position) * 6.0
			if score > best_score:
				best_score = score
				best = other
	return best


## Everybody comes together, and some say a few words.
func _farewell(record: Dictionary) -> void:
	var life := Game.life
	mode = Mode.MENU
	hud.hint = ""
	hud.toast("The village says farewell to %s." % record.name)
	var center := area.spawn
	for tile in life.tiles_with("grave"):
		if life.thing(tile).about == record.name:
			center = (area as IsleArea).place(tile)
	await _fade_to(1.0)
	var guests := pets.filter(func(p: Puddling) -> bool: return p.state != Puddling.State.EGG)
	for i in guests.size():
		var a := PI * 0.15 + PI * 0.7 * i / maxf(guests.size() - 1.0, 1.0)
		guests[i].stand_at(area.push_out(center + Vector3(cos(a), 0, sin(a)) * 1.5, 0.2), center)
	player.position = area.push_out(center + Vector3(1.6, 0, 2.2), 0.28)
	player.turn_to(atan2(center.x - player.position.x, center.z - player.position.z))
	_look_at = center
	_camera_yaw = 0.35
	await _fade_to(0.0)
	var lines := GardenTalk.eulogy(life, record)
	if lines.is_empty():
		lines.append({ "who": record, "text": "%s went back to the rain, after %d days." % [record.name, record.days] })
	for line in lines:
		hud.selected = 0
		var answered := [false]
		hud.open_talk(line.who, line.text, [{ "text": "" }], func(_i: int) -> void: answered[0] = true)
		while not answered[0]:
			if randf() < 0.35:
				effects.emit("drop", center + Vector3(randf_range(-3, 3), 3.5, randf_range(-3, 3)), 1, 0.2, Vector3.DOWN * 2.0, 0.7, 0.09)
			await get_tree().process_frame
	for data in life.here("isle"):
		data.grief = maxf(data.grief - 25.0, 0.0)
		data.company = 100.0
	for guest in guests:
		if is_instance_valid(guest):
			guest.listen(false)
	_look_at = Vector3.INF
	mode = Mode.PLAY


func _fade_to(goal: float) -> void:
	while hud.fade != goal:
		hud.fade = move_toward(hud.fade, goal, minf(get_process_delta_time(), 0.05) * 2.5)
		await get_tree().process_frame


#endregion
#region Talking


func talk_to(pet: Puddling) -> void:
	mode = Mode.MENU
	hud.hint = ""
	_partner = pet
	if pet != player.held:
		pet.listen(true)
	hud.selected = 0
	_say(pet, GardenTalk.greeting(Game.life, pet.data))


func _say(pet: Puddling, text: String, selected := 0) -> void:
	var life := Game.life
	var data := pet.data
	var entries := [{ "id": "how", "text": "How are you?" }, { "id": "do", "text": "What do you do?" }, { "id": "dream", "text": "Any dreams?" }, { "id": "others", "text": "And the others?" }]
	entries.append({ "id": "comfort", "text": "(A long hug)" })
	entries.append({ "id": "praise", "text": "You are doing great!" })
	if not Game.bag.is_empty():
		entries.append({ "id": "gift", "text": "This is for you" })
	if not data.offer.is_empty():
		entries.append({ "id": "trade", "text": "Let's trade" })
	entries.append({ "id": "look", "text": "(Look closer)" })
	if data.stage >= 2 and not player.held:
		entries.append({ "id": "carry", "text": "Come with me!" })
	entries.append({ "id": "bye", "text": "See you!" })
	hud.selected = selected
	hud.open_talk(data, text, entries, func(index: int) -> void: _answered(pet, entries[index].id if index >= 0 else "bye", maxi(index, 0)))


func _answered(pet: Puddling, id: String, index: int) -> void:
	var life := Game.life
	var data := pet.data
	match id:
		"how":
			var meant := life.ask_how(data)
			if meant > 0.0:
				effects.emit("heart", pet.global_position + Vector3.UP * 0.8, 3, 0.15, Vector3.UP * 0.5, 1.2, 0.2)
			_say(pet, GardenTalk.feeling(life, data), index)
		"do": _say(pet, GardenTalk.deeds(life, data), index)
		"dream": _say(pet, GardenTalk.dream(life, data), index)
		"others": _say(pet, GardenTalk.gossip(life, data), index)
		"comfort":
			life.comfort(data)
			Game.play("chirp", 0.9)
			effects.emit("heart", pet.global_position + Vector3.UP * 0.8, 2, 0.15, Vector3.UP * 0.5, 1.2, 0.2)
			_say(pet, GardenTalk.comforted(data), index)
		"praise":
			life.praise(data)
			Game.play("chirp", 1.2)
			_say(pet, GardenTalk.praised(data), index)
		"gift": _choose_gift(pet)
		"trade": _offer(pet)
		"look":
			hud.open_status(Game.pets, Game.pets.find(data), func(_i: int) -> void: _say(pet, "...", index))
		"carry":
			mode = Mode.PLAY
			_partner = null
			player.held = pet
			pet.hold()
		_:
			mode = Mode.PLAY
			_partner = null
			if pet != player.held:
				pet.listen(false)


func _choose_gift(pet: Puddling) -> void:
	var entries := []
	for item: String in Game.bag:
		var info: Dictionary = Game.ITEMS[item]
		entries.append({ "id": item, "text": info.name, "note": info.note, "icon": info.icon, "right": "x%d" % Game.bag[item] })
	hud.selected = 0
	hud.open_menu("For %s" % pet.data.name, entries, func(index: int) -> void:
		if index < 0:
			_say(pet, "...")
		else:
			give(pet, entries[index].id))


func give(pet: Puddling, item: String) -> void:
	mode = Mode.MENU
	hud.hint = ""
	_partner = pet
	if pet != player.held:
		pet.listen(true)
	Game.add_item(item, -1)
	if Game.ITEMS[item].has("food"):
		Game.life.fed(pet.data, item)
		Game.play("munch")
	elif Game.ITEMS[item].has("wear"):
		var slot: String = Game.ITEMS[item].wear
		if pet.data[slot]:
			Game.add_item(pet.data[slot], 1)
		pet.data[slot] = item
		pet.dress()
	var result := Game.life.gift(pet.data, item)
	Game.play("chirp", 1.2)
	effects.emit("heart", pet.global_position + Vector3.UP * 0.8, 6 if result != "fine" else 3, 0.2, Vector3.UP * 0.6, 1.3, 0.22)
	hud.selected = 0
	_say(pet, GardenTalk.thanks(pet.data, result, Game.item_name(item).to_lower(), Game.life))


func _offer(pet: Puddling) -> void:
	var offer: Dictionary = pet.data.offer
	var want := Game.item_name(offer.want).to_lower()
	var have := Game.bag.has(offer.want)
	hud.selected = 0
	var entries := [{ "text": "Deal!" if have else "(You have none)", "off": not have }, { "text": "Not now" }]
	hud.open_talk(pet.data, GardenTalk.offer(pet.data, want, Game.item_name(offer.give).to_lower()), entries, func(index: int) -> void:
		if index == 0 and have:
			Game.add_item(offer.want, -1)
			Game.add_item(offer.give, 1)
			Game.life.trade(pet.data)
			Game.play("buy")
			hud.toast("You got: " + Game.item_name(offer.give))
			_say(pet, "Both happy! That is how it should flow.")
		else:
			_say(pet, "Then another time."))


#endregion
#region The water gun


func _at_gun() -> bool:
	return _gun != null and player.position.distance_to(GUN_AT) < 1.3


func _aim(delta: float) -> void:
	Game.life.tick(delta, Game.area)
	var turn := Input.get_vector("left", "right", "up", "down")
	_gun_yaw -= turn.x * delta * 1.6
	_gun_pitch = clampf(_gun_pitch - turn.y * delta * 0.8, 0.0, 0.9)
	_gun.rotation.y = _gun_yaw
	_gun.get_child(0).rotation.x = -_gun_pitch
	var way := Vector3(sin(_gun_yaw), 0, cos(_gun_yaw))
	player.position = GUN_AT - way * 0.75 + Vector3(way.z, 0, -way.x) * 0.3
	player.turn_to(_gun_yaw)
	player.move(Vector2.ZERO, 0.0, delta)
	_camera_yaw = lerp_angle(_camera_yaw, _gun_yaw + PI + 0.45, minf(delta * 6.0, 1.0))
	if Input.is_action_just_pressed("stroke"):
		mode = Mode.PLAY
		return
	if not Input.is_action_pressed("act"):
		return
	var from := GUN_AT + Vector3.UP * 0.85 + way * 0.7
	var speed := (way * cos(_gun_pitch) + Vector3.UP * sin(_gun_pitch)) * 8.0
	if fmod(_clock, 0.04) < delta:
		effects.stream("drop", from, speed, 0.95, 0.2)
	if fmod(_clock, 0.35) < delta:
		Game.play("splash", 1.8, -12.0)
	for i in range(1, 16):
		var t := i * 0.1
		var at := from + speed * t + Vector3.DOWN * 3.0 * t * t
		for pet in pets:
			if pet.position.distance_squared_to(at - Vector3.UP * 0.35) < 0.6:
				pet.spray()
		if at.y < -0.3:
			break


## The answer, a moment later.
func splashed_back(pet: Puddling, answer: String) -> void:
	if player.position.distance_to(pet.position) > 12.0:
		return
	Game.play("splash", 1.2 if answer == "giggle" else 0.8)
	effects.emit("drop", player.position + Vector3.UP * 0.7, 14 if answer == "angry" else 8, 0.3, Vector3.UP * 2.0, 0.8, 0.2)
	if answer == "angry":
		_shake = Vector3(0.06, 0.05, 0)
		get_tree().create_timer(0.12).timeout.connect(func() -> void: _shake = Vector3.ZERO)
		hud.toast("%s got you, and meant it!" % pet.data.name)
	else:
		hud.toast("%s got you! Hihi!" % pet.data.name)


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
		if not info.has("price"):
			continue # Only by trading.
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


func open_start() -> void:
	hud.selected = 0
	_open("Puddling Garden", [
		{ "id": "help", "text": "How to play" },
		{ "id": "reflections", "text": "Reflections", "right": "on" if Game.reflections else "off", "note": "Water mirrors the area. Costs some speed." },
		{ "id": "speed", "text": "Speed display", "right": "on" if hud.show_speed else "off", "note": "How long the console works on each picture." },
	], _choose_start)


func _choose_start(entry: Dictionary) -> void:
	match entry.id:
		"help": open_help()
		"reflections":
			Game.reflections = not Game.reflections
			_show_reflections()
			Game.save_game()
		"speed": hud.show_speed = not hud.show_speed


func _show_reflections() -> void:
	if area.has_node("Reflections"):
		area.get_node("Reflections").visible = Game.reflections


func open_help() -> void:
	mode = Mode.MENU
	hud.hint = ""
	hud.open_text("How to play", [
		"D-pad or nub: walk     L / R: turn the camera",
		"X: talk, pick up, use     O: stroke     Square: bag",
		"Triangle: talk, or look at everybody     Select: build, move",
		"What they eat decides which land they raise.",
		"Ask how they are, give gifts, trade up from a pebble.",
		"Play the piano with somebody, and see what happens.",
		"The young learn to swim in any pool. The pad takes",
		"you elsewhere. The village waits when you are away.",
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
	_coins.append(add_mesh(self, "coin"))
	_place_coin(_coins[-1])


func _place_coin(coin: Node3D) -> void:
	coin.position = area.coin_point()
	coin.position.y = area.height_at(coin.position) + 0.35


## Coins get out of the way of what is built, grows or is put there.
func _clear_coins(tile: int) -> void:
	if area is not IsleArea or Game.life.thing(tile).is_empty():
		return
	for coin in _coins:
		if Game.life.tile_at(coin.position) == tile:
			_place_coin(coin)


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
	if _look_at.is_finite():
		focus = _look_at + Vector3.UP * 0.6
	elif _partner and is_instance_valid(_partner) and mode == Mode.MENU:
		# Both in the picture, above the box with the text.
		focus = (player.position + _partner.global_position) * 0.5 + Vector3.UP * 0.2
		distance = 2.9
		height = 1.9
		var side := _partner.global_position - player.position
		if side.length_squared() > 0.1:
			_camera_yaw = lerp_angle(_camera_yaw, atan2(side.x, side.z) + (PI / 2 if sin(_camera_yaw - atan2(side.x, side.z)) > 0.0 else -PI / 2), minf(delta * 5.0, 1.0))
	_camera_at = focus if now else _camera_at.lerp(focus, minf(delta * 8.0, 1.0))
	var at := _camera_at + Vector3(sin(_camera_yaw), 0, cos(_camera_yaw)) * distance + Vector3.UP * (height - 0.75)
	# Comes closer rather than looking from inside of a tree.
	var back := at - _camera_at
	var length := back.length()
	var wanted := 1.0
	for i in range(0, area.crowns.size(), 4):
		var crown := Vector3(area.crowns[i], area.crowns[i + 1], area.crowns[i + 2])
		var reach := area.crowns[i + 3] + 0.3
		if at.distance_squared_to(crown) < reach * reach:
			var along := (crown - _camera_at).dot(back) / length
			var side := (crown - _camera_at).length_squared() - along * along
			wanted = minf(wanted, maxf((along - sqrt(maxf(reach * reach - side, 0.0))) / length, 0.3))
	_camera_reach = wanted if now else move_toward(_camera_reach, wanted, delta * 3.0)
	at = _camera_at + back * _camera_reach
	at.y = maxf(at.y, area.height_at(at) + 0.5)
	if small:
		var flat := Vector2(at.x, at.z).limit_length(5.2)
		at = Vector3(flat.x, at.y, flat.y)
	if Vector2(at.x - _camera_at.x, at.z - _camera_at.z).length() < 0.2:
		# Not straight from above, it would turn wildly.
		at += Vector3(sin(_camera_yaw), 0, cos(_camera_yaw)) * 0.4
	if area is IsleArea:
		(area as IsleArea).clear_view(at, _camera_at, 1.0 if now else delta)
	_camera.look_at_from_position(at + _shake * 1.5, _camera_at + Vector3.UP * 0.15 + _shake * 0.5)


#endregion
