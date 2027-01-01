extends Node3D
# The 3D features that the PSP's renderer supports. Picture 0 is in perspective, picture 1 is orthogonal.

const TILES := preload("res://tiles_blue.png")
var camera := Camera3D.new()
var frames := 0


func add_mesh(mesh: Mesh, at: Vector3, color: Color) -> StandardMaterial3D:
	var node := MeshInstance3D.new()
	node.mesh = mesh
	node.position = at
	var material := StandardMaterial3D.new()
	material.albedo_color = color
	node.material_override = material
	add_child(node)
	return material


func _ready() -> void:
	add_child(camera)
	camera.fov = 60
	camera.look_at_from_position(Vector3(0, 3.2, 6.5), Vector3(0, 0.4, 0))
	var world := WorldEnvironment.new()
	world.environment = Environment.new()
	world.environment.background_mode = Environment.BG_COLOR
	world.environment.background_color = Color(0.2, 0.25, 0.35)
	world.environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	world.environment.ambient_light_color = Color(0.4, 0.45, 0.6)
	world.environment.ambient_light_energy = 0.5
	add_child(world)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-50, 30, 0)
	sun.light_energy = 0.8
	add_child(sun)
	var lamp := OmniLight3D.new()
	lamp.position = Vector3(2.5, 1.2, 1.5)
	lamp.light_color = Color(1, 0.5, 0.2)
	lamp.omni_range = 4
	lamp.light_energy = 2
	add_child(lamp)

	var plane := PlaneMesh.new()
	plane.size = Vector2(12, 8)
	plane.subdivide_width = 12
	plane.subdivide_depth = 12
	var floor_material := add_mesh(plane, Vector3(0, -0.5, 0), Color.WHITE)
	floor_material.albedo_texture = TILES
	floor_material.uv1_scale = Vector3(5, 4, 1)
	add_mesh(BoxMesh.new(), Vector3(-3, 0.3, 0), Color.WHITE).albedo_texture = TILES
	add_mesh(TorusMesh.new(), Vector3(-1.2, 0.3, 0), Color(1, 0.4, 0.5))
	for child in get_children():
		if child is MeshInstance3D and not child.mesh is PlaneMesh:
			child.rotation = Vector3(0.6, 0.7, 0)
	add_mesh(SphereMesh.new(), Vector3(0.8, 0.2, 0), Color(0.3, 1, 0.4, 0.5)).transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	var glow := add_mesh(CapsuleMesh.new(), Vector3(2.4, 0.6, 0), Color(0.8, 0.8, 0.8))
	glow.emission_enabled = true
	glow.emission = Color(0.2, 0, 0.3)
	add_mesh(BoxMesh.new(), Vector3(4.2, 0.1, -1), Color(0.7, 0.7, 0.7))

	var sprite := Sprite3D.new()
	sprite.texture = preload("res://icons.png")
	sprite.region_enabled = true
	sprite.region_rect = Rect2(0, 0, 32, 32)
	sprite.pixel_size = 0.03
	sprite.position = Vector3(-3, 1.7, 0)
	sprite.billboard = BaseMaterial3D.BILLBOARD_ENABLED
	add_child(sprite)
	var text := Label3D.new()
	text.text = "Label3D"
	text.font_size = 48
	text.position = Vector3(0, 1.9, 0)
	add_child(text)

	var particles := CPUParticles3D.new()
	particles.mesh = QuadMesh.new()
	particles.mesh.size = Vector2(0.12, 0.12)
	var spark := StandardMaterial3D.new()
	spark.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	spark.vertex_color_use_as_albedo = true
	spark.billboard_mode = BaseMaterial3D.BILLBOARD_PARTICLES
	particles.mesh.material = spark
	particles.position = Vector3(3.4, 0.2, 0.5)
	particles.amount = 24
	particles.direction = Vector3.UP
	particles.initial_velocity_min = 3
	particles.initial_velocity_max = 4
	particles.color = Color.YELLOW
	add_child(particles)

	var line := ImmediateMesh.new()
	line.surface_begin(Mesh.PRIMITIVE_LINE_STRIP)
	for i in 40:
		line.surface_set_color(Color.from_hsv(i / 40.0, 1, 1))
		line.surface_add_vertex(Vector3(-4 + i * 0.2, 1.2 + sin(i * 0.5) * 0.15, -1))
	line.surface_end()
	var line_material := add_mesh(line, Vector3.ZERO, Color.WHITE)
	line_material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	line_material.vertex_color_use_as_albedo = true

	# A second view of the same world, shown in the interface.
	var viewport := SubViewport.new()
	viewport.size = Vector2i(128, 128)
	add_child(viewport)
	var second := Camera3D.new()
	viewport.add_child(second)
	second.look_at_from_position(Vector3(4, 4, 4), Vector3.ZERO)
	var picture := TextureRect.new()
	picture.texture = viewport.get_texture()
	picture.position = Vector2(344, 8)
	add_child(picture)
	var label := Label.new()
	label.text = "2D over 3D"
	label.position = Vector2(8, 8)
	add_child(label)


func _process(_delta: float) -> void:
	frames += 1
	if frames == 60 or frames == 120:
		await RenderingServer.frame_post_draw
		get_viewport().get_texture().get_image().save_png("user://shot%d.png" % (frames / 60 - 1))
		if frames == 60:
			camera.set_orthogonal(5.0, 0.1, 50.0)
		else:
			print("TEST END")
			get_tree().quit()
