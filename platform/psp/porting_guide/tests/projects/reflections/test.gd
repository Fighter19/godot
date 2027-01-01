extends Node3D
# A reflection probe in a room with coloured walls. Balls from left to right: mirror, metal with roughness
# 0.35 and 0.7, shiny plastic, glass.

const VIEWS: Array[Vector3] = [Vector3(0, 1.6, 4.2), Vector3(2.5, 0.8, 3.6)]
var camera := Camera3D.new()
var frames := 0
var view := 0


func add_mesh(mesh: Mesh, at: Vector3, color: Color) -> MeshInstance3D:
	var node := MeshInstance3D.new()
	node.mesh = mesh
	node.position = at
	node.material_override = StandardMaterial3D.new()
	node.material_override.albedo_color = color
	add_child(node)
	return node


func add_wall(size: Vector3, at: Vector3, color: Color) -> void:
	var box := BoxMesh.new()
	box.size = size
	add_mesh(box, at, color).material_override.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED


func add_ball(x: float, color: Color, metallic: float, roughness: float) -> void:
	var ball := add_mesh(SphereMesh.new(), Vector3(x, 0.2, 0.3), color)
	ball.layers = 2 # The probe does not see this layer.
	ball.material_override.metallic = metallic
	ball.material_override.roughness = roughness
	if color.a < 1.0:
		ball.material_override.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA


func _ready() -> void:
	add_child(camera)
	camera.fov = 60
	var world := WorldEnvironment.new()
	world.environment = Environment.new()
	world.environment.background_mode = Environment.BG_COLOR
	world.environment.background_color = Color(0.5, 0.75, 0.95)
	world.environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	world.environment.ambient_light_color = Color(0.6, 0.6, 0.6)
	add_child(world)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-50, 30, 0)
	sun.light_specular = 0.0 # The PSP draws no highlights.
	add_child(sun)

	add_wall(Vector3(0.2, 4, 10), Vector3(-5, 1.5, 0), Color(0.9, 0.2, 0.2))
	add_wall(Vector3(0.2, 4, 10), Vector3(5, 1.5, 0), Color(0.2, 0.8, 0.3))
	add_wall(Vector3(10, 4, 0.2), Vector3(0, 1.5, -5), Color(1, 0.85, 0.2))
	add_wall(Vector3(1, 3, 1), Vector3(-2.5, 1, -3.5), Color(0.3, 0.1, 0.7))
	add_wall(Vector3(1, 3, 1), Vector3(2.5, 1, -3.5), Color.WHITE)
	# Reflections are calculated per vertex, so even a flat floor needs some.
	var plane := PlaneMesh.new()
	plane.size = Vector2(10, 10)
	plane.subdivide_width = 16
	plane.subdivide_depth = 16
	var ground := add_mesh(plane, Vector3(0, -0.5, 0), Color(0.3, 0.4, 0.5))
	ground.material_override.roughness = 0.05
	ground.material_override.metallic = 0.5
	add_ball(-2.4, Color(1, 0.9, 0.7), 1.0, 0.0)
	add_ball(-1.1, Color(1, 0.9, 0.7), 1.0, 0.35)
	add_ball(0.2, Color(1, 0.9, 0.7), 1.0, 0.7)
	add_ball(1.5, Color(0.8, 0.1, 0.3), 0.0, 0.05)
	add_ball(2.8, Color(0.5, 0.8, 1, 0.4), 0.0, 0.0)

	var probe := ReflectionProbe.new()
	probe.size = Vector3(10, 6, 10)
	probe.position = Vector3(0, 1.5, 0)
	probe.origin_offset = Vector3(0, -0.3, 0)
	probe.box_projection = true
	probe.max_distance = 30
	probe.cull_mask = 1
	probe.reflection_mask = 3
	add_child(probe)
	camera.look_at_from_position(VIEWS[0], Vector3(0, 0.2, 0))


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
			camera.look_at_from_position(VIEWS[view], Vector3(0, 0.2, 0))
