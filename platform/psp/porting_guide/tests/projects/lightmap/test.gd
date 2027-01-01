extends Node3D
# A room lit by a baked lightmap. The light of the red and the green wall on their surroundings, and the
# soft shadows, come from it. The ball is lit by the light probes.

const VIEWS: Array[Vector3] = [Vector3(0, 1.9, 5.6), Vector3(-2.2, 2.8, 3.4)]
var camera := Camera3D.new()
var frames := 0
var view := 0


func _ready() -> void:
	add_child(camera)
	camera.fov = 55
	camera.near = 0.2
	camera.look_at_from_position(VIEWS[0], Vector3(0, 1.3, 0))


func _process(_delta: float) -> void:
	frames += 1
	if frames % 60 == 0 and view < VIEWS.size():
		await RenderingServer.frame_post_draw
		get_viewport().get_texture().get_image().save_png("user://shot%d.png" % view)
		view += 1
		if view == VIEWS.size():
			print("TEST END")
			get_tree().quit()
		else:
			camera.look_at_from_position(VIEWS[view], Vector3(0, 0.7, 0))
