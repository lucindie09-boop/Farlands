extends SceneTree
## Where a body's ~55 us a frame actually goes, on a real crowd.
##
## `probes/probe_goblin_swarm.gd` says what a crowd costs and `probes/probe_crowd_draw_cost.gd`
## prices the buffer writes; what is left is `player_model._process` and its goblin half, and this
## splits THAT. Three arms on the same hundred bodies, alternated, each a real window of frames:
##
##   full        every body's own `_process` -- the clips and the head look, the world lighting,
##               the two hands' materials, the hand stand-ins and the batch feed.
##   no_clips    the same, with `skip_head_look` set: `_process` stops after the hand stand-ins,
##               so the clips and the head look are the difference. (The property is the body's
##               own and is meant to freeze a pose clone, so this is an arm the script already
##               supports rather than a hook added for the probe.)
##   no_process  `set_process(false)` on every body: the whole chain.
##
## The three numbers are what a C++ pose pass has to be compared against: `no_clips` is the glue
## it would NOT remove (lighting, hands, materials), and `full - no_clips` is the most any
## replacement of the animation can win. Frame time is this probe's own microsecond clock, and
## the crowd is settled first, because streaming is bigger than any of these arms.
##
##   probes/run_probe_shot.sh probes/probe_body_frame_cost.gd 300
##   or: "$GODOT" --path . --script res://probes/probe_body_frame_cost.gd
##
## It prints rather than asserts -- the number is the finding -- and it is windowed: the crowd is
## drawn through the batch, and a headless renderer changes what that costs.

const GOBLIN_SCRIPT := "res://scripts/goblin.gd"
const MODEL_SCRIPT := "res://scripts/goblin_model.gd"
const MODEL_PATH := "res://assets/models/Goblin.obj"
const BODY_COUNT := 100
const COLUMNS := 10
const SPACING := 0.75
const SETTLE_SECONDS := 2.5
const WINDOW_SECONDS := 3.0
const ROUNDS := 2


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


## One window of frames, timed by this probe: the mean frame in ms.
## Draw the crowd or not: the MultiMeshInstance3Ds on or off. The pass still runs either way, which
## is what makes the three arms separate the two halves.
func _show(batch: Node, on: bool) -> void:
	for child in batch.get_children():
		var drawn := child as MultiMeshInstance3D
		if drawn != null:
			drawn.visible = on


func _measure(label: String) -> float:
	var start := Time.get_ticks_usec()
	var last := start
	var frames := 0
	var total := 0.0
	while float(Time.get_ticks_usec() - start) / 1_000_000.0 < WINDOW_SECONDS:
		await process_frame
		var now := Time.get_ticks_usec()
		total += float(now - last) / 1000.0
		last = now
		frames += 1
	var mean := total / maxf(float(frames), 1.0)
	print("PROBE body %-10s frame_ms=%.3f frames=%d" % [label, mean, frames])
	return mean


func _run() -> void:
	DisplayServer.window_set_size(Vector2i(1280, 720))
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
	var models: Array[Node] = []
	for i in BODY_COUNT:
		var at := origin + Vector3(
			(float(i % COLUMNS) - float(COLUMNS - 1) * 0.5) * SPACING, 0.5,
			(float(i / COLUMNS) - float(rows - 1) * 0.5) * SPACING)
		var body := _spawn(main, at, mesh, body_script, model_script)
		var model := body.get_node_or_null("Model")
		if model != null:
			models.append(model)
	var batch := root.get_node_or_null("BodyBatch")
	if batch == null or models.size() < BODY_COUNT:
		print("PROBE FAIL: %d model(s), batch=%s" % [models.size(), str(batch != null)])
		quit(1)
		return
	# Landed, and the chunks they woke are done installing: streaming is bigger than every arm.
	await _seconds(SETTLE_SECONDS)

	# A batched body runs no `_process` at all (`_native_frame` calls `set_process(false)` at
	# install), so the crowd's cost is exactly two things: the batch's frame pass
	# (`Bodies.crowd_frame` -- pose, walk amount, clocks, cell light, neck, stand-ins, hand lights)
	# and the draw (`Bodies.draw_crowd` -- one MultiMesh buffer per part). The arms switch those off
	# one at a time, so each half pays for itself; the total is what the crowd costs a frame.
	#
	# The old arms are gone with the script they measured: `skip_head_look` and `_tree = null` are
	# read by `_process`, which no longer runs, and `set_process(false)` is what install already did
	# -- all three read as "the same frame as full", which is a lie a probe should not tell.
	var full := 0.0
	var pass_off := 0.0
	var nothing := 0.0
	var coarse := 0.0
	# The BODY's own rate is the 30 Hz one while it is being tried (`goblin_model.POSE_SECONDS`),
	# and these arms price the every-frame write it replaced: pin it here, or `full` and `coarse`
	# measure the same thing and the difference reads as zero.
	(batch.get("_pose_options") as Dictionary)["pose_seconds"] = 0.0
	for round_index in ROUNDS:
		batch.set("_frame_native", true)
		_show(batch, true)
		full += await _measure("full-%d" % round_index)
		batch.set("_frame_native", false)
		pass_off += await _measure("passoff-%d" % round_index)
		# The lever: pose the crowd at 30 Hz instead of every frame. The light, the neck and the
		# hands keep their own rates, so the difference is the PART WRITES' price and nothing else.
		batch.set("_frame_native", true)
		(batch.get("_pose_options") as Dictionary)["pose_seconds"] = 1.0 / 30.0
		coarse += await _measure("coarse-%d" % round_index)
		(batch.get("_pose_options") as Dictionary)["pose_seconds"] = 0.0
		batch.set("_frame_native", false)
		_show(batch, false)
		nothing += await _measure("nothing-%d" % round_index)
	batch.set("_frame_native", true)
	_show(batch, true)
	var full_ms := full / float(ROUNDS)
	var pass_ms := pass_off / float(ROUNDS)
	var coarse_ms := coarse / float(ROUNDS)
	var none_ms := nothing / float(ROUNDS)
	var per := float(BODY_COUNT)
	print("PROBE body: full %.3f ms, frame pass off %.3f ms, nothing drawn %.3f ms"
		% [full_ms, pass_ms, none_ms])
	print("PROBE body: the frame pass %.3f ms (%.1f us a body)"
		% [full_ms - pass_ms, (full_ms - pass_ms) * 1000.0 / per])
	print("PROBE body: the crowd's draw %.3f ms (%.1f us a body)"
		% [pass_ms - none_ms, (pass_ms - none_ms) * 1000.0 / per])
	print("PROBE body: a body's frame %.3f ms (%.1f us a body) over %d bodies"
		% [full_ms - none_ms, (full_ms - none_ms) * 1000.0 / per, BODY_COUNT])
	# Both per-body figures are against the SAME floor (`nothing`), or the coarse arm's number would
	# be the whole scene divided by a hundred and read as three times the every-frame one.
	print("PROBE body: posing at 30 Hz %.3f ms (%.1f us a body) against every frame %.3f ms (%.1f us) "
		% [coarse_ms, (coarse_ms - none_ms) * 1000.0 / per, full_ms, (full_ms - none_ms) * 1000.0 / per]
		+ "-- the part writes cost %.1f us a body" % [(coarse_ms - full_ms) * -1000.0 / per])
	quit(0)
