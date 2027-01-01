@tool
class_name IsleArea
extends GardenArea
## Land that grows. Its ground is made from the tiles of the village while the game runs, a piece per frame, and is lit
## by one light in realtime. That is the price for changing: the other areas have lightmaps.

const N := 28 # Cells of 1 m per side.
const CHUNK := 7
const COLORS := [Color(0.95, 0.88, 0.68), Color(0.5, 0.82, 0.25), Color(1.0, 0.9, 0.66), Color(0.42, 0.55, 0.85), Color(0.86, 0.52, 0.4), Color(1.0, 0.74, 0.86)]
const TALL := { "stuff": [0.75, 2.3], "hut": [0.9, 1.7], "workshop": [0.8, 1.5] } # What can hide somebody: radius, height.
## Things to walk around, with their radius.
const SOLID := { "stuff": 0.35, "bench": 0.5, "lamp": 0.2, "hut": 0.85, "kitchen": 0.8, "workshop": 0.8, "bath": 0.98, "piano": 0.7, "studio": 0.6,
	"telescope": 0.45, "site": 0.75, "statue": 0.45, "grave": 0.35 }
const PEAK := 0.32

var life: VillageLife

var _colors := PackedColorArray()
var _chunks: Array[MeshInstance3D] = []
var _dirty := {}
var _nodes := {} # tile -> Node3D
var _ground: Material
var _stone: Material
var _sun: DirectionalLight3D
var _environment: Environment
var _sky: StandardMaterial3D
var _light_timer := 0.0
var _moving := -1 # The tile of a building that is about to be moved.
var _ghost: Node3D
var _ghost_tile := -1
var _ghost_fits := true
var _forbidden := StandardMaterial3D.new()


func _ready() -> void:
	super()
	if Engine.is_editor_hint():
		return
	life = get_node("/root/Game").life
	life.tile_changed.connect(_on_tile_changed)
	_ground = load("res://materials/ground.tres")
	_stone = load("res://materials/stone.tres")
	_sun = $Sun
	_environment = $Environment.environment
	_sky = ($Sky as MeshInstance3D).mesh.surface_get_material(0).duplicate()
	$Sky.material_override = _sky
	# Not the arrays from the scene: equal ones are stored once there, all share it, and the scene stays loaded.
	heights = PackedFloat32Array()
	pools = PackedFloat32Array()
	heights.resize((N + 1) * (N + 1))
	_colors.resize(heights.size())
	for i in heights.size():
		_update_corner(i % (N + 1), i / (N + 1))
	for i in (N / CHUNK) * (N / CHUNK):
		var node := MeshInstance3D.new()
		node.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_OFF
		add_child(node)
		_chunks.append(node)
		_build_chunk(i)
	for tile: String in life.things:
		_show_thing(int(tile))
	_update_pools()
	_update_light()


func _process(delta: float) -> void:
	super(delta)
	if not _dirty.is_empty():
		var i: int = _dirty.keys()[0]
		_dirty.erase(i)
		_build_chunk(i)
	_light_timer -= delta
	if _light_timer < 0.0:
		_light_timer = 0.4
		_update_light()


## The time of day.
func _update_light() -> void:
	var hour := life.hour()
	var sunlight := smoothstep(4.5, 7.5, hour) * (1.0 - smoothstep(18.5, 21.0, hour))
	var evening := (1.0 - absf(sunlight - 0.5) * 2.0)
	var tint := Color(0.3, 0.36, 0.68).lerp(Color.WHITE, sunlight).lerp(Color(1.0, 0.74, 0.6), evening * 0.6)
	_sky.albedo_color = tint
	_sun.light_color = Color(0.55, 0.66, 1.0).lerp(Color(1.0, 0.96, 0.84), sunlight).lerp(Color(1.0, 0.7, 0.45), evening * 0.6)
	_sun.light_energy = lerpf(0.35, 0.75, sunlight)
	_environment.ambient_light_energy = lerpf(0.42, 0.62, sunlight)
	_environment.ambient_light_color = Color(0.45, 0.55, 0.95).lerp(Color(0.72, 0.86, 1.0), sunlight)
	_environment.fog_light_color = Color(0.86, 0.96, 0.98) * tint
	_environment.background_color = _environment.fog_light_color


#region Ground


func _update_corner(x: int, y: int) -> void:
	var land := 0.0
	var color := Color(0, 0, 0)
	for i in 4:
		# The tiles around this corner. In the middle of a tile it is four times the same one.
		var tx := (x + (i & 1) - 1) >> 1
		var ty := (y + (i >> 1) - 1) >> 1
		if tx < 0 or ty < 0 or tx >= VillageLife.SIZE or ty >= VillageLife.SIZE:
			continue
		var kind := life.land[ty * VillageLife.SIZE + tx]
		if kind:
			land += 0.25
			color += COLORS[kind] * 0.25
	var i := y * (N + 1) + x
	if land > 0.0:
		color /= land
	color = COLORS[0].lerp(color, smoothstep(0.4, 1.0, land))
	var bump := sin(x * 1.3 + y * 0.7) * cos(y * 1.1 - x * 0.4)
	heights[i] = lerpf(-0.7, PEAK, smoothstep(0.0, 0.7, land)) + (bump * 0.07 if land == 1.0 else 0.0)
	color *= 0.94 + bump * 0.06
	color.a = 1.0
	_colors[i] = color


func _on_tile_changed(tile: int) -> void:
	var tx := tile % VillageLife.SIZE * 2
	var ty := tile / VillageLife.SIZE * 2
	var changed := false
	for y in range(ty, ty + 3):
		for x in range(tx, tx + 3):
			var before := _colors[y * (N + 1) + x]
			_update_corner(x, y)
			changed = changed or before != _colors[y * (N + 1) + x]
	_show_thing(tile)
	_update_pools()
	if changed:
		for y in range(maxi(ty - 1, 0) / CHUNK, mini(ty + 3, N - 1) / CHUNK + 1):
			for x in range(maxi(tx - 1, 0) / CHUNK, mini(tx + 3, N - 1) / CHUNK + 1):
				_dirty[y * (N / CHUNK) + x] = true


func _build_chunk(index: int) -> void:
	var ox := index % (N / CHUNK) * CHUNK
	var oy := index / (N / CHUNK) * CHUNK
	var positions := PackedVector3Array()
	var normals := PackedVector3Array()
	var uvs := PackedVector2Array()
	var colors := PackedColorArray()
	var indices := PackedInt32Array()
	var high := false
	var row := N + 1
	for y in range(oy, oy + CHUNK + 1):
		for x in range(ox, ox + CHUNK + 1):
			var i := y * row + x
			var h := heights[i]
			high = high or h > -0.69
			positions.append(Vector3(x - HALF, h, y - HALF))
			var dx := heights[y * row + mini(x + 1, N)] - heights[y * row + maxi(x - 1, 0)]
			var dy := heights[mini(y + 1, N) * row + x] - heights[maxi(y - 1, 0) * row + x]
			normals.append(Vector3(-dx * 0.5, 1, -dy * 0.5).normalized())
			uvs.append(Vector2(x, y) / 2.5)
			colors.append(_colors[i])
	var node := _chunks[index]
	if not high:
		node.mesh = null
		return
	for y in CHUNK:
		for x in CHUNK:
			var i := y * (CHUNK + 1) + x
			indices.append_array([i, i + 1, i + CHUNK + 1, i + 1, i + CHUNK + 2, i + CHUNK + 1])
	var arrays := []
	arrays.resize(Mesh.ARRAY_MAX)
	arrays[Mesh.ARRAY_VERTEX] = positions
	arrays[Mesh.ARRAY_NORMAL] = normals
	arrays[Mesh.ARRAY_TEX_UV] = uvs
	arrays[Mesh.ARRAY_COLOR] = colors
	arrays[Mesh.ARRAY_INDEX] = indices
	var mesh := ArrayMesh.new()
	mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays)
	mesh.surface_set_material(0, _ground)
	node.mesh = mesh


func height_at(p: Vector3) -> float:
	var x := clampf(p.x + HALF, 0.0, N - 0.01)
	var y := clampf(p.z + HALF, 0.0, N - 0.01)
	var i := int(y) * (N + 1) + int(x)
	var fx := x - int(x)
	return lerpf(lerpf(heights[i], heights[i + 1], fx), lerpf(heights[i + N + 1], heights[i + N + 2], fx), y - int(y))


#endregion
#region Things


func _show_thing(tile: int) -> void:
	var node: Node3D = _nodes.get(tile)
	var data := life.thing(tile)
	if data.is_empty():
		if node:
			node.queue_free()
			_nodes.erase(tile)
		return
	var kind: String = data.k
	var look := kind
	if kind == "plant" or kind == "stuff":
		look = "%s_%d" % [kind, life.land[tile]]
	elif kind == "statue":
		look = "plinth"
	if node and node.get_meta("look") != look:
		node.queue_free()
		node = null
	if not node:
		node = Garden.add_mesh(self, look, place(tile))
		node.set_meta("look", look)
		node.rotation.y = _turn_of(tile, kind)
		_nodes[tile] = node
		if kind == "plant":
			Garden.add_mesh(node, "fruit_%d" % life.land[tile])
		elif kind == "statue":
			_add_statue(node, data)
	if kind == "plant" or kind == "stuff":
		var ripe: bool = data.g >= 1.0
		node.scale = Vector3.ONE * (1.0 if ripe else 0.6)
		if kind == "plant":
			node.get_child(0).visible = ripe


## What stands between the camera and whom it follows becomes see-through.
func clear_view(camera: Vector3, focus: Vector3, delta: float) -> void:
	for tile: int in _nodes:
		var node: Node3D = _nodes[tile]
		var kind: String = life.thing(tile).get("k", "")
		if TALL.has(kind) and tile != _moving:
			var way := focus - camera
			way.y = 0.0
			var to := node.position - camera
			to.y = 0.0
			var size: Array = TALL[kind]
			var t := to.dot(way) / maxf(way.length_squared(), 0.01)
			var covers: bool = t > 0.0 and t < 0.95 and (to - way * t).length_squared() < size[0] * size[0] \
					and lerpf(camera.y, focus.y, t) < node.position.y + size[1] * node.scale.y + 0.2
			# Fades, so that nothing seems to vanish.
			var mesh: MeshInstance3D = node
			var goal := 0.65 if covers else 0.0
			if mesh.transparency != goal:
				mesh.transparency = move_toward(mesh.transparency, goal, delta * 3.0)


## Statues look like whom they are about, in stone.
func _add_statue(plinth: Node3D, data: Dictionary) -> void:
	for part: Array in [["pet_body", Vector3(0, 0.4, 0)], ["pet_head", Vector3(0, 0.64, 0)], ["pet_leaf", Vector3(0, 1.04, -0.05)]]:
		var mesh := Garden.add_mesh(plinth, part[0], part[1])
		mesh.material_override = _stone if data.quality < 66.0 else load("res://materials/gold.tres")
	for side: float in [-1.0, 1.0]:
		var arm := Garden.add_mesh(plinth, "pet_arm", Vector3(side * 0.12, 0.635, 0))
		arm.rotation.z = side * (2.4 if data.quality > 30.0 and side > 0.0 else 0.4)
		arm.material_override = _stone if data.quality < 66.0 else load("res://materials/gold.tres")


## Baths can be bathed in, like the pools elsewhere.
func _update_pools() -> void:
	pools.clear()
	for tile in life.tiles_with("bath"):
		var at := place(tile)
		pools.append_array([at.x, at.z, 0.95, 0.95, at.y + 0.3, 0.3])


func place(tile: int) -> Vector3:
	var at := life.place_of(tile)
	at.y = height_at(at)
	return at


## Where to stand to use what is on a tile.
func beside(tile: int, from: Vector3) -> Vector3:
	var at := place(tile)
	var data := life.thing(tile)
	if data.is_empty():
		return at
	var away := from - at
	away.y = 0.0
	if data.k in ["piano", "studio", "telescope", "kitchen", "workshop", "bench"]:
		away = Vector3.BACK
	return push_out(at + away.normalized() * (SOLID.get(data.k, 0.4) + 0.35), 0.22)


## The building stays where it is, half gone, until it is put down. So nothing is lost if the game ends meanwhile.
func start_moving(tile: int) -> void:
	_moving = tile
	_ghost_tile = -1
	_ghost = _nodes[tile].duplicate()
	add_child(_ghost)
	_forbidden.albedo_color = Color(1.0, 0.2, 0.15, 0.55)
	_forbidden.transparency = BaseMaterial3D.TRANSPARENCY_ALPHA
	_forbidden.shading_mode = BaseMaterial3D.SHADING_MODE_UNSHADED
	_set_transparency(_nodes[tile], 0.75)
	_set_transparency(_ghost, 0.4)


## Shows the preview on a tile. Red, if the building can't stand there.
func move_ghost(tile: int) -> void:
	var fits := life.is_free(tile) or tile == _moving
	if tile == _ghost_tile and fits == _ghost_fits:
		return
	_ghost.visible = tile >= 0
	if tile >= 0:
		_ghost.position = place(tile)
		_ghost.position.y = maxf(_ghost.position.y, 0.05) + 0.02
		_ghost.rotation.y = _turn_of(tile, "")
	if fits != _ghost_fits or _ghost_tile < 0:
		_tint(_ghost, null if fits else _forbidden)
	_ghost_tile = tile
	_ghost_fits = fits


func stop_moving() -> void:
	if _nodes.has(_moving):
		_set_transparency(_nodes[_moving], 0.0)
	_moving = -1
	_ghost.queue_free()
	_ghost = null
	_ghost_fits = true


func _set_transparency(node: Node3D, amount: float) -> void:
	(node as MeshInstance3D).transparency = amount
	for child: Node3D in node.get_children():
		_set_transparency(child, amount)


func _tint(node: Node3D, material: Material) -> void:
	# Parts of statues have a material of their own.
	if not node.has_meta("material"):
		node.set_meta("material", (node as MeshInstance3D).material_override)
	(node as MeshInstance3D).material_override = material if material else node.get_meta("material")
	for child: Node3D in node.get_children():
		_tint(child, material)


func _turn_of(tile: int, kind: String) -> float:
	return (tile * 37 % 7 - 3) * (0.5 if kind in ["plant", "stuff"] else 0.08)


#endregion
#region Walking


func step_at(p: Vector3) -> float:
	var tile := life.tile_at(p)
	if tile < 0 or life.thing(tile).get("k", "") != "bath":
		return 0.0
	var center := life.place_of(tile)
	var distance := Vector2(p.x - center.x, p.z - center.z).length()
	return 0.42 * smoothstep(0.34, 0.1, absf(distance - 0.92))


func push_out(p: Vector3, radius: float, wades := false) -> Vector3:
	var tile := life.tile_at(p)
	if tile >= 0:
		var data := life.thing(tile)
		if not data.is_empty() and SOLID.has(data.k) and not (wades and data.k == "bath"):
			var center := life.place_of(tile)
			var reach: float = SOLID[data.k] + radius
			var dx := p.x - center.x
			var dz := p.z - center.z
			var length := dx * dx + dz * dz
			if length < reach * reach:
				var scale_by := reach / maxf(sqrt(length), 0.01)
				p.x = center.x + dx * scale_by
				p.z = center.z + dz * scale_by
	# Back up the beach, whoever gets too deep.
	for i in 6:
		if height_at(p) >= -0.12:
			break
		var up := Vector3(height_at(p + Vector3(0.5, 0, 0)) - height_at(p - Vector3(0.5, 0, 0)), 0, height_at(p + Vector3(0, 0, 0.5)) - height_at(p - Vector3(0, 0, 0.5)))
		p += up.normalized() * 0.15 if up.length_squared() > 0.0001 else -Vector3(p.x, 0, p.z).normalized() * 0.3
	return p


## On empty land only, not even in a bush.
func coin_point() -> Vector3:
	var tiles := life.empty_tiles()
	for attempt in 12:
		if tiles.is_empty():
			break
		var p := life.place_of(tiles[randi() % tiles.size()]) + Vector3(randf() - 0.5, 0, randf() - 0.5)
		if height_at(p) > 0.0:
			return p
	return free_point()


func free_point(_reach := 0.9) -> Vector3:
	for attempt in 10:
		var tile := randi() % life.land.size()
		if life.land[tile] and not SOLID.has(life.thing(tile).get("k", "")):
			return life.place_of(tile) + Vector3(randf() - 0.5, 0, randf() - 0.5)
	return spawn


#endregion
