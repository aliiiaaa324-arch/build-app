class_name City
extends Node3D
## Builds a city from assets/data/<name>.json (centimetres, x/y on the ground plane -> Godot x/z).

const CM := 0.01
const BAY_W := 13.6      # facade atlas: 4 bays across 13.6 m
const BAY_H := 14.0      # and 4 floors over 14 m

@export var city_name := "Miami"
var data := {}
var miami := true
var spawn := Vector3.ZERO
var _tex := {}


func _t(path: String) -> Texture2D:
	if not _tex.has(path):
		_tex[path] = load(path)
	return _tex[path]


func build() -> void:
	var f := FileAccess.open("res://assets/data/%s.json" % city_name, FileAccess.READ)
	data = JSON.parse_string(f.get_as_text())
	miami = data.get("style", "Miami") == "Miami"
	var sp: Array = data["spawn"]
	spawn = Vector3(sp[0] * CM, 0, sp[1] * CM)
	print("city: ground"); _ground()
	print("city: areas"); _areas()
	print("city: roads"); _roads()
	print("city: buildings"); _buildings()
	print("city: trees"); _trees()


func _p(pt: Array) -> Vector2:
	return Vector2(pt[0] * CM, pt[1] * CM)


# ---------------------------------------------------------------- materials

const GROUND_TINTS := {
	"grass": [Color(0.62, 0.74, 0.5), Color(0.92, 0.85, 0.55)],
	"sand": [Color(1.0, 0.98, 0.94), Color(0.9, 0.86, 0.78)],
	"road": [Color(0.78, 0.78, 0.8), Color(0.92, 0.9, 0.88)],
	"plaza": [Color(0.9, 0.88, 0.84), Color(0.75, 0.73, 0.7)],
	"walk_mia": [Color(0.95, 0.93, 0.9), Color(0.8, 0.78, 0.74)],
	"walk_ny": [Color(0.85, 0.85, 0.85), Color(0.7, 0.7, 0.7)],
}


func _ground_mat(name: String, scale: float, tint := Color.WHITE) -> ShaderMaterial:
	var m := ShaderMaterial.new()
	m.shader = load("res://shaders/ground.gdshader")
	m.set_shader_parameter("diff", _t("res://assets/textures/ph_%s_diff.jpg" % name))
	m.set_shader_parameter("nrm", _t("res://assets/textures/ph_%s_nrm.jpg" % name))
	m.set_shader_parameter("rough", _t("res://assets/textures/ph_%s_rough.jpg" % name))
	m.set_shader_parameter("scale", scale)
	var tints: Array = GROUND_TINTS.get(name, [Color.WHITE, Color(0.9, 0.9, 0.9)])
	m.set_shader_parameter("tint_a", tints[0] * tint)
	m.set_shader_parameter("tint_b", tints[1] * tint)
	return m


func _facade_mat(style: int) -> StandardMaterial3D:
	var m := StandardMaterial3D.new()
	var base := "res://assets/textures/fc_%d_" % style
	m.albedo_texture = _t(base + "d.jpg")
	m.vertex_color_use_as_albedo = true
	m.normal_enabled = true
	m.normal_texture = _t(base + "n.jpg")
	m.roughness_texture = _t(base + "r.jpg")
	m.metallic_texture = _t(base + "m.jpg")
	m.metallic = 1.0
	m.emission_enabled = true
	m.emission_texture = _t(base + "e.jpg")
	m.emission_energy_multiplier = 0.0      # lit windows at night (set by the day cycle)
	m.texture_filter = BaseMaterial3D.TEXTURE_FILTER_LINEAR_WITH_MIPMAPS_ANISOTROPIC
	return m


# ---------------------------------------------------------------- ground, areas

func _ground() -> void:
	var b: Array = data["bounds"]
	var x0: float = b[0] * CM - 300.0
	var z0: float = b[1] * CM - 300.0
	var x1: float = b[2] * CM + 300.0
	var z1: float = b[3] * CM + 300.0
	var mi := MeshInstance3D.new()
	var pm := PlaneMesh.new()
	pm.size = Vector2(x1 - x0, z1 - z0)
	mi.mesh = pm
	mi.position = Vector3((x0 + x1) * 0.5, -0.02, (z0 + z1) * 0.5)
	mi.material_override = _ground_mat("plaza", 0.25, Color(0.7, 0.68, 0.64))
	add_child(mi)
	var body := StaticBody3D.new()
	var cs := CollisionShape3D.new()
	var bs := BoxShape3D.new()
	bs.size = Vector3(x1 - x0, 1, z1 - z0)
	cs.shape = bs
	cs.position = Vector3((x0 + x1) * 0.5, -0.5, (z0 + z1) * 0.5)
	body.add_child(cs)
	add_child(body)


func _poly_mesh(pts: PackedVector2Array, y: float, mat: Material) -> MeshInstance3D:
	var idx := Geometry2D.triangulate_polygon(pts)
	var st := SurfaceTool.new()
	st.begin(Mesh.PRIMITIVE_TRIANGLES)
	st.set_normal(Vector3.UP)
	for i in range(0, idx.size(), 3):
		for k in [0, 1, 2]:
			var p := pts[idx[i + k]]
			st.set_uv(p * 0.25)
			st.add_vertex(Vector3(p.x, y, p.y))
	st.generate_tangents()
	var mi := MeshInstance3D.new()
	mi.mesh = st.commit()
	mi.material_override = mat
	return mi


func _areas() -> void:
	for a in data["areas"]:
		var pts := PackedVector2Array()
		for pt in a["pts"]:
			pts.append(_p(pt))
		if Geometry2D.is_polygon_clockwise(pts):
			pts.reverse()
		match a["type"]:
			"ocean":
				var water := StandardMaterial3D.new()
				water.albedo_color = Color(0.05, 0.28, 0.36)
				water.roughness = 0.06
				water.metallic = 0.2
				water.normal_enabled = true
				water.normal_texture = _t("res://assets/textures/ph_sand_nrm.jpg")
				water.normal_scale = 0.25
				water.uv1_scale = Vector3(0.05, 0.05, 1)
				add_child(_poly_mesh(pts, 0.0, water))
			"sand":
				add_child(_poly_mesh(pts, 0.01, _ground_mat("sand", 0.2)))
			"grass", "park":
				add_child(_poly_mesh(pts, 0.03, _ground_mat("grass", 0.3)))
			_:
				add_child(_poly_mesh(pts, 0.02, _ground_mat("plaza", 0.25)))


# ---------------------------------------------------------------- roads

func _roads() -> void:
	var road := SurfaceTool.new()
	road.begin(Mesh.PRIMITIVE_TRIANGLES)
	var walk := SurfaceTool.new()
	walk.begin(Mesh.PRIMITIVE_TRIANGLES)
	var paint := SurfaceTool.new()
	paint.begin(Mesh.PRIMITIVE_TRIANGLES)
	var ri := 0
	for r in data["roads"]:
		var w: float = r["w"] * CM
		var pts: Array = r["pts"]
		var avenue: bool = r.get("kind", "street") == "avenue"
		var along := 0.0
		var y := 0.045 + ri * 0.0015
		for i in pts.size() - 1:
			var a := _p(pts[i])
			var b := _p(pts[i + 1])
			var d := (b - a)
			var l := d.length()
			if l < 0.01:
				continue
			var n := Vector2(-d.y, d.x) / l
			_band(road, a, b, n, -w * 0.5, w * 0.5, y, along / w, (along + l) / w, 1.0)
			for sd: float in [-1.0, 1.0]:
				var e0: float = w * 0.5 * sd
				var e1: float = (w * 0.5 + 4.0) * sd
				_band(walk, a, b, n, minf(e0, e1), maxf(e0, e1), 0.03, along / 4.0, (along + l) / 4.0, 1.0)
				# edge lines
				var o: float = (w * 0.5 - 0.35) * sd
				_band(paint, a, b, n, o - 0.06, o + 0.06, y + 0.004, 0, 1, 1)
			# centre line: double solid on avenues, dashes on streets
			if avenue:
				for o2: float in [-0.12, 0.12]:
					_band(paint, a, b, n, o2 - 0.05, o2 + 0.05, y + 0.004, 0, 1, 1)
			else:
				var t := 1.5
				while t < l - 1.5:
					var p0 := a + d / l * t
					var p1 := a + d / l * minf(t + 3.0, l - 1.5)
					_band(paint, p0, p1, n, -0.06, 0.06, y + 0.004, 0, 1, 1)
					t += 7.5
			along += l
		ri += 1
	var paint_m := StandardMaterial3D.new()
	paint_m.albedo_color = Color(0.92, 0.9, 0.82)
	paint_m.roughness = 0.65
	for pair in [[road, _ground_mat("road", 0.12)], [walk, _ground_mat("walk_mia" if miami else "walk_ny", 0.3)], [paint, paint_m]]:
		var st: SurfaceTool = pair[0]
		st.generate_normals()
		st.generate_tangents()
		var mi := MeshInstance3D.new()
		mi.mesh = st.commit()
		mi.material_override = pair[1]
		add_child(mi)


func _band(st: SurfaceTool, a: Vector2, b: Vector2, n: Vector2, d0: float, d1: float, y: float, v0: float, v1: float, u: float) -> void:
	var p := [a + n * d0, a + n * d1, b + n * d1, b + n * d0]
	var uv := [Vector2(0, v0), Vector2(u, v0), Vector2(u, v1), Vector2(0, v1)]
	for k in [0, 1, 2, 0, 2, 3]:
		st.set_uv(uv[k])
		st.add_vertex(Vector3(p[k].x, y, p[k].y))





func _strip(st: SurfaceTool, a: Vector2, b: Vector2, n: Vector2, hw: float, y: float, v0: float, v1: float, u: float) -> void:
	var p := [a - n * hw, a + n * hw, b + n * hw, b - n * hw]
	var uv := [Vector2(0, v0), Vector2(u, v0), Vector2(u, v1), Vector2(0, v1)]
	for k in [0, 1, 2, 0, 2, 3]:
		st.set_uv(uv[k])
		st.add_vertex(Vector3(p[k].x, y, p[k].y))


func _curb(st: SurfaceTool, a: Vector2, b: Vector2, out: Vector2, y: float) -> void:
	# the vertical face from the road up to the sidewalk
	var q := [Vector3(a.x, y, a.y), Vector3(b.x, y, b.y), Vector3(b.x, 0.15, b.y), Vector3(a.x, 0.15, a.y)]
	var flip: bool = Vector2(b - a).cross(out) > 0
	var order := [0, 1, 2, 0, 2, 3] if flip else [0, 2, 1, 0, 3, 2]
	for k in order:
		st.set_uv(Vector2(q[k].x + q[k].z, q[k].y) * 0.5)
		st.add_vertex(q[k])


# ---------------------------------------------------------------- buildings

func _style_for(h: float, i: int) -> int:
	if miami:
		return 1 if h > 45.0 else 2
	if h < 26.0:
		return 0 if i % 4 == 0 else 3
	if i % 5 == 0 and h > 60.0:
		return 1
	return 4 if i % 3 == 1 else 0


func _buildings() -> void:
	var walls := {}
	var roof := SurfaceTool.new()
	roof.begin(Mesh.PRIMITIVE_TRIANGLES)
	var body := StaticBody3D.new()
	add_child(body)
	var trim := SurfaceTool.new()
	trim.begin(Mesh.PRIMITIVE_TRIANGLES)
	var drng := RandomNumberGenerator.new()
	drng.seed = 77
	var i := 0
	for bd in data["buildings"]:
		var pts := PackedVector2Array()
		for pt in bd["pts"]:
			pts.append(_p(pt))
		if pts.size() < 3:
			continue
		if Geometry2D.is_polygon_clockwise(pts):
			pts.reverse()
		var h: float = bd["h"] * CM
		var tiers: Array = bd.get("tiers", [[1.0, bd["h"]]])
		var style := _style_for(h, i)
		if not walls.has(style):
			var st := SurfaceTool.new()
			st.begin(Mesh.PRIMITIVE_TRIANGLES)
			walls[style] = st
		var c: Array = bd["c"]
		var tint := Color(c[0], c[1], c[2])
		if style != 2:
			var k := 0.85 + float(i % 30) / 100.0
			tint = tint * 0.45 + Color(k, k, k) * 0.55
		var centre := Vector2.ZERO
		for p in pts:
			centre += p
		centre /= pts.size()
		var y0 := 0.0
		var top_pts := pts
		for t in tiers:
			var s: float = t[0]
			var y1: float = t[1] * CM
			var tp := PackedVector2Array()
			for p in pts:
				tp.append(centre + (p - centre) * s)
			_walls(walls[style], tp, y0, y1, tint)
			_cap(roof, tp, y1)
			y0 = y1
			top_pts = tp
			_details(trim, tp, y1, tint, style, t == tiers[0], drng)
		# collision: the base footprint as a prism
		var hull := PackedVector3Array()
		for p in pts:
			hull.append(Vector3(p.x, 0, p.y))
			hull.append(Vector3(p.x, h, p.y))
		var cs := CollisionShape3D.new()
		var shape := ConvexPolygonShape3D.new()
		shape.points = hull
		cs.shape = shape
		body.add_child(cs)
		i += 1
	for style in walls:
		var st: SurfaceTool = walls[style]
		st.generate_normals()
		st.generate_tangents()
		var mi := MeshInstance3D.new()
		mi.mesh = st.commit()
		mi.material_override = _facade_mat(style)
		mi.name = "Facades%d" % style
		add_child(mi)
	var tm := MeshInstance3D.new()
	tm.mesh = trim.commit()
	var tmat := StandardMaterial3D.new()
	tmat.vertex_color_use_as_albedo = true
	tmat.roughness = 0.85
	tm.material_override = tmat
	tm.name = "Details"
	add_child(tm)
	roof.generate_normals()
	var rm := MeshInstance3D.new()
	rm.mesh = roof.commit()
	var rmat := _ground_mat("plaza", 0.2, Color(0.78, 0.77, 0.74))
	rm.material_override = rmat
	add_child(rm)


func _walls(st: SurfaceTool, pts: PackedVector2Array, y0: float, y1: float, tint: Color) -> void:
	var u := 0.0
	for k in pts.size():
		var a := pts[k]
		var b := pts[(k + 1) % pts.size()]
		var l := a.distance_to(b)
		var u1 := u + l / BAY_W
		var q := [Vector3(a.x, y0, a.y), Vector3(b.x, y0, b.y), Vector3(b.x, y1, b.y), Vector3(a.x, y1, a.y)]
		var uv := [Vector2(u, -y0 / BAY_H), Vector2(u1, -y0 / BAY_H), Vector2(u1, -y1 / BAY_H), Vector2(u, -y1 / BAY_H)]
		# counter-clockwise footprint: outward faces wind clockwise seen from outside in Godot's convention
		for idx in [0, 1, 2, 0, 2, 3]:
			st.set_color(tint)
			st.set_uv(uv[idx])
			st.add_vertex(q[idx])
		u = u1


func _cap(st: SurfaceTool, pts: PackedVector2Array, y: float) -> void:
	var idx := Geometry2D.triangulate_polygon(pts)
	for i in range(0, idx.size(), 3):
		for k in [0, 1, 2]:
			var p := pts[idx[i + k]]
			st.set_uv(p * 0.2)
			st.add_vertex(Vector3(p.x, y, p.y))


# ---------------------------------------------------------------- trees

func _foliage_mat(tex: String, sway: float, sway_from: float) -> ShaderMaterial:
	var m := ShaderMaterial.new()
	m.shader = load("res://shaders/foliage.gdshader")
	m.set_shader_parameter("albedo_tex", _t("res://assets/textures/%s.png" % tex))
	m.set_shader_parameter("sway", sway)
	m.set_shader_parameter("sway_from", sway_from)
	return m


func _bark_mat(tex: String, tint: Color) -> StandardMaterial3D:
	var m := StandardMaterial3D.new()
	m.albedo_texture = _t("res://assets/textures/%s.png" % tex)
	m.albedo_color = tint
	m.roughness = 0.95
	m.vertex_color_use_as_albedo = true
	return m


## Coconut palm: ringed, slightly leaning trunk; keeled, arching fronds (folded along the rachis); a few dead
## fronds hanging under the crown; coconuts.
func _palm_mesh(variant: int) -> ArrayMesh:
	var rng := RandomNumberGenerator.new()
	rng.seed = 100 + variant
	var trunk_h := rng.randf_range(7.0, 9.5)
	var lean := rng.randf_range(0.4, 1.2)
	var trunk := SurfaceTool.new()
	trunk.begin(Mesh.PRIMITIVE_TRIANGLES)
	var segs := 10
	var rings := 16
	var axis := func(t: float) -> Vector3:
		return Vector3(lean * t * t, t * trunk_h, 0.15 * lean * sin(t * 2.0))
	for ring in rings:
		var t0 := float(ring) / rings
		var t1 := float(ring + 1) / rings
		for sgi in segs:
			var a0 := TAU * sgi / segs
			var a1 := TAU * (sgi + 1) / segs
			var r0 := 0.17 + 0.09 * pow(1.0 - t0, 6.0)
			var r1 := 0.17 + 0.09 * pow(1.0 - t1, 6.0)
			var c0: Vector3 = axis.call(t0)
			var c1: Vector3 = axis.call(t1)
			var q := [c0 + Vector3(cos(a0) * r0, 0, sin(a0) * r0), c0 + Vector3(cos(a1) * r0, 0, sin(a1) * r0),
					c1 + Vector3(cos(a1) * r1, 0, sin(a1) * r1), c1 + Vector3(cos(a0) * r1, 0, sin(a0) * r1)]
			var uv := [Vector2(float(sgi) / segs, t0 * trunk_h / 1.6), Vector2(float(sgi + 1) / segs, t0 * trunk_h / 1.6),
					Vector2(float(sgi + 1) / segs, t1 * trunk_h / 1.6), Vector2(float(sgi) / segs, t1 * trunk_h / 1.6)]
			for k in [0, 1, 2, 0, 2, 3]:
				trunk.set_color(Color(1, 1, 1))
				trunk.set_uv(uv[k])
				trunk.add_vertex(q[k])
	var crown: Vector3 = axis.call(1.0)
	# coconuts
	var nut := SphereMesh.new()
	nut.radius = 0.11
	nut.height = 0.24
	nut.radial_segments = 8
	nut.rings = 4
	var nuts := SurfaceTool.new()
	nuts.begin(Mesh.PRIMITIVE_TRIANGLES)
	for k in 5:
		var a := TAU * k / 5.0 + rng.randf() * 0.5
		nuts.append_from(nut, 0, Transform3D(Basis(), crown + Vector3(cos(a) * 0.2, -0.25 - rng.randf() * 0.15, sin(a) * 0.2)))
	trunk.generate_normals()
	var mesh := trunk.commit()
	mesh.surface_set_material(0, _bark_mat("palm_bark", Color(0.95, 0.9, 0.85)))
	var fr := SurfaceTool.new()
	fr.begin(Mesh.PRIMITIVE_TRIANGLES)
	var n_fronds := 18
	for f in n_fronds + 4:
		var dead := f >= n_fronds
		var ang := TAU * f / n_fronds + rng.randf_range(-0.15, 0.15)
		var dir := Vector3(cos(ang), 0, sin(ang))
		var side := Vector3(-dir.z, 0, dir.x)
		var length := rng.randf_range(3.6, 4.6) * (0.8 if dead else 1.0)
		var rise := rng.randf_range(0.6, 1.6) if not dead else -1.5
		var droop := rng.randf_range(1.8, 2.8) if not dead else 0.8
		var half_w := 0.85
		var tint := Color(0.62, 0.5, 0.28) if dead else Color(1, 1, 1) * rng.randf_range(0.85, 1.05)
		var steps := 8
		var prev_c := Vector3.ZERO
		for sidx in steps + 1:
			var t := float(sidx) / steps
			var c := crown + dir * length * t + Vector3.UP * (rise * t - droop * t * t)
			if sidx > 0:
				var t0 := float(sidx - 1) / steps
				var w0 := half_w * (0.35 + 0.65 * sin(PI * minf(t0 * 1.15 + 0.05, 1.0)))
				var w1 := half_w * (0.35 + 0.65 * sin(PI * minf(t * 1.15 + 0.05, 1.0)))
				var fold := 0.45      # leaflets angle down from the rachis (keel)
				var pts := [prev_c - side * w0 + Vector3.DOWN * w0 * fold, prev_c, prev_c + side * w0 + Vector3.DOWN * w0 * fold,
						c - side * w1 + Vector3.DOWN * w1 * fold, c, c + side * w1 + Vector3.DOWN * w1 * fold]
				var v0 := 1.0 - t0
				var v1 := 1.0 - t
				var uvs := [Vector2(0, v0), Vector2(0.5, v0), Vector2(1, v0), Vector2(0, v1), Vector2(0.5, v1), Vector2(1, v1)]
				for k in [0, 1, 4, 0, 4, 3, 1, 2, 5, 1, 5, 4]:
					fr.set_color(tint)
					fr.set_uv(uvs[k])
					fr.add_vertex(pts[k])
			prev_c = c
	fr.generate_normals()
	fr.commit(mesh)
	mesh.surface_set_material(1, _foliage_mat("palm_frond", 0.05, trunk_h - 0.5))
	nuts.commit(mesh)
	var nm := StandardMaterial3D.new()
	nm.albedo_color = Color(0.32, 0.26, 0.12)
	nm.roughness = 0.7
	mesh.surface_set_material(2, nm)
	return mesh


## Street tree: trunk with a few limbs and a canopy of alpha leaf cards whose normals point out of the crown.
func _tree_mesh(variant: int) -> ArrayMesh:
	var rng := RandomNumberGenerator.new()
	rng.seed = 300 + variant
	var st := SurfaceTool.new()
	st.begin(Mesh.PRIMITIVE_TRIANGLES)
	var trunk := CylinderMesh.new()
	trunk.top_radius = 0.1
	trunk.bottom_radius = 0.17
	trunk.height = 3.2
	trunk.radial_segments = 8
	st.append_from(trunk, 0, Transform3D(Basis(), Vector3(0, 1.6, 0)))
	for k in 4:
		var limb := CylinderMesh.new()
		limb.top_radius = 0.03
		limb.bottom_radius = 0.07
		limb.height = 1.8
		limb.radial_segments = 6
		var a := TAU * k / 4.0 + rng.randf() * 0.6
		var b := Basis(Vector3(cos(a + PI / 2), 0, sin(a + PI / 2)), 0.6)
		st.append_from(limb, 0, Transform3D(b, Vector3(cos(a) * 0.45, 3.6, sin(a) * 0.45)))
	st.generate_normals()
	var mesh := st.commit()
	mesh.surface_set_material(0, _bark_mat("palm_bark", Color(0.55, 0.48, 0.42)))
	var lv := SurfaceTool.new()
	lv.begin(Mesh.PRIMITIVE_TRIANGLES)
	var centre := Vector3(0, 4.8, 0)
	for k in 46:
		var dirv := Vector3(rng.randf_range(-1, 1), rng.randf_range(-0.6, 1), rng.randf_range(-1, 1)).normalized()
		var p := centre + dirv * Vector3(2.2, 1.6, 2.2) * rng.randf_range(0.4, 1.0)
		var size := rng.randf_range(1.1, 1.7)
		var basis := Basis(Vector3.UP, rng.randf() * TAU) * Basis(Vector3.RIGHT, rng.randf_range(-0.6, 0.6))
		var tint := Color(1, 1, 1) * rng.randf_range(0.8, 1.1)
		var corners := [Vector3(-1, -1, 0), Vector3(1, -1, 0), Vector3(1, 1, 0), Vector3(-1, 1, 0)]
		var uvs := [Vector2(0, 1), Vector2(1, 1), Vector2(1, 0), Vector2(0, 0)]
		for idx in [0, 1, 2, 0, 2, 3]:
			var q: Vector3 = p + basis * (corners[idx] * size * 0.5)
			lv.set_color(tint)
			lv.set_normal((q - centre + Vector3(0, 0.6, 0)).normalized())
			lv.set_uv(uvs[idx])
			lv.add_vertex(q)
	lv.commit(mesh)
	mesh.surface_set_material(1, _foliage_mat("leaf_cluster", 0.03, 3.0))
	return mesh


func _trees() -> void:
	var rng := RandomNumberGenerator.new()
	rng.seed = 11
	var groups := {}
	for t in data["trees"]:
		var p := Vector3(t[0] * CM, 0, t[1] * CM)
		var v := rng.randi() % 3
		var key := ("p" if miami else "t") + str(v)
		if not groups.has(key):
			groups[key] = []
		groups[key].append(p)
	for key in groups:
		var v := int(key.substr(1))
		var mesh: ArrayMesh = _palm_mesh(v) if key.begins_with("p") else _tree_mesh(v)
		add_child(_multi(mesh, null, groups[key], rng))


func _multi(mesh: Mesh, mat: Material, pts: Array, rng: RandomNumberGenerator) -> MultiMeshInstance3D:
	var mm := MultiMesh.new()
	mm.transform_format = MultiMesh.TRANSFORM_3D
	mm.mesh = mesh
	mm.instance_count = pts.size()
	for k in pts.size():
		var b := Basis(Vector3.UP, rng.randf() * TAU).scaled(Vector3.ONE * rng.randf_range(0.9, 1.15))
		mm.set_instance_transform(k, Transform3D(b, pts[k]))
	var mmi := MultiMeshInstance3D.new()
	mmi.multimesh = mm
	if mat:
		mmi.material_override = mat
	return mmi


# ---------------------------------------------------------------- building details

func _quad(st: SurfaceTool, q: Array, n: Vector3, col: Color) -> void:
	var p0: Vector3 = q[0]
	var p1: Vector3 = q[1]
	var p2: Vector3 = q[2]
	var order := [0, 1, 2, 0, 2, 3]
	if (p1 - p0).cross(p2 - p0).dot(n) < 0:
		order = [0, 2, 1, 0, 3, 2]
	for k in order:
		st.set_color(col)
		st.set_normal(n)
		st.add_vertex(q[k])


func _box(st: SurfaceTool, c: Vector3, ex: Vector3, ey: Vector3, ez: Vector3, col: Color) -> void:
	for ax in [[ex, ey, ez], [ey, ez, ex], [ez, ex, ey]]:
		var a: Vector3 = ax[0]
		var b: Vector3 = ax[1]
		var d: Vector3 = ax[2]
		for sg in [-1.0, 1.0]:
			var f: Vector3 = c + d * sg
			var shade := 1.0 if d.y > 0.5 * d.length() or sg < 0 else 0.92
			_quad(st, [f - a - b, f + a - b, f + a + b, f - a + b], (d * sg).normalized(), col * shade)


func _outward(pts: PackedVector2Array, a: Vector2, b: Vector2) -> Vector2:
	var d := (b - a).normalized()
	var n := Vector2(-d.y, d.x)
	if Geometry2D.is_point_in_polygon((a + b) * 0.5 + n * 0.2, pts):
		n = -n
	return n


const AWNINGS := [Color(0.1, 0.45, 0.45), Color(0.85, 0.35, 0.3), Color(0.12, 0.18, 0.35), Color(0.92, 0.9, 0.85), Color(0.95, 0.75, 0.25)]


func _details(st: SurfaceTool, pts: PackedVector2Array, top: float, tint: Color, style: int, ground_tier: bool, rng: RandomNumberGenerator) -> void:
	var glass := style == 1
	var trim_col := tint.lerp(Color(0.95, 0.94, 0.9), 0.55)
	var cnt := pts.size()
	var awning_col: Color = AWNINGS[rng.randi() % AWNINGS.size()]
	for k in cnt:
		var a := pts[k]
		var b := pts[(k + 1) % cnt]
		var l := a.distance_to(b)
		if l < 1.0:
			continue
		var d2 := (b - a) / l
		var n2 := _outward(pts, a, b)
		var dir := Vector3(d2.x, 0, d2.y)
		var nrm := Vector3(n2.x, 0, n2.y)
		var mid := Vector3((a.x + b.x) * 0.5, 0, (a.y + b.y) * 0.5)
		# parapet around the roof
		_box(st, mid + Vector3(0, top + 0.45, 0) - nrm * 0.12, dir * (l * 0.5), Vector3(0, 0.45, 0), nrm * 0.12, trim_col * 0.95)
		if glass:
			continue
		# cornice under the roof line
		_box(st, mid + Vector3(0, top - 0.3, 0) + nrm * 0.14, dir * (l * 0.5 + 0.2), Vector3(0, 0.22, 0), nrm * 0.22, trim_col)
		if ground_tier and top > 6.0:
			# belt course above the shop floor
			_box(st, mid + Vector3(0, 4.2, 0) + nrm * 0.08, dir * (l * 0.5 + 0.08), Vector3(0, 0.14, 0), nrm * 0.12, trim_col)
			# awnings over shop fronts (Miami), on longer walls
			if miami and l > 6.0 and rng.randf() < 0.55:
				var w := minf(l - 1.5, 9.0) * 0.5
				var q := [mid + Vector3(0, 3.7, 0) - dir * w + nrm * 0.05, mid + Vector3(0, 3.7, 0) + dir * w + nrm * 0.05,
						mid + Vector3(0, 3.05, 0) + dir * w + nrm * 1.4, mid + Vector3(0, 3.05, 0) - dir * w + nrm * 1.4]
				var q0: Vector3 = q[0]
				var up: Vector3 = (q[1] - q0).cross(q[3] - q0).normalized()
				if up.y < 0:
					up = -up
				_quad(st, q, up, awning_col)
				_quad(st, q, -up, awning_col * 0.7)
				# valance
				_box(st, mid + Vector3(0, 2.9, 0) + nrm * 1.4, dir * w, Vector3(0, 0.15, 0), nrm * 0.02, awning_col * 0.9)
	# rooftop plant: AC units / stair house
	if top > 5.0:
		var c := Vector2.ZERO
		for p in pts:
			c += p
		c /= cnt
		var units := 1 + rng.randi() % 3
		for u in units:
			var off := Vector2(rng.randf_range(-3, 3), rng.randf_range(-3, 3))
			if not Geometry2D.is_point_in_polygon(c + off, pts):
				off = Vector2.ZERO
			var p := Vector3(c.x + off.x, top + 0.5, c.y + off.y)
			var col := Color(0.62, 0.63, 0.64) * rng.randf_range(0.85, 1.05)
			_box(st, p, Vector3(rng.randf_range(0.5, 0.9), 0, 0), Vector3(0, 0.5, 0), Vector3(0, 0, rng.randf_range(0.4, 0.7)), col)
