extends SceneTree
## First-person frame with the viewmodel arm, saved as a PNG for side-by-side
## comparison with V1's `--stream --player --shot`.
##
##   probes/run_probe_shot.sh probes/probe_viewmodel_shot.gd
##
## Loads the real Main scene, lets streaming settle, then photographs the
## viewport. Written to res://.freebuff/shots/ like the other shot probes.

const SETTLE_FRAMES := 300

var frames := 0
var scene: Node = null
var failed := false


func _initialize() -> void:
	var packed: PackedScene = load("res://Main.tscn")
	if packed == null:
		print("PROBE vm_shot FAIL: Main.tscn did not load")
		failed = true
		quit(1)
		return
	scene = packed.instantiate()
	if scene == null:
		print("PROBE vm_shot FAIL: Main.tscn did not instantiate")
		failed = true
		quit(1)
		return
	root.add_child(scene)
	print("PROBE vm_shot start settle=", SETTLE_FRAMES)


func _process(_delta: float) -> bool:
	if failed:
		return true
	frames += 1
	if frames < SETTLE_FRAMES:
		return false
	if frames > SETTLE_FRAMES:
		return true
	var texture: ViewportTexture = root.get_texture()
	var image: Image = null if texture == null else texture.get_image()
	if image == null:
		print("PROBE vm_shot FAIL: no viewport image")
		quit(1)
		return true
	DirAccess.make_dir_recursive_absolute("res://.freebuff/shots")
	var err := image.save_png("res://.freebuff/shots/vm_godot.png")
	print("PROBE vm_shot wrote vm_godot.png (%s)" % error_string(err))
	quit(0)
	return true
