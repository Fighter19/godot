extends Node2D

const SAVE_PATH := "user://save.cfg"
const MAX_CRATES := 12

var starts := 0
var status_time := 0.0


func _ready() -> void:
	$MiniSprite.texture = $MiniView.get_texture()
	$Music.stream.loop = true

	var save := ConfigFile.new()
	save.load(SAVE_PATH) # Fails on the first start.
	starts = save.get_value("game", "starts", 0) + 1
	save.set_value("game", "starts", starts)
	var error := save.save(SAVE_PATH)
	print("PSP sample: start ", starts, ", save: ", error_string(error))

	for i in 5:
		add_crate(Vector2(200 + i * 26, 120 - i * 25))


func _process(delta: float) -> void:
	$MiniView/Spinner.rotation += delta * 2.0
	status_time -= delta
	if status_time <= 0.0:
		status_time = 0.5
		var free_kib: int = OS.get_memory_info()["free"] / 1024
		$Panel/Label.text = "Godot on PSP, start %d\n%d FPS, %d draw calls\n%d KiB free, %s" % [
			starts,
			Engine.get_frames_per_second(),
			Performance.get_monitor(Performance.RENDER_TOTAL_DRAW_CALLS_IN_FRAME),
			free_kib,
			OS.get_name(),
		]


func _unhandled_input(event: InputEvent) -> void:
	# Square is JOY_BUTTON_X, by position on the pad.
	if event is InputEventJoypadButton and event.pressed and event.button_index == JOY_BUTTON_X:
		add_crate(Vector2(randf_range(150, 330), -20))


func add_crate(at: Vector2) -> void:
	if $Crates.get_child_count() >= MAX_CRATES:
		$Crates.get_child(0).queue_free()
	var crate := RigidBody2D.new()
	var sprite := Sprite2D.new()
	sprite.texture = preload("res://crate.png")
	var shape := CollisionShape2D.new()
	shape.shape = RectangleShape2D.new()
	shape.shape.size = Vector2(24, 24)
	crate.add_child(sprite)
	crate.add_child(shape)
	crate.position = at
	$Crates.add_child(crate)
