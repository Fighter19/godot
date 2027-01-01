extends Node2D
# CPU time of typical 2D scenes and script loops.

var sprites: Array[Sprite2D] = []
var vel: PackedVector2Array = []
var step := 0
var frames := 0
var t0 := 0
var root_node: Node

func mem() -> int:
	return OS.get_memory_info()["free"] / 1024

func _ready() -> void:
	print("free KiB at the start ", mem())
	var t := Time.get_ticks_usec()
	var x := 0.0
	for i in 100000: x += i * 0.5
	print("100k float ops loop: ", Time.get_ticks_usec() - t, " us")
	t = Time.get_ticks_usec()
	var n := 0
	for i in 100000: n += i & 3
	print("100k int ops loop: ", Time.get_ticks_usec() - t, " us")
	t = Time.get_ticks_usec()
	var v := Vector2()
	var d := Vector2(0.5, 1)
	for i in 100000: v += d
	print("100k vector adds: ", Time.get_ticks_usec() - t, " us")
	next.call_deferred()

func next() -> void:
	if root_node: root_node.queue_free()
	root_node = Node2D.new()
	add_child(root_node)
	sprites.clear(); vel.clear()
	match step:
		1: # static sprites
			for i in 200: add_sprite()
			set_meta("move", false)
		2:
			for i in 200: add_sprite()
			set_meta("move", true)
		3:
			for i in 30:
				var b := RigidBody2D.new()
				var s := CollisionShape2D.new(); s.shape = RectangleShape2D.new(); s.shape.size = Vector2(24, 24)
				var p := Sprite2D.new(); p.texture = preload("res://crate.png")
				b.add_child(s); b.add_child(p); b.position = Vector2(100 + (i % 6) * 40, 200 - i / 6 * 30)
				root_node.add_child(b)
			var f := StaticBody2D.new(); f.position = Vector2(240, 262)
			var fs := CollisionShape2D.new(); fs.shape = RectangleShape2D.new(); fs.shape.size = Vector2(480, 20); f.add_child(fs)
			root_node.add_child(f)
		4:
			var p := CPUParticles2D.new(); p.amount = 200; p.position = Vector2(240, 130); p.texture = preload("res://player.png"); p.initial_velocity_max = 80; p.spread = 180; p.gravity = Vector2.ZERO
			root_node.add_child(p)
		5:
			for i in 12:
				var l := Label.new(); l.text = "The quick brown fox jumps over the lazy dog"; l.position = Vector2(10, i * 20); root_node.add_child(l)
		6:
			print("free KiB at the end ", mem())
			print("TEST END")
			get_tree().quit()
	frames = 0
	t0 = Time.get_ticks_usec()

func add_sprite() -> void:
	var s := Sprite2D.new()
	s.texture = preload("res://player.png")
	s.position = Vector2(randf_range(0, 480), randf_range(0, 272))
	root_node.add_child(s); sprites.append(s); vel.append(Vector2(randf_range(-60, 60), randf_range(-60, 60)))

func _process(delta: float) -> void:
	if step == 2:
		for i in sprites.size():
			var s := sprites[i]
			var p := s.position + vel[i] * delta
			if p.x < 0 or p.x > 480: vel[i].x = -vel[i].x
			if p.y < 0 or p.y > 272: vel[i].y = -vel[i].y
			s.position = p
	frames += 1
	var e := Time.get_ticks_usec() - t0
	if e > 1500000:
		print(["empty", "200 static sprites", "200 sprites moved by script", "30 rigid bodies", "200 particles", "12 labels"][step], ": ", e / frames, " us per frame, ", Performance.get_monitor(Performance.RENDER_TOTAL_DRAW_CALLS_IN_FRAME), " draws, free ", mem())
		step += 1
		next()
