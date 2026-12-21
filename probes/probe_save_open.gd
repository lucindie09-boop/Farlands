extends SceneTree
## Save cross-check, other direction: whatever is in user://chunks is what the game opens.
## Prints whether world.meta exists, whether it loads, and the seed it carries, so a run
## against a V1-written save (APPDATA pointed at a dir holding V1's chunks/) can be compared
## with the seed V1 wrote.
##
##   godot --path <project> --script res://probes/probe_save_open.gd

func _initialize() -> void:
	_run()

func _run() -> void:
	root.add_child((load("res://Main.tscn") as PackedScene).instantiate())
	var main: Node = root.get_child(root.get_child_count() - 1)
	current_scene = main
	var cm := main.get_node_or_null("ChunkManager")
	if cm == null:
		print("PROBE FAIL: the world has no ChunkManager")
		quit(1)
		return
	print("PROBE meta exists: %s" % str(cm.call("world_metadata_exists")))
	print("PROBE load metadata: %s" % str(cm.call("load_world_metadata")))
	print("PROBE seed: %d" % int(cm.get("seed")))
	quit(0)
