extends SceneTree
## The native cloud node's per-frame body: wind advance, tile snap and the
## day/night tint, measured in the same 320x180 scene and 2,000-call x 5-round
## loop used to record the script's 1.74 / 1.77 us min/median before the port.
## The node is stepped by name (`step`), because a native `_process` is not
## callable directly; the call overhead is the same Variant call the script arm
## used.
##
##   probes/probe_cloud_cost.gd

const CALLS := 2000
const ROUNDS := 5

class SunStub:
	extends Node
	var day_night_cycle_enabled := true

	func get_sun_direction() -> Vector3:
		return Vector3(0.0, 1.0, 0.0).normalized()

var _layer: Node = null

func _step(delta: float) -> void:
	_layer.call("step", delta)

func _measure(label: String) -> void:
	var samples: Array[float] = []
	for round_index in ROUNDS:
		var started := Time.get_ticks_usec()
		for i in CALLS:
			_step(1.0 / 60.0)
		samples.append(float(Time.get_ticks_usec() - started) / float(CALLS))
	samples.sort()
	print("PROBE cloud %-8s min %6.2f us, median %6.2f us over %d calls x %d rounds"
		% [label, samples[0], samples[ROUNDS / 2], CALLS, ROUNDS])

func _initialize() -> void:
	_run()

func _run() -> void:
	var viewport := SubViewport.new()
	viewport.size = Vector2i(320, 180)
	root.add_child(viewport)
	var player := Node3D.new()
	player.name = "Player"
	player.position = Vector3(123.0, 64.0, -456.0)
	viewport.add_child(player)
	var sun := SunStub.new()
	sun.name = "ChunkManager"
	viewport.add_child(sun)
	var layer: Node = ClassDB.instantiate("CloudLayer")
	viewport.add_child(layer)
	_layer = layer
	# Measure the steady state, not the frame that attaches the generated mesh.
	for i in 4000:
		await process_frame
		if (layer as MeshInstance3D).mesh != null:
			break
	_measure("process")
	print("PROBE cloud PASS")
	quit(0)
