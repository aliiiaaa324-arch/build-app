extends Node3D
## Game world: environment, city, player and pedestrians.
## Screenshot mode: `godot --path godot res://world.tscn -- --out=<dir>` renders a few fixed views and quits.

var city: City
var player: Player
var env: Environment
var sun: DirectionalLight3D
var out_dir := ""


func _ready() -> void:
	for a in OS.get_cmdline_user_args():
		if a.begins_with("--out="):
			out_dir = a.substr(6)
	_environment()
	city = City.new()
	city.city_name = "Miami"
	add_child(city)
	city.build()
	player = Player.new()
	player.position = city.spawn + Vector3(0, 0.2, 0)
	add_child(player)
	_pedestrians()
	print("world ready")
	if out_dir != "":
		_shots()


func _environment() -> void:
	var we := WorldEnvironment.new()
	env = Environment.new()
	var sky := Sky.new()
	var pm := PanoramaSkyMaterial.new()
	pm.panorama = load("res://assets/sky/sky_golden.jpg")
	sky.sky_material = pm
	env.background_mode = Environment.BG_SKY
	env.sky = sky
	env.ambient_light_source = Environment.AMBIENT_SOURCE_SKY
	env.ambient_light_energy = 0.6
	env.reflected_light_source = Environment.REFLECTION_SOURCE_SKY
	env.tonemap_mode = Environment.TONE_MAPPER_FILMIC
	env.tonemap_exposure = 0.9
	env.tonemap_white = 6.0
	env.ssao_enabled = true
	env.ssao_radius = 1.5
	env.ssao_intensity = 1.6
	env.ssr_enabled = true
	env.glow_enabled = true
	env.glow_intensity = 0.4
	env.glow_bloom = 0.05
	env.fog_enabled = true
	env.fog_light_color = Color(0.85, 0.75, 0.62)
	env.fog_density = 0.0007
	env.fog_aerial_perspective = 0.6
	env.adjustment_enabled = true
	env.adjustment_saturation = 1.08
	env.adjustment_contrast = 1.05
	we.environment = env
	add_child(we)
	sun = DirectionalLight3D.new()
	sun.rotation_degrees = Vector3(-24, -60, 0)
	sun.light_color = Color(1.0, 0.86, 0.7)
	sun.light_energy = 1.5
	sun.shadow_enabled = true
	sun.directional_shadow_max_distance = 160
	sun.directional_shadow_mode = DirectionalLight3D.SHADOW_PARALLEL_4_SPLITS
	add_child(sun)


func _pedestrians() -> void:
	var rng := RandomNumberGenerator.new()
	rng.seed = 7
	var shirts := [Color("ffffff"), Color("ff8a80"), Color("80d8ff"), Color("fff59d"), Color("b9f6ca"), Color("ff80ab"), Color("ffd180")]
	var pants := [Color("f5f5dc"), Color("1565c0"), Color("8d6e63"), Color("eeeeee"), Color("26a69a")]
	for i in 14:
		var h := Human.new()
		h.female = rng.randf() < 0.45
		h.skin_tone = Human.SKINS[rng.randi() % Human.SKINS.size()]
		h.shirt = shirts[rng.randi() % shirts.size()]
		h.pants = pants[rng.randi() % pants.size()]
		h.shorts = rng.randf() < 0.4
		h.height = rng.randf_range(1.6, 1.9) * (0.94 if h.female else 1.0)
		h.eye_color = ["brown", "hazel", "blue"][rng.randi() % 3]
		var a := rng.randf() * TAU
		var r := rng.randf_range(4.0, 22.0)
		h.position = city.spawn + Vector3(cos(a) * r, 0, sin(a) * r)
		h.rotation.y = rng.randf() * TAU
		h.speed = 1.3 if rng.randf() < 0.6 else 0.0
		h.set_meta("walker", h.speed > 0)
		add_child(h)


func _process(dt: float) -> void:
	for c in get_children():
		if c is Human and c.get_meta("walker", false):
			var h: Human = c
			h.position += -h.global_transform.basis.z * h.speed * dt


func _shots() -> void:
	var cam := Camera3D.new()
	cam.far = 3000
	add_child(cam)
	cam.make_current()
	var s := city.spawn
	var shots := [["street", s + Vector3(-14, 1.7, 6), s + Vector3(-12, 3.5, -30), 60.0],
				  ["player", s + Vector3(2.2, 1.6, 3.0), s + Vector3(0, 1.1, 0), 45.0],
				  ["aerial", s + Vector3(-120, 90, 140), s + Vector3(0, 0, -80), 55.0],
				  ["avenue", s + Vector3(0, 12, 40), s + Vector3(0, 6, -80), 60.0]]
	for k in 4:
		await get_tree().process_frame
	for sh in shots:
		cam.position = sh[1]
		cam.look_at(sh[2])
		cam.fov = sh[3]
		for k in 10:
			await get_tree().process_frame
		get_viewport().get_texture().get_image().save_png(out_dir.path_join("%s.png" % sh[0]))
		print("saved ", sh[0])
	get_tree().quit()
