extends SceneTree
## What the crowd's DRAW PATH costs a frame: one call for the whole crowd, or six a body.
##
## A body used to write its own parts (`scripts/body_batch.gd`'s `write_parts`): six GDScript-to-
## native calls and the script loop around them, a hundred bodies a frame. `Bodies.draw_crowd`
## (`src/godot_bindings/bodies.cpp`) does the same work in one call -- a MultiMesh buffer is per
## PART, so the crowd is six uploads however many bodies there are.
##
## The arms are the SAME hundred bodies, the SAME slots and the SAME nodes, alternated inside ONE
## frame: no world streaming, no settle, no frame clock in the difference. Each arm is timed with
## `Time.get_ticks_usec` around REPS runs and the BEST sample is reported, because a busy machine
## only ever adds time to a run, never takes it away -- the minimum is the closest thing to the
## work itself. The whole-frame tables (`probes/probe_goblin_swarm.gd`) cannot resolve this: a
## 1 ms difference between 100 bodies sits inside that probe's +-30% run-to-run noise, which is
## why the layer that is being replaced gets measured on its own here.
##
##   probes/run_probe_shot.sh probes/probe_crowd_draw_cost.gd 240
##   or: "$GODOT" --path . --script res://probes/probe_crowd_draw_cost.gd
##
## Windowed on purpose: `Bodies.draw_crowd` learns the engine's instance float order from a
## MultiMesh buffer on its first frame, and a headless renderer keeps no such buffer -- it would
## fall back to the setters and measure the slow arm twice.

const GOBLIN_SCRIPT := "res://scripts/goblin.gd"
const MODEL_SCRIPT := "res://scripts/goblin_model.gd"
const MODEL_PATH := "res://assets/models/Goblin.obj"
const BODY_COUNT := 100
const COLUMNS := 10
const SPACING := 0.75
const SETTLE_SECONDS := 2.5
## Runs of one arm inside one frame, and how many frames are sampled. The best of each is kept.
const REPS := 8
const SAMPLES := 12


func _initialize() -> void:
	_run()


func _seconds(seconds: float) -> void:
	var t0 := Time.get_ticks_usec()
	while float(Time.get_ticks_usec() - t0) / 1_000_000.0 < seconds:
		await process_frame


## One goblin: the entity body in the two groups the crowd is found by, and the Model child the
## model script draws with. Health is pinned out of the way so nobody dies mid-measurement.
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
	if not ClassDB.class_has_method("Bodies", "draw_crowd"):
		print("PROBE FAIL: this extension has no Bodies.draw_crowd (rebuild it: scons)")
		quit(1)
		return

	var mesh: Mesh = load(MODEL_PATH)
	var body_script: Script = load(GOBLIN_SCRIPT)
	var model_script: Script = load(MODEL_SCRIPT)
	var origin := player.global_position + Vector3(0.0, 0.0, -10.0)
	var rows := ceili(float(BODY_COUNT) / float(COLUMNS))
	var bodies: Array[Node3D] = []
	for i in BODY_COUNT:
		var at := origin + Vector3(
			(float(i % COLUMNS) - float(COLUMNS - 1) * 0.5) * SPACING, 0.5,
			(float(i / COLUMNS) - float(rows - 1) * 0.5) * SPACING)
		bodies.append(_spawn(main, at, mesh, body_script, model_script))
	# Landed, and the chunks they woke are not installing: a body still falling is the world's
	# cost, not the draw path's.
	await _seconds(SETTLE_SECONDS)

	var batch := root.get_node_or_null("BodyBatch")
	if batch == null:
		print("PROBE FAIL: no BodyBatch was made by the crowd")
		quit(1)
		return
	# This probe times the writes itself: the batch's own once-a-frame draw is the other arm.
	batch.set_process(false)

	# The per-body entries exactly as a body's `_push_batch` hands them over.
	var entries := []
	for body in bodies:
		if not is_instance_valid(body):
			continue
		var model := body.get_node_or_null("Model")
		if model == null:
			continue
		var slot := int(model.get("_batch_slot"))
		if slot < 0:
			continue
		entries.append([slot, model.get("_batch_nodes"), model.get("_body_light")])
	var parts: Array = batch.get("_draw")
	var slot_nodes: Array = batch.get("_slot_nodes")
	var slot_model: Array = batch.get("_slot_model")
	print("PROBE crowd %d body(ies) in %d slot(s), %d part(s)" %
		[entries.size(), int(batch.call("used_slots")), parts.size()])
	if entries.size() < BODY_COUNT:
		print("PROBE FAIL: only %d of %d bodies are in the batch" % [entries.size(), BODY_COUNT])
		quit(1)
		return

	var best_per_body := 1e18
	var best_native := 1e18
	for sample in SAMPLES:
		var t0 := Time.get_ticks_usec()
		for rep in REPS:
			for entry in entries:
				batch.call("write_parts", entry[0], entry[1], entry[2])
		var per_body := float(Time.get_ticks_usec() - t0) / float(REPS)
		t0 = Time.get_ticks_usec()
		for rep in REPS:
			# 0: this probe poses its own nodes, so every part's transform comes from the tree.
			Bodies.draw_crowd(parts, slot_nodes, slot_model, 0)
		var native := float(Time.get_ticks_usec() - t0) / float(REPS)
		best_per_body = minf(best_per_body, per_body)
		best_native = minf(best_native, native)
		print("PROBE sample %2d  per_body=%7.1f us  native=%7.1f us"
			% [sample, per_body, native])
		await process_frame

	var saved := best_per_body - best_native
	print("PROBE draw path: per body %.1f us (%.2f us a body) against one call %.1f us (%.2f us a body)"
		% [best_per_body, best_per_body / float(entries.size()), best_native,
			best_native / float(entries.size())])
	print("PROBE draw path saves %.1f us a frame at %d bodies (%.0f%%), %.2f us a body"
		% [saved, BODY_COUNT, 100.0 * saved / maxf(best_per_body, 0.001),
			saved / float(entries.size())])
	quit(0 if best_native < best_per_body else 1)
