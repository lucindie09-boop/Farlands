extends SceneTree
## The drawn cloud frame, at a fixed camera and a fixed state.
##
## Runs WINDOWED: `--headless` has the dummy renderer and no frame to read.
##
##   probes/run_probe_shot.sh probes/probe_cloud_shot.gd
##
## The cloud node is stopped after its mesh attaches and put back on the tile
## origin, so the wind offset cannot make the pixels depend on how many frames
## the attach took. Nothing else is in the scene except the sky, a Player and a
## stub ChunkManager; the shader is the game's own. The hash is the RGBA8 bytes
## of the whole 640x360 frame, recorded from the script and native (3581239315).
##
## Exits non-zero on a mismatch.

const SIZE := Vector2i(640, 360)
# Recorded from the script and the native node before the script was deleted.
const EXPECTED_HASH := 3581239315

class SunStub:
	extends Node
	var day_night_cycle_enabled := true

	func get_sun_direction() -> Vector3:
		return Vector3(0.0, 1.0, 0.0)

var failures := 0

func _check(condition: bool, message: String) -> void:
	if not condition:
		failures += 1
		push_error("PROBE cloud shot FAIL: " + message)

func _initialize() -> void:
	_run()

func _run() -> void:
	DisplayServer.window_set_size(SIZE)
	var world := Node3D.new()
	root.add_child(world)
	var player := Node3D.new()
	player.name = "Player"
	world.add_child(player)
	var sun := SunStub.new()
	sun.name = "ChunkManager"
	world.add_child(sun)

	var environment := Environment.new()
	environment.background_mode = Environment.BG_COLOR
	environment.background_color = Color(0.16, 0.34, 0.62, 1.0)
	environment.ambient_light_source = Environment.AMBIENT_SOURCE_DISABLED
	var world_environment := WorldEnvironment.new()
	world_environment.environment = environment
	world.add_child(world_environment)

	var camera := Camera3D.new()
	camera.fov = 70.0
	camera.near = 0.05
	camera.far = 1200.0
	world.add_child(camera)
	camera.look_at_from_position(Vector3(0.0, 300.0, 0.0), Vector3(0.0, 408.0, 0.0),
		Vector3(0.0, 0.0, 1.0))
	camera.make_current()

	var cloud: Node = ClassDB.instantiate("CloudLayer")
	world.add_child(cloud)
	for i in 6000:
		await process_frame
		if (cloud as MeshInstance3D).mesh != null:
			break
	_check((cloud as MeshInstance3D).mesh != null, "cloud mesh never attached")
	# Freeze the wind at the tile origin: attach took a variable number of frames.
	cloud.set_process(false)
	(cloud as MeshInstance3D).set_global_position(Vector3(0.0, 408.0, 0.0))
	for i in 3:
		await process_frame

	var image := root.get_texture().get_image()
	_check(image != null, "no frame")
	if image == null:
		quit(1)
		return
	image.convert(Image.FORMAT_RGBA8)
	var image_hash := hash(image.get_data())
	print("PROBE cloud shot size=%dx%d hash=%d" % [
		image.get_width(), image.get_height(), image_hash])
	_check(image_hash == EXPECTED_HASH,
		"frame hash %d != %d" % [image_hash, EXPECTED_HASH])
	print("PROBE cloud shot failures=%d" % failures)
	quit(0 if failures == 0 else 1)
