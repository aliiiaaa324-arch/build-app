extends Node3D
## Game entry point.

func _ready() -> void:
	get_tree().change_scene_to_file.call_deferred("res://world.tscn")
