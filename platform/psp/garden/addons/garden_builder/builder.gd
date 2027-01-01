@tool
extends Node
## Builds all levels: meshes from code, scenes around them, and their lightmaps.

const Kit := preload("mesh_kit.gd")
const AreaScript := preload("res://scripts/area.gd")
const IsleScript := preload("res://scripts/isle.gd")
const CELLS := 56 # Of the ground, 0.5 m each.
const HALF := 14.0
const CHUNKS := 4 # Per side. The renderer skips those out of view.
const CHUNK_TEXELS := 64

const MATERIALS := {
	"grass": { "texture": "grass" }, "sand": { "texture": "sand" }, "path": { "texture": "path" }, "rock": { "texture": "rock" },
	"grass_night": { "texture": "grass_night" }, "rock_night": { "texture": "rock_night" },
	"tiles_blue": { "texture": "tiles_blue" }, "tiles_white": { "texture": "tiles_white" }, "tiles_coral": { "texture": "tiles_coral" },
	"wood": { "texture": "wood" }, "leaves": { "texture": "leaves" }, "leaves_night": { "texture": "leaves_night" },
	"leaves_flat": { "texture": "leaves", "double": true },
	"stripes_red": { "texture": "stripes_red", "double": true }, "stripes_blue": { "texture": "stripes_blue", "double": true },
	"slide": { "texture": "slide", "double": true }, "mushroom": { "texture": "mushroom", "gloss": 0.1 },
	"mushroom_glow": { "texture": "mushroom", "color": Color(0.8, 0.85, 1.0), "unshaded": true },
	"crystal": { "color": Color(0.45, 0.95, 1.0), "unshaded": true },
	"lamp": { "color": Color(1.0, 0.93, 0.7), "unshaded": true },
	"white": { "color": Color(0.96, 0.98, 1.0) }, "aqua": { "color": Color(0.3, 0.8, 0.95) }, "lime": { "color": Color(0.6, 0.9, 0.25) },
	"orange": { "color": Color(1.0, 0.55, 0.15) }, "pink": { "color": Color(1.0, 0.5, 0.7) }, "yellow": { "color": Color(1.0, 0.85, 0.25) },
	"red": { "color": Color(0.95, 0.25, 0.25) }, "navy": { "color": Color(0.12, 0.2, 0.42) }, "cream": { "color": Color(1.0, 0.92, 0.78) },
	"gold": { "color": Color(1.0, 0.78, 0.2) }, "mint": { "color": Color(0.5, 0.92, 0.82) },
	"ground": { "texture": "ground", "vertex": true }, "sea": { "color": Color(0.35, 0.8, 0.86), "unshaded": true },
	"stone": { "color": Color(0.74, 0.78, 0.84) }, "fluff": { "color": Color(1.0, 0.84, 0.92) }, "ember": { "color": Color(1.0, 0.42, 0.16), "unshaded": true },
	"glowcap": { "color": Color(0.55, 0.62, 1.0), "unshaded": true },
	"pad": { "texture": "pad" }, "skin": { "texture": "skin" },
	"plants": { "texture": "plants", "unshaded": true, "scissor": true, "double": true },
	"plants_night": { "texture": "plants", "color": Color(0.35, 0.6, 0.85), "unshaded": true, "scissor": true, "double": true },
	"water": { "texture": "water", "unshaded": true, "alpha": true, "double": true },
	"pool": { "texture": "water", "alpha": true, "gloss": 0.05, "specular": 0.75 },
	"pool_night": { "texture": "water_night", "alpha": true, "gloss": 0.05, "specular": 0.9 },
	"waterfall": { "texture": "waterfall", "unshaded": true, "alpha": true, "double": true },
	"beam": { "texture": "beam", "unshaded": true, "add": true, "double": true },
	"foam": { "texture": "foam", "unshaded": true, "alpha": true },
	"bubble": { "texture": "bubble", "unshaded": true, "alpha": true, "billboard": true },
	"sparkle": { "texture": "sparkle", "unshaded": true, "add": true, "billboard": true },
	"glow": { "texture": "glow", "unshaded": true, "add": true, "billboard": true },
	"heart": { "texture": "heart", "unshaded": true, "scissor": true, "billboard": true },
	"drop": { "texture": "drop", "unshaded": true, "scissor": true, "billboard": true },
	"moods": { "texture": "moods", "unshaded": true, "scissor": true, "billboard": true },
	"shadow": { "texture": "shadow", "unshaded": true, "alpha": true },
	"faces": { "texture": "faces", "unshaded": true, "alpha": true },
	"sky_meadow": { "texture": "sky_meadow", "unshaded": true, "sky": true },
	"sky_park": { "texture": "sky_park", "unshaded": true, "sky": true },
	"sky_night": { "texture": "sky_night", "unshaded": true, "sky": true },
}

var _noise := FastNoiseLite.new()
var _materials := {}
var _root: Node3D
var _static: Node3D
var _folder: String
var _random := RandomNumberGenerator.new()


func build(only: Array[String] = []) -> bool:
	_noise.seed = 4
	_noise.frequency = 0.12
	for folder in ["materials", "areas", "models"]:
		DirAccess.make_dir_recursive_absolute("res://" + folder)
	for name: String in MATERIALS:
		_material(name)
	if only.is_empty() or "models" in only:
		_build_models()
	var ok := true
	for name: String in ["meadow", "park", "night", "shop", "isle"]:
		if only.is_empty() or name in only:
			ok = await _build_area(name) and ok
	return ok


func _material(name: String) -> StandardMaterial3D:
	if _materials.has(name):
		return _materials[name]
	var info: Dictionary = MATERIALS[name]
	var m := StandardMaterial3D.new()
	m.resource_name = name
	m.roughness = 1.0
	m.metallic_specular = 0.0
	if info.has("gloss"):
		# Shows the picture of the area's reflection probe.
		m.roughness = info.gloss
		m.metallic_specular = info.get("specular", 0.5)
	if info.has("texture"):
		m.albedo_texture = load("res://textures/%s.png" % info.texture)
	m.albedo_color = info.get("color", Color.WHITE)
	m.diffuse_mode = BaseMaterial3D.DIFFUSE_LAMBERT
	if info.get("vertex", false):
		m.vertex_color_use_as_albedo = true
	if info.get("unshaded", false):
		m.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	if info.get("alpha", false):
		m.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	if info.get("scissor", false):
		m.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA_SCISSOR
		m.alpha_scissor_threshold = 0.5
	if info.get("add", false):
		m.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
		m.blend_mode = BaseMaterial3D.BLEND_MODE_ADD
	if info.get("double", false):
		m.cull_mode = BaseMaterial3D.CULL_DISABLED
	if info.get("sky", false):
		m.disable_fog = true
	if info.get("billboard", false):
		m.billboard_mode = BaseMaterial3D.BILLBOARD_ENABLED
		m.billboard_keep_scale = true
	var path := "res://materials/%s.tres" % name
	ResourceSaver.save(m, path)
	m.take_over_path(path)
	_materials[name] = m
	return m


#region Models


func _save_mesh(kit: Kit, path: String) -> ArrayMesh:
	var mesh := kit.commit(_material)
	ResourceSaver.save(mesh, path, ResourceSaver.FLAG_COMPRESS)
	mesh.take_over_path(path)
	return mesh


func _model(name: String, make: Callable) -> void:
	var kit := Kit.new()
	make.call(kit)
	_save_mesh(kit, "res://models/%s.res" % name)


func _build_models() -> void:
	# The pets, "Puddlings". Their origin is between their feet, heads and limbs turn around theirs.
	_model("pet_body", func(k: Kit) -> void:
		k.lathe("skin", [Vector2(0, 0.06), Vector2(0.11, 0.07), Vector2(0.155, 0.13), Vector2(0.13, 0.22), Vector2(0.07, 0.29), Vector2(0, 0.31)], 10, Transform3D(), Vector2(1, 1)))
	_model("pet_head", func(k: Kit) -> void:
		# A drop of water that is bent backwards.
		var profile: PackedVector2Array = []
		for i in 9:
			var a := -PI / 2 + PI * 0.82 * i / 8.0
			profile.append(Vector2(cos(a) * 0.235, sin(a) * 0.2 + 0.17))
		profile.append_array([Vector2(0.085, 0.42), Vector2(0.035, 0.5), Vector2(0, 0.54)])
		k.lathe("skin", profile, 12, Transform3D(), Vector2(1, 1))
		var p := k.part("skin")
		for i in p.positions.size():
			p.positions[i].z -= maxf(p.positions[i].y - 0.33, 0.0) * 0.55)
	_model("pet_face", func(k: Kit) -> void:
		k.grid("faces", 6, 4,
			func(x: float, y: float) -> Vector3:
				var a := (x - 0.5) * 1.55
				var b := (0.5 - y) * 1.35
				return Vector3(sin(a) * cos(b) * 0.243, sin(b) * 0.208 + 0.165, cos(a) * cos(b) * 0.243),
			func(x: float, _y: float) -> Vector3: return Vector3(sin((x - 0.5) * 1.55), 0, cos((x - 0.5) * 1.55)),
			func(x: float, y: float) -> Vector2: return Vector2(x * 0.25, y * 0.5)))
	_model("pet_foot", func(k: Kit) -> void: k.sphere("skin", Vector3(0, -0.01, 0.03), Vector3(0.062, 0.045, 0.085), 7, 4, Vector2.ONE))
	_model("pet_arm", func(k: Kit) -> void: k.sphere("skin", Vector3(0, -0.07, 0), Vector3(0.042, 0.09, 0.042), 6, 4, Vector2.ONE))
	_model("pet_leaf", func(k: Kit) -> void:
		k.cylinder("lime", Vector3.ZERO, 0.012, 0.1, 5, Vector2.ONE, 0.01, false)
		for side: float in [-1.0, 1.0]:
			k.sphere("lime", Vector3(side * 0.07, 0.115, 0), Vector3(0.075, 0.016, 0.042), 7, 4))
	_model("egg", func(k: Kit) -> void:
		k.lathe("skin", [Vector2(0, 0), Vector2(0.12, 0.03), Vector2(0.18, 0.13), Vector2(0.17, 0.25), Vector2(0.1, 0.38), Vector2(0, 0.42)], 12, Transform3D(), Vector2.ONE)
		for i in 7:
			var a := i * 2.4
			var y := 0.09 + i * 0.038
			k.sphere("aqua", Vector3(cos(a) * 0.165, y, sin(a) * 0.165), Vector3(0.035, 0.04, 0.035), 6, 4))

	_build_village_models()

	# The player.
	_model("player_body", func(k: Kit) -> void:
		k.lathe("aqua", [Vector2(0.0, 0.36), Vector2(0.17, 0.37), Vector2(0.2, 0.5), Vector2(0.17, 0.7), Vector2(0.1, 0.82), Vector2(0, 0.84)], 10)
		k.lathe("white", [Vector2(0.203, 0.5), Vector2(0.196, 0.58)], 10))
	_model("player_head", func(k: Kit) -> void:
		k.sphere("cream", Vector3(0, 0.2, 0), Vector3(0.21, 0.21, 0.2), 12, 8)
		k.sphere("navy", Vector3(0, 0.22, -0.02), Vector3(0.225, 0.225, 0.215), 12, 5, Vector2.ONE, 0.52, 1.0)
		k.sphere("orange", Vector3(0, 0.27, 0), Vector3(0.232, 0.2, 0.225), 12, 4, Vector2.ONE, 0.5, 1.0)
		k.disc("orange", Vector3(0, 0.27, 0.16), 0.2, 10, 1.0, Vector2(0.95, 0.9))
		for side: float in [-1.0, 1.0]:
			k.sphere("navy", Vector3(side * 0.075, 0.2, 0.185), Vector3(0.026, 0.042, 0.02), 6, 4))
	_model("player_arm", func(k: Kit) -> void:
		k.cylinder("aqua", Vector3(0, -0.15, 0), 0.05, 0.17, 7, Vector2.ONE, 0.055)
		k.cylinder("cream", Vector3(0, -0.29, 0), 0.036, 0.15, 6, Vector2.ONE, 0.036, false)
		k.sphere("cream", Vector3(0, -0.31, 0), Vector3.ONE * 0.048, 6, 4))
	_model("player_leg", func(k: Kit) -> void:
		k.cylinder("navy", Vector3(0, -0.2, 0), 0.07, 0.24, 7, Vector2.ONE, 0.08, false)
		k.cylinder("cream", Vector3(0, -0.34, 0), 0.042, 0.16, 6, Vector2.ONE, 0.045, false)
		k.sphere("orange", Vector3(0, -0.34, 0.04), Vector3(0.062, 0.05, 0.11), 7, 4))

	# The shopkeeper is a grown up one.
	_model("keeper", func(k: Kit) -> void:
		k.lathe("skin", [Vector2(0, 0), Vector2(0.5, 0.02), Vector2(0.62, 0.3), Vector2(0.5, 0.75), Vector2(0.4, 0.9), Vector2(0.46, 1.1), Vector2(0.44, 1.35), Vector2(0.25, 1.62), Vector2(0.08, 1.8), Vector2(0, 1.9)], 14, Transform3D(), Vector2.ONE)
		for side: float in [-1.0, 1.0]:
			k.sphere("red", Vector3(side * 0.13, 0.86, 0.43), Vector3(0.13, 0.08, 0.05), 7, 4)
			k.sphere("navy", Vector3(side * 0.15, 1.22, 0.42), Vector3(0.045, 0.075, 0.03), 7, 4)
			k.sphere("skin", Vector3(side * 0.55, 0.6, 0.12), Vector3(0.12, 0.24, 0.13), 8, 5, Vector2.ONE)
		k.sphere("navy", Vector3(0, 1.09, 0.45), Vector3(0.13, 0.03, 0.03), 8, 4)
		k.sphere("gold", Vector3(0, 0.86, 0.47), Vector3.ONE * 0.045, 6, 4))

	# Teleporter and effects.
	_model("pad", func(k: Kit) -> void:
		k.lathe("white", [Vector2(1.25, 0), Vector2(1.2, 0.14), Vector2(1.05, 0.17)], 24, Transform3D(), Vector2(8, 1))
		k.disc("pad", Vector3(0, 0.17, 0), 1.05, 24, 0.5 / 1.05)
		for i in 4:
			var a := TAU * (i + 0.5) / 4
			var at := Vector3(cos(a), 0, sin(a)) * 1.3
			k.lathe("aqua", [Vector2(0.1, 0), Vector2(0.08, 0.5), Vector2(0.05, 0.62)], 8, Transform3D(Basis(), at))
			k.sphere("lime", at + Vector3.UP * 0.7, Vector3.ONE * 0.1, 8, 5))
	_model("beam", func(k: Kit) -> void:
		k.lathe("beam", [Vector2(1.0, 0), Vector2(1.0, 1)], 16, Transform3D(), Vector2(4, 1)))
	_model("quad", func(k: Kit) -> void:
		k.grid("bubble", 1, 1, func(x: float, y: float) -> Vector3: return Vector3(x - 0.5, 0.5 - y, 0), func(_x: float, _y: float) -> Vector3: return Vector3.BACK, func(x: float, y: float) -> Vector2: return Vector2(x, y)))
	_model("shadow", func(k: Kit) -> void:
		k.grid("shadow", 1, 1, func(x: float, y: float) -> Vector3: return Vector3(x - 0.5, 0, y - 0.5), func(_x: float, _y: float) -> Vector3: return Vector3.UP, func(x: float, y: float) -> Vector2: return Vector2(x, y)))

	# Items.
	_model("berry", func(k: Kit) -> void:
		k.sphere("red", Vector3(-0.06, 0.09, 0), Vector3.ONE * 0.085, 8, 5)
		k.sphere("red", Vector3(0.07, 0.08, 0.03), Vector3.ONE * 0.08, 8, 5)
		k.cylinder("lime", Vector3(0, 0.14, 0), 0.012, 0.12, 5))
	_model("melon", func(k: Kit) -> void:
		k.sphere("lime", Vector3(0, 0.13, 0), Vector3(0.17, 0.13, 0.15), 10, 6)
		k.cylinder("wood", Vector3(0, 0.25, 0), 0.016, 0.06, 5))
	_model("cake", func(k: Kit) -> void:
		k.cylinder("cream", Vector3.ZERO, 0.14, 0.1, 12)
		k.cylinder("pink", Vector3(0, 0.1, 0), 0.15, 0.05, 12, Vector2(3, 1), 0.13)
		k.sphere("red", Vector3(0, 0.18, 0), Vector3.ONE * 0.045, 7, 4))
	_model("soap", func(k: Kit) -> void: k.sphere("mint", Vector3(0, 0.05, 0), Vector3(0.14, 0.05, 0.09), 10, 5))
	_model("float_ring", func(k: Kit) -> void:
		k.ring("stripes_red", Vector3(0, 0, 0), Vector2(0.2, 0.2), Vector2(0.075, 0.07), 14, 6, Vector2(3, 1)))
	_model("ball", func(k: Kit) -> void: k.sphere("stripes_blue", Vector3(0, 0.16, 0), Vector3.ONE * 0.16, 12, 7, Vector2(2, 1)))
	_model("hat", func(k: Kit) -> void:
		k.lathe("yellow", [Vector2(0.2, 0), Vector2(0.11, 0.02), Vector2(0.1, 0.1), Vector2(0, 0.13)], 12)
		k.disc("yellow", Vector3(0, 0.004, 0), 0.2, 12)
		k.lathe("red", [Vector2(0.114, 0.02), Vector2(0.108, 0.055)], 12))
	_model("crown", func(k: Kit) -> void:
		k.lathe("gold", [Vector2(0.09, 0), Vector2(0.105, 0.07)], 10)
		for i in 5:
			var a := TAU * i / 5
			k.sphere("gold", Vector3(cos(a), 0, sin(a)) * 0.105 + Vector3.UP * 0.09, Vector3.ONE * 0.026, 6, 4))
	_model("coin", func(k: Kit) -> void:
		var b := Basis(Vector3.RIGHT, PI / 2)
		k.lathe("gold", [Vector2(0, -0.03), Vector2(0.17, -0.03), Vector2(0.17, 0.03), Vector2(0, 0.03)], 12, Transform3D(b, Vector3.ZERO), Vector2.ONE, true)
		k.lathe("lamp", [Vector2(0, -0.034), Vector2(0.11, -0.034), Vector2(0.11, 0.034), Vector2(0, 0.034)], 10, Transform3D(b, Vector3.ZERO), Vector2.ONE, true))


## What grows and what is built on the island. Every model fits onto a tile of 2 x 2 m.
func _build_village_models() -> void:
	# For each kind of land: a plant without and one with its fruit, and something to collect.
	_model("plant_1", func(k: Kit) -> void:
		k.sphere("leaves", Vector3(0, 0.3, 0), Vector3(0.5, 0.36, 0.48), 9, 5)
		k.sphere("leaves", Vector3(0.25, 0.42, 0.1), Vector3.ONE * 0.28, 7, 4))
	_model("fruit_1", func(k: Kit) -> void:
		for i in 7:
			var a := i * 2.4
			k.sphere("red", Vector3(cos(a) * 0.42, 0.28 + (i % 3) * 0.13, sin(a) * 0.4), Vector3.ONE * 0.08, 6, 4))
	_model("plant_2", func(k: Kit) -> void:
		for i in 5:
			var a := TAU * i / 5
			k.sphere("lime", Vector3(cos(a) * 0.36, 0.08, sin(a) * 0.36), Vector3(0.24, 0.05, 0.2), 7, 4)
		k.ring("lime", Vector3(0, 0.05, 0), Vector2(0.3, 0.3), Vector2(0.025, 0.025), 10, 4))
	_model("fruit_2", func(k: Kit) -> void:
		for at: Vector3 in [Vector3(0.12, 0.17, 0.1), Vector3(-0.28, 0.15, -0.12)]:
			k.sphere("mint", at, Vector3(0.22, 0.18, 0.2), 9, 6)
			k.cylinder("wood", at + Vector3.UP * 0.16, 0.018, 0.07, 5))
	_model("plant_3", func(k: Kit) -> void:
		for m: Array in [[0.0, 0.0, 0.5], [0.3, 0.2, 0.34], [-0.28, 0.16, 0.3]]:
			k.cylinder("cream", Vector3(m[0], 0, m[1]), 0.06 * m[2] * 2, m[2] * 0.8, 6, Vector2.ONE, -1.0, false))
	_model("fruit_3", func(k: Kit) -> void:
		for m: Array in [[0.0, 0.0, 0.5], [0.3, 0.2, 0.34], [-0.28, 0.16, 0.3]]:
			k.lathe("glowcap", [Vector2(0.03, 0.72), Vector2(0.5, 0.68), Vector2(0.46, 0.86), Vector2(0.24, 1.04), Vector2(0, 1.08)], 9, Transform3D(Basis.from_scale(Vector3.ONE * m[2]), Vector3(m[0], 0, m[1]))))
	_model("plant_4", func(k: Kit) -> void:
		k.cylinder("wood", Vector3.ZERO, 0.05, 0.4, 5, Vector2.ONE, 0.03, false)
		for i in 4:
			var a := TAU * i / 4 + 0.4
			k.sphere("leaves", Vector3(cos(a) * 0.22, 0.42, sin(a) * 0.22), Vector3(0.2, 0.08, 0.15), 7, 4))
	_model("fruit_4", func(k: Kit) -> void:
		for i in 5:
			var a := TAU * i / 5
			k.lathe("ember", [Vector2(0, 0.08), Vector2(0.045, 0.2), Vector2(0.06, 0.32), Vector2(0, 0.36)], 6, Transform3D(Basis(), Vector3(cos(a) * 0.27, 0, sin(a) * 0.27))))
	_model("plant_5", func(k: Kit) -> void:
		k.cylinder("wood", Vector3.ZERO, 0.04, 0.55, 5, Vector2.ONE, 0.03, false)
		for i in 3:
			var a := TAU * i / 3
			k.sphere("mint", Vector3(cos(a) * 0.17, 0.3, sin(a) * 0.17), Vector3(0.15, 0.04, 0.1), 7, 4))
	_model("fruit_5", func(k: Kit) -> void:
		k.cylinder("cream", Vector3(0, 0.52, 0), 0.16, 0.12, 9)
		k.sphere("pink", Vector3(0, 0.68, 0), Vector3(0.21, 0.12, 0.21), 9, 5)
		k.sphere("red", Vector3(0, 0.82, 0), Vector3.ONE * 0.05, 6, 4))
	_model("stuff_1", func(k: Kit) -> void: _tree(k, Vector3.ZERO, 0.75))
	_model("stuff_2", func(k: Kit) -> void:
		for s: Array in [[0.0, 0.0, 0.3], [0.32, 0.25, 0.18], [-0.3, 0.2, 0.2]]:
			for i in 5:
				var a := -0.9 + i * 0.45
				k.sphere("pink" if i % 2 else "cream", Vector3(s[0] + sin(a) * s[2] * 0.6, cos(a) * s[2] * 0.55, s[1]), Vector3(0.24, 0.6, 0.3) * s[2], 6, 4))
	_model("stuff_3", func(k: Kit) -> void:
		for i in 4:
			var tilt := Basis(Vector3(cos(i * 1.9), 0, sin(i * 1.9)), 0.4 if i else 0.0)
			k.lathe("crystal", [Vector2(0.13, -0.1), Vector2(0.17, 0.55), Vector2(0, 0.95)], 5, Transform3D(tilt.scaled(Vector3.ONE * (0.6 + 0.35 * (i % 2))), Vector3.ZERO), Vector2.ONE, true))
	_model("stuff_4", func(k: Kit) -> void:
		_rock(k, Vector3(0, 0.25, 0), Vector3(0.55, 0.5, 0.5))
		_rock(k, Vector3(0.45, 0.1, 0.35), Vector3.ONE * 0.25)
		k.sphere("ember", Vector3(-0.1, 0.4, 0.42), Vector3(0.1, 0.16, 0.05), 6, 4))
	_model("stuff_5", func(k: Kit) -> void:
		k.cylinder("wood", Vector3.ZERO, 0.07, 0.8, 5, Vector2.ONE, -1.0, false)
		for at: Vector3 in [Vector3(0, 1.0, 0), Vector3(0.32, 0.82, 0.1), Vector3(-0.3, 0.86, -0.08), Vector3(0.05, 0.85, -0.3)]:
			k.sphere("fluff", at, Vector3(0.36, 0.3, 0.34), 8, 5))

	_model("bench", func(k: Kit) -> void:
		k.box("wood", Vector3(0, 0.32, 0), Vector3(1.3, 0.08, 0.42))
		k.box("wood", Vector3(0, 0.62, -0.2), Vector3(1.3, 0.3, 0.07))
		for side: float in [-0.5, 0.5]:
			k.box("aqua", Vector3(side, 0.15, 0), Vector3(0.09, 0.3, 0.38)))
	_model("lamp", func(k: Kit) -> void:
		k.cylinder("white", Vector3.ZERO, 0.05, 1.5, 7, Vector2.ONE, 0.035, false)
		k.cylinder("aqua", Vector3.ZERO, 0.16, 0.1, 9)
		k.sphere("lamp", Vector3(0, 1.62, 0), Vector3.ONE * 0.18, 9, 6))
	_model("flowerbed", func(k: Kit) -> void:
		k.ring("wood", Vector3(0, 0.08, 0), Vector2(0.7, 0.5), Vector2(0.07, 0.09), 14, 5)
		k.disc("leaves", Vector3(0, 0.1, 0), 1.0, 14, 1.0, Vector2(0.68, 0.48))
		for i in 11:
			var a := i * 2.4
			var at := Vector3(cos(a) * 0.55, 0.1, sin(a) * 0.36) * Vector3(sqrt(i / 11.0), 1, sqrt(i / 11.0))
			k.cylinder("lime", at, 0.012, 0.2, 4, Vector2.ONE, -1.0, false)
			k.sphere(["pink", "yellow", "white", "orange"][i % 4], at + Vector3.UP * 0.24, Vector3(0.09, 0.05, 0.09), 7, 4))
	_model("hut", func(k: Kit) -> void:
		k.lathe("cream", [Vector2(0.72, 0), Vector2(0.78, 0.4), Vector2(0.7, 0.85)], 14, Transform3D(), Vector2(4, 1))
		k.lathe("aqua", [Vector2(0.98, 0.75), Vector2(0.8, 1.05), Vector2(0.4, 1.4), Vector2(0.1, 1.62), Vector2(0, 1.68)], 14)
		k.sphere("lime", Vector3(0, 1.7, 0), Vector3.ONE * 0.1, 7, 5)
		k.sphere("navy", Vector3(0, 0.28, 0.66), Vector3(0.28, 0.4, 0.15), 9, 6)
		k.sphere("lamp", Vector3(0.52, 0.55, 0.52), Vector3.ONE * 0.12, 7, 5))
	_model("kitchen", func(k: Kit) -> void:
		k.cylinder("stone", Vector3(-0.2, 0, 0), 0.48, 0.42, 12, Vector2.ONE, 0.44)
		k.lathe("navy", [Vector2(0.2, 0.42), Vector2(0.4, 0.55), Vector2(0.42, 0.8), Vector2(0.36, 0.82)], 12, Transform3D(Basis(), Vector3(-0.2, 0, 0)))
		k.disc("orange", Vector3(-0.2, 0.77, 0), 0.37, 12)
		k.sphere("ember", Vector3(-0.2, 0.2, 0.42), Vector3(0.18, 0.14, 0.08), 7, 4)
		k.box("wood", Vector3(0.6, 0.45, 0), Vector3(0.5, 0.07, 0.8))
		for z: float in [-0.3, 0.3]:
			k.box("wood", Vector3(0.6, 0.2, z), Vector3(0.08, 0.42, 0.08))
		k.sphere("red", Vector3(0.6, 0.54, 0.1), Vector3.ONE * 0.08, 6, 4)
		k.sphere("lime", Vector3(0.65, 0.55, -0.15), Vector3.ONE * 0.1, 7, 4))
	_model("workshop", func(k: Kit) -> void:
		k.box("wood", Vector3(0, 0.5, 0.1), Vector3(1.4, 0.1, 0.65))
		for side: float in [-0.6, 0.6]:
			k.box("wood", Vector3(side, 0.24, 0.1), Vector3(0.1, 0.48, 0.55))
			k.cylinder("white", Vector3(side * 1.15, 0, -0.45), 0.045, 1.5, 6, Vector2.ONE, -1.0, false)
		k.grid("stripes_red", 4, 2, func(x: float, y: float) -> Vector3: return Vector3((x - 0.5) * 1.7, 1.55 - y * 0.35, -0.6 + y * 1.1), func(_x: float, _y: float) -> Vector3: return Vector3(0, 1, 0.3).normalized(), func(x: float, y: float) -> Vector2: return Vector2(x * 3, y))
		k.box("stone", Vector3(-0.35, 0.63, 0.1), Vector3(0.24, 0.16, 0.2))
		k.sphere("gold", Vector3(0.3, 0.62, 0.15), Vector3.ONE * 0.08, 7, 4))
	_model("bath", func(k: Kit) -> void:
		k.lathe("tiles_blue", [Vector2(0.95, 0), Vector2(0.95, 0.36)], 18, Transform3D(), Vector2(6, 0.5))
		k.ring("white", Vector3(0, 0.36, 0), Vector2(0.9, 0.9), Vector2(0.08, 0.06), 18, 6)
		k.disc("water", Vector3(0, 0.3, 0), 0.88, 18, 0.6)
		k.disc("sea", Vector3(0, 0.1, 0), 0.9, 18))
	_model("piano", func(k: Kit) -> void:
		k.box("white", Vector3(0, 0.5, -0.15), Vector3(1.2, 0.95, 0.4))
		k.box("white", Vector3(0, 0.55, 0.16), Vector3(1.2, 0.1, 0.3))
		k.box("cream", Vector3(0, 0.61, 0.18), Vector3(1.1, 0.03, 0.22))
		for i in 7:
			k.box("navy", Vector3(-0.45 + i * 0.15, 0.63, 0.14), Vector3(0.05, 0.04, 0.13))
		k.box("gold", Vector3(0, 0.98, -0.15), Vector3(1.24, 0.04, 0.44))
		k.cylinder("aqua", Vector3(0, 0, 0.62), 0.2, 0.3, 10))
	_model("studio", func(k: Kit) -> void:
		k.cylinder("wood", Vector3.ZERO, 0.5, 0.16, 12)
		_rock(k, Vector3(0, 0.62, 0), Vector3(0.36, 0.5, 0.34))
		k.box("wood", Vector3(0.65, 0.2, 0.3), Vector3(0.35, 0.4, 0.3))
		k.cylinder("stone", Vector3(0.65, 0.4, 0.3), 0.03, 0.25, 5))
	_model("telescope", func(k: Kit) -> void:
		for i in 3:
			var a := TAU * i / 3
			k.sweep("wood", [Vector3(cos(a) * 0.4, 0, sin(a) * 0.4), Vector3(0, 0.85, 0)], [Vector2(-0.03, 0), Vector2(0, 0.03), Vector2(0.03, 0), Vector2(0, -0.03), Vector2(-0.03, 0)], Vector2.ONE, true)
		var tube := Transform3D(Basis(Vector3.RIGHT, 0.85), Vector3(0, 0.95, 0))
		k.lathe("aqua", [Vector2(0.09, -0.35), Vector2(0.09, 0.1), Vector2(0.13, 0.14), Vector2(0.13, 0.6)], 10, tube)
		k.lathe("gold", [Vector2(0.145, 0.52), Vector2(0.145, 0.62), Vector2(0, 0.62)], 10, tube, Vector2.ONE, true))
	_model("site", func(k: Kit) -> void:
		for x: float in [-0.7, 0.7]:
			for z: float in [-0.7, 0.7]:
				k.cylinder("orange", Vector3(x, 0, z), 0.05, 0.55, 6)
			k.box("yellow", Vector3(x, 0.42, 0), Vector3(0.03, 0.08, 1.4))
			k.box("yellow", Vector3(0, 0.42, x), Vector3(1.4, 0.08, 0.03))
		for i in 3:
			k.cylinder("wood", Vector3(-0.35 + i * 0.3, 0.02, -0.1), 0.1, 0.3, 6))
	_model("plinth", func(k: Kit) -> void:
		k.cylinder("white", Vector3.ZERO, 0.42, 0.1, 14)
		k.cylinder("white", Vector3(0, 0.1, 0), 0.34, 0.3, 14))
	_model("grave", func(k: Kit) -> void:
		k.sphere("stone", Vector3(0, 0.22, 0), Vector3(0.32, 0.42, 0.14), 10, 6)
		k.sphere("aqua", Vector3(0, 0.36, 0.13), Vector3(0.07, 0.1, 0.03), 7, 4)
		for i in 5:
			k.sphere(["pink", "white"][i % 2], Vector3(-0.35 + i * 0.17, 0.06, 0.25), Vector3(0.07, 0.05, 0.07), 6, 4))
	_model("watergun", func(k: Kit) -> void:
		k.sphere("orange", Vector3(0, 0.0, -0.1), Vector3(0.2, 0.2, 0.3), 9, 6)
		k.lathe("yellow", [Vector2(0.1, 0), Vector2(0.09, 0.6), Vector2(0.14, 0.7), Vector2(0.11, 0.72)], 10, Transform3D(Basis(Vector3.RIGHT, PI / 2), Vector3(0, 0, 0.1)))
		k.sphere("aqua", Vector3(0, 0.26, -0.12), Vector3(0.16, 0.14, 0.2), 8, 5))
	_model("gunstand", func(k: Kit) -> void:
		k.cylinder("white", Vector3.ZERO, 0.36, 0.12, 14)
		k.cylinder("aqua", Vector3(0, 0.1, 0), 0.09, 0.62, 8))
	_model("glowcap", func(k: Kit) -> void:
		k.cylinder("cream", Vector3.ZERO, 0.045, 0.14, 6)
		k.lathe("glowcap", [Vector2(0.03, 0.12), Vector2(0.15, 0.12), Vector2(0.12, 0.2), Vector2(0, 0.25)], 9))
	_model("pepper", func(k: Kit) -> void: k.lathe("ember", [Vector2(0, 0), Vector2(0.05, 0.1), Vector2(0.075, 0.22), Vector2(0, 0.27)], 7))


#endregion
#region Pieces of the levels


func _tree(k: Kit, at: Vector3, size: float, leaves := "leaves") -> void:
	k.cylinder("wood", at - Vector3.UP * 0.3, 0.17 * size, 1.6 * size, 7, Vector2(1, 1), 0.1 * size, false)
	var top := at + Vector3.UP * 1.9 * size
	k.sphere(leaves, top, Vector3(0.95, 0.85, 0.95) * size, 10, 7)
	if at != Vector3.ZERO and _root:
		_root.crowns.append_array([top.x, top.y, top.z, 1.25 * size])
	k.sphere(leaves, top + Vector3(0.6, -0.25, 0.3) * size, Vector3.ONE * 0.6 * size, 8, 5)
	k.sphere(leaves, top + Vector3(-0.55, -0.15, -0.25) * size, Vector3.ONE * 0.62 * size, 8, 5)


func _palm(k: Kit, at: Vector3, size: float, lean: Vector3) -> void:
	var path: PackedVector3Array = []
	for i in 6:
		var t := i / 5.0
		path.append(at + Vector3.UP * (t * 3.2 * size - 0.2) + lean * t * t)
	var section: PackedVector2Array = []
	for i in 7:
		section.append(Vector2(cos(-TAU * i / 6), sin(-TAU * i / 6)) * 0.13 * size)
	k.sweep("wood", path, section, Vector2(1, 3), true)
	var top := path[5]
	for i in 7:
		var a := TAU * i / 7 + at.x
		var out := Vector3(cos(a), 0, sin(a))
		var side := Vector3(-sin(a), 0, cos(a))
		k.grid("leaves_flat", 2, 4,
			func(x: float, y: float) -> Vector3:
				var width := sin(clampf(y * 0.9 + 0.12, 0, 1) * PI) * 0.34 * size
				return top + out * y * 1.7 * size + Vector3.UP * (0.5 * y - 1.25 * y * y - absf(x - 0.5) * 0.3) * size + side * (x - 0.5) * 2 * width,
			func(_x: float, y: float) -> Vector3: return (Vector3.UP + out * y).normalized(),
			func(x: float, y: float) -> Vector2: return Vector2(x, y * 2))
	for i in 3:
		k.sphere("wood", top + Vector3(cos(i * 2.1), -0.8, sin(i * 2.1)) * 0.17 * size, Vector3.ONE * 0.12 * size, 6, 4)


func _rock(k: Kit, at: Vector3, size: Vector3, material := "rock") -> void:
	var first := k.part(material).positions.size()
	k.sphere(material, Vector3.ZERO, Vector3.ONE, 9, 6, Vector2(2, 1.5))
	var p := k.part(material)
	for i in range(first, p.positions.size()):
		var v := p.positions[i]
		var bump := 1.0 + _noise.get_noise_3d(v.x * 9 + at.x * 7, v.y * 9, v.z * 9 + at.z * 7) * 0.45
		p.positions[i] = at + v * bump * size
		p.normals[i] = (p.normals[i] / size).normalized()


func _umbrella(k: Kit, at: Vector3, material: String) -> void:
	k.cylinder("white", at, 0.04, 2.1, 6, Vector2.ONE, -1.0, false)
	k.lathe(material, [Vector2(1.25, 1.75), Vector2(0.75, 2.05), Vector2(0, 2.25)], 16, Transform3D(Basis(), at), Vector2(4, 1))


func _mushroom(k: Kit, at: Vector3, size: float, cap := "mushroom_glow") -> void:
	k.lathe("cream", [Vector2(0.24, -0.2), Vector2(0.15, 0.5), Vector2(0.2, 1.15)], 9, Transform3D(Basis.from_scale(Vector3.ONE * size), at))
	k.lathe(cap, [Vector2(0.18, 1.1), Vector2(0.8, 0.98), Vector2(0.86, 1.1), Vector2(0.62, 1.45), Vector2(0.3, 1.62), Vector2(0, 1.66)], 14, Transform3D(Basis.from_scale(Vector3.ONE * size), at), Vector2(4, 2))


func _turbine(k: Kit, at: Vector3, size: float) -> void:
	k.cylinder("white", at - Vector3.UP * 0.3, 0.12 * size, 4.6 * size, 8, Vector2.ONE, 0.06 * size)
	k.sphere("white", at + Vector3(0, 4.35 * size, 0.08), Vector3(0.13, 0.13, 0.24) * size, 8, 5)
	var blades := Kit.new()
	for i in 3:
		var a := Basis(Vector3.BACK, TAU * i / 3)
		blades.grid("white", 1, 3,
			func(x: float, y: float) -> Vector3: return a * Vector3((x - 0.35) * lerpf(0.26, 0.06, y), y * 1.7 + 0.05, (x - 0.5) * 0.1) * size,
			func(_x: float, _y: float) -> Vector3: return Vector3.BACK,
			func(x: float, y: float) -> Vector2: return Vector2(x, y))
	blades.sphere("orange", Vector3.ZERO, Vector3.ONE * 0.12 * size, 8, 5)
	var node := _dynamic(blades, "Spin%d" % _root.get_child_count(), at + Vector3(0, 4.35 * size, 0.36 * size))
	node.material_override = null


func _plants(count: int, material: String, area: Dictionary) -> void:
	var k := Kit.new()
	while count > 0:
		var at := Vector2(_random.randf_range(-13, 13), _random.randf_range(-13, 13))
		var ground: String = area.ground.call(at.x, at.y)
		if not ground.begins_with("grass") or not _is_free(area, at, 0.2):
			continue
		count -= 1
		var cell := Rect2(0.5 if _random.randf() < 0.4 else 0.0, 0, 0.5, 1)
		var size := _random.randf_range(0.45, 0.8)
		k.cross_quads(material, Vector3(at.x, area.height.call(at.x, at.y) - 0.03, at.y), Vector2(size, size), _random.randf() * PI, cell)
	var node := _dynamic(k, "Plants")
	node.gi_mode = GeometryInstance3D.GI_MODE_DISABLED


func _is_free(area: Dictionary, at: Vector2, margin: float) -> bool:
	for pool: Array in area.pools:
		if ((at - Vector2(pool[0], pool[1])) / (Vector2(pool[2], pool[3]) + Vector2.ONE * (margin + 0.4))).length() < 1.0:
			return false
	for b: Array in area.blockers:
		if at.distance_to(Vector2(b[0], b[1])) < b[2] + margin:
			return false
	return at.distance_to(Vector2(area.pad.x, area.pad.z)) > 1.7


func _pool_height(area: Dictionary, h: float, x: float, z: float) -> float:
	for pool: Array in area.pools:
		var t := ((Vector2(x, z) - Vector2(pool[0], pool[1])) / Vector2(pool[2], pool[3])).length()
		h = lerpf(h, pool[4] - pool[5], 1.0 - smoothstep(0.76, 1.08, t))
	return h


#endregion
#region Scenes


func _add(node: Node, name: String, parent: Node = null) -> Node:
	node.name = name
	(parent if parent else _root).add_child(node)
	node.owner = _root
	return node


## Lit in realtime, or not at all.
func _dynamic(kit: Kit, name: String, at := Vector3.ZERO) -> MeshInstance3D:
	var node := MeshInstance3D.new()
	node.mesh = _save_mesh(kit, "%s/%s.res" % [_folder, name.to_snake_case()])
	node.position = at
	node.gi_mode = GeometryInstance3D.GI_MODE_DISABLED
	node.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
	_add(node, name)
	node.layers = 3 # The second one is for the reflection probe.
	return node


## Gets a lightmap. texel_size is in meters.
func _baked(kit: Kit, name: String, texel_size: float) -> void:
	var mesh := kit.commit(_material)
	if texel_size > 0.0:
		var error := mesh.lightmap_unwrap(Transform3D.IDENTITY, texel_size)
		if error != OK:
			push_error("Can't unwrap %s: %s" % [name, error_string(error)])
	else:
		mesh.lightmap_size_hint = Vector2i.ONE * CHUNK_TEXELS
	var path := "%s/%s.res" % [_folder, name.to_snake_case()]
	ResourceSaver.save(mesh, path, ResourceSaver.FLAG_COMPRESS)
	mesh.take_over_path(path)
	var node := MeshInstance3D.new()
	node.mesh = mesh
	node.gi_mode = GeometryInstance3D.GI_MODE_STATIC
	_add(node, name, _static)
	node.layers = 3


func _light(at: Vector3, color: Color, energy: float, reach: float) -> void:
	var light := OmniLight3D.new()
	light.position = at
	light.light_color = color
	light.light_energy = energy
	light.omni_range = reach
	light.shadow_enabled = false
	light.light_bake_mode = Light3D.BAKE_STATIC
	light.light_specular = 0.0
	_add(light, "Light%d" % _root.get_child_count())


func _ground(area: Dictionary) -> void:
	var height: Callable = area.height
	var step := HALF * 2 / CELLS
	var per_chunk := CELLS / CHUNKS
	# Flat ground of one material needs few triangles.
	var materials := {}
	var levels := {}
	for z in CELLS + 1:
		for x in CELLS + 1:
			var q := Vector2(x, z) * step - Vector2.ONE * HALF
			levels[Vector2i(x, z)] = height.call(q.x, q.y)
			if x < CELLS and z < CELLS:
				materials[Vector2i(x, z)] = area.ground.call(q.x + step * 0.5, q.y + step * 0.5)
	var is_flat := func(rect: Rect2i) -> bool:
		for z in rect.size.y + 1:
			for x in rect.size.x + 1:
				var v := rect.position + Vector2i(x, z)
				if absf(levels[v] - levels[rect.position]) > 0.001:
					return false
				if x < rect.size.x and z < rect.size.y and materials[v] != materials[rect.position]:
					return false
		return true
	var patches: Array[Rect2i] = []
	var corners := {}
	var taken := {}
	for cell in CELLS * CELLS:
		var c := Vector2i(cell % CELLS, cell / CELLS)
		if taken.has(c):
			continue
		var patch := Rect2i(c, Vector2i.ONE)
		for axis: Vector2i in [Vector2i(1, 0), Vector2i(0, 1)]:
			while is_flat.call(patch):
				var wider := Rect2i(patch.position, patch.size + axis)
				if (wider.end - Vector2i.ONE) / per_chunk != c / per_chunk or not is_flat.call(wider):
					break
				var free := true
				for z in wider.size.y:
					for x in wider.size.x:
						free = free and not taken.has(c + Vector2i(x, z))
				if not free:
					break
				patch = wider
		patches.append(patch)
		for z in patch.size.y:
			for x in patch.size.x:
				taken[c + Vector2i(x, z)] = true
		for v: Vector2i in [patch.position, patch.end, patch.position + Vector2i(patch.size.x, 0), patch.position + Vector2i(0, patch.size.y)]:
			corners[v] = true
	for chunk in CHUNKS * CHUNKS:
		var k := Kit.new()
		var origin := Vector2i(chunk % CHUNKS, chunk / CHUNKS) * per_chunk
		var used := {}
		for patch: Rect2i in patches:
			if patch.position / per_chunk != origin / per_chunk:
				continue
			var material: String = materials[patch.position]
			var p := k.part(material)
			var vertex := func(at: Vector2) -> int:
				var key := [material, at]
				if not used.has(key):
					used[key] = p.positions.size()
					var q := at * step - Vector2.ONE * HALF
					p.positions.append(Vector3(q.x, height.call(q.x, q.y), q.y))
					var slope := Vector2(height.call(q.x + 0.2, q.y) - height.call(q.x - 0.2, q.y), height.call(q.x, q.y + 0.2) - height.call(q.x, q.y - 0.2)) / 0.4
					p.normals.append(Vector3(-slope.x, 1, -slope.y).normalized())
					p.uvs.append(q / (2.0 if material.begins_with("tiles") else 3.0))
					# The chunks share their outer texels, or seams would show.
					p.uv2s.append(((at - Vector2(origin)) / per_chunk * (CHUNK_TEXELS - 3) + Vector2.ONE * 1.5) / CHUNK_TEXELS)
				return used[key]
			# Around the patch, with the corners of its neighbors: no gaps.
			var border: Array[Vector2i] = []
			for i in patch.size.x:
				border.append(patch.position + Vector2i(i, 0))
			for i in patch.size.y:
				border.append(patch.position + Vector2i(patch.size.x, i))
			for i in patch.size.x:
				border.append(patch.end - Vector2i(i, 0))
			for i in patch.size.y:
				border.append(patch.end - Vector2i(patch.size.x, i))
			border = border.filter(func(v: Vector2i) -> bool: return corners.has(v))
			if border.size() == 4:
				var c := border.map(func(v: Vector2i) -> int: return vertex.call(Vector2(v)))
				k._triangle(p, c[0], c[1], c[3])
				k._triangle(p, c[1], c[2], c[3])
			else:
				var middle: int = vertex.call(Vector2(patch.position) + Vector2(patch.size) * 0.5)
				for i in border.size():
					k._triangle(p, middle, vertex.call(Vector2(border[i])), vertex.call(Vector2(border[(i + 1) % border.size()])))
		_baked(k, "Ground%d" % chunk, 0.0)
	var heights: PackedFloat32Array = []
	for z in CELLS + 1:
		for x in CELLS + 1:
			heights.append(height.call(x * step - HALF, z * step - HALF))
	_root.heights = heights


func _water(area: Dictionary, material: String) -> void:
	for i in area.pools.size():
		var pool: Array = area.pools[i]
		var k := Kit.new()
		k.disc(material, Vector3.ZERO, 1.0, 28, 0.35, Vector2(pool[2], pool[3]) * 1.03, 4)
		_dynamic(k, "Water%d" % i, Vector3(pool[0], pool[4], pool[1]))
		_root.pools.append_array([pool[0], pool[1], pool[2], pool[3], pool[4], pool[5]])
	_reflections(area)


## What the water of the pools mirrors. Takes a picture once, of all that never moves.
func _reflections(area: Dictionary) -> void:
	var probe := ReflectionProbe.new()
	probe.position = Vector3(area.pools[0][0], 1.2, area.pools[0][1])
	probe.size = Vector3.ONE * 60.0
	probe.max_distance = 90.0
	probe.cull_mask = 2
	_add(probe, "Reflections")


func _sky(material: String) -> void:
	var k := Kit.new()
	k.lathe(material, [Vector2(58, -9), Vector2(60, 0), Vector2(56, 14), Vector2(44, 32), Vector2(24, 46), Vector2(0, 52)], 24, Transform3D(), Vector2(2, 1), false, true)
	var p := k.part(material)
	for i in p.uvs.size():
		p.uvs[i].y = clampf(0.93 - p.positions[i].y / 56.0, 0.0, 1.0)
	_dynamic(k, "Sky")


func _build_area(name: String) -> bool:
	print("Building ", name)
	_folder = "res://areas/" + name
	DirAccess.make_dir_recursive_absolute(_folder)
	_random.seed = hash(name)
	_root = Node3D.new()
	_root.name = name.to_pascal_case()
	_root.set_script(IsleScript if name == "isle" else AreaScript)
	_static = Node3D.new()
	_add(_static, "Static")

	var environment := Environment.new()
	environment.background_mode = Environment.BG_COLOR
	environment.ambient_light_source = Environment.AMBIENT_SOURCE_COLOR
	environment.fog_enabled = true
	environment.fog_mode = Environment.FOG_MODE_DEPTH
	environment.fog_sky_affect = 0.0
	environment.fog_depth_curve = 1.0
	environment.fog_depth_begin = 12.0
	environment.fog_depth_end = 60.0

	var area: Dictionary = call("_describe_" + name)
	_root.title = area.title
	_root.music = load("res://sounds/%s" % area.music)
	_root.pad = area.pad
	_root.pad.y = area.height.call(area.pad.x, area.pad.z)
	_root.spawn = area.spawn
	_root.limit = area.limit
	_root.bubble_color = area.get("bubble_color", Color.WHITE)
	for b: Array in area.blockers:
		_root.blockers.append_array(b)
	environment.background_color = area.horizon
	environment.fog_light_color = area.horizon
	environment.ambient_light_color = area.ambient
	environment.ambient_light_energy = area.ambient_energy
	environment.fog_enabled = area.get("fog", true)
	call("_build_" + name, area)

	var world := WorldEnvironment.new()
	world.environment = environment
	_add(world, "Environment")
	if area.has("sun"):
		var sun := DirectionalLight3D.new()
		sun.rotation_degrees = area.sun_angle
		sun.light_color = area.sun
		sun.light_energy = area.sun_energy
		sun.light_bake_mode = Light3D.BAKE_DISABLED if area.has("dynamic") else Light3D.BAKE_STATIC
		sun.light_angular_distance = 1.5
		sun.light_specular = 0.0
		_add(sun, "Sun")

	if area.has("dynamic"):
		# Nothing to bake, everything can change.
		var moving := PackedScene.new()
		moving.pack(_root)
		ResourceSaver.save(moving, _folder + ".tscn")
		_root.free()
		return true

	var gi := LightmapGI.new()
	gi.quality = LightmapGI.BAKE_QUALITY_MEDIUM
	gi.bounces = 3
	gi.directional = false
	gi.interior = name == "shop"
	gi.use_denoiser = true
	gi.max_texture_size = 2048
	gi.generate_probes_subdiv = LightmapGI.GENERATE_PROBES_SUBDIV_8
	gi.environment_mode = LightmapGI.ENVIRONMENT_MODE_CUSTOM_COLOR
	gi.environment_custom_color = area.ambient
	gi.environment_custom_energy = area.ambient_energy
	_add(gi, "LightmapGI")

	# Bakes need the scene in a tree, and a frame for the renderer to see it.
	get_tree().root.add_child(_root)
	for i in 3:
		await get_tree().process_frame
	var started := Time.get_ticks_msec()
	var error: int = gi.bake(_root, _folder + "/lightmap.lmbake")
	print("Lightmap of %s: %s, %.1f s" % [name, "done" if error == LightmapGI.BAKE_ERROR_OK else "error %d" % error, (Time.get_ticks_msec() - started) / 1000.0])
	get_tree().root.remove_child(_root)

	var scene := PackedScene.new()
	scene.pack(_root)
	ResourceSaver.save(scene, _folder + ".tscn")
	_root.free()
	return error == LightmapGI.BAKE_ERROR_OK


func _describe_meadow() -> Dictionary:
	var area := {
		"title": "Aqua Meadow", "music": "meadow.ogg", "limit": 10.6, "pad": Vector3(7.2, 0, 4.6), "spawn": Vector3(5.2, 0, 5.4),
		"pools": [[0.0, -5.6, 5.0, 3.6, -0.22, 1.15]],
		"blockers": [[-7.6, 1.2, 0.5], [6.6, -2.2, 0.5], [-5.4, 7.4, 0.45], [2.4, 8.8, 0.5], [-6.2, -5.4, 0.9], [6.0, -7.0, 1.0]],
		"horizon": Color(0.86, 0.96, 0.98), "ambient": Color(0.62, 0.84, 1.0), "ambient_energy": 0.75,
		"sun": Color(1.0, 0.96, 0.84), "sun_energy": 1.0, "sun_angle": Vector3(-48, 38, 0),
	}
	area.height = func(x: float, z: float) -> float:
		var r := Vector2(x, z).length()
		var h := _noise.get_noise_2d(x, z) * 0.35 * smoothstep(2.0, 7.0, r)
		h += smoothstep(9.8, 14.0, r) * (2.4 + _noise.get_noise_2d(x * 0.7 + 40, z * 0.7) * 3.0)
		var cliff := smoothstep(-9.0, -10.4, z) * (1.0 - smoothstep(2.6, 6.5, absf(x)))
		h = lerpf(h, 4.4, cliff)
		return _pool_height(area, h, x, z)
	area.ground = func(x: float, z: float) -> String:
		if z < -8.6 and absf(x) < 4.6 + _noise.get_noise_2d(x * 3, z * 3) * 2:
			return "rock"
		if ((Vector2(x, z) - Vector2(0, -5.6)) / Vector2(5.5, 4.1)).length() < 1.0:
			return "sand"
		var trail := absf(z - 4.8 - sin(x * 0.5) * 1.4)
		return "path" if trail < 0.8 and x < 7.5 and x > -9.0 else "grass"
	return area


func _build_meadow(area: Dictionary) -> void:
	_ground(area)
	_water(area, "pool")
	_sky("sky_meadow")
	var height: Callable = area.height
	var trees := [Kit.new(), Kit.new()]
	for t: Array in [[-7.6, 1.2, 1.2], [6.6, -2.2, 1.05], [-5.4, 7.4, 1.0], [2.4, 8.8, 1.25], [11.6, 1.0, 1.4], [-11.4, -4.0, 1.5], [-10.6, 8.0, 1.2], [9.6, 9.0, 1.3], [-1.0, 12.2, 1.4]]:
		_tree(trees[0 if t[0] < 0 else 1], Vector3(t[0], height.call(t[0], t[1]), t[1]), t[2])
	_baked(trees[0], "TreesWest", 0.22)
	_baked(trees[1], "TreesEast", 0.22)
	var rocks := Kit.new()
	for r: Array in [[-3.3, -9.2, 1.3], [3.4, -9.4, 1.5], [-6.2, -5.4, 0.9], [6.0, -7.0, 1.0], [-2.3, -10.6, 1.2], [2.4, -10.8, 1.1], [-4.6, -7.8, 0.7], [4.9, -3.0, 0.45], [-1.6, -8.8, 0.45], [1.9, -8.7, 0.5]]:
		_rock(rocks, Vector3(r[0], height.call(r[0], r[1]) + r[2] * 0.2, r[1]), Vector3(1.1, 0.85, 1.0) * r[2])
	_baked(rocks, "Rocks", 0.2)
	var turbines := Kit.new()
	_turbine(turbines, Vector3(-9.6, height.call(-9.6, -9.0), -9.0), 1.25)
	_turbine(turbines, Vector3(10.4, height.call(10.4, -8.4), -8.4), 1.0)
	_baked(turbines, "Turbines", 0.25)

	# The waterfall runs over the edge of the cliff.
	var fall := Kit.new()
	fall.grid("waterfall", 6, 10,
		func(x: float, y: float) -> Vector3:
			var a := minf(y * 3.2, 1.0) * PI / 2
			var out := sin(a) * 0.9 + maxf(y - 0.31, 0) * 0.5
			var drop := (1.0 - cos(a)) * 0.6 + maxf(y - 0.31, 0) * 6.0
			return Vector3((x - 0.5) * lerpf(2.8, 3.5, y), 4.6 - drop, -10.2 + out + cos((x - 0.5) * PI) * 0.35 * y),
		func(_x: float, _y: float) -> Vector3: return Vector3.BACK,
		func(x: float, y: float) -> Vector2: return Vector2(x * 1.4, -y * 1.6))
	_dynamic(fall, "Waterfall")
	var foam := Kit.new()
	for i in 5:
		foam.grid("foam", 1, 1,
			func(x: float, y: float) -> Vector3: return Vector3((i - 2) * 0.75 + (x - 0.5) * 1.5, 0.02 + i * 0.004, (y - 0.5) * 1.4),
			func(_x: float, _y: float) -> Vector3: return Vector3.UP, func(x: float, y: float) -> Vector2: return Vector2(x, y))
	_dynamic(foam, "Foam", Vector3(0, -0.2, -8.6))
	_root.splash = Vector3(0, -0.1, -8.6)
	_plants(70, "plants", area)


func _describe_park() -> Dictionary:
	var area := {
		"title": "Splash Park", "music": "park.ogg", "limit": 11.2, "pad": Vector3(8.0, 0, 6.0), "spawn": Vector3(6.0, 0, 6.4),
		"pools": [[1.2, -1.4, 5.0, 4.0, -0.2, 1.35], [-7.2, 6.2, 2.3, 2.0, -0.18, 0.6]],
		"blockers": [[-7.0, -6.6, 1.5], [8.2, -1.2, 0.3], [6.8, -7.0, 0.3], [-1.6, 8.6, 0.3], [-10.0, 1.6, 0.35], [9.6, 2.2, 0.35], [2.0, -8.8, 0.35], [-7.2, 6.2, 0.5]],
		"horizon": Color(0.9, 0.98, 0.98), "ambient": Color(0.66, 0.88, 1.0), "ambient_energy": 0.8,
		"sun": Color(1.0, 0.95, 0.82), "sun_energy": 1.0, "sun_angle": Vector3(-56, -35, 0),
		"bubble_color": Color(1.0, 0.95, 0.8),
	}
	area.height = func(x: float, z: float) -> float:
		var r := Vector2(x, z).length()
		var h := smoothstep(10.8, 14.0, r) * (0.9 + _noise.get_noise_2d(x, z) * 1.6)
		return _pool_height(area, h, x, z)
	area.ground = func(x: float, z: float) -> String:
		for pool: Array in area.pools:
			var t := ((Vector2(x, z) - Vector2(pool[0], pool[1])) / (Vector2(pool[2], pool[3]) + Vector2.ONE * 0.1)).length()
			if t < 1.0:
				return "tiles_blue"
			if t < 1.0 + 1.1 / pool[2]:
				return "tiles_coral"
		return "tiles_white" if Vector2(x, z).length() < 9.8 else "sand"
	return area


func _build_park(area: Dictionary) -> void:
	_ground(area)
	_water(area, "pool")
	_sky("sky_park")
	var height: Callable = area.height

	# The slide: around the tower, then towards the middle of the pool.
	var tower := Vector3(-7.0, 0, -6.6)
	var curve := Curve3D.new()
	var path: PackedVector3Array = []
	var from := PI * 0.5
	var turn := -TAU * 1.42
	for i in 33:
		var t := i / 32.0
		var a := from + turn * t
		path.append(tower + Vector3(cos(a) * 2.35, lerpf(4.75, 1.55, t), sin(a) * 2.35))
	var end := path[32]
	var forward := (path[32] - path[31]).normalized()
	var target := Vector3(-1.7, 0.25, -2.6)
	for i in range(1, 15):
		var t := i / 14.0
		path.append(end.bezier_interpolate(end + forward * 1.8, target + Vector3(-2.2, 0.35, -0.9), target, t))
	for q in path:
		curve.add_point(q)
	curve.bake_interval = 0.25
	path = curve.tessellate_even_length(3, 0.6)
	var section: PackedVector2Array = []
	for i in 7:
		var a := PI + PI * i / 6.0
		section.append(Vector2(cos(a) * 0.62, sin(a) * 0.5 + 0.38))
	var slide := Kit.new()
	slide.sweep("slide", path, section, Vector2(1, 12))
	for side: float in [-1.0, 1.0]:
		var edge: PackedVector2Array = []
		for i in 5:
			edge.append(Vector2(side * 0.63, 0.4) + Vector2(cos(TAU * i / 4.0), sin(TAU * i / 4.0)) * 0.07)
		slide.sweep("yellow", path, edge, Vector2(1, 1), true)
	_baked(slide, "Slide", 0.2)
	_root.slide = path
	_root.ladder = tower + Vector3(0, 0, 1.75)
	_root.ladder_top = tower + Vector3(0, 4.95, 0.6)

	var k := Kit.new()
	for i in 4:
		var a := TAU * (i + 0.5) / 4
		k.cylinder("white", tower + Vector3(cos(a), 0, sin(a)) * 1.35, 0.1, 7.0, 7, Vector2.ONE, -1.0, false)
	k.lathe("tiles_blue", [Vector2(0, 4.7), Vector2(1.6, 4.7), Vector2(1.6, 4.9), Vector2(0, 4.9)], 16, Transform3D(Basis(), tower), Vector2(4, 1), true)
	k.lathe("stripes_blue", [Vector2(2.0, 6.7), Vector2(1.0, 7.5), Vector2(0, 7.9)], 16, Transform3D(Basis(), tower), Vector2(5, 1))
	k.sphere("yellow", tower + Vector3.UP * 7.95, Vector3.ONE * 0.18, 8, 5)
	for i in 11:
		k.box("aqua", tower + Vector3(0, 0.35 + i * 0.42, 1.5), Vector3(0.7, 0.07, 0.07))
	for side: float in [-1.0, 1.0]:
		k.box("aqua", tower + Vector3(side * 0.38, 2.6, 1.5), Vector3(0.08, 5.2, 0.08))
	# Posts below the slide.
	for i in [8, 14, 20, 26, 32]:
		if i < path.size():
			k.cylinder("white", Vector3(path[i].x, 0, path[i].z), 0.07, path[i].y - 0.1, 6, Vector2.ONE, -1.0, false)
	_baked(k, "Tower", 0.22)

	var props := [Kit.new(), Kit.new()]
	for u: Array in [[8.2, -1.2, "stripes_red"], [6.8, -7.0, "stripes_blue"], [-1.6, 8.6, "stripes_red"]]:
		_umbrella(props[0], Vector3(u[0], 0, u[1]), u[2])
		for side: float in [-1.0, 1.0]:
			var at := Vector3(u[0] + side * 0.75, 0, u[1])
			props[0].box("white", at + Vector3(0, 0.28, 0.25), Vector3(0.6, 0.08, 1.2))
			props[0].box("aqua", at + Vector3(0, 0.52, -0.5), Vector3(0.6, 0.08, 0.75), 1.0, Basis(Vector3.RIGHT, 0.8))
			for leg: float in [-0.2, 0.7]:
				props[0].box("white", at + Vector3(0, 0.12, leg), Vector3(0.5, 0.26, 0.06))
	for pool: Array in area.pools:
		props[0].ring("white", Vector3(pool[0], 0.0, pool[1]), Vector2(pool[2], pool[3]) * 1.02, Vector2(0.17, 0.1), 32, 6, Vector2(24, 1))
	_baked(props[0], "Furniture", 0.22)
	for p: Array in [[-10.0, 1.6, 1.0], [9.6, 2.2, 1.05], [2.0, -8.8, 1.1], [11.8, -6.0, 1.25], [-12.0, -2.0, 1.3], [-4.0, 12.0, 1.2], [5.0, 12.2, 1.1], [-3.5, -12.0, 1.3]]:
		var ground: float = height.call(p[0], p[1])
		_palm(props[1], Vector3(p[0], ground, p[1]), p[2], Vector3(_random.randf_range(-0.8, 0.8), 0, _random.randf_range(-0.8, 0.8)))
	_baked(props[1], "Palms", 0.25)

	# A mushroom that rains into the small pool.
	var fountain := Kit.new()
	_mushroom(fountain, Vector3(-7.2, -0.5, 6.2), 1.6, "mushroom")
	_baked(fountain, "Fountain", 0.2)
	var rain := Kit.new()
	rain.lathe("waterfall", [Vector2(1.42, 0), Vector2(1.38, 1.4)], 20, Transform3D(), Vector2(5, 1))
	_dynamic(rain, "Waterfall", Vector3(-7.2, -0.2, 6.2))
	_root.splash = Vector3(-1.7, -0.1, -2.6)


func _describe_night() -> Dictionary:
	var area := {
		"title": "Aurora Hollow", "music": "night.ogg", "limit": 10.8, "pad": Vector3(-7.0, 0, 5.4), "spawn": Vector3(-5.0, 0, 5.8),
		"pools": [[2.4, -2.0, 4.0, 3.2, -0.2, 1.0], [-6.2, -5.4, 2.0, 1.7, -0.2, 0.7]],
		"blockers": [[7.6, 2.0, 0.7], [-1.6, -7.6, 0.8], [5.0, 7.4, 0.6], [-9.0, 0.0, 0.6], [8.0, -6.0, 0.7], [-3.4, 0.6, 0.25], [1.2, 4.4, 0.25]],
		"horizon": Color(0.36, 0.3, 0.6), "ambient": Color(0.32, 0.36, 0.85), "ambient_energy": 0.42,
		"sun": Color(0.6, 0.72, 1.0), "sun_energy": 0.32, "sun_angle": Vector3(-40, -140, 0),
		"bubble_color": Color(0.6, 1.0, 0.85),
	}
	area.height = func(x: float, z: float) -> float:
		var r := Vector2(x, z).length()
		var h := _noise.get_noise_2d(x + 90, z) * 0.4 * smoothstep(1.0, 6.0, r)
		h += smoothstep(9.8, 14.0, r) * (3.0 + _noise.get_noise_2d(x * 0.8, z * 0.8 + 70) * 3.5)
		return _pool_height(area, h, x, z)
	area.ground = func(x: float, z: float) -> String:
		for pool: Array in area.pools:
			if ((Vector2(x, z) - Vector2(pool[0], pool[1])) / (Vector2(pool[2], pool[3]) + Vector2.ONE * 0.55)).length() < 1.0:
				return "rock_night"
		return "path" if absf(z - 4.6 - sin(x * 0.6) * 1.1) < 0.7 and absf(x) < 8.0 else "grass_night"
	return area


func _build_night(area: Dictionary) -> void:
	_ground(area)
	_water(area, "pool_night")
	_sky("sky_night")
	var height: Callable = area.height
	var at := func(x: float, z: float) -> Vector3: return Vector3(x, height.call(x, z), z)
	var mushrooms := Kit.new()
	var glow := [Color(1.0, 0.45, 0.8), Color(0.45, 0.8, 1.0), Color(0.75, 0.5, 1.0)]
	var i := 0
	for m: Array in [[7.6, 2.0, 1.9], [-1.6, -7.6, 2.3], [5.0, 7.4, 1.5], [-9.0, 0.0, 1.7], [8.0, -6.0, 2.0], [6.5, 1.1, 0.7], [-0.4, -8.4, 0.8], [4.1, 8.2, 0.6]]:
		_mushroom(mushrooms, at.call(m[0], m[1]), m[2])
		if m[2] > 1.0:
			_light(at.call(m[0], m[1]) + Vector3(0, m[2] * 0.75, 0) + Vector3(-m[0], 0, -m[1]).normalized() * m[2] * 0.55, glow[i % 3], 2.2, 5.5)
			i += 1
	_baked(mushrooms, "Mushrooms", 0.2)
	var props := Kit.new()
	for c: Array in [[-3.0, -5.0, 0.9], [-8.2, -7.2, 1.3], [6.2, -4.6, 0.8], [9.4, 5.2, 1.2], [1.4, 9.6, 1.0]]:
		for n in 4:
			var tilt := Basis(Vector3(cos(n * 1.9), 0, sin(n * 1.9)), 0.35 if n else 0.0)
			props.lathe("crystal", [Vector2(0.16, -0.2), Vector2(0.2, 0.7), Vector2(0, 1.15)], 5, Transform3D(tilt.scaled(Vector3.ONE * c[2] * (0.6 + 0.4 * (n % 2))), at.call(c[0], c[1])), Vector2.ONE, true)
		_light(at.call(c[0], c[1]) + Vector3(0, 0.9, 0.4), Color(0.4, 0.95, 1.0), 1.6, 4.0)
	for l: Array in [[-3.4, 0.6], [1.2, 4.4]]:
		var base: Vector3 = at.call(l[0], l[1])
		props.cylinder("navy", base, 0.05, 1.7, 6, Vector2.ONE, -1.0, false)
		props.sphere("lamp", base + Vector3.UP * 1.85, Vector3.ONE * 0.2, 9, 6)
		_light(base + Vector3(0, 1.75, 0.3), Color(1.0, 0.82, 0.5), 2.4, 5.5)
	_baked(props, "Props", 0.2)
	var rocks := Kit.new()
	for n in 13:
		var a := TAU * n / 13
		_rock(rocks, Vector3(-6.2 + cos(a) * 2.35, -0.05, -5.4 + sin(a) * 2.05), Vector3(0.5, 0.36, 0.45) * _random.randf_range(0.8, 1.25), "rock_night")
	_baked(rocks, "Rocks", 0.2)
	var trees := Kit.new()
	for t: Array in [[-11.2, 4.4, 1.4], [11.6, -1.6, 1.5], [3.0, -11.4, 1.6], [-5.6, 11.0, 1.3], [-9.4, -9.6, 1.4], [9.0, 9.4, 1.3]]:
		_tree(trees, at.call(t[0], t[1]), t[2], "leaves_night")
	_baked(trees, "Trees", 0.28)
	_root.splash = Vector3(-6.2, 0.0, -5.4)
	_root.steam = true
	_plants(60, "plants_night", area)


func _describe_shop() -> Dictionary:
	return {
		"title": "Bubble Shop", "music": "park.ogg", "limit": 4.3, "pad": Vector3(0, 0, 3.6), "spawn": Vector3(0, 0, 1.6), "fog": false,
		"pools": [], "blockers": [[0.0, -2.9, 1.5], [1.6, -2.6, 0.9], [-1.6, -2.6, 0.9], [-4.0, 0.2, 0.7], [4.0, 0.2, 0.7], [-3.5, 2.2, 0.7], [3.5, 2.2, 0.7]],
		"horizon": Color(0.8, 0.94, 1.0), "ambient": Color(0.8, 0.92, 1.0), "ambient_energy": 0.35,
		"height": func(_x: float, _z: float) -> float: return 0.0,
	}


func _build_shop(_area: Dictionary) -> void:
	var room := Kit.new()
	room.disc("tiles_white", Vector3.ZERO, 5.6, 32, 0.5)
	room.disc("tiles_blue", Vector3.UP * 0.012, 1.7, 24, 0.5)
	room.lathe("tiles_blue", [Vector2(5.6, 0), Vector2(5.6, 1.1)], 32, Transform3D(), Vector2(16, 0.5), false, true)
	room.lathe("white", [Vector2(5.6, 1.1), Vector2(5.5, 1.1), Vector2(5.5, 1.2), Vector2(5.6, 1.2)], 32, Transform3D(), Vector2.ONE, true, true)
	room.lathe("aqua", [Vector2(5.6, 1.2), Vector2(5.55, 2.6), Vector2(4.9, 3.7), Vector2(3.3, 4.6), Vector2(0, 5.0)], 32, Transform3D(), Vector2.ONE, false, true)
	_baked(room, "Room", 0.2)
	var k := Kit.new()
	# A counter that curves around the shopkeeper.
	for part: Array in [["wood", 2.35, 0.0, 0.85], ["white", 2.45, 0.85, 0.95]]:
		var center := Vector3(0, 0, -4.2)
		for side: float in [-1.0, 1.0]:
			k.grid(part[0], 14, 1,
				func(x: float, y: float) -> Vector3:
					var a := lerpf(0.42, PI - 0.42, x)
					var r: float = part[1] - (0.0 if side > 0 else 0.5)
					return center + Vector3(cos(a) * r, lerpf(part[2], part[3], y), sin(a) * r),
				func(x: float, _y: float) -> Vector3:
					var a := lerpf(0.42, PI - 0.42, x)
					return Vector3(cos(a), 0, sin(a)) * side,
				func(x: float, y: float) -> Vector2: return Vector2(x * 4, y))
		k.grid(part[0], 14, 1,
			func(x: float, y: float) -> Vector3:
				var a := lerpf(0.42, PI - 0.42, x)
				var r: float = part[1] - 0.5 * y
				return center + Vector3(cos(a) * r, part[3], sin(a) * r),
			func(_x: float, _y: float) -> Vector3: return Vector3.UP,
			func(x: float, y: float) -> Vector2: return Vector2(x * 4, y))
	var stands: PackedVector3Array = []
	for s: Array in [[-4.0, 0.2], [4.0, 0.2], [-3.5, 2.2], [3.5, 2.2], [-3.9, -1.7], [3.9, -1.7]]:
		var at := Vector3(s[0], 0, s[1])
		k.lathe("white", [Vector2(0.45, 0), Vector2(0.28, 0.2), Vector2(0.25, 0.75), Vector2(0.5, 0.95), Vector2(0.5, 1.0), Vector2(0, 1.0)], 14, Transform3D(Basis(), at), Vector2(3, 1))
		k.ring("lime", at + Vector3.UP * 0.98, Vector2(0.5, 0.5), Vector2(0.035, 0.035), 14, 5)
		stands.append(at + Vector3.UP * 1.0)
	for side: float in [-1.0, 1.0]:
		k.cylinder("orange", Vector3(side * 4.4, 0, -3.0), 0.3, 0.5, 10, Vector2.ONE, 0.36)
		k.sphere("leaves", Vector3(side * 4.4, 1.0, -3.0), Vector3(0.45, 0.65, 0.45), 9, 6)
	_baked(k, "Furniture", 0.12)
	_root.stands = stands
	_root.keeper = Vector3(0, 0, -3.7)
	var lamps := Kit.new()
	for at: Vector3 in [Vector3(0, 3.6, -0.5), Vector3(-2.9, 3.0, 1.4), Vector3(2.9, 3.0, 1.4)]:
		lamps.sphere("lamp", at, Vector3.ONE * 0.24, 10, 6)
		lamps.cylinder("white", at + Vector3.UP * 0.2, 0.02, 1.6, 5, Vector2.ONE, -1.0, false)
		_light(at - Vector3.UP * 0.45, Color(1.0, 0.95, 0.85), 1.5, 7.5)
	_dynamic(lamps, "Lamps")


## Only the sky and the sea. The land is data, see scripts/isle.gd.
func _describe_isle() -> Dictionary:
	return {
		"title": "Sprout Isle", "music": "meadow.ogg", "limit": 13.0, "pad": Vector3(-1, 0, 5), "spawn": Vector3(-1, 0, 2.5), "dynamic": true,
		"pools": [], "blockers": [], "horizon": Color(0.86, 0.96, 0.98), "ambient": Color(0.72, 0.86, 1.0), "ambient_energy": 0.62,
		"sun": Color(1.0, 0.96, 0.84), "sun_energy": 0.75, "sun_angle": Vector3(-52, 38, 0),
		"height": func(_x: float, _z: float) -> float: return 0.3,
	}


func _build_isle(_area: Dictionary) -> void:
	_sky("sky_meadow")
	for part: Array in [["sea", "Seabed", -0.75, 4.0], ["water", "Water", 0.0, 3.0]]:
		var k := Kit.new()
		var count := int(60.0 / part[3])
		k.grid(part[0], count, count,
			func(x: float, y: float) -> Vector3: return Vector3((x - 0.5) * count * part[3], 0, (y - 0.5) * count * part[3]),
			func(_x: float, _y: float) -> Vector3: return Vector3.UP,
			func(x: float, y: float) -> Vector2: return Vector2(x, y) * count * part[3] / 4.0)
		_dynamic(k, part[1], Vector3(0, part[2], 0))


#endregion
