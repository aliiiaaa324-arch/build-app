class_name Human
extends Node3D
## Realistic skinned person built from the CC0 MakeHuman body (tools/make_human.py).
## The model is authored with +X forward; this node faces -Z like every Godot node.

const SKINS := [Color("f1c8a8"), Color("e0ac8a"), Color("c68f6c"), Color("8d5a3f"), Color("5c3a28"), Color("f5d5bd")]

@export var female := false
@export var hero := false
@export var height := 1.8
@export var skin_tone := Color("e0ac8a")
@export var shirt := Color("2b2f36")
@export var pants := Color("2f3b4c")
@export var shoes := Color("161616")
@export var hair := Color("1e1611")
@export var eye_color := "brown"     ## brown, hazel or blue
@export var short_sleeves := true
@export var shorts := false

var skeleton: Skeleton3D
var body: MeshInstance3D
var _b := {}
var _arm_hang := {}
var _phase := 0.0
var speed := 0.0          ## metres per second, set by the owner
var turn_rate := 0.0
var aiming := false

static var _cache := {}
static var _fabric := {}


static func _load_state(path: String) -> GLTFState:
	# generate_scene() mutates the state (bone names get uniquified), so each person parses its own copy
	if not _cache.has(path):
		_cache[path] = FileAccess.get_file_as_bytes(path)
	var doc := GLTFDocument.new()
	var st := GLTFState.new()
	var err := doc.append_from_buffer(_cache[path], "", st)
	if err != OK:
		push_error("cannot load " + path)
		return null
	return st


func _ready() -> void:
	var path := "res://assets/characters/human_%s%s.glbdata" % ["female" if female else "male", "_hero" if hero else ""]
	var st := _load_state(path)
	if st == null:
		return
	var model: Node3D = GLTFDocument.new().generate_scene(st)
	model.rotation.y = PI / 2          # model +X forward -> node -Z
	model.scale = Vector3.ONE * height
	add_child(model)
	skeleton = _find(model, "Skeleton3D") as Skeleton3D
	body = _find(model, "MeshInstance3D") as MeshInstance3D
	if body == null:
		var imp := _find(model, "ImporterMeshInstance3D") as ImporterMeshInstance3D
		if imp:
			body = MeshInstance3D.new()
			body.name = imp.name
			body.mesh = imp.mesh.get_mesh()
			body.skin = imp.skin
			var parent := imp.get_parent()
			parent.remove_child(imp)
			imp.queue_free()
			parent.add_child(body)
			body.skeleton = body.get_path_to(skeleton)
	if skeleton == null or body == null:
		push_error("human model incomplete")
		skeleton = null
		return
	for n in ["hips", "torso", "head", "armL", "elbowL", "armR", "elbowR", "legL", "kneeL", "footL", "legR", "kneeR", "footR"]:
		_b[n] = skeleton.find_bone(n)
	# arms are modelled in an A-pose: work out the rotation that lets them hang at the sides
	for sd in ["L", "R"]:
		var sh := skeleton.get_bone_global_rest(_b["arm" + sd]).origin
		var el := skeleton.get_bone_global_rest(_b["elbow" + sd]).origin
		var down := Vector3(0, -1, 0.09 * (-1.0 if sd == "L" else 1.0)).normalized()
		_arm_hang[sd] = Quaternion((el - sh).normalized(), down)
	_apply_materials()
	body.cast_shadow = GeometryInstance3D.SHADOW_CASTING_SETTING_ON


static func _find(n: Node, cls: String) -> Node:
	for c in n.get_children():
		if c.is_class(cls):
			return c
		var r := _find(c, cls)
		if r:
			return r
	return null


func _tex(name: String) -> Texture2D:
	if not _fabric.has(name):
		_fabric[name] = load("res://assets/textures/%s.png" % name)
	return _fabric[name]


func _fabric_normal(name: String) -> Texture2D:
	if not _fabric.has(name):
		_fabric[name] = load("res://assets/textures/%s.jpg" % name)
	return _fabric[name]


func _apply_materials() -> void:
	var m := body.mesh
	for i in m.get_surface_count():
		var sec := m.surface_get_material(i).resource_name if m.surface_get_material(i) else ""
		body.set_surface_override_material(i, _material_for(sec))


func _skin_mat() -> StandardMaterial3D:
	var s := StandardMaterial3D.new()
	s.albedo_color = skin_tone
	s.vertex_color_use_as_albedo = true
	s.roughness = 0.52
	s.specular = 0.32
	# pores, fine creases and mottling, projected in model space so they need no UVs
	s.normal_enabled = true
	s.normal_texture = _tex("skin_pores_nrm")
	s.normal_scale = 0.45
	s.detail_enabled = true
	s.detail_albedo = _tex("skin_mottle")
	s.detail_blend_mode = BaseMaterial3D.BLEND_MODE_MUL
	s.uv1_triplanar = true
	s.uv1_triplanar_sharpness = 4.0
	s.uv1_scale = Vector3(22, 22, 22)
	s.subsurf_scatter_enabled = true
	s.subsurf_scatter_strength = 0.35
	s.subsurf_scatter_skin_mode = true
	s.rim_enabled = true
	s.rim = 0.12
	s.rim_tint = 0.6
	return s


func _cloth(color: Color, nrm: String, scale: float, rough := 0.88) -> StandardMaterial3D:
	var s := StandardMaterial3D.new()
	s.albedo_color = color
	s.roughness = rough
	s.normal_enabled = true
	s.normal_texture = _fabric_normal(nrm)
	s.normal_scale = 0.7
	s.uv1_scale = Vector3(scale, scale, 1)
	s.texture_filter = BaseMaterial3D.TEXTURE_FILTER_LINEAR_WITH_MIPMAPS_ANISOTROPIC
	return s


func _material_for(sec: String) -> Material:
	match sec:
		"skin":
			return _skin_mat()
		"shirt", "sleeve":
			return _cloth(shirt, "ph_jersey_nrm", 6.0)
		"upperArmLow", "forearm":
			return _skin_mat() if short_sleeves else _cloth(shirt, "ph_jersey_nrm", 6.0)
		"pants":
			return _cloth(pants, "ph_denim_nrm", 5.0)
		"thighLow", "shin":
			return _skin_mat() if shorts else _cloth(pants, "ph_denim_nrm", 5.0)
		"shoes":
			var s := StandardMaterial3D.new()
			s.albedo_color = shoes
			s.roughness = 0.45
			s.clearcoat_enabled = true
			s.clearcoat = 0.3
			return s
		"eyes":
			var e := StandardMaterial3D.new()
			e.vertex_color_use_as_albedo = true
			e.albedo_texture = _tex("iris_" + eye_color)
			e.roughness = 0.05
			e.clearcoat_enabled = true
			e.clearcoat = 1.0
			e.clearcoat_roughness = 0.02
			return e
		"hair":
			var h := StandardMaterial3D.new()
			h.albedo_color = hair
			h.roughness = 0.55
			h.anisotropy_enabled = true
			h.anisotropy = 0.6
			h.normal_enabled = true
			h.vertex_color_use_as_albedo = true
			h.albedo_texture = _tex("hair_strands")
			h.normal_texture = _tex("hair_strands_nrm")
			h.normal_scale = 0.8
			h.uv1_scale = Vector3(5, 3, 1)
			return h
		"teeth":
			var t := StandardMaterial3D.new()
			t.vertex_color_use_as_albedo = true
			t.roughness = 0.3
			return t
		"lashes":
			var l := StandardMaterial3D.new()
			l.vertex_color_use_as_albedo = true
			l.cull_mode = BaseMaterial3D.CULL_DISABLED
			l.roughness = 0.6
			return l
	return _skin_mat()


## Procedural gait: stride and cadence grow with speed; arms counter-swing; idle breathing.
func _process(dt: float) -> void:
	if skeleton == null:
		return
	var spd: float = speed
	var run: float = clampf((spd - 2.2) / 2.5, 0.0, 1.0)
	var moving: float = clampf(spd / 0.6, 0.0, 1.0)
	var stride: float = 0.75 + 0.6 * run + 0.15 * clamp(spd / 6.0, 0.0, 1.0)
	_phase += spd / (stride * 2.0) * dt * TAU
	if moving < 0.01:
		_phase += dt * 1.6        # breathing cycle when idle
	var s0 := sin(_phase)
	var c0 := cos(_phase)
	var hip_amp := (0.42 + 0.38 * run) * moving
	var knee_base := 0.06 + 0.12 * run
	var knee_amp := (0.55 + 0.95 * run) * moving
	var z := Vector3(0, 0, 1)
	_rot("legL", Quaternion(z, s0 * hip_amp + 0.12 * run * moving))
	_rot("legR", Quaternion(z, -s0 * hip_amp + 0.12 * run * moving))
	_rot("kneeL", Quaternion(z, -(knee_base * moving + maxf(0.0, -c0) * knee_amp + maxf(0.0, s0) * 0.1 * moving)))
	_rot("kneeR", Quaternion(z, -(knee_base * moving + maxf(0.0, c0) * knee_amp + maxf(0.0, -s0) * 0.1 * moving)))
	_rot("footL", Quaternion(z, s0 * 0.2 * moving))
	_rot("footR", Quaternion(z, -s0 * 0.2 * moving))
	var arm_amp := (0.35 + 0.55 * run) * moving
	for sd in ["L", "R"]:
		var sg := 1.0 if sd == "L" else -1.0
		var swing := -s0 * arm_amp * sg
		var elbow_bend := 0.2 + 0.25 * moving + 0.9 * run
		_rot("arm" + sd, Quaternion(z, swing) * _arm_hang[sd])
		_rot("elbow" + sd, Quaternion(_arm_hang[sd].inverse() * z, elbow_bend))
	# torso: lean with speed, counter-rotate against the hips, breathe
	var breath := sin(_phase) * 0.012 * (1.0 - moving)
	_rot("torso", Quaternion(z, -(0.04 + 0.2 * run) * moving + breath) * Quaternion(Vector3.UP, -s0 * 0.14 * moving))
	_rot("head", Quaternion(Vector3.UP, s0 * 0.1 * moving) * Quaternion(z, (0.03 + 0.15 * run) * moving))
	_rot("hips", Quaternion(Vector3.UP, s0 * 0.1 * moving))
	var bob: float = absf(sin(_phase)) * (0.012 + 0.03 * run) * moving
	var hips_rest := skeleton.get_bone_rest(_b["hips"]).origin
	skeleton.set_bone_pose_position(_b["hips"], hips_rest + Vector3(0, bob - (0.01 + 0.025 * run) * moving, 0) / height)


func _rot(bone: String, q: Quaternion) -> void:
	skeleton.set_bone_pose_rotation(_b[bone], q)
