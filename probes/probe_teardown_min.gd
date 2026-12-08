extends SceneTree
## The smallest possible headless probe: it touches no Farlands class, loads no
## scene and creates no node, then quits. If this crashes at teardown, the crash
## is not in the game's code -- it is in the extension's static destruction or in
## godot-cpp itself, and the world/lighting batches are innocent.
##
## Run: godot --headless --path . -s probes/probe_teardown_min.gd

func _initialize() -> void:
	print("probe: alive, quitting at once")
	quit(0)
