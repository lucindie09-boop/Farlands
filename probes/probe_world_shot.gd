extends SceneTree
## The whole world's render path, as one number.
##
## Runs WINDOWED: --headless has the dummy renderer and no frame to read.
##
##   <godot> --path . --script res://probes/probe_world_shot.gd
##
## Loads the real Main scene, lets the world settle (streaming, meshing, light and
## the sky all still move for the first seconds), then hashes the viewport image.
## It exists as the before/after check for work that changes how geometry reaches
## the engine: the handle swap cannot be certified by comparing arrays, but a frame
## of the real world is the thing the player actually sees, and a hash of it moves
## if any surface, material, transform or bounds call changed behaviour.
##
## Two runs must print the same hash. If they do not, the scene is not settled and
## SETTLE_FRAMES is too low -- a moving baseline proves nothing. The camera is the
## player's own (no probe moves it), so the same save must be loaded both times.
##
## MEASURED 2026-12-07: it is NOT stable yet. Two runs at SETTLE_FRAMES=240 on the
## same save printed 203114844 and 1587358877, so this cannot be the swap's check
## as it stands. The moving parts are known and each is one switch: the cloud layer
## drifts and its layers are time-based, the sky and the day/night tint follow the
## clock, the water animator and the wind shader are continuous, and mob spawns
## differ per run. Pinning those (or hashing a static region of the terrain with
## them hidden) is the step before this probe is worth a baseline. It is committed
## in this state deliberately: the measurement is the finding.

const SETTLE_FRAMES := 240

var frames := 0
var scene: Node = null
var failed := false


func _initialize() -> void:
	var packed: PackedScene = load("res://Main.tscn")
	if packed == null:
		print("PROBE world_shot FAIL: Main.tscn did not load")
		failed = true
		quit(1)
		return
	scene = packed.instantiate()
	if scene == null:
		print("PROBE world_shot FAIL: Main.tscn did not instantiate")
		failed = true
		quit(1)
		return
	root.add_child(scene)
	print("PROBE world_shot start settle=", SETTLE_FRAMES)


func _process(_delta: float) -> bool:
	if failed:
		return true
	frames += 1
	if frames < SETTLE_FRAMES:
		return false
	if frames > SETTLE_FRAMES:
		return true  # already reported: hold the frame until quit lands
	var texture: ViewportTexture = root.get_texture()
	var image: Image = null if texture == null else texture.get_image()
	if image == null:
		print("PROBE world_shot FAIL: no viewport image")
		quit(1)
		return true
	var data: PackedByteArray = image.get_data()
	print("PROBE world_shot hash=%d bytes=%d size=%s" % [hash(data), data.size(), image.get_size()])
	quit(0)
	return true
