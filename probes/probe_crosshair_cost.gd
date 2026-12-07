extends SceneTree
## What the crosshair costs per frame now that it is native.
##
## Only per-node timings resolve this: whole-frame A/B noise in this project is
## around ±100 us, an order of magnitude more than the number being measured. The
## comparison is the GDScript original, timed the same way when it was still the
## node: min 2.98 us, median 3.16 us per frame (scripts/crosshair.gd's `_process`,
## which synced a material and hashed twenty-one terms every frame).
##
## Three paths are timed, because they are different work: a still reticle (the
## material sync plus the hash, the common case), the same with the contrast
## material off (the sync exits early), and a reticle changing every frame (the hash
## moves, so a redraw is queued).
##
##   probes/run_probe_shot.sh probes/probe_crosshair_cost.gd

const CALLS := 3000
const BATCH := 100
const SCRIPT_MIN := 2.98
const SCRIPT_MEDIAN := 3.16

var ok := true


func _fail(msg: String) -> void:
	ok = false
	print("PROBE FAIL: " + msg)


func _initialize() -> void:
	_run()


func _measure(node: Node, label: String, changing: bool) -> float:
	var per: Array[float] = []
	var rounds := CALLS / BATCH
	var flip := false
	for r in rounds:
		var start := Time.get_ticks_usec()
		for i in BATCH:
			if changing:
				flip = not flip
				node.set("cross_opacity", 0.5 if flip else 1.0)
			node.call("step", 0.016)
		per.append(float(Time.get_ticks_usec() - start) / float(BATCH))
	per.sort()
	var low: float = per[0]
	var median: float = per[per.size() / 2]
	print("PROBE crosshair cost %-24s min=%5.2f median=%5.2f us/frame over %d calls" %
		[label, low, median, rounds * BATCH])
	return median


func _run() -> void:
	var native: Node = ClassDB.instantiate("Crosshair")
	if native == null:
		_fail("Crosshair is not registered")
		quit(1)
		return
	root.add_child(native)
	await process_frame
	# The probe drives the frame body itself, so the engine's own call cannot mix in.
	native.set_process(false)

	var steady := _measure(native, "still, contrast on", false)
	native.set("cross_contrast", false)
	var plain := _measure(native, "still, contrast off", false)
	native.set("cross_contrast", true)
	var changing := _measure(native, "a change every frame", true)

	if steady <= 0.0 or plain <= 0.0 or changing <= 0.0:
		_fail("a measured path cost nothing, so nothing was timed")
	if steady > SCRIPT_MEDIAN * 2.0:
		_fail("still reticle costs %.2f us against the script's %.2f us" % [steady, SCRIPT_MEDIAN])
	print("PROBE crosshair cost result=%s script=%.2f/%.2f us native=%.2f/%.2f us" %
		["ok" if ok else "FAIL", SCRIPT_MIN, SCRIPT_MEDIAN, steady, plain])
	quit(0 if ok else 1)
