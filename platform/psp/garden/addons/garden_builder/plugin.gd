@tool
extends EditorPlugin
## Adds Project > Tools > Build Garden. From a command line, with a GPU or a software Vulkan driver:
## godot --editor --path platform/psp/garden -- --build-garden [area...]

const Builder := preload("builder.gd")
const MENU := "Build Garden"


func _enter_tree() -> void:
	add_tool_menu_item(MENU, build)
	var args := OS.get_cmdline_user_args()
	if "--build-garden" in args:
		var areas: Array[String] = []
		for arg in args:
			if not arg.begins_with("--"):
				areas.append(arg)
		run_and_quit.call_deferred(areas)


func _exit_tree() -> void:
	remove_tool_menu_item(MENU)


func run_and_quit(areas: Array[String]) -> void:
	var files := EditorInterface.get_resource_filesystem()
	while files.is_scanning() or files.is_importing() or files.get_filesystem_path("res://textures") == null:
		await get_tree().process_frame
	await get_tree().create_timer(1.0).timeout
	var ok: bool = await build(areas)
	get_tree().quit(0 if ok else 1)


func build(areas: Array[String] = []) -> bool:
	var builder := Builder.new()
	add_child(builder)
	var ok: bool = await builder.build(areas)
	builder.queue_free()
	EditorInterface.get_resource_filesystem().scan()
	return ok
