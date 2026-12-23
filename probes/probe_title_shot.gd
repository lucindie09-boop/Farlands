extends SceneTree
## The boot title screen -- wordmark, left rail, the three right-hand cards --
## photographed for side-by-side with V1's `--launcher` shot.
##
##   probes/run_probe_shot.sh probes/probe_title_shot.gd
##
## Boot.tscn is the run/main_scene: it shows the title, then swaps Main.tscn in
## behind it. A handful of frames catches the title before (or as) the world
## fades in -- the cards are what is being judged, and they sit over the live
## world either way, so a slightly-later frame is still the same screen.

const FRAMES := 90

var frames := 0
var failed := false


func _initialize() -> void:
	var packed: PackedScene = load("res://Boot.tscn")
	if packed == null:
		print("PROBE title_shot FAIL: Boot.tscn did not load")
		failed = true
		quit(1)
		return
	root.add_child(packed.instantiate())
	print("PROBE title_shot start frames=", FRAMES)


func _process(_delta: float) -> bool:
	if failed:
		return true
	frames += 1
	if frames < FRAMES:
		return false
	var texture: ViewportTexture = root.get_texture()
	var image: Image = null if texture == null else texture.get_image()
	if image == null:
		print("PROBE title_shot FAIL: no viewport image")
		quit(1)
		return true
	DirAccess.make_dir_recursive_absolute("res://.freebuff/shots")
	var err := image.save_png("res://.freebuff/shots/title_godot.png")
	print("PROBE title_shot wrote title_godot.png (%s)" % error_string(err))
	quit(0)
	return true
