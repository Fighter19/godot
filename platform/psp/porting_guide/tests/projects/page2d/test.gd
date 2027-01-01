extends Node2D
# One page with every kind of 2D drawing. The PC's picture is the reference.

var mark := preload("res://mark.png")
var nine := preload("res://nine.png")
var bg := preload("res://background.png")
var mm := MultiMesh.new()
var mesh := ArrayMesh.new()
var frames := 0

func _ready() -> void:
	var a := []
	a.resize(Mesh.ARRAY_MAX)
	a[Mesh.ARRAY_VERTEX] = PackedVector2Array([Vector2(-8,-8),Vector2(8,-8),Vector2(8,8),Vector2(-8,8)])
	a[Mesh.ARRAY_TEX_UV] = PackedVector2Array([Vector2(0,0),Vector2(1,0),Vector2(1,1),Vector2(0,1)])
	a[Mesh.ARRAY_COLOR] = PackedColorArray([Color.WHITE,Color.WHITE,Color.RED,Color.WHITE])
	a[Mesh.ARRAY_INDEX] = PackedInt32Array([0,1,2,0,2,3])
	mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, a)
	mm.transform_format = MultiMesh.TRANSFORM_2D
	mm.use_colors = true
	mm.mesh = mesh
	mm.instance_count = 4
	for i in 4:
		mm.set_instance_transform_2d(i, Transform2D(i * 0.4, Vector2(20 * i, 0)))
		mm.set_instance_color(i, Color.from_hsv(i / 4.0, 0.5, 1))
	# Clipping container
	var c := Control.new()
	c.clip_contents = true
	c.position = Vector2(8, 200); c.size = Vector2(60, 40)
	add_child(c)
	var r := TextureRect.new()
	r.texture = preload("res://big.png")
	r.position = Vector2(-20, -20)
	c.add_child(r)
	# DXT
	var s := Sprite2D.new()
	var img: Image = load("res://dxt.png").get_image()
	print("lossless readback: ", img.get_size(), " ", img.get_pixel(64, 64), img.get_pixel(0, 0))
	s.texture = load("res://dxt_vram.png")
	print("dxt readback: ", s.texture.get_image().get_format(), " ", s.texture.get_image().get_size())
	s.position = Vector2(120, 215); s.scale = Vector2(0.6, 0.6)
	add_child(s)
	var s2 := Sprite2D.new()
	s2.texture = load("res://dxt.png"); s2.position = Vector2(200, 215); s2.scale = Vector2(0.6, 0.6)
	add_child(s2)
	# Blend modes
	for m in 5:
		var b := Sprite2D.new()
		b.texture = load("res://dxt.png")
		b.scale = Vector2(0.25, 0.25)
		b.position = Vector2(265 + m * 36, 215)
		b.material = CanvasItemMaterial.new()
		b.material.blend_mode = m
		add_child(b)
	var l := Label.new()
	l.text = "Ünïcödé Outline ÄÖ 123"
	l.add_theme_constant_override("outline_size", 6)
	l.add_theme_color_override("font_outline_color", Color.DARK_RED)
	l.position = Vector2(245, 240)
	add_child(l)
	var par := Sprite2D.new()
	par.texture = bg; par.region_enabled = true; par.region_rect = Rect2(-40, 0, 200, 40); par.texture_repeat = CanvasItem.TEXTURE_REPEAT_ENABLED
	par.position = Vector2(370, 170); par.rotation = 0.08
	add_child(par)

func _process(_delta: float) -> void:
	frames += 1
	if frames == 30:
		await RenderingServer.frame_post_draw
		get_viewport().get_texture().get_image().save_png("user://shot0.png")
		print("TEST END")
		get_tree().quit()

func _draw() -> void:
	# Row 1: plain, flip h, flip v, transpose, region, scaled
	draw_texture(mark, Vector2(8, 8))
	draw_texture_rect(mark, Rect2(48, 8, -32, 24), false)
	draw_texture_rect(mark, Rect2(88, 8, 32, -24), false)
	draw_texture_rect(mark, Rect2(128, 8, 32, 24), false, Color.WHITE, true)
	draw_texture_rect_region(mark, Rect2(170, 8, 24, 24), Rect2(20, 0, 12, 12))
	draw_texture_rect(mark, Rect2(204, 8, 64, 48), false)
	draw_texture_rect(mark, Rect2(276, 8, 80, 60), true)
	draw_set_transform(Vector2(390, 34), 0.5)
	draw_texture(mark, Vector2(-16, -12))
	draw_texture_rect(mark, Rect2(20, -30, 60, 50), true)
	draw_set_transform(Vector2.ZERO)
	# Row 2: primitives
	draw_line(Vector2(8, 50), Vector2(60, 90), Color.WHITE)
	draw_line(Vector2(20, 50), Vector2(72, 90), Color.YELLOW, 4)
	draw_circle(Vector2(95, 75), 18, Color.ORANGE)
	draw_arc(Vector2(140, 75), 18, 0, 4, 20, Color.CYAN, 3)
	draw_rect(Rect2(170, 58, 30, 30), Color.GREEN, false, 2)
	draw_colored_polygon([Vector2(210, 60), Vector2(250, 70), Vector2(230, 95)], Color.MAGENTA)
	draw_polygon([Vector2(260, 75), Vector2(300, 75), Vector2(300, 100), Vector2(260, 100)], [Color.RED, Color.GREEN, Color.BLUE, Color.WHITE])
	draw_polygon([Vector2(310, 75), Vector2(350, 75), Vector2(350, 105), Vector2(310, 105)], [Color.WHITE], [Vector2(0,0),Vector2(1,0),Vector2(1,1),Vector2(0,1)], mark)
	draw_polyline([Vector2(360, 80), Vector2(380, 100), Vector2(400, 80), Vector2(420, 100)], Color.WHITE)
	draw_line(Vector2(-99999, 108), Vector2(99999, 108), Color.GRAY)
	draw_colored_polygon([Vector2(-50000, 111), Vector2(50000, 111), Vector2(50000, 114), Vector2(-50000, 114)], Color.DIM_GRAY)
	# Row 3: ninepatch stretch, tile, tile fit
	for i in 3:
		var sb := StyleBoxTexture.new()
		sb.texture = nine
		sb.set_texture_margin_all(10)
		sb.axis_stretch_horizontal = i
		sb.axis_stretch_vertical = i
		draw_style_box(sb, Rect2(8 + i * 80, 120, 74, 50))
	var f := StyleBoxFlat.new()
	f.set_corner_radius_all(10); f.bg_color = Color.STEEL_BLUE; f.set_border_width_all(3); f.border_color = Color.WHITE; f.shadow_size = 5
	draw_style_box(f, Rect2(8, 176, 60, 20))
	draw_mesh(mesh, mark, Transform2D(0, Vector2(440, 90)))
	draw_multimesh(mm, mark)
	draw_set_transform(Vector2(270, 140))
	draw_multimesh(mm, null)
