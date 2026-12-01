extends SceneTree
## What the first-person viewmodel costs a frame, as a number.
##
## The held item, arm, swing, bob, equip and world-light push run every frame in
## first person, and this is the instrument that says so: it calls the node's own
## per-frame step in a tight loop (the script's `_process`, the native node's
## `step`, which is the same code `_process` runs) and prints the best and median
## microseconds a call. The frame on/off delta is printed beside it as the
## engine-dispatched view; it is noisier because a headless frame carries the whole
## world.
##
## Recorded in docs/gui-notes.md. Run:
##
##   probes/run_probe.sh probes/probe_viewmodel_cost.gd
##
## It writes nothing and reads no shot, so it runs headless too.

const CALLS := 2000
const ROUNDS := 5
const FRAMES := 150


func _initialize() -> void:
	_run()


func _usec(t0: int) -> float:
	return float(Time.get_ticks_usec() - t0)


func _step_call(node: Node) -> void:
	if node.has_method("step"):
		node.call("step", 1.0 / 60.0)
	else:
		node._process(1.0 / 60.0)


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

	var samples: Array[float] = []
	for r in ROUNDS:
		var t0 := Time.get_ticks_usec()
		for i in CALLS:
			_step_call(vm)
		samples.append(_usec(t0) / float(CALLS))
	samples.sort()
	print("PROBE viewmodel step: min %.1f us, median %.1f us over %d calls x %d rounds"
		% [samples[0], samples[ROUNDS / 2], CALLS, ROUNDS])

	# Engine-dispatched view: frames with the node's processing off against the same
	# frames with it on, interleaved so a drifting world cannot favour one phase.
	var off_best := 1e30
	var on_best := 1e30
	for r in 3:
		vm.set_process(false)
		var t0 := Time.get_ticks_usec()
		for i in FRAMES:
			await process_frame
		off_best = minf(off_best, _usec(t0) / float(FRAMES))
		vm.set_process(true)
		t0 = Time.get_ticks_usec()
		for i in FRAMES:
			await process_frame
		on_best = minf(on_best, _usec(t0) / float(FRAMES))
	vm.set_process(true)
	print("PROBE viewmodel frame delta: +%.1f us (off %.3f ms, on %.3f ms)"
		% [on_best - off_best, off_best / 1000.0, on_best / 1000.0])
	print("PROBE PASS")
	quit(0)
