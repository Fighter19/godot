class_name GardenHud
extends CanvasLayer
## Everything in 2D, drawn by one node. It only redraws when something changes.

const WIDTH := 480.0
const HEIGHT := 272.0
const ROWS := 5
const INK := Color(0.02, 0.2, 0.4)

var hint := "":
	set(value):
		if value != hint:
			hint = value
			_page.queue_redraw()
var fade := 0.0: # White, for the teleporter.
	set(value):
		fade = value
		_white.color.a = value
		_white.visible = value > 0.0
var loading := -1.0:
	set(value):
		loading = value
		_white.queue_redraw()
var glow := -1.0: # On the white screen, while a trip still loads.
	set(value):
		glow = value
		_white.queue_redraw()
var selected := 0

var _page := Control.new()
var _white := ColorRect.new()
var _font := ThemeDB.fallback_font
var _panel := _style("panel")
var _green := _style("panel_green")
var _dark := _style("panel_dark")
var _icons: Texture2D = load("res://textures/icons.png")
var _toast := ""
var _toast_time := 0.0
var _title := ""
var _entries := []
var _lines := []
var _pets: Array[Dictionary] = []
var _done := Callable()
var _repeat := 0.0


func _init() -> void:
	_page.size = Vector2(WIDTH, HEIGHT)
	_page.draw.connect(_draw_page)
	add_child(_page)
	_white.size = Vector2(WIDTH, HEIGHT)
	_white.color = Color(1, 1, 1, 0)
	_white.draw.connect(_draw_loading)
	add_child(_white)
	Game.changed.connect(_page.queue_redraw)


func _style(name: String) -> StyleBoxTexture:
	var style := StyleBoxTexture.new()
	style.texture = load("res://textures/%s.png" % name)
	style.set_texture_margin_all(12)
	return style


func toast(text: String) -> void:
	_toast = text
	_toast_time = 2.6
	_page.queue_redraw()


func is_open() -> bool:
	return _done.is_valid()


## entries: dictionaries with text, note, icon, right, coin and off. done gets an index, or -1.
func open_menu(title: String, entries: Array, done: Callable) -> void:
	_title = title
	_entries = entries
	selected = clampi(selected, 0, entries.size() - 1)
	_open(done)


func open_status(pets: Array[Dictionary], index: int, done: Callable) -> void:
	_pets = pets
	selected = index
	_open(done)


func open_text(title: String, lines: Array, done: Callable) -> void:
	_title = title
	_lines = lines
	_open(done)


func _open(done: Callable) -> void:
	_done = done
	_repeat = 0.3
	Game.play("select")
	_page.queue_redraw()


func _close(index: int) -> void:
	var done := _done
	_done = Callable()
	_entries = []
	_lines = []
	_pets = []
	Game.play("select" if index >= 0 else "cancel")
	_page.queue_redraw()
	done.call(index)


func _process(delta: float) -> void:
	if _toast_time > 0.0:
		_toast_time -= delta
		if _toast_time <= 0.0:
			_page.queue_redraw()
	if not is_open():
		return
	if _repeat > 0.2:
		# The press that opened it does not count.
		_repeat -= delta
		return
	if Input.is_action_just_pressed("stroke") or Input.is_action_just_pressed("bag") or Input.is_action_just_pressed("status") or Input.is_action_just_pressed("help"):
		_close(-1)
		return
	if Input.is_action_just_pressed("act"):
		_close(selected if not _entries.is_empty() else -1)
		return
	var count := maxi(_entries.size(), _pets.size())
	var step := int(Input.is_action_just_pressed("down") or Input.is_action_just_pressed("right")) - int(Input.is_action_just_pressed("up") or Input.is_action_just_pressed("left"))
	if step and count:
		selected = posmod(selected + step, count)
		Game.play("select", 1.2, -6.0)
		_page.queue_redraw()


func _text(at: Vector2, text: String, size := 13, color := Color.WHITE, width := -1.0, align := HORIZONTAL_ALIGNMENT_LEFT) -> void:
	if color == Color.WHITE:
		_page.draw_string(_font, at + Vector2.ONE, text, align, width, size, Color(0, 0.12, 0.3, 0.7))
	_page.draw_string(_font, at, text, align, width, size, color)


func _icon(index: int, at: Vector2, size := 24.0, tint := Color.WHITE) -> void:
	_page.draw_texture_rect_region(_icons, Rect2(at, Vector2(size, size)), Rect2(index % 8 * 32, index / 8 * 32, 32, 32), tint)


func _draw_page() -> void:
	# Coins.
	var coins := str(Game.coins)
	var width := 40.0 + _font.get_string_size(coins, HORIZONTAL_ALIGNMENT_LEFT, -1, 14).x
	_page.draw_style_box(_panel, Rect2(WIDTH - width - 8, 8, width, 26))
	_icon(8, Vector2(WIDTH - width - 4, 11), 20)
	_text(Vector2(WIDTH - width + 20, 26), coins, 14)

	if _toast_time > 0.0:
		width = _font.get_string_size(_toast, HORIZONTAL_ALIGNMENT_LEFT, -1, 13).x + 28
		_page.draw_style_box(_green, Rect2((WIDTH - width) / 2, 40 if not is_open() else 8, width, 26))
		_text(Vector2((WIDTH - width) / 2 + 14, 58 if not is_open() else 26), _toast)
	if hint:
		width = _font.get_string_size(hint, HORIZONTAL_ALIGNMENT_LEFT, -1, 13).x + 28
		_page.draw_style_box(_dark, Rect2((WIDTH - width) / 2, HEIGHT - 36, width, 26))
		_text(Vector2((WIDTH - width) / 2 + 14, HEIGHT - 18), hint)
	if not is_open():
		return
	if not _entries.is_empty():
		_draw_menu()
	elif not _pets.is_empty():
		_draw_pet(_pets[selected])
	else:
		_page.draw_style_box(_panel, Rect2(50, 34, 380, 214))
		_text(Vector2(70, 60), _title, 18)
		for i in _lines.size():
			_text(Vector2(70, 86 + i * 19), _lines[i])


func _draw_menu() -> void:
	_page.draw_style_box(_panel, Rect2(90, 38, 300, 214))
	_text(Vector2(108, 62), _title, 18)
	var first := clampi(selected - ROWS / 2, 0, maxi(_entries.size() - ROWS, 0))
	for row in mini(ROWS, _entries.size()):
		var entry: Dictionary = _entries[first + row]
		var y := 72.0 + row * 29
		if first + row == selected:
			_page.draw_style_box(_green, Rect2(100, y, 280, 28))
		var tint := Color(1, 1, 1, 0.55) if entry.get("off", false) else Color.WHITE
		if entry.has("icon"):
			_icon(entry.icon, Vector2(108, y + 2), 24, tint)
		_text(Vector2(140 if entry.has("icon") else 114, y + 19), entry.text, 14, tint)
		var right: String = entry.get("right", "")
		_text(Vector2(270, y + 19), right, 14, tint, 82 if entry.has("coin") else 100, HORIZONTAL_ALIGNMENT_RIGHT)
		if entry.has("coin"):
			_icon(8, Vector2(356, y + 5), 18, tint)
	_text(Vector2(108, 238), _entries[selected].note, 12)


func _bar(at: Vector2, label: String, value: float, color: Color) -> void:
	_text(at + Vector2(0, 10), label, 12)
	_page.draw_rect(Rect2(at + Vector2(84, 0), Vector2(150, 12)), Color(0, 0.15, 0.35, 0.6))
	_page.draw_rect(Rect2(at + Vector2(85, 1), Vector2(148 * clampf(value, 0, 1), 10)), color)
	_page.draw_rect(Rect2(at + Vector2(85, 1), Vector2(148 * clampf(value, 0, 1), 4)), Color(1, 1, 1, 0.35))


func _draw_pet(pet: Dictionary) -> void:
	_page.draw_style_box(_panel, Rect2(90, 38, 300, 214))
	_page.draw_circle(Vector2(118, 62), 9, Color(pet.color))
	_text(Vector2(134, 68), pet.name, 18)
	_text(Vector2(250, 67), Game.AREA_NAMES[pet.area], 12, Color.WHITE, 124, HORIZONTAL_ALIGNMENT_RIGHT)
	if pet.egg > 0.0:
		_text(Vector2(110, 110), "Still an egg. Stay close and keep it warm.")
		_bar(Vector2(110, 130), "Hatching", pet.egg / Puddling.HATCH_SECONDS, Color(1, 0.8, 0.3))
	else:
		_bar(Vector2(110, 82), "Mood", pet.mood / 100.0, Color(1, 0.45, 0.65))
		_bar(Vector2(110, 101), "Tummy", pet.food / 100.0, Color(1, 0.65, 0.2))
		_bar(Vector2(110, 120), "Clean", pet.clean / 100.0, Color(0.5, 0.95, 1))
		_bar(Vector2(110, 139), "Friendship", pet.bond / 100.0, Color(1, 0.85, 0.3))
		var level := Game.swim_level(pet)
		_bar(Vector2(110, 164), "Swimming", 1.0 if level == 5 else fmod(pet.swim, 20.0) / 20.0, Color(0.55, 0.95, 0.35))
		_text(Vector2(110, 196), "%s, level %d" % [Puddling.SWIM_NAMES[level], level], 14)
		_text(Vector2(250, 196), "Slides: %d" % pet.slides, 12, Color.WHITE, 124, HORIZONTAL_ALIGNMENT_RIGHT)
	_text(Vector2(110, 238), "%d of %d   Up / Down: next" % [selected + 1, _pets.size()], 12)


func _draw_loading() -> void:
	if glow >= 0.0:
		for i in 12:
			var a := TAU * i / 12.0 + glow * 9.0
			var at := Vector2(WIDTH, HEIGHT) / 2 + Vector2(cos(a), sin(a)) * (26.0 + 8.0 * sin(glow * 20.0 + i))
			_white.draw_circle(at, 3.0 + 2.0 * sin(glow * 25.0 + i * 0.5), Color(0.35, 0.8, 1.0, 0.7))
	if loading >= 0.0:
		_white.draw_rect(Rect2(140, 150, 200, 8), Color(0.75, 0.9, 1.0))
		_white.draw_rect(Rect2(140, 150, 200 * loading, 8), Color(0.2, 0.65, 0.95))
		_white.draw_string(_font, Vector2(140, 138), "Puddling Garden", HORIZONTAL_ALIGNMENT_CENTER, 200, 18, INK)
