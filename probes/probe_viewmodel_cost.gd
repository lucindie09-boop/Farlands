extends SceneTree
## What the first-person viewmodel costs a frame, as a number.
##
## The held item, arm, swing, bob, equip and world-light push run every frame in
## first person, and this is the instrument that says so: it calls the node's own
## per-frame step in a tight loop -- the script's `_process`, the native node's
## `step`, which is the same code `_process` runs -- and prints the best and median
## microseconds a call over 2,000 calls x 5 rounds.
##
## Recorded in docs/gui-notes.md: 18.9 us min / 19.1 us median before the port,
## 11.0-12.2 us min across nine runs after it (the same scene and call count; the
## spread is stated in the notes rather than the best run). Run:
##
##   probes/run_probe.sh probes/probe_viewmodel_cost.gd
##
## It writes nothing and reads no shot, so it runs headless too. No frame on/off
## delta is printed: a headless frame carries the whole world, and the difference
## between two 7.8 ms frames is noise (+-46 to +-86 us read on this machine).

const CALLS := 2000
const ROUNDS := 5


func _initialize() -> void:
	_run()


func _usec(t0: int) -> float:
	return float(Time.get_ticks_usec() - t0)


func _run() -> void:
	var scene: PackedScene = load("res://Main.tscn")
	if scene == null:
		print("PROBE FAIL: no Main.tscn")
		quit(1)
		return
	var main: Node = scene.instantiate()
	root.add_child(main)
	current_scene = main
	for i in 120:
		await process_frame
	var vm: Node = main.get_node_or_null("Player/Camera3D/Viewmodel")
	if vm == null:
		print("PROBE FAIL: Main.tscn has no Player/Camera3D/Viewmodel")
		quit(1)
		return
	if not vm.visible:
		print("PROBE FAIL: the viewmodel is hidden in first person")
		quit(1)
		return

	# The step is one method either way; which one is decided once, not per call.
	var native := vm.has_method("step")
	var samples: Array[float] = []
	for r in ROUNDS:
		var t0 := Time.get_ticks_usec()
		for i in CALLS:
			if native:
				vm.step(1.0 / 60.0)
			else:
				vm._process(1.0 / 60.0)
		samples.append(_usec(t0) / float(CALLS))
	samples.sort()
	print("PROBE viewmodel step (%s): min %.1f us, median %.1f us over %d calls x %d rounds"
		% ["native" if native else "script", samples[0], samples[ROUNDS / 2], CALLS, ROUNDS])
	print("PROBE PASS")
	quit(0)
