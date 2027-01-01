extends Node3D
# Triangles that are much larger than the view, and boxes that the camera almost touches. Without clipping on the
# CPU, the GE leaves out every triangle with a corner too far outside of the screen: large parts are missing.

const TILES := preload("res://tiles_blue.png")
const VIEWS: Array[Array] = [
	[Vector3(0, 1.0, 0), Vector3(0, 0.7, -3)],
	[Vector3(0, 0.6, 0), Vector3(2, 0, -2)],
	[Vector3(-3.2, 0.9, -3.0), Vector3(-2, 0.6, -6)],
	[Vector3(0, 3.0, 0), Vector3(0.1, 0, -0.5)],
]
var camera := Camera3D.new()
var frames := 0
var view := 0


func add_mesh(mesh: Mesh, at: Vector3, color: Color, scale_uv: float) -> void:
	var node := MeshInstance3D.new()
	node.mesh = mesh
	node.position = at
	var material := StandardMaterial3D.new()
	material.albedo_color = color
	material.albedo_texture = TILES
	material.uv1_scale = Vector3.ONE * scale_uv
	material.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	node.material_override = material
	add_child(node)


func _ready() -> void:
	add_child(camera)
	camera.near = 0.2
	var plane := PlaneMesh.new()
	plane.size = Vector2(60, 60) # Two triangles.
	add_mesh(plane, Vector3.ZERO, Color.WHITE, 30)
	var boxes: Array = [[Vector3(-3, 1, -5), Color.ORANGE], [Vector3(3, 1, -4), Color.LIGHT_GREEN], [Vector3(0, 1, -12), Color.PINK]]
	for box in boxes:
		var mesh := BoxMesh.new()
		mesh.size = Vector3(2, 2, 2)
		add_mesh(mesh, box[0], box[1], 1)
	look()


func look() -> void:
	camera.look_at_from_position(VIEWS[view][0], VIEWS[view][1])


func _process(_delta: float) -> void:
	frames += 1
	if frames % 30 == 0 and view < VIEWS.size():
		await RenderingServer.frame_post_draw
		get_viewport().get_texture().get_image().save_png("user://shot%d.png" % view)
		view += 1
		if view == VIEWS.size():
			print("TEST END")
			get_tree().quit()
		else:
			look()
