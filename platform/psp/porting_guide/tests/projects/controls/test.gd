extends Node2D
# Creates every class a project can create, then puts all controls through layout, drawing and focus.
func _ready() -> void:
	var made := 0
	var skip := ["Window", "Popup", "PopupPanel"]
	for c in ClassDB.get_class_list():
		if c in skip or not ClassDB.can_instantiate(c) or not (ClassDB.is_parent_class(c, "Node") or ClassDB.is_parent_class(c, "Resource")): continue
		print("c ", c)
		var o = ClassDB.instantiate(c)
		if o == null: print("null ", c); continue
		made += 1
		o.get_property_list(); o.get_method_list(); o.get_signal_list()
		if o is Control:
			for q in ["text", "title"]:
				if q in o: o.set(q, "Text")
			o.position = Vector2(randi() % 380, randi() % 230); o.size = Vector2(90, 34)
			add_child(o)
			if o.focus_mode == Control.FOCUS_ALL: o.grab_focus()
			o.get_minimum_size()
			o.add_child(Label.new())
		elif o is Node:
			add_child(o)
			remove_child(o); o.free()
		elif not (o is RefCounted): o.free()
	print("made ", made)
	await get_tree().create_timer(0.5).timeout
	for i in 60:
		for act in ["ui_focus_next", "ui_accept", "ui_right", "ui_left", "ui_down", "ui_up"]:
			var e := InputEventAction.new(); e.action = act; e.pressed = true; Input.parse_input_event(e)
			e = InputEventAction.new(); e.action = act; e.pressed = false; Input.parse_input_event(e)
		var m := InputEventMouseButton.new(); m.button_index = 1 + i % 5; m.pressed = i % 2 == 0; m.position = Vector2(randi() % 480, randi() % 272); Input.parse_input_event(m)
		await get_tree().process_frame
	print("free KiB ", OS.get_memory_info()["free"] / 1024)
	print("TEST END")
	get_tree().quit()
