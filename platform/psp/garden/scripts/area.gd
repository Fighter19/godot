@tool
class_name GardenArea
extends Node3D
## A level. The garden builder fills in the data, so that nothing has to be searched or
## computed when it is loaded. There is no 3D physics: walking needs the height of the ground,
## the pools and a few circles to walk around.

const HALF := 14.0 # Of the ground, in meters.
const CELLS := 56

@export var title := ""
@export var music: AudioStream
@export var spawn := Vector3.ZERO
@export var pad := Vector3.ZERO
@export var limit := 10.0 # How far one can walk from the middle.
@export var heights := PackedFloat32Array() # (CELLS + 1)², row by row.
@export var pools := PackedFloat32Array() # x, z, x radius, z radius, water level, depth.
@export var blockers := PackedFloat32Array() # x, z, radius.
@export var crowns := PackedFloat32Array() # Of trees: x, y, z, radius. The camera stays out of them.
@export var bubble_color := Color.WHITE
@export var splash := Vector3.INF # Where water falls.
@export var steam := false
@export var slide := PackedVector3Array()
@export var ladder := Vector3.INF
@export var ladder_top := Vector3.INF
@export var stands := PackedVector3Array() # Where the shop shows its items.
@export var keeper := Vector3.INF

var _spinning: Array[Node3D] = []
var _flowing: Array[StandardMaterial3D] = []
var _falling: Array[StandardMaterial3D] = []
var _flow := Vector3.ZERO
var _fall := Vector3.ZERO


func _ready() -> void:
	set_process(not Engine.is_editor_hint())
	for child in get_children():
		var mesh := child as MeshInstance3D
		if not mesh:
			continue
		var n := String(mesh.name)
		if n.begins_with("Spin"):
			_spinning.append(mesh)
		elif n.begins_with("Water") and mesh.mesh and mesh.mesh.get_surface_count() > 0:
			var list := _falling if n.begins_with("Waterfall") else _flowing
			var material: StandardMaterial3D = mesh.mesh.surface_get_material(0)
			if material and material not in list:
				list.append(material)


func _process(delta: float) -> void:
	_flow += Vector3(0.03, 0.045, 0) * delta
	_fall += Vector3(0, 0.75, 0) * delta
	for material in _flowing:
		material.uv1_offset = _flow
	for material in _falling:
		material.uv1_offset = _fall
	for node in _spinning:
		node.rotate_z(delta * 0.9)


func height_at(p: Vector3) -> float:
	if heights.is_empty():
		return 0.0
	var q := (Vector2(p.x, p.z) + Vector2(HALF, HALF)) * (CELLS / (HALF * 2))
	q = q.clamp(Vector2.ZERO, Vector2(CELLS - 0.01, CELLS - 0.01))
	var cell := Vector2i(q)
	var f := q - Vector2(cell)
	var i := cell.y * (CELLS + 1) + cell.x
	var top := lerpf(heights[i], heights[i + 1], f.x)
	var bottom := lerpf(heights[i + CELLS + 1], heights[i + CELLS + 2], f.x)
	return lerpf(top, bottom, f.y)


## How much higher than the ground one has to step here, for the walls of baths.
func step_at(_p: Vector3) -> float:
	return 0.0


## The index of the pool at a place, or -1.
func pool_at(p: Vector3) -> int:
	for i in range(0, pools.size(), 6):
		var d := Vector2(p.x - pools[i], p.z - pools[i + 1]) / Vector2(pools[i + 2], pools[i + 3])
		if d.length_squared() < 0.92:
			return i
	return -1


func water_level(pool: int) -> float:
	return pools[pool + 4]


func pool_center(pool: int) -> Vector3:
	return Vector3(pools[pool], pools[pool + 4], pools[pool + 1])


## A random place in the water.
func pool_point(pool: int, reach := 0.75) -> Vector3:
	var a := randf() * TAU
	var r := sqrt(randf()) * reach
	return pool_center(pool) + Vector3(cos(a) * pools[pool + 2] * r, 0, sin(a) * pools[pool + 3] * r)


## A random place to walk to.
func free_point(reach := 0.9) -> Vector3:
	for attempt in 12:
		var a := randf() * TAU
		var p := Vector3(cos(a), 0, sin(a)) * sqrt(randf()) * limit * reach
		if pool_at(p) < 0 and push_out(p, 0.3).is_equal_approx(p):
			return p
	return spawn


## Where a coin can lie: with enough room around it to be seen and reached.
func coin_point() -> Vector3:
	for attempt in 12:
		var p := free_point()
		if push_out(p, 0.6).is_equal_approx(p):
			return p
	return free_point()


## Keeps a walker inside of the area and out of obstacles. Who wades may climb into baths.
func push_out(p: Vector3, radius: float, _wades := false) -> Vector3:
	var q := Vector2(p.x, p.z)
	for i in range(0, blockers.size(), 3):
		var center := Vector2(blockers[i], blockers[i + 1])
		var reach := blockers[i + 2] + radius
		var away := q - center
		if away.length_squared() < reach * reach:
			q = center + (away.normalized() if away != Vector2.ZERO else Vector2.RIGHT) * reach
	q = q.limit_length(limit)
	return Vector3(q.x, p.y, q.y)


## Keeps a walker out of the water.
func keep_dry(p: Vector3) -> Vector3:
	for i in range(0, pools.size(), 6):
		var radii := Vector2(pools[i + 2], pools[i + 3])
		var d := Vector2(p.x - pools[i], p.z - pools[i + 1]) / radii
		if d.length_squared() < 1.1:
			d = d.normalized() * 1.05 * radii
			return Vector3(pools[i] + d.x, p.y, pools[i + 1] + d.y)
	return p


## A place on the shore, near p if possible, where one can climb out.
func shore_point(pool: int, p: Vector3) -> Vector3:
	var center := pool_center(pool)
	var radii := Vector2(pools[pool + 2], pools[pool + 3])
	var start := Vector2((p.x - center.x) / radii.x, (p.z - center.z) / radii.y).angle()
	for i in 9:
		var a := start + (i + 1) / 2 * (0.4 if i % 2 else -0.4)
		var q := center + Vector3(cos(a) * (radii.x + 0.7), 0, sin(a) * (radii.y + 0.7))
		q.y = height_at(q)
		if q.y < 0.5 and Vector2(q.x, q.z).length() < limit and push_out(q, 0.2).distance_to(q) < 0.05:
			return q
	return spawn


func slide_length() -> float:
	return (slide.size() - 1) * 0.42


## The place on the slide after some meters, its points are evenly spaced.
func slide_point(distance: float) -> Vector3:
	var at := clampf(distance / 0.42, 0.0, slide.size() - 1.001)
	return slide[int(at)].lerp(slide[int(at) + 1], at - int(at))
