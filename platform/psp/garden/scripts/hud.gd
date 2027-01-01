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
var clock := "":
	set(value):
		if value != clock:
			clock = value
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
var _sheet := 0 # Which page about a creature.
var _speaker := {}
var _speech := PackedStringArray()
var _whisper := ""
var _whisperer := {}
var _whisper_time := 0.0
var _done := Callable()
var _repeat := 0.0
var show_speed := false:
	set(value):
		show_speed = value
		_speed = ""
		_page.queue_redraw()
var _speed := ""
var _speed_sum := Vector3.ZERO # Milliseconds of CPU, waiting for the GE, and frames.
var _speed_time := 0.0


func _init() -> void:
	# Every size has its own sheet of glyphs. Claim them while memory is in one piece, and use no other sizes.
	for size: int in [12, 13, 14, 18]:
		_font.get_string_size("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789", HORIZONTAL_ALIGNMENT_LEFT, -1, size)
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


## Something said nearby, not to the player.
func whisper(who: Dictionary, text: String) -> void:
	_whisperer = who
	_whisper = text
	_whisper_time = 3.0 + text.length() * 0.035
	_page.queue_redraw()


## A conversation. entries are the answers one can give.
func open_talk(speaker: Dictionary, text: String, entries: Array, done: Callable) -> void:
	_speaker = speaker
	_speech = _wrap(text, 268 if entries.size() > 1 else 420, 13)
	_entries = entries
	selected = clampi(selected, 0, entries.size() - 1)
	_whisper_time = 0.0
	_open(done)


func _wrap(text: String, width: float, size: int) -> PackedStringArray:
	var lines: PackedStringArray = []
	var line := ""
	for word in text.split(" ", false):
		var longer := line + " " + word if line else word
		if _font.get_string_size(longer, HORIZONTAL_ALIGNMENT_LEFT, -1, size).x > width:
			lines.append(line)
			line = word
		else:
			line = longer
	lines.append(line)
	return lines


func is_open() -> bool:
	return _done.is_valid()


## entries: dictionaries with text, note, icon, right, coin and off. done gets an index, or -1.
func open_menu(title: String, entries: Array, done: Callable) -> void:
	_speaker = {}
	_title = title
	_entries = entries
	selected = clampi(selected, 0, entries.size() - 1)
	_open(done)


func open_status(pets: Array[Dictionary], index: int, done: Callable) -> void:
	_speaker = {}
	_pets = pets
	_sheet = 0
	selected = index
	_open(done)


func open_text(title: String, lines: Array, done: Callable) -> void:
	_speaker = {}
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
	_speaker = {}
	Game.play("select" if index >= 0 else "cancel")
	_page.queue_redraw()
	done.call(index)


## Averages of a second, as drawing this takes time itself.
func _measure(delta: float) -> void:
	_speed_time += delta
	_speed_sum.z += 1.0
	if Engine.has_singleton("PSP"):
		var console := Engine.get_singleton("PSP")
		_speed_sum.x += console.get_cpu_usec() / 1000.0
		_speed_sum.y += console.get_ge_wait_usec() / 1000.0
	if _speed_time >= 1.0:
		_speed = "%.0f FPS   CPU %.1f ms   GPU +%.1f ms" % [_speed_sum.z / _speed_time, _speed_sum.x / _speed_sum.z, _speed_sum.y / _speed_sum.z]
		_speed_time = 0.0
		_speed_sum = Vector3.ZERO
		_page.queue_redraw()


func _process(delta: float) -> void:
	if show_speed:
		_measure(delta)
	if _toast_time > 0.0:
		_toast_time -= delta
		if _toast_time <= 0.0:
			_page.queue_redraw()
	if _whisper_time > 0.0:
		_whisper_time -= delta
		if _whisper_time <= 0.0:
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
	if not _pets.is_empty():
		var turn := int(Input.is_action_just_pressed("right")) - int(Input.is_action_just_pressed("left"))
		if turn:
			_sheet = posmod(_sheet + turn, 3)
			Game.play("select", 1.2, -6.0)
			_page.queue_redraw()
			return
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
	_icon(8, Vector2(WIDTH - width - 4, 12), 20)
	_text(Vector2(WIDTH - width + 20, 26), coins, 14)
	if clock and not is_open():
		_page.draw_style_box(_panel, Rect2(8, 8, 118, 26))
		_text(Vector2(20, 26), clock, 13)

	if show_speed:
		_page.draw_style_box(_dark, Rect2(132, 8, 252, 26))
		_text(Vector2(144, 26), _speed, 12)
	if _toast_time > 0.0:
		width = _font.get_string_size(_toast, HORIZONTAL_ALIGNMENT_LEFT, -1, 13).x + 28
		_page.draw_style_box(_green, Rect2((WIDTH - width) / 2, 40 if not is_open() else 8, width, 26))
		_text(Vector2((WIDTH - width) / 2 + 14, 58 if not is_open() else 26), _toast)
	if _whisper_time > 0.0 and not is_open():
		var lines := _wrap(_whisper, 330, 12)
		var top := HEIGHT - (56.0 if hint else 22.0) - lines.size() * 15
		_page.draw_style_box(_dark, Rect2(60, top, 360, lines.size() * 15 + 12))
		_text(Vector2(8 + 60, top - 3), _whisperer.name, 12, Color(_whisperer.color).lightened(0.4))
		for i in lines.size():
			_text(Vector2(74, top + 17 + i * 15), lines[i], 12)
	if hint:
		width = _font.get_string_size(hint, HORIZONTAL_ALIGNMENT_LEFT, -1, 13).x + 28
		_page.draw_style_box(_dark, Rect2((WIDTH - width) / 2, HEIGHT - 36, width, 26))
		_text(Vector2((WIDTH - width) / 2 + 14, HEIGHT - 18), hint)
	if not is_open():
		return
	if not _speaker.is_empty():
		_draw_talk()
	elif not _entries.is_empty():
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
		_text(Vector2(200, y + 19), right, 14 if right.length() < 14 else 12, tint, 152 if entry.has("coin") else 170, HORIZONTAL_ALIGNMENT_RIGHT)
		if entry.has("coin"):
			_icon(8, Vector2(356, y + 5), 18, tint)
	_text(Vector2(108, 238), _entries[selected].note, 12)


func _draw_talk() -> void:
	var rows := mini(_entries.size(), 5)
	var many := _entries.size() > 1
	var height := maxf(34.0 + _speech.size() * 17.0, 24.0 + rows * 19.0 if many else 0.0)
	var top := HEIGHT - height - 8
	_page.draw_style_box(_panel, Rect2(10, top, 460, height))
	_page.draw_circle(Vector2(30, top + 16), 7, Color(_speaker.color))
	_text(Vector2(42, top + 21), _speaker.name, 14)
	var known: String = Game.life.title(_speaker) if _speaker.has("genes") else _speaker.get("role", "")
	_text(Vector2(46 + _font.get_string_size(_speaker.name, HORIZONTAL_ALIGNMENT_LEFT, -1, 14).x, top + 21), known, 12, Color(0.85, 0.97, 1.0))
	for i in _speech.size():
		_text(Vector2(24, top + 41 + i * 17), _speech[i])
	if not many:
		_text(Vector2(440, top + height - 9), "X", 12, Color(0.8, 1.0, 0.6))
		return
	var first := clampi(selected - 2, 0, maxi(_entries.size() - 5, 0))
	for row in rows:
		var entry: Dictionary = _entries[first + row]
		var y := top + 12 + row * 19
		if first + row == selected:
			_page.draw_style_box(_green, Rect2(302, y - 2, 162, 21))
		_text(Vector2(312, y + 13), entry.text, 12, Color(1, 1, 1, 0.55) if entry.get("off", false) else Color.WHITE)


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
	elif _sheet == 0:
		_text(Vector2(110, 86), "%s, %d days old. Inside: %s." % [Game.life.STAGES[pet.stage], int(pet.age), GardenTalk.weather(pet)], 12, Color(0.85, 0.97, 1.0))
		_bar(Vector2(110, 94), "Mood", pet.mood / 100.0, Color(1, 0.45, 0.65))
		_bar(Vector2(110, 111), "Tummy", pet.food / 100.0, Color(1, 0.65, 0.2))
		_bar(Vector2(110, 128), "Clean", pet.clean / 100.0, Color(0.5, 0.95, 1))
		_bar(Vector2(110, 145), "Company", pet.company / 100.0, Color(0.7, 0.75, 1))
		_bar(Vector2(110, 162), "Worries", pet.stress / 100.0, Color(0.62, 0.5, 0.95))
		_bar(Vector2(110, 179), "Friendship", pet.bond / 100.0, Color(1, 0.85, 0.3))
		var level := Game.swim_level(pet)
		_bar(Vector2(110, 196), "Swimming", 1.0 if level == 5 else fmod(pet.swim, 20.0) / 20.0, Color(0.55, 0.95, 0.35))
		_text(Vector2(348, 206), str(level), 12)
	elif _sheet == 1:
		_draw_life(pet)
	else:
		_draw_circle_of_friends(pet)
	_text(Vector2(110, 238), "%d of %d   Up / Down: next   Left / Right: more" % [selected + 1, _pets.size()], 12)


## Some things one only learns about friends.
func _draw_life(pet: Dictionary) -> void:
	var life := Game.life
	var lines: Array[String] = []
	if pet.role:
		lines.append("Role: %s, %s%s" % [pet.role, life.rank(life.skill(pet, pet.role)), " (junior)" if pet.senior else ""])
	elif pet.stage == 0:
		lines.append("Too young for a role")
	if pet.hobby:
		lines.append("Hobby: %s, %s" % [pet.hobby, life.rank(life.skill(pet, pet.hobby))])
	lines.append("Dream: " + life.GOALS[pet.goal].trim_prefix("to "))
	lines.append("   %s" % ("It came true!" if pet.reached else "%d %% there" % int(minf(life.goal_progress(pet), 1.0) * 100)))
	lines.append("Fear: " + (life.FEARS[pet.fear] if pet.bond >= 15.0 or pet.stage == 0 else "? (not close enough yet)"))
	lines.append("Loves: " + (Game.item_name(pet.likes) if pet.bond >= 10.0 else "?"))
	for mind: String in pet.minds:
		if pet.bond < 25.0:
			lines.append("There is more to know about %s." % pet.name)
			break
		var info: Dictionary = life.MINDS[mind]
		for line in _wrap("%s. %s Helps: %s" % [info.name, info.about, info.helps], 262, 12):
			lines.append(line)
	for i in mini(lines.size(), 9):
		_text(Vector2(110, 88 + i * 16), lines[i], 12)


func _draw_circle_of_friends(pet: Dictionary) -> void:
	var life := Game.life
	var known := life.people.filter(func(o: Dictionary) -> bool: return pet.bonds.has(o.id))
	known.sort_custom(func(a: Dictionary, b: Dictionary) -> bool: return pet.bonds[a.id] > pet.bonds[b.id])
	for i in mini(known.size(), 4):
		var felt: float = pet.bonds[known[i].id]
		_page.draw_circle(Vector2(117, 85 + i * 17), 5, Color(known[i].color))
		var what: String = "partner" if pet.partner == known[i].id else ("crush" if pet.crush == known[i].id and pet.bond > 20.0 else ("close friend" if felt > 60.0 else ("friend" if felt > 25.0 else ("trouble" if felt < -15.0 else "knows"))))
		_text(Vector2(128, 90 + i * 17), known[i].name, 12)
		_text(Vector2(200, 90 + i * 17), what, 12)
		_page.draw_rect(Rect2(290, 81 + i * 17, 84, 9), Color(0, 0.15, 0.35, 0.6))
		_page.draw_rect(Rect2(332, 82 + i * 17, 41 * felt / 100.0, 7), Color(1, 0.5, 0.65) if felt > 0.0 else Color(0.45, 0.5, 0.75))
	if known.is_empty():
		_text(Vector2(110, 90), "Knows nobody yet.", 12)
	_text(Vector2(110, 166), "Known for:", 12, Color(0.85, 0.97, 1.0))
	var feats: Array = pet.feats.slice(-3)
	if feats.is_empty():
		feats = ["A life still to be written"]
	for i in feats.size():
		_text(Vector2(118, 182 + i * 15), "%s" % feats[i], 12, Color.WHITE, 262)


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
