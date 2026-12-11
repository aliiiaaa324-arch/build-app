class_name Player
extends CharacterBody3D
## Third-person on-foot controller: left half of the screen is a virtual joystick, right half drags the camera.

const WALK := 1.6
const RUN := 6.2
const GRAVITY := 22.0

var human: Human
var cam_yaw := 0.0
var cam_pitch := -0.22
var cam: Camera3D
var _stick_id := -1
var _stick_origin := Vector2.ZERO
var _stick := Vector2.ZERO
var _look_id := -1
var _run := false


func _ready() -> void:
	var shape := CollisionShape3D.new()
	var cap := CapsuleShape3D.new()
	cap.radius = 0.32
	cap.height = 1.8
	shape.shape = cap
	shape.position = Vector3(0, 0.9, 0)
	add_child(shape)
	human = Human.new()
	human.hero = true
	human.shirt = Color("2b2b2b")
	human.pants = Color("37474f")
	add_child(human)
	cam = Camera3D.new()
	cam.fov = 62
	cam.far = 2500
	add_child(cam)
	cam.top_level = true


func _unhandled_input(e: InputEvent) -> void:
	var half := get_viewport().get_visible_rect().size.x * 0.5
	if e is InputEventScreenTouch:
		if e.pressed:
			if e.position.x < half and _stick_id < 0:
				_stick_id = e.index
				_stick_origin = e.position
				_stick = Vector2.ZERO
			elif _look_id < 0:
				_look_id = e.index
		else:
			if e.index == _stick_id:
				_stick_id = -1
				_stick = Vector2.ZERO
			elif e.index == _look_id:
				_look_id = -1
	elif e is InputEventScreenDrag:
		if e.index == _stick_id:
			_stick = ((e.position - _stick_origin) / 90.0).limit_length(1.0)
		elif e.index == _look_id:
			cam_yaw -= e.relative.x * 0.006
			cam_pitch = clampf(cam_pitch - e.relative.y * 0.004, -1.1, 0.5)
	elif e is InputEventMouseMotion and Input.is_mouse_button_pressed(MOUSE_BUTTON_RIGHT):
		cam_yaw -= e.relative.x * 0.006
		cam_pitch = clampf(cam_pitch - e.relative.y * 0.004, -1.1, 0.5)


func _physics_process(dt: float) -> void:
	var input := _stick
	var k := Vector2(float(Input.is_key_pressed(KEY_D)) - float(Input.is_key_pressed(KEY_A)),
			float(Input.is_key_pressed(KEY_S)) - float(Input.is_key_pressed(KEY_W)))
	if k.length() > 0:
		input = k.normalized()
	_run = input.length() > 0.85 or Input.is_key_pressed(KEY_SHIFT)
	var fwd := Vector3(sin(cam_yaw), 0, cos(cam_yaw)) * -1.0
	var right := Vector3(cos(cam_yaw), 0, -sin(cam_yaw))
	var dir := (right * input.x - fwd * input.y)
	var target := dir.normalized() * (RUN if _run else WALK) * minf(1.0, input.length() * 1.4) if dir.length() > 0.05 else Vector3.ZERO
	var hv := Vector3(velocity.x, 0, velocity.z)
	hv = hv.lerp(target, 1.0 - exp(-8.0 * dt))
	velocity.x = hv.x
	velocity.z = hv.z
	velocity.y = 0.0 if is_on_floor() else velocity.y - GRAVITY * dt
	move_and_slide()
	if hv.length() > 0.3:
		var want := atan2(-hv.x, -hv.z)
		human.rotation.y = lerp_angle(human.rotation.y, want, 1.0 - exp(-10.0 * dt))
	human.speed = hv.length()
	_update_camera(dt)


func _update_camera(dt: float) -> void:
	var head := global_position + Vector3(0, 1.55, 0)
	var back := Vector3(sin(cam_yaw) * cos(cam_pitch), -sin(cam_pitch), cos(cam_yaw) * cos(cam_pitch))
	var dist := 3.6
	var want := head + back * dist + Vector3(0, 0.2, 0)
	# keep the camera out of walls
	var space := get_world_3d().direct_space_state
	var q := PhysicsRayQueryParameters3D.create(head, want)
	q.exclude = [get_rid()]
	var hit := space.intersect_ray(q)
	if hit:
		want = head + (hit["position"] - head) * 0.9
	cam.global_position = cam.global_position.lerp(want, 1.0 - exp(-12.0 * dt)) if cam.global_position.length() > 0 else want
	cam.look_at(head + Vector3(0, 0.05, 0))
