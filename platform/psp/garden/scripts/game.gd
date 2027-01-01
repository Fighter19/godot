extends Node
## What outlives the areas: coins, items, the pets' data and the save file.

signal changed

const SAVE_PATH := "user://garden.json"
const AREAS := ["isle", "meadow", "park", "night", "shop"]
const AREA_NAMES := { "isle": "Sprout Isle", "meadow": "Aqua Meadow", "park": "Splash Park", "night": "Aurora Hollow", "shop": "Bubble Shop" }
const AREA_NOTES := {
	"isle": "The village. It grows.", "meadow": "Green hills and a waterfall", "park": "Pools, the great slide, a water gun",
	"night": "Hot springs below the aurora", "shop": "Snacks, toys and eggs",
}
# icon: the cell in textures/icons.png.
const ITEMS := {
	"berry": { "name": "Twin Berry", "price": 5, "icon": 0, "food": 30.0, "note": "A snack. Pets run to it." },
	"melon": { "name": "Lime Melon", "price": 12, "icon": 1, "food": 55.0, "note": "Filling, and good for swimming." },
	"cake": { "name": "Cloud Cake", "price": 20, "icon": 2, "food": 45.0, "note": "Makes any pet happy." },
	"soap": { "name": "Bubble Soap", "price": 10, "icon": 3, "note": "Washes a pet at once." },
	"float_ring": { "name": "Swim Ring", "price": 30, "icon": 4, "wear": "ring", "note": "Beginners learn faster with it." },
	"ball": { "name": "Beach Ball", "price": 25, "icon": 5, "note": "Pets like to kick it around." },
	"hat": { "name": "Sun Hat", "price": 40, "icon": 6, "wear": "hat", "note": "For stylish pets." },
	"crown": { "name": "Tiny Crown", "price": 150, "icon": 13, "wear": "hat", "note": "For whoever rules the pool." },
	"egg": { "name": "Puddling Egg", "price": 60, "icon": 7, "note": "Keep it company until it hatches." },
	"glowcap": { "name": "Glowcap", "price": 14, "icon": 16, "food": 40.0, "note": "Who eats these raises glowing groves." },
	"pepper": { "name": "Ember Pepper", "price": 14, "icon": 17, "food": 40.0, "note": "Hot! Makes land of warm rock." },
	"plush": { "name": "Plush Bear", "price": 80, "icon": 30, "note": "Calms storms inside." },
	"pebble": { "name": "Smooth Pebble", "icon": 18, "note": "Worthless. Or is it? Try to trade it." },
	"shell": { "name": "Shell", "icon": 21, "note": "Listen, the sea!" },
	"fluff": { "name": "Fluff", "icon": 23, "note": "Soft and light." },
	"chisel": { "name": "Chisel", "icon": 25, "note": "For somebody with an eye for stone." },
	"song": { "name": "Song Sheet", "icon": 26, "note": "For somebody with music inside." },
	"lens": { "name": "Star Lens", "icon": 27, "note": "Shows stars nobody has seen." },
	"trowel": { "name": "Trowel", "icon": 28, "note": "For green fingers." },
	"cookbook": { "name": "Cookbook", "icon": 29, "note": "Turns cooking into an art." },
	"pearl": { "name": "Pearl", "icon": 31, "note": "Gives the courage to tell somebody." },
}

var reflections := true
var coins := 25
var bag := { "berry": 3, "float_ring": 1 }
var life := VillageLife.new()
var pets := life.people
var area := "isle"
var farewells := [] # Funerals wait for the player.
var news := [] # To be shown, one after the other.
var muted := false

var _sounds := {}
var _players: Array[AudioStreamPlayer] = []
var _music := AudioStreamPlayer.new()
var _next_player := 0


func _init() -> void:
	_add_action("left", [KEY_A, KEY_LEFT], JOY_BUTTON_DPAD_LEFT, JOY_AXIS_LEFT_X, -1.0)
	_add_action("right", [KEY_D, KEY_RIGHT], JOY_BUTTON_DPAD_RIGHT, JOY_AXIS_LEFT_X, 1.0)
	_add_action("up", [KEY_W, KEY_UP], JOY_BUTTON_DPAD_UP, JOY_AXIS_LEFT_Y, -1.0)
	_add_action("down", [KEY_S, KEY_DOWN], JOY_BUTTON_DPAD_DOWN, JOY_AXIS_LEFT_Y, 1.0)
	_add_action("act", [KEY_SPACE, KEY_ENTER], JOY_BUTTON_A)
	_add_action("stroke", [KEY_F, KEY_ESCAPE], JOY_BUTTON_B)
	_add_action("bag", [KEY_E], JOY_BUTTON_X)
	_add_action("status", [KEY_TAB], JOY_BUTTON_Y)
	_add_action("turn_left", [KEY_Q], JOY_BUTTON_LEFT_SHOULDER)
	_add_action("turn_right", [KEY_R], JOY_BUTTON_RIGHT_SHOULDER)
	_add_action("help", [KEY_H], JOY_BUTTON_START)
	_add_action("build", [KEY_B], JOY_BUTTON_BACK)


func _add_action(action: String, keys: Array, button: JoyButton, axis := JOY_AXIS_INVALID, direction := 0.0) -> void:
	InputMap.add_action(action, 0.35)
	for key: Key in keys:
		var event := InputEventKey.new()
		event.physical_keycode = key
		InputMap.action_add_event(action, event)
	var pressed := InputEventJoypadButton.new()
	pressed.device = -1
	pressed.button_index = button
	InputMap.action_add_event(action, pressed)
	if axis != JOY_AXIS_INVALID:
		var motion := InputEventJoypadMotion.new()
		motion.device = -1
		motion.axis = axis
		motion.axis_value = direction
		InputMap.action_add_event(action, motion)


func _ready() -> void:
	for sound in ["coin", "select", "cancel", "buy", "chirp", "sad", "munch", "splash", "levelup", "teleport", "arrive"]:
		_sounds[sound] = load("res://sounds/%s.wav" % sound)
	for i in 5:
		var player := AudioStreamPlayer.new()
		add_child(player)
		_players.append(player)
	_music.volume_db = -9.0
	add_child(_music)
	if not load_game():
		life.start()
		pets.append_array([life.new_person(0), life.new_person(1), life.new_person(2)])
	life.happened.connect(func(text: String, important: bool) -> void:
		if important or (area == "isle" and news.size() < 2):
			news.append(text))
	life.funeral_starts.connect(func(record: Dictionary) -> void: farewells.append(record))


func play(sound: String, pitch := 1.0, volume := 0.0) -> void:
	var player := _players[_next_player]
	_next_player = (_next_player + 1) % _players.size()
	player.stream = _sounds[sound]
	player.pitch_scale = pitch
	player.volume_db = volume - 4.0
	player.play()


func play_music(stream: AudioStream) -> void:
	if stream != _music.stream or not _music.playing:
		_music.stream = stream
		_music.play()


func item_name(item: String) -> String:
	return ITEMS[item].name if ITEMS.has(item) else item.capitalize()


func pets_in(where: String) -> Array[Dictionary]:
	return pets.filter(func(pet: Dictionary) -> bool: return pet.area == where)


func add_coins(amount: int) -> void:
	coins += amount
	changed.emit()


func add_item(item: String, amount: int) -> void:
	bag[item] = bag.get(item, 0) + amount
	if bag[item] <= 0:
		bag.erase(item)
	changed.emit()


func buy(item: String) -> bool:
	var price: int = ITEMS[item].price
	if coins < price:
		play("cancel")
		return false
	play("buy")
	add_coins(-price)
	add_item(item, 1)
	save_game()
	return true


## The battery may die while this writes. So the new file gets its name once it is complete, and the last one stays.
func save_game() -> void:
	var file := FileAccess.open(SAVE_PATH + ".new", FileAccess.WRITE)
	if file:
		var complete := file.store_string(JSON.stringify({ "version": 2, "reflections": reflections, "coins": coins, "bag": bag, "pets": pets, "area": area, "village": life.to_data(),
			"farewells": farewells, "played": Time.get_unix_time_from_system() }))
		file.flush()
		complete = complete and file.get_error() == OK
		file.close()
		if not complete:
			return # The Memory Stick is full.
		if FileAccess.file_exists(SAVE_PATH):
			if FileAccess.file_exists(SAVE_PATH + ".old"):
				DirAccess.remove_absolute(SAVE_PATH + ".old")
			DirAccess.rename_absolute(SAVE_PATH, SAVE_PATH + ".old")
		DirAccess.rename_absolute(SAVE_PATH + ".new", SAVE_PATH)


func load_game() -> bool:
	var data: Variant = null
	for path: String in [SAVE_PATH, SAVE_PATH + ".new", SAVE_PATH + ".old"]:
		if FileAccess.file_exists(path):
			data = JSON.parse_string(FileAccess.get_file_as_string(path))
			if data is Dictionary and not data.get("pets", []).is_empty():
				break
	if data is not Dictionary or data.get("pets", []).is_empty():
		return false
	coins = int(data.coins)
	reflections = data.get("reflections", true)
	bag.clear()
	for item: String in data.bag:
		if ITEMS.has(item):
			bag[item] = int(data.bag[item])
	area = data.area if data.area in AREAS else "isle"
	if data.has("village"):
		life.from_data(data.village)
	else:
		# From before there was a village. Everybody moves in.
		life.start()
		area = "isle"
		for pet: Dictionary in data.pets:
			pet.area = "isle"
	farewells = data.get("farewells", [])
	pets.clear()
	for saved: Dictionary in data.pets:
		pets.append(life.complete(saved))
	life.welcome_back((Time.get_unix_time_from_system() - data.get("played", 0.0)) / 3600.0)
	return true


## 0: sinks like a stone, 5: a champion.
static func swim_level(pet: Dictionary) -> int:
	return mini(int(pet.swim / 20.0), 5)
