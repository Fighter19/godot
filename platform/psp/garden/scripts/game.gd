extends Node
## What outlives the areas: coins, items, the pets' data and the save file.

signal changed

const SAVE_PATH := "user://garden.json"
const AREAS := ["meadow", "park", "night", "shop"]
const AREA_NAMES := { "meadow": "Aqua Meadow", "park": "Splash Park", "night": "Aurora Hollow", "shop": "Bubble Shop" }
const AREA_NOTES := {
	"meadow": "Green hills and a waterfall", "park": "Pools and the great slide",
	"night": "Hot springs below the aurora", "shop": "Snacks, toys and eggs",
}
const MAX_PETS := 6
const NAMES := ["Pip", "Momo", "Bibi", "Lulu", "Taro", "Nemi", "Coco", "Fizz", "Olli", "Suki"]
const COLORS := ["5cc8ff", "8ee35a", "ff9ac6", "ffd35a", "b79bff", "ff9d6b", "6fe8d2"]
# icon: the cell in textures/icons.png.
const ITEMS := {
	"berry": { "name": "Twin Berry", "price": 5, "icon": 0, "food": 30.0, "note": "A snack. Pets run to it." },
	"melon": { "name": "Lime Melon", "price": 12, "icon": 1, "food": 55.0, "note": "Filling, and good for swimming." },
	"cake": { "name": "Cloud Cake", "price": 20, "icon": 2, "food": 45.0, "note": "Makes any pet happy." },
	"soap": { "name": "Bubble Soap", "price": 10, "icon": 3, "note": "Washes a pet at once." },
	"float_ring": { "name": "Swim Ring", "price": 30, "icon": 4, "wear": "ring", "note": "Beginners learn faster with it." },
	"ball": { "name": "Beach Ball", "price": 25, "icon": 5, "note": "Pets like to kick it around." },
	"hat": { "name": "Sun Hat", "price": 40, "icon": 6, "wear": "hat", "note": "For stylish pets." },
	"crown": { "name": "Tiny Crown", "price": 150, "icon": 13, "wear": "hat", "note": "For the king of the pool." },
	"egg": { "name": "Puddling Egg", "price": 60, "icon": 7, "note": "Keep it company until it hatches." },
}

var coins := 25
var bag := { "berry": 3, "float_ring": 1 }
var pets: Array[Dictionary] = []
var area := "meadow"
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
		pets = [new_pet(0), new_pet(1)]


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


func new_pet(index: int) -> Dictionary:
	return {
		"name": NAMES[index % NAMES.size()], "color": COLORS[index % COLORS.size()], "area": area, "egg": 0.0,
		"swim": 0.0, "food": 70.0, "clean": 60.0, "mood": 60.0, "bond": 0.0, "size": 0.8, "ring": "", "hat": "", "slides": 0,
	}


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


func save_game() -> void:
	var file := FileAccess.open(SAVE_PATH, FileAccess.WRITE)
	if file:
		file.store_string(JSON.stringify({ "version": 1, "coins": coins, "bag": bag, "pets": pets, "area": area }))


func load_game() -> bool:
	if not FileAccess.file_exists(SAVE_PATH):
		return false
	var data: Variant = JSON.parse_string(FileAccess.get_file_as_string(SAVE_PATH))
	if data is not Dictionary or data.get("pets", []).is_empty():
		return false
	coins = int(data.coins)
	bag.clear()
	for item: String in data.bag:
		if ITEMS.has(item):
			bag[item] = int(data.bag[item])
	area = data.area if data.area in AREAS else "meadow"
	pets.clear()
	for saved: Dictionary in data.pets:
		var pet := new_pet(pets.size())
		pet.merge(saved, true)
		pets.append(pet)
	return true


## 0: sinks like a stone, 5: a champion.
static func swim_level(pet: Dictionary) -> int:
	return mini(int(pet.swim / 20.0), 5)
