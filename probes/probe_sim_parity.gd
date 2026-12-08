extends SceneTree
## The extension's leg of the headless parity check.
##
## Runs `ChunkManager.sim_parity(ticks)` — which is the same function
## `bin/parity_sim` runs — and prints its `[parity]` lines. Save this output and
## diff it against the binary's:
##
##   godot --headless --path . --script res://probes/probe_sim_parity.gd > ext.txt
##   bin/parity_sim | grep '^\[parity\]' > head.txt
##   py -3 tools/check_parity.py --headless head.txt --extension ext.txt
##
## The node is instantiated WITHOUT being added to the scene tree and without
## stepping a frame: the run builds its own scratch world, so this probe cannot
## disturb the game's world, its locks or its queues. That is the point — what is
## compared is the simulation, not the streaming around it.

const TICKS := 100

var ok := true


func _fail(message: String) -> void:
	print("PROBE FAIL: " + message)
	ok = false


func _init() -> void:
	if not ClassDB.class_exists("ChunkManager"):
		_fail("ChunkManager is not registered; the extension did not load")
		quit(1)
		return
	if not ClassDB.class_has_method("ChunkManager", "sim_parity"):
		_fail("ChunkManager has no sim_parity method")
		quit(1)
		return

	var manager: Object = ClassDB.instantiate("ChunkManager")
	if manager == null:
		_fail("ChunkManager could not be instantiated")
		quit(1)
		return

	var text: String = manager.call("sim_parity", TICKS)
	manager.free()

	var lines := text.split("\n", false)
	var samples := 0
	for line in lines:
		print(line)
		if line.begins_with("[parity] tick="):
			samples += 1

	# The shape of the run, checked here so a truncated or empty report fails in
	# the probe rather than as an unexplained diff later.
	if lines.size() < 2:
		_fail("the report has %d line(s); expected a sample and a final line" % lines.size())
	if samples < 1:
		_fail("the report holds no sample lines")
	if not lines[lines.size() - 1].begins_with("[parity] final "):
		_fail("the last line is not the final one: " + lines[lines.size() - 1])

	print("PROBE OK: %d sample line(s), %d tick(s)" % [samples, TICKS])
	quit(0 if ok else 1)
