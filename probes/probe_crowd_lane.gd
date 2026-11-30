extends SceneTree
## Whether the crowd's heavy pass actually runs on its lane (`body_seconds`).
##
## `crowd_frame` returns the number of bodies that ran the heavy pass this call, and that number is
## the instrument: with `body_seconds` at 1/30 a hundred bodies at 500 fps should run about six of
## them a frame, and with it at 0 all hundred. The microseconds around the same call are the other
## half -- a lane that runs 6 of 100 but still costs what 100 did is not saving anything, because
## the visit (a cast, an id compare and the owed-time add) is per SLOT either way.
##
## The arms are the SAME hundred bodies, the SAME slots and the SAME batch, alternated frame by
## frame inside one settled world: no streaming, no spawn, no frame clock in the difference. The
## order swaps each round because run-to-run drift on this machine is larger than the effect.
##
##   "$GODOT" --headless --script res://probes/probe_crowd_lane.gd
##   "$GODOT" --headless --script res://probes/probe_crowd_lane.gd -- --frame-ms=1.923
##
## An interval shorter than the frame this probe actually achieves is due on every call, so the
## lane has nothing to skip and the arm prices only itself: `--frame-ms` hands the calls the delta a
## game frame would have (`--frame-ms=1.923` is 520 fps), which is how a 150 Hz interval is priced.
##
## Headless is enough: nothing here touches a MultiMesh buffer.

const GOBLIN_SCRIPT := "res://scripts/goblin.gd"
const MODEL_SCRIPT := "res://scripts/goblin_model.gd"
const MODEL_PATH := "res://assets/models/Goblin.obj"
const BODY_COUNT := 100
const COLUMNS := 10
const SPACING := 0.75
const SETTLE_SECONDS := 2.5
## Frames an arm is measured for, and how many times the two arms swap.
const WINDOW_FRAMES := 24
const ROUNDS := 3
## The lane's interval: the same `POSE_SECONDS` the model hands over by default.
const BODY_SECONDS := 1.0 / 30.0


func _initialize() -> void:
	_run()


func _seconds(seconds: float) -> void:
	var t0 := Time.get_ticks_usec()
	while float(Time.get_ticks_usec() - t0) / 1_000_000.0 < seconds:
		await process_frame


func _spawn(main: Node, at: Vector3, mesh: Mesh, body_script: Script,
		model_script: Script) -> Node3D:
	var body := Node3D.new()
	body.name = "Goblin"
	body.set_script(body_script)
	body.add_to_group("pose_clone")
	body.add_to_group("goblin")
	body.position = at
	main.add_child(body)
	var model := Node3D.new()
	model.name = "Model"
	model.set_script(model_script)
	model.set("source_mesh", mesh)
	body.add_child(model)
	body.set("_max_health", 1000000.0)
	body.set("_health", 1000000.0)
	return body


func _median(values: Array[float]) -> float:
	var sorted := values.duplicate()
	sorted.sort()
	if sorted.is_empty():
		return 0.0
	return sorted[sorted.size() / 2]


func _run() -> void:
	var scene: PackedScene = load("res://Main.tscn")
	if scene == null:
		print("PROBE FAIL: Main.tscn missing")
		quit(1)
		return
	var main: Node = scene.instantiate()
	root.add_child(main)
	current_scene = main
	var player := main.get_node_or_null("Player") as Node3D
	if player == null:
		print("PROBE FAIL: Main.tscn has no Player")
		quit(1)
		return
	if not ClassDB.class_has_method("Bodies", "crowd_frame"):
		print("PROBE FAIL: this extension has no Bodies.crowd_frame (rebuild it: scons)")
		quit(1)
		return
	var waited := 0
	while waited < 4000:
		await process_frame
		waited += 1
		if waited > 60 and player.is_on_floor():
			break

	var mesh: Mesh = load(MODEL_PATH)
	var body_script: Script = load(GOBLIN_SCRIPT)
	var model_script: Script = load(MODEL_SCRIPT)
	var origin := player.global_position + Vector3(0.0, 0.0, -10.0)
	var rows := ceili(float(BODY_COUNT) / float(COLUMNS))
	for i in BODY_COUNT:
		var at := origin + Vector3(
			(float(i % COLUMNS) - float(COLUMNS - 1) * 0.5) * SPACING, 0.5,
			(float(i / COLUMNS) - float(rows - 1) * 0.5) * SPACING)
		_spawn(main, at, mesh, body_script, model_script)
	await _seconds(SETTLE_SECONDS)

	var batch := root.get_node_or_null("BodyBatch")
	if batch == null:
		print("PROBE FAIL: no BodyBatch was made by the crowd")
		quit(1)
		return
	# The probe owns the calls from here: the batch's own `_process` would be a second caller.
	batch.set_process(false)
	var slots := int(batch.call("used_slots"))
	if slots < BODY_COUNT:
		print("PROBE FAIL: only %d of %d bodies are in the batch" % [slots, BODY_COUNT])
		quit(1)
		return

	var rig: String = batch.get("_pose_rig")
	var chunk_manager: Node = batch.get("_chunks")
	var base: Dictionary = batch.get("_pose_options")
	base.erase("delta")
	# The lane arm is whatever the build ships, so the probe prices the real default rather than a
	# number it carries itself.
	var shipped := float(base.get("body_seconds", BODY_SECONDS))
	var off_arm: Dictionary = base.duplicate()
	off_arm["body_seconds"] = 0.0
	var lane_arm: Dictionary = base.duplicate()
	lane_arm["body_seconds"] = shipped
	print("PROBE crowd %d slot(s), rig '%s', options carry body_seconds: %s" %
		[slots, rig, base.has("body_seconds")])
	print("PROBE shipped body_seconds = %.5f: one pass every %.1f frames at 520 fps (%.0f%% of frames)" %
		[shipped, maxf(shipped * 520.0, 1.0),
			100.0 * minf(1.0, 1.0 / maxf(shipped * 520.0, 0.001))])

	var delta_override := 0.0
	for arg in OS.get_cmdline_user_args():
		if arg.begins_with("--frame-ms="):
			delta_override = maxf(float(arg.split("=")[1]) / 1000.0, 0.0)
	if delta_override > 0.0:
		print("PROBE frame delta pinned to %.4f ms" % (delta_override * 1000.0))
	var cost := {false: [] as Array[float], true: [] as Array[float]}
	var ran := {false: 0, true: 0}
	var frame_us := 0.0
	var frame_calls := 0
	var last_frame := Time.get_ticks_usec()
	for round in ROUNDS:
		var lane_first := round % 2 == 1
		for lane in [lane_first, not lane_first]:
			var arm: Dictionary = lane_arm if lane else off_arm
			var frames := 0
			var usize := 0
			while frames < WINDOW_FRAMES:
				await process_frame
				var now := Time.get_ticks_usec()
				var frame_delta := delta_override if delta_override > 0.0 \
					else clampf(float(now - last_frame) / 1_000_000.0, 1.0 / 1000.0, 0.25)
				last_frame = now
				arm["delta"] = frame_delta
				frame_us += frame_delta * 1_000_000.0
				frame_calls += 1
				var t0 := Time.get_ticks_usec()
				var posed := Bodies.crowd_frame(rig, batch.get("_slot_nodes"),
					batch.get("_slot_model"), batch.get("_slot_owner"),
					batch.get("_slot_hands"), chunk_manager, arm, batch.get_instance_id())
				var us := Time.get_ticks_usec() - t0
				if posed < 0:
					print("PROBE FAIL: crowd_frame returned %d (rig tables missing?)" % posed)
					quit(1)
					return
				cost[lane].append(float(us))
				ran[lane] += posed
				usize += us
				frames += 1
			print("PROBE round %d %-4s  mean %6.1f us  median %6.1f us  wrote %5d parts  (%.1f a frame)" %
				[round, "lane" if lane else "off", float(usize) / float(frames),
					_median(cost[lane].slice(cost[lane].size() - WINDOW_FRAMES)),
					ran[lane], float(ran[lane]) / float(WINDOW_FRAMES)])

	var off_mean := 0.0
	var lane_mean := 0.0
	for v in cost[false]:
		off_mean += v
	for v in cost[true]:
		lane_mean += v
	off_mean /= float(cost[false].size())
	lane_mean /= float(cost[true].size())
	print("PROBE lane: %.1f us a call against %.1f every-frame (%.0f%% less), part writes per call %.1f against %.1f" %
		[lane_mean, off_mean, 100.0 * (off_mean - lane_mean) / maxf(off_mean, 0.001),
			float(ran[true]) / float(cost[true].size()), float(ran[false]) / float(cost[false].size())])
	# Judged on the COST, not on `posed`: that counts limb writes, and `pose_seconds` caps those
	# independently of `body_seconds`, so the two arms write the same number of parts while only one
	# of them runs the bodies' property reads, light and neck.
	var mean_frame_ms := frame_us / maxf(float(frame_calls), 1.0) / 1000.0
	print("PROBE every-frame %.1f us, lane %.1f us (%.0f%% of the cost), this run's frame %.2f ms" %
		[off_mean, lane_mean, 100.0 * lane_mean / maxf(off_mean, 0.001), mean_frame_ms])
	if shipped * 1000.0 < mean_frame_ms:
		# An interval shorter than a frame is due on every frame by construction: nothing to skip,
		# and this run's frame rate is what decides it, not the code.
		print("PROBE the lane cannot engage here: its %.2f ms interval is under this run's %.2f ms frame" %
			[shipped * 1000.0, mean_frame_ms])
		quit(0)
	var lane_ok := lane_mean < 0.75 * off_mean
	print("PROBE %s" % ("the lane engages" if lane_ok else "THE LANE IS NOT ENGAGING"))
	quit(0 if lane_ok else 1)
