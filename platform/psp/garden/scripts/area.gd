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


## Keeps a walker inside of the area and out of obstacles.
func push_out(p: Vector3, radius: float) -> Vector3:
	var q := Vector2(p.x, p.z)
	for i in range(0, blockers.size(), 3):
		var center := Vector2(blockers[i], blockers[i + 1])
		var reach := blockers[i + 2] + radius
		var away := q - center
		if away.length_squared() < reach * reach:
			q = center + (away.normalized() if away != Vector2.ZERO else Vector2.RIGHT) * reach
	q = q.limit_length(limit)
	return Vector3(q.x, p.y, q.y)
