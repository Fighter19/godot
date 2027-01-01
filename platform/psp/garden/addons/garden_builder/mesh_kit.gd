@tool
extends RefCounted
## Collects geometry, sorted by material. Normals decide which side of a triangle is the front.

class Part:
	var positions := PackedVector3Array()
	var normals := PackedVector3Array()
	var uvs := PackedVector2Array()
	var uv2s := PackedVector2Array()
	var colors := PackedColorArray()
	var indices := PackedInt32Array()

var parts := {}


func part(material: String) -> Part:
	if not parts.has(material):
		parts[material] = Part.new()
	return parts[material]


func _triangle(p: Part, a: int, b: int, c: int) -> void:
	var face := (p.positions[c] - p.positions[a]).cross(p.positions[b] - p.positions[a])
	if face.length_squared() < 1e-12:
		return
	if face.dot(p.normals[a] + p.normals[b] + p.normals[c]) < 0.0:
		p.indices.append_array([a, c, b])
	else:
		p.indices.append_array([a, b, c])


## A grid of columns * rows vertices from callables that get (column, row), both 0..1.
func grid(material: String, columns: int, rows: int, position: Callable, normal: Callable, uv: Callable) -> void:
	var p := part(material)
	var first := p.positions.size()
	for r in rows + 1:
		for c in columns + 1:
			var x := float(c) / columns
			var y := float(r) / rows
			p.positions.append(position.call(x, y))
			p.normals.append(normal.call(x, y))
			p.uvs.append(uv.call(x, y))
	for r in rows:
		for c in columns:
			var i := first + r * (columns + 1) + c
			_triangle(p, i, i + 1, i + columns + 1)
			_triangle(p, i + 1, i + columns + 2, i + columns + 1)


## Turns a profile of (radius, height) points around the Y axis. sharp: flat bands.
func lathe(material: String, profile: PackedVector2Array, segments: int, at := Transform3D.IDENTITY, uv := Vector2(4, 1), sharp := false, inside := false) -> void:
	var normal_basis := at.basis.inverse().transposed()
	var length := 0.0
	var lengths := PackedFloat32Array([0.0])
	for i in range(1, profile.size()):
		length += profile[i].distance_to(profile[i - 1])
		lengths.append(length)
	var bands: Array[Vector2i] = []
	if sharp:
		for i in profile.size() - 1:
			bands.append(Vector2i(i, i + 1))
	else:
		bands.append(Vector2i(0, profile.size() - 1))
	for band in bands:
		var rows := band.y - band.x
		grid(material, segments, rows,
			func(x: float, y: float) -> Vector3:
				var q := profile[band.x + roundi(y * rows)]
				return at * Vector3(cos(x * TAU) * q.x, q.y, sin(x * TAU) * q.x),
			func(x: float, y: float) -> Vector3:
				var i := band.x + roundi(y * rows)
				var t := profile[mini(i + 1, band.y)] - profile[maxi(i - 1, band.x)]
				var n := Vector2(t.y, -t.x).normalized() * (-1.0 if inside else 1.0)
				return (normal_basis * Vector3(cos(x * TAU) * n.x, n.y, sin(x * TAU) * n.x)).normalized(),
			func(x: float, y: float) -> Vector2:
				return Vector2(x * uv.x, (1.0 - lengths[band.x + roundi(y * rows)] / length) * uv.y))


func sphere(material: String, center: Vector3, radius: Vector3, segments := 12, rings := 8, uv := Vector2(3, 2), from := 0.0, to := 1.0) -> void:
	var profile := PackedVector2Array()
	for i in rings + 1:
		var a := lerpf(-PI / 2, PI / 2, lerpf(from, to, float(i) / rings))
		profile.append(Vector2(cos(a), sin(a)))
	lathe(material, profile, segments, Transform3D(Basis.from_scale(radius), center), uv)


func cylinder(material: String, base: Vector3, radius: float, height: float, segments := 10, uv := Vector2(3, 1), top_radius := -1.0, cap := true) -> void:
	var r := radius if top_radius < 0.0 else top_radius
	lathe(material, [Vector2(radius, 0), Vector2(r, height)], segments, Transform3D(Basis(), base), uv)
	if cap and r > 0.0:
		disc(material, base + Vector3.UP * height, r, segments, uv.x / TAU)


func disc(material: String, center: Vector3, radius: float, segments := 16, uv_scale := 1.0, ellipse := Vector2.ONE, rings := 1) -> void:
	grid(material, segments, rings,
		func(x: float, y: float) -> Vector3: return center + Vector3(cos(x * TAU) * ellipse.x, 0, sin(x * TAU) * ellipse.y) * radius * y,
		func(_x: float, _y: float) -> Vector3: return Vector3.UP,
		func(x: float, y: float) -> Vector2: return Vector2(0.5, 0.5) + Vector2(cos(x * TAU) * ellipse.x, sin(x * TAU) * ellipse.y) * y * radius * uv_scale)


## A box with rounded shading only at its material's texture. uv_scale: repeats per meter.
func box(material: String, center: Vector3, size: Vector3, uv_scale := 1.0, basis := Basis(), subdivide := 1) -> void:
	for axis in 3:
		for side: float in [-1.0, 1.0]:
			var n := Vector3.ZERO
			n[axis] = side
			var u := Vector3.ZERO
			u[(axis + 1) % 3 if axis != 0 else 2] = 1.0
			var v := n.abs().cross(u).abs()
			var half := size * 0.5
			var su := (size * u).length()
			var sv := (size * v).length()
			grid(material, subdivide, subdivide,
				func(x: float, y: float) -> Vector3: return center + basis * (n * half + u * (x - 0.5) * su + v * (y - 0.5) * sv),
				func(_x: float, _y: float) -> Vector3: return basis * n,
				func(x: float, y: float) -> Vector2: return Vector2(x * su, (1.0 - y) * sv) * uv_scale)


## A torus, or a part of an elliptical one.
func ring(material: String, center: Vector3, radius: Vector2, thickness: Vector2, segments := 24, sides := 6, uv := Vector2(16, 1)) -> void:
	grid(material, segments, sides,
		func(x: float, y: float) -> Vector3:
			var a := x * TAU
			var b := y * TAU
			var out := Vector3(cos(a) * radius.y, 0, sin(a) * radius.x).normalized()
			return center + Vector3(cos(a) * radius.x, 0, sin(a) * radius.y) + out * cos(b) * thickness.x + Vector3.UP * sin(b) * thickness.y,
		func(x: float, y: float) -> Vector3:
			var a := x * TAU
			var b := y * TAU
			var out := Vector3(cos(a) * radius.y, 0, sin(a) * radius.x).normalized()
			return (out * cos(b) + Vector3.UP * sin(b)).normalized(),
		func(x: float, y: float) -> Vector2: return Vector2(x, y) * uv)


## Pushes a cross section along a path. section: (sideways, up) points.
func sweep(material: String, path: PackedVector3Array, section: PackedVector2Array, uv := Vector2(1, 8), flip := false) -> void:
	var frames: Array[Basis] = []
	for i in path.size():
		var forward := (path[mini(i + 1, path.size() - 1)] - path[maxi(i - 1, 0)]).normalized()
		var side := forward.cross(Vector3.UP).normalized()
		frames.append(Basis(side, side.cross(forward).normalized(), forward))
	var rows := path.size() - 1
	var columns := section.size() - 1
	grid(material, columns, rows,
		func(x: float, y: float) -> Vector3:
			var i := roundi(y * rows)
			var q := section[roundi(x * columns)]
			return path[i] + frames[i].x * q.x + frames[i].y * q.y,
		func(x: float, y: float) -> Vector3:
			var i := roundi(y * rows)
			var c := roundi(x * columns)
			var t := section[mini(c + 1, columns)] - section[maxi(c - 1, 0)]
			var n := Vector2(-t.y, t.x).normalized() * (-1.0 if flip else 1.0)
			return frames[i].x * n.x + frames[i].y * n.y,
		func(x: float, y: float) -> Vector2: return Vector2(x, y) * uv)


## Two crossed quads that show one of the cells of an atlas.
func cross_quads(material: String, base: Vector3, size: Vector2, angle: float, cell: Rect2) -> void:
	var p := part(material)
	for k in 2:
		var side := Vector3(cos(angle + k * PI / 2), 0, sin(angle + k * PI / 2)) * size.x * 0.5
		var first := p.positions.size()
		for i in 4:
			var x := float(i & 1)
			var y := float(i >> 1)
			p.positions.append(base + side * (x * 2 - 1) + Vector3.UP * size.y * y)
			p.normals.append(Vector3.UP)
			p.uvs.append(cell.position + Vector2(x, 1.0 - y) * cell.size)
		p.indices.append_array([first, first + 2, first + 1, first + 1, first + 2, first + 3])


func commit(materials: Callable) -> ArrayMesh:
	var mesh := ArrayMesh.new()
	for name: String in parts:
		var p: Part = parts[name]
		if p.indices.is_empty():
			continue
		var arrays := []
		arrays.resize(Mesh.ARRAY_MAX)
		arrays[Mesh.ARRAY_VERTEX] = p.positions
		arrays[Mesh.ARRAY_NORMAL] = p.normals
		arrays[Mesh.ARRAY_TEX_UV] = p.uvs
		if not p.uv2s.is_empty():
			arrays[Mesh.ARRAY_TEX_UV2] = p.uv2s
		arrays[Mesh.ARRAY_INDEX] = p.indices
		mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES, arrays)
		mesh.surface_set_material(mesh.get_surface_count() - 1, materials.call(name))
	return mesh
