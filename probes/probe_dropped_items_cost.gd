extends SceneTree
## What the dropped-item node costs a frame, in the real Main scene, with a pile of
## piles on the ground.
##
## The node is native now (src/godot_bindings/dropped_items*.cpp). It used to be
## scripts/dropped_items.gd, whose `_process` measured 362-422 us a frame for 39-41
## piles (~10 us a pile) on this same scene, headless; the native node measured
## 122-141 us on the same load (~3 us a pile, 2.6-3.5x less). The number is the
## finding, so this prints rather than asserts, and it is the arm that has to be
## re-run after a change to the solve, the merge or the draw.
##
## The walk is the same both ways: load Main.tscn, let the player land, put N piles
## down, then time frames with the node's own processing switched off and on, twice,
## and report the difference (which is the node's cost, not the scene's).
##
##   probes/run_probe.sh probes/probe_dropped_items_cost.gd

const PILES := 200
const WINDOW_SECONDS := 2.0
const ROUNDS := 2


func _initialize() -> void:
	_run()


func _window(dropped: Node, on: bool) -> float:
	dropped.set_process(on)
	var start := Time.get_ticks_usec()
	var last := start
	var total := 0.0
	var frames := 0
	while float(Time.get_ticks_usec() - start) / 1_000_000.0 < WINDOW_SECONDS:
		await process_frame
		var now := Time.get_ticks_usec()
		total += float(now - last) / 1000.0
		last = now
		frames += 1
	dropped.set_process(true)
	return total / maxf(float(frames), 1.0)


func _run() -> void:
	var scene: PackedScene = load("res://Main.tscn")
	if scene == null:
		print("PROBE FAIL: no Main.tscn")
		quit(1)
		return
	var main: Node = scene.instantiate()
	root.add_child(main)
	current_scene = main
	var player := main.get_node_or_null("Player") as Node3D
	var dropped := main.get_node_or_null("DroppedItems")
	if player == null or dropped == null:
		print("PROBE FAIL: Main.tscn has no Player or DroppedItems")
		quit(1)
		return
	for i in 180:
		await process_frame

	var base := player.global_position + Vector3(0.0, 0.6, 0.0)
	var side := ceili(sqrt(float(PILES)))
	for i in PILES:
		var at := base + Vector3(
			(float(i % side) - float(side) * 0.5) * 0.7, 2.0,
			(float(i / side) - float(side) * 0.5) * 0.7)
		dropped.call("spawn_at", 1, 1, at, 0.0)
	for i in 90:
		await process_frame
	var piles: Array = dropped.call("get_items")
	print("PROBE piles %d piles after merge" % piles.size())

	var on_ms := 0.0
	var off_ms := 0.0
	for round_index in ROUNDS:
		on_ms += await _window(dropped, true)
		off_ms += await _window(dropped, false)
	on_ms /= float(ROUNDS)
	off_ms /= float(ROUNDS)
	print("PROBE dropped items %d piles: %.1f us a frame (on %.3f ms, off %.3f ms)"
		% [piles.size(), (on_ms - off_ms) * 1000.0, on_ms, off_ms])
	quit(0)
