extends SceneTree
## What one body's two hottest calls cost, in microseconds, on a real world.
##
## The number this exists for is the port's: `scripts/goblin.gd`'s `_steer` and `_advance_ticks`
## were 0.36 and 3.5 us on the same body in the same state, and the native class answers 0.11 and
## 0.9 us. The GDScript arm cannot be run any more (the script is gone), so this probe prints the
## NATIVE numbers and the header keeps the script's measured pair: a future change that makes
## either call slower has one command to prove it.
##
## What is timed is the call itself: the body stands on the ground beside the player with its idle
## clock pinned (so no stroll is rolled), no enemy, no route and no job -- the `sim` state
## `probe_goblin_swarm.gd` uses. Five rounds of 4,000 calls each, and the best round is reported,
## because the noise in this measurement is all on the slow side (a frame, a GC, another body).
##
## `_advance_ticks(1)` is the 20 Hz layer one tick at a time: the crowd push, the gaze, the enemy
## and the loot clocks. `_steer` is the physics-frame layer: the route bookkeeping and the wish.
##
##   "$GODOT" --headless --path . --script res://probes/probe_goblin_tick_cost.gd
##
## It prints rather than asserts -- the number is the finding -- and it does not edit the world.

const ROUNDS := 5
const CALLS := 4000

## The GDScript body's pair, measured the same way before the port (best of five, two runs):
## steer 0.362 / 0.358 us, advance_ticks 3.526 / 3.616 us.
const SCRIPT_STEER_US := 0.360
const SCRIPT_TICK_US := 3.571


func _initialize() -> void:
	_run()


func _run() -> void:
	var scene: PackedScene = load("res://Main.tscn")
	if scene == null:
		print("PROBE FAIL: no Main.tscn")
		quit(1)
		return
	var main := scene.instantiate()
	root.add_child(main)
	await process_frame
	var cm = main.get_node_or_null("ChunkManager")
	var player = main.get_node_or_null("Player")
	if cm == null or player == null:
		print("PROBE FAIL: Main.tscn has no Player / ChunkManager")
		quit(1)
		return
	var feet: Vector3 = player.global_position
	var body := Goblin.new()
	body.name = "Goblin"
	body.position = feet + Vector3(2.0, 0.0, 0.0)
	main.add_child(body)
	body.set_physics_process(false)
	body.set_process(false)
	body.set("_idle_ticks", 100000)
	await process_frame
	await process_frame
	var steer_best := 1e9
	var tick_best := 1e9
	for round in ROUNDS:
		var t0 := Time.get_ticks_usec()
		for i in CALLS:
			body.call("_steer")
		var steer_us := float(Time.get_ticks_usec() - t0) / float(CALLS)
		var t1 := Time.get_ticks_usec()
		for i in CALLS:
			body.call("_advance_ticks", 1)
		var tick_us := float(Time.get_ticks_usec() - t1) / float(CALLS)
		steer_best = min(steer_best, steer_us)
		tick_best = min(tick_best, tick_us)
	print("PROBE cost _steer %.3f us (script %.3f), _advance_ticks %.3f us (script %.3f)"
		% [steer_best, SCRIPT_STEER_US, tick_best, SCRIPT_TICK_US])
	quit(0)
