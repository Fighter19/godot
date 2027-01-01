extends Node2D
# Prints results of many engine calls. The lines that start with R must be the same on the PC and the PSP.

signal custom(a, b)
@export var speed := 3
var n := 0
func p(a = null, b = null, c = null, d = null) -> void:
	n += 1
	print("R ", n, " ", var_to_str(a), " ", var_to_str(b), " ", var_to_str(c), " ", var_to_str(d))
func dyn(v): return v
func _ready() -> void:
	# built-in methods: typed, untyped, default arguments, conversions
	var s: String = "Hello,World,,x"
	p(s.split(","), s.split(",", false), s.split(",", true, 1), dyn(s).split(",", false, 1))
	p(s.substr(2), s.substr(2, 3), dyn(s).substr(2, 3.0), s.find("o", 5))
	p("a%sb%05.2f" % ["x", 1.5], "{a}-{b}".format({"a": 1, "b": 2}), s.pad_zeros(20), "12.5".to_float())
	p("abc".to_utf8_buffer(), "ff".hex_to_int(), "Ünï".to_upper(), "x".repeat(3))
	p(s.md5_text(), s.sha256_text().left(8), s.hash(), "a/b.c".get_extension())
	p(String.num(3.14159, 2), String.chr(65), String.num_int64(255, 16), str(1.0, " ", 2, null))
	var a := [3, 1, 2]
	a.sort(); p(a, a.map(func(x): return x * 2), a.filter(func(x): return x > 1), a.reduce(func(x, y): return x + y, 10))
	a.append_array([5, 4]); a.insert(1, 9); p(a, a.slice(1, 4), a.slice(-2), dyn(a).slice(0, 100, 2))
	a.sort_custom(func(x, y): return x > y); p(a, a.has(9), a.bsearch(4), a.pop_back())
	p([1, [2]].duplicate(true), [1, 2] + [3], [1, 2] == [1, 2], a.hash() != 0)
	var d := {"k": 1, 2: "v"}
	p(d.get("k"), d.get("z"), d.get("z", 7), d.merged({"q": 1}))
	p(d.keys(), d.values(), d.erase(2), d)
	var tarr: Array[int] = [1, 2]; p(tarr, tarr.is_typed(), tarr.get_typed_builtin(), tarr.max())
	# maths types
	var v := Vector2(3, 4)
	p(v.length(), v.normalized(), v.rotated(PI / 2).round(), v.move_toward(Vector2.ZERO, 1))
	p(dyn(v).lerp(Vector2(5, 5), 0.5), v.clamp(Vector2.ONE, Vector2(2, 9)), v.snappedf(2), v.max_axis_index())
	p(Vector2.LEFT, Vector2i.MAX, Color.RED, Vector3.UP)
	p(Vector2.AXIS_X, Vector3.AXIS_Z, Color.CORNFLOWER_BLUE, Transform2D.FLIP_X)
	p(Transform2D(0.5, v), Transform2D(0.5, v).affine_inverse(), Transform2D(0, v) * v, v * Transform2D(0, v))
	p(Rect2(0, 0, 4, 4).intersection(Rect2(1, 1, 9, 9)), Rect2(0, 0, 4, 4).has_point(v), Rect2i(1, 2, 3, 4).end, Rect2(1, 1, 1, 1).grow(2))
	p(Color("#ff8000"), Color("red", 0.5), Color.from_hsv(0.5, 1, 1), Color(1, 0, 0).lerp(Color.BLUE, 0.25))
	p(Color(0.2, 0.4, 0.6).to_html(), Color(0.2, 0.4, 0.6).h, Color.RED.lightened(0.2), Color.from_rgba8(1, 2, 3))
	p(Basis.IDENTITY, Quaternion(Vector3.UP, 1.0), Plane(0, 1, 0, 2), AABB(Vector3.ZERO, Vector3.ONE).get_volume())
	p(v.x, dyn(v).y, dyn(v)[0], dyn(Color.RED).a)
	# operators over dynamic types
	p(dyn(1) + dyn(2.5), dyn("a") + dyn("b"), dyn(v) * dyn(2), dyn(7) % dyn(4))
	p(dyn(7) / dyn(2), dyn(7.0) / dyn(2), dyn(1) < dyn(2.0), dyn("a") in dyn(["a"]))
	p(dyn(5) << dyn(2), ~dyn(5), -dyn(v), not dyn(""))
	p(dyn(2) ** dyn(10), dyn(null) == dyn(1), dyn(v) == dyn(Vector2(3, 4)), dyn(v) is Vector2)
	# packed arrays
	var pf := PackedFloat32Array([1, 2.5]); pf.append(3); pf.push_back(4); p(pf, pf.size(), pf.slice(1), pf.to_byte_array().size())
	var pb := PackedByteArray([1, 2, 3, 4, 5, 6, 7, 8]); p(pb.decode_u32(0), pb.decode_float(4) > 0, pb.hex_encode(), pb.compress(1).size() > 0)
	pb.encode_s16(0, -2); p(pb, pb.to_int32_array(), pb.has(3), pb.count(7))
	var ps := PackedStringArray(["b", "a"]); ps.sort(); p(ps, ",".join(ps), ps.find("b"), PackedVector2Array([v]))
	# utility functions
	p(clamp(5, 1, 3), clampf(5, 1, 3), lerp(1.0, 2.0, 0.5), max(1, 2.5, -1))
	p(snapped(3.7, 0.5), wrapi(7, 0, 5), fposmod(-1, 3), sign(-2))
	p(var_to_str({"a": [1, v]}), str_to_var("Vector2(1, 2)"), type_string(TYPE_VECTOR2), typeof(v))
	p(hash("x"), is_equal_approx(0.1 + 0.2, 0.3), ceili(1.2), error_string(ERR_BUSY))
	p(bytes_to_var(var_to_bytes([1, "a", v])), type_convert("5", TYPE_INT), deg_to_rad(180), move_toward(1, 5, 2))
	p(int("12"), float("1.5"), bool(1), str(v))
	# callables, signals, lazily bound classes
	custom.connect(func(x, y): p("sig", x, y)); custom.emit(1, 2); emit_signal("custom", 3, 4)
	custom.connect(_two.bind(9)); custom.emit(5, 6); p(custom.get_connections().size(), has_signal("custom"), has_signal("ready"), has_signal("nope"))
	p(Callable(self, "dyn").call(5), dyn.callv([6]), dyn.bind(7).call(), dyn.is_valid())
	var spr := Sprite2D.new()
	p(spr.has_signal("texture_changed"), spr.has_signal("draw"), spr.has_signal("tree_entered"), spr.has_method("set_flip_h"))
	spr.connect("texture_changed", func(): p("texture_changed")); spr.texture = load("res://crate.png")
	spr.set("flip_h", true); spr.set("position", Vector2(5, 6)); spr.set("position:x", 1); spr.set_indexed("position:y", 2)
	p(spr.get("flip_h"), spr.position, spr.get("nope"), spr.get_indexed("position:y"))
	p(ClassDB.class_exists("Sprite2D"), ClassDB.get_parent_class("Sprite2D"), ClassDB.class_has_method("Sprite2D", "get_rect"), ClassDB.class_has_method("Sprite2D", "add_child"))
	p(ClassDB.class_get_enum_constants("Node", "ProcessMode"), ClassDB.class_get_integer_constant("Node", "PROCESS_MODE_ALWAYS"), ClassDB.class_has_signal("Sprite2D", "draw"), ClassDB.class_get_property_default_value("Sprite2D", "centered"))
	p(ClassDB.is_parent_class("Sprite2D", "Node"), ClassDB.can_instantiate("CanvasItem"), ClassDB.instantiate("Timer").get_class(), Node.PROCESS_MODE_PAUSABLE)
	var names := []; for q in spr.get_property_list(): if q.usage & PROPERTY_USAGE_STORAGE: names.append(q.name)
	p(names)
	var ms := []; for q in ClassDB.class_get_method_list("Sprite2D", true): ms.append(q.name)
	p(ms.slice(0, 400).size(), ms.has("set_texture"), ms.has("is_pixel_opaque"))
	p(spr.is_class("Node2D"), spr is CanvasItem, spr.get_rect(), spr.call("is_flipped_h"))
	spr.queue_free()
	# default arguments of bound methods, errors do not crash
	var c := Node.new(); c.name = "c"; add_child(c); c.add_to_group("g"); p(c.is_in_group("g"), get_tree().get_nodes_in_group("g").size(), get_node("c") == c, get_node_or_null("zz"))
	p(find_children("*", "Node", true, false).size(), c.get_path(), get("speed"), get_child_count())
	var cv := Curve2D.new(); cv.add_point(Vector2.ZERO); cv.add_point(Vector2(10, 0), Vector2(-3, 3)); p(cv.get_baked_length() > 9.9, cv.sample(0, 0.5), cv.point_count)
	p(Geometry2D.segment_intersects_segment(Vector2(0, 0), Vector2(2, 2), Vector2(0, 2), Vector2(2, 0)), Geometry2D.convex_hull([Vector2(0, 0), Vector2(1, 0), Vector2(0, 1)]), Geometry2D.triangulate_polygon([Vector2(0, 0), Vector2(1, 0), Vector2(0, 1)]), Geometry2D.offset_polygon([Vector2(0, 0), Vector2(9, 0), Vector2(0, 9)], 1).size())
	p(JSON.stringify({"a": [1, 2.5, null, true]}), JSON.parse_string('{"x":[1,2]}'), JSON.stringify([1], "\t"))
	var rng := RandomNumberGenerator.new(); rng.seed = 5; p(rng.randi(), rng.randi_range(1, 6), rng.randf(), rng.randf_range(1, 2))
	var f := FileAccess.open("user://t.txt", FileAccess.WRITE); f.store_line("one"); f.store_var({"a": 1}); f.close()
	f = FileAccess.open("user://t.txt", FileAccess.READ); p(f.get_line(), f.get_var(), f.eof_reached(), f.get_length())
	var cf := ConfigFile.new(); cf.set_value("s", "k", Vector2(1, 2)); cf.save("user://c.cfg"); cf = ConfigFile.new(); p(cf.load("user://c.cfg"), cf.get_value("s", "k"), cf.get_value("s", "z", 5), cf.get_sections())
	var tw := create_tween(); tw.tween_property(c, "process_priority", 5, 0.1); tw.tween_callback(func(): p("tween", c.process_priority)); await tw.finished
	await get_tree().create_timer(0.05).timeout; p("timer")
	var an := Animation.new(); var tr := an.add_track(Animation.TYPE_VALUE); an.track_set_path(tr, "c:process_priority"); an.track_insert_key(tr, 0.0, 0); an.track_insert_key(tr, 0.1, 10); an.length = 0.1
	var lib := AnimationLibrary.new(); lib.add_animation("x", an); var ap := AnimationPlayer.new(); add_child(ap); ap.add_animation_library("", lib); ap.play("x"); await ap.animation_finished; p("anim", c.process_priority, ap.get_animation_list())
	var pk := PackedScene.new(); var o := Node2D.new(); var o2 := Label.new(); o.add_child(o2); o2.owner = o; o2.text = "T"; p(pk.pack(o)); ResourceSaver.save(pk, "user://s.scn"); var back = load("user://s.scn").instantiate(); p(back.get_child(0).text, back.get_child_count())
	var g := GDScript.new(); g.source_code = "extends RefCounted\nclass A:\n\tvar z := 4\nstatic func f(a: int, b := 2) -> int:\n\tmatch a:\n\t\t1: return b\n\t\t[_, ..]: return 0\n\t\t_: return a * A.new().z\n"; p(g.reload(), g.new().f(1), g.new().f(3))
	print("TEST END"); get_tree().quit()
func _two(a, b, c) -> void: p("two", a, b, c)
