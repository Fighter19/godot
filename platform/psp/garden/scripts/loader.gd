class_name GardenLoader
extends RefCounted
## Loads a scene one resource at a time, so that something can move on the screen meanwhile.
## The PSP has no loading threads. Whatever is still in the engine's cache costs nothing.

var path: String
var loaded := 0
var reused := 0
var slowest_msec := 0
var failed := false

var _pending: Array[String] = [] # A stack.
var _expanded := {}
var _keep: Array[Resource] = [] # Until the scene holds them.


func _init(scene: String) -> void:
	path = scene
	_pending.append(scene)


## Loads one more resource. Returns the scene once everything is there.
func step() -> PackedScene:
	while not _pending.is_empty():
		var next := _pending[-1]
		if not _expanded.has(next):
			_expanded[next] = true
			if ResourceLoader.has_cached(next):
				# Its dependencies are in memory too.
				_pending.pop_back()
				_keep.append(ResourceLoader.load(next))
				reused += 1
				if _pending.is_empty():
					return _keep[-1]
				continue
			for dependency in ResourceLoader.get_dependencies(next):
				var file := dependency.get_slice("::", 2) if dependency.contains("::") else dependency
				if file and not _expanded.has(file):
					_pending.append(file)
			if _pending[-1] != next:
				continue
		_pending.pop_back()
		if ResourceLoader.has_cached(next) and not _pending.is_empty():
			continue
		var start := Time.get_ticks_msec()
		var resource := ResourceLoader.load(next)
		if not resource:
			failed = true
			printerr("Can't load %s, %d KB free." % [next, OS.get_memory_info().available / 1024])
			_pending.clear()
			_keep.clear()
			return null
		if resource is Mesh:
			# Makes the renderer convert it now, not all of them together when the scene appears.
			var node := MeshInstance3D.new()
			node.mesh = resource
			node.free()
		_keep.append(resource)
		slowest_msec = maxi(slowest_msec, Time.get_ticks_msec() - start)
		loaded += 1
		return _keep[-1] if _pending.is_empty() else null
	return null


## A guess, new dependencies turn up on the way.
func progress() -> float:
	return float(_expanded.size() - _pending.size()) / maxi(_expanded.size(), 1)
