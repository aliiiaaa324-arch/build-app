extends Node3D
## Character close-up renders: `godot --path godot res://preview.tscn -- --out=<dir>`

var out_dir := "user://"


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--out="):
			out_dir = a.substr(6)
	var env := WorldEnvironment.new()
	var e := Environment.new()
	var sky := Sky.new()
	var pm := PanoramaSkyMaterial.new()
	pm.panorama = load("res://assets/sky/sky_day.jpg")
	sky.sky_material = pm
	e.background_mode = Environment.BG_SKY
	e.sky = sky
	e.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
	e.tonemap_mode = Environment.TONE_MAPPER_FILMIC
	e.ssao_enabled = true
	e.ambient_light_energy = 0.55
	e.tonemap_exposure = 0.8
	e.tonemap_white = 6.0
	env.environment = e
	add_child(env)
	var sun := DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-38, 35, 0)
	sun.light_energy = 1.1
	sun.shadow_enabled = true
	add_child(sun)
	var people := [[false, Color("e0ac8a"), Color("2b4a7a"), Color("2f3b4c")], [true, Color("c99366"), Color("f2f2ee"), Color("27324a")]]
	for i in people.size():
		var h := Human.new()
		h.hero = true
		h.female = people[i][0]
		h.eye_color = "hazel" if h.female else "brown"
		h.skin_tone = people[i][1]
		h.shirt = people[i][2]
		h.pants = people[i][3]
		h.hair = Color("1a120d")
		h.height = 1.8 if not h.female else 1.68
		h.position = Vector3(i * 1.2 - 0.6, 0, 0)
		h.rotation.y = PI
		add_child(h)
	var floor := MeshInstance3D.new()
	var pl := PlaneMesh.new()
	pl.size = Vector2(40, 40)
	floor.mesh = pl
	var fm := StandardMaterial3D.new()
	fm.albedo_texture = load("res://assets/textures/ph_plaza_diff.jpg")
	fm.uv1_scale = Vector3(8, 8, 1)
	fm.roughness = 0.9
	floor.material_override = fm
	add_child(floor)
	var cam := Camera3D.new()
	add_child(cam)
	print("scene ready")
	await get_tree().process_frame
	await get_tree().process_frame
	var shots := [["full", Vector3(0, 1.0, 3.6), Vector3(0, 0.9, 0), 40.0],
				  ["face_m", Vector3(-0.6, 1.66, 0.55), Vector3(-0.6, 1.66, 0), 30.0],
				  ["face_f", Vector3(0.6, 1.55, 0.55), Vector3(0.6, 1.55, 0), 30.0],
				  ["top", Vector3(-0.6, 2.0, 0.45), Vector3(-0.6, 1.7, 0), 34.0],
				  ["side_f", Vector3(1.5, 1.45, 0.5), Vector3(0.6, 1.4, 0), 34.0],
				  ["three_q", Vector3(-1.6, 1.5, 2.2), Vector3(-0.3, 1.1, 0), 38.0]]
	for s in shots:
		cam.position = s[1]
		cam.look_at(s[2])
		cam.fov = s[3]
		for k in 8:
			await get_tree().process_frame
		get_viewport().get_texture().get_image().save_png(out_dir.path_join("%s.png" % s[0]))
		print("saved ", s[0])
	get_tree().quit()
