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

	# The tree detached, so the clips cannot run at all while the script around them still does:
	# `_animate_body` returns on a null tree, and the head look, the lighting and the hands keep
	# going. This is the arm that says whether the 20 us is the `AnimationTree`'s own evaluation or
	# the GDScript that drives it -- the two want opposite fixes.
	var trees := []
	for model in models:
		trees.append(model.get("_tree"))

	var full := 0.0
	var no_clips := 0.0
	var tree_off := 0.0
	var no_process := 0.0
	for round_index in ROUNDS:
		for model in models:
			model.set("skip_head_look", false)
			model.set_process(true)
		full += await _measure("full-%d" % round_index)
		for model in models:
			model.set("skip_head_look", true)
		no_clips += await _measure("no_clips-%d" % round_index)
		for model in models:
			model.set("skip_head_look", false)
			model.set("_tree", null)
		tree_off += await _measure("tree_off-%d" % round_index)
		for i in models.size():
			models[i].set("_tree", trees[i])
		for model in models:
			model.set("skip_head_look", false)
			model.set_process(false)
		no_process += await _measure("no_proc-%d" % round_index)
		for model in models:
			model.set_process(true)
	var full_ms := full / float(ROUNDS)
	var clips_ms := no_clips / float(ROUNDS)
	var tree_ms := tree_off / float(ROUNDS)
	var none_ms := no_process / float(ROUNDS)
	var per := float(BODY_COUNT)
	print("PROBE body chain: full %.3f ms, no clips+head look %.3f ms, tree detached %.3f ms, "
		% [full_ms, clips_ms, tree_ms]
		+ "no body process %.3f ms" % none_ms)
	print("PROBE body chain: clips and head look %.3f ms (%.1f us a body); of that the tree's own "
		% [full_ms - clips_ms, (full_ms - clips_ms) * 1000.0 / per]
		+ "evaluation %.3f ms (%.1f us a body), the script driving it %.3f ms (%.1f us a body)"
		% [full_ms - tree_ms, (full_ms - tree_ms) * 1000.0 / per,
			tree_ms - clips_ms, (tree_ms - clips_ms) * 1000.0 / per])
	print("PROBE body chain: the rest of the body's frame %.3f ms (%.1f us a body)"
		% [clips_ms - none_ms, (clips_ms - none_ms) * 1000.0 / per])
	quit(0)
