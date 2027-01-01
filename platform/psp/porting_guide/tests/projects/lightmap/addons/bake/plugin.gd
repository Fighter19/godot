@tool
extends EditorPlugin
# The baked room is included. To make it again (needs Vulkan and the scripted LightmapGI.bake(), see the guide):
#
#   godot --headless --path . --import
#   godot --editor --path . -- --bake
#
# Without that function, run it, open room.tscn in the editor, select the LightmapGI and press "Bake Lightmaps".

var root: Node3D


func _enter_tree() -> void:
	if "--bake" in OS.get_cmdline_user_args():
		_run.call_deferred()


func _add(node: Node, title: String) -> void:
	node.name = title
	root.add_child(node)
	node.owner = root


func _box(size: Vector3, at: Vector3, color: Color, title: String, turn := 0.0) -> StandardMaterial3D:
	var node := MeshInstance3D.new()
	var mesh := BoxMesh.new()
	mesh.size = size
	mesh.add_uv2 = true # The second UV set that lightmaps need.
	node.mesh = mesh
	node.position = at
	node.rotation.y = turn
	node.gi_mode = GeometryInstance3D.GI_MODE_STATIC
	var material := StandardMaterial3D.new()
	material.albedo_color = color
	mesh.material = material
	_add(node, title)
	return material


func _run() -> void:
	var files := EditorInterface.get_resource_filesystem()
	while files.is_scanning() or files.is_importing():
		await get_tree().process_frame
	await get_tree().create_timer(1.0).timeout

	root = Node3D.new()
	root.name = "Room"
	root.set_script(load("res://test.gd"))
	var ground := _box(Vector3(6, 0.2, 6), Vector3(0, -0.1, 0), Color.WHITE, "Floor")
	ground.albedo_texture = load("res://tiles_blue.png")
	ground.uv1_scale = Vector3(6, 4, 1)
	_box(Vector3(0.2, 4, 6), Vector3(-3, 2, 0), Color(0.95, 0.15, 0.1), "WallLeft")
	_box(Vector3(0.2, 4, 6), Vector3(3, 2, 0), Color(0.15, 0.8, 0.2), "WallRight")
	_box(Vector3(6, 4, 0.2), Vector3(0, 2, -3), Color(0.9, 0.9, 0.9), "WallBack")
	_box(Vector3(1.3, 2.2, 1.3), Vector3(-1.1, 1.1, -1.2), Color(0.9, 0.9, 0.9), "BoxTall", 0.35)
	_box(Vector3(1.2, 1.2, 1.2), Vector3(1.2, 0.6, 0.3), Color(0.9, 0.9, 0.9), "BoxLow", -0.3)

	var lamp := OmniLight3D.new()
	lamp.position = Vector3(0.3, 3.3, 0.2)
	lamp.omni_range = 9
	lamp.light_energy = 2.2
	lamp.light_size = 0.4
	lamp.shadow_enabled = true
	lamp.light_bake_mode = Light3D.BAKE_STATIC # Or it is added a second time while the game runs.
	_add(lamp, "Lamp")

	# Gets its light from the baked probes.
	var ball := MeshInstance3D.new()
	ball.mesh = SphereMesh.new()
	ball.position = Vector3(-2.0, 0.5, 1.2)
	ball.gi_mode = GeometryInstance3D.GI_MODE_DYNAMIC
	_add(ball, "Ball")

	var gi := LightmapGI.new()
	gi.directional = false # The GE can't use it.
	gi.quality = LightmapGI.BAKE_QUALITY_MEDIUM
	gi.bounces = 3
	gi.texel_scale = 0.5
	gi.generate_probes_subdiv = LightmapGI.GENERATE_PROBES_SUBDIV_8
	gi.environment_mode = LightmapGI.ENVIRONMENT_MODE_DISABLED
	_add(gi, "LightmapGI")

	get_tree().root.add_child(root)
	for i in 3:
		await get_tree().process_frame
	var error := LightmapGI.BAKE_ERROR_OK
	if gi.has_method("bake"):
		error = gi.call("bake", root, "res://room.lmbake")
	print("bake: ", error)
	get_tree().root.remove_child(root)
	var scene := PackedScene.new()
	scene.pack(root)
	ResourceSaver.save(scene, "res://room.tscn")
	get_tree().quit()
