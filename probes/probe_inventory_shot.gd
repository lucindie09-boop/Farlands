extends SceneTree
## Inventory + crafting screen, photographed for side-by-side with V1's
## `--stream --inventory --shot`.
##
##   probes/run_probe_shot.sh probes/probe_inventory_shot.gd
##
## Loads the real Main scene, lets streaming settle, opens the inventory the
## way the E key does (HUD/Inventory.toggle_inventory), then photographs the
## viewport. Written to res://.freebuff/shots/ like the other shot probes.

const SETTLE_FRAMES := 240
const OPEN_FRAMES := 40

var frames := 0
var scene: Node = null
var opened := false
var failed := false


func _initialize() -> void:
	var packed: PackedScene = load("res://Main.tscn")
	if packed == null:
		print("PROBE inv_shot FAIL: Main.tscn did not load")
		failed = true
		quit(1)
		return
	scene = packed.instantiate()
	if scene == null:
		print("PROBE inv_shot FAIL: Main.tscn did not instantiate")
		failed = true
		quit(1)
		return
	root.add_child(scene)
	print("PROBE inv_shot start settle=", SETTLE_FRAMES)


func _process(_delta: float) -> bool:
	if failed:
		return true
	frames += 1
	if frames == SETTLE_FRAMES and not opened:
		var inv: Node = scene.get_node_or_null("HUD/Inventory")
		if inv == null:
			print("PROBE inv_shot FAIL: no HUD/Inventory")
			quit(1)
			return true
		inv.call("toggle_inventory")
		opened = true
		print("PROBE inv_shot inventory toggled open")
	if frames < SETTLE_FRAMES + OPEN_FRAMES:
		return false
	var texture: ViewportTexture = root.get_texture()
	var image: Image = null if texture == null else texture.get_image()
	if image == null:
		print("PROBE inv_shot FAIL: no viewport image")
		quit(1)
		return true
	DirAccess.make_dir_recursive_absolute("res://.freebuff/shots")
	var err := image.save_png("res://.freebuff/shots/inv_godot.png")
	print("PROBE inv_shot wrote inv_godot.png (%s)" % error_string(err))
	quit(0)
	return true
