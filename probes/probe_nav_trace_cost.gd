extends SceneTree
## What the session's nav trace costs the FRAME.
##
## `scripts/nav_trace.gd` is installed by the FIRST goblin to wake and then lives for the rest of
## the session. Its `_process` keeps the player's step track, whose 3x3 column map is nine columns
## of fifteen cells -- 135 block reads through a Variant `call` -- and that map used to be computed
## BEFORE the cheap gates, so a game with one goblin in it paid for a player who had not moved a
## tenth of a block.
##
## The arms are the SAME recorder node with its processing toggled off and on, alternated
## A/B/A/B, and the frame clock is this probe's own (`Time.get_ticks_usec` between frames) rather
## than a smoothed engine average: freeing the node and measuring after it made world streaming the
## difference between the windows, which is bigger than the thing being measured.
##
##   probes/run_probe_shot.sh probes/probe_nav_trace_cost.gd 240
##   or: "$GODOT" --path . --script res://probes/probe_nav_trace_cost.gd
##
## It prints rather than asserts -- the number IS the finding -- and it mutes the recorder so a
## check never writes over the session's own `user://nav_trace.txt`.

const GOBLIN_SCRIPT := "res://scripts/goblin.gd"
const MODEL_SCRIPT := "res://scripts/goblin_model.gd"
const MODEL_PATH := "res://assets/models/Goblin.obj"
const NAV_TRACE := "res://scripts/nav_trace.gd"
const WINDOW_SECONDS := 3.0
const SETTLE_SECONDS := 2.0


func _initialize() -> void:
	_run()


func _seconds(seconds: float) -> void:
	var t0 := Time.get_ticks_usec()
	while float(Time.get_ticks_usec() - t0) / 1_000_000.0 < seconds:
		await process_frame


## Mean and worst frame, measured to the microsecond by this probe.
func _measure(label: String, trace: Node) -> Vector2:
	var lines_before := int((trace.get("_player_lines") as Array).size())
	var start := Time.get_ticks_usec()
	var last := start
	var frames := 0
	var total := 0.0
	var worst := 0.0
	while float(Time.get_ticks_usec() - start) / 1_000_000.0 < WINDOW_SECONDS:
		await process_frame
		var now := Time.get_ticks_usec()
		var delta_ms := float(now - last) / 1000.0
		last = now
		frames += 1
		total += delta_ms
		worst = maxf(worst, delta_ms)
	var mean := total / maxf(float(frames), 1.0)
	var lines := int((trace.get("_player_lines") as Array).size()) - lines_before
	print("PROBE trace %-6s frame_ms=%.3f worst_ms=%.2f frames=%d player_lines=%d"
		% [label, mean, worst, frames, lines])
	return Vector2(mean, worst)


func _spawn(main: Node, at: Vector3) -> Node3D:
	var mesh: Mesh = load(MODEL_PATH)
	var body := Node3D.new()
	body.name = "Goblin"
	body.set_script(load(GOBLIN_SCRIPT))
	body.add_to_group("pose_clone")
	body.add_to_group("goblin")
	body.position = at
	main.add_child(body)
	var model := Node3D.new()
	model.name = "Model"
	model.set_script(load(MODEL_SCRIPT))
	model.set("source_mesh", mesh)
	body.add_child(model)
	# The question is the recorder's own fixed cost, not a crowd's per-body work.
	body.set_physics_process(false)
	return body


func _run() -> void:
	DisplayServer.window_set_size(Vector2i(1280, 720))
	var scene: PackedScene = load("res://Main.tscn")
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
	# The recorder is muted from the start: this probe never wants the session's trace file.
	var nav: GDScript = load(NAV_TRACE)
	if nav != null:
		nav.set("muted", true)
	_spawn(main, player.global_position + Vector3(0.0, 0.0, -3.0))
	var trace: Node = null
	for i in 60:
		await process_frame
		trace = root.get_node_or_null(NodePath("NavTrace"))
		if trace != null:
			break
	print("PROBE trace node present=%s" % str(trace != null))
	if trace == null:
		print("PROBE FAIL: no NavTrace was installed by the body, nothing to measure")
		quit(1)
		return
	# Let the world finish streaming first: an install is tens of milliseconds and has nothing to
	# do with the recorder.
	await _seconds(SETTLE_SECONDS)
	# A/B/A/B on the SAME node, so neither the allocator nor the streaming can be the difference.
	var on1 := await _measure("on-1", trace)
	trace.set_process(false)
	await _seconds(0.4)
	var off1 := await _measure("off-1", trace)
	trace.set_process(true)
	await _seconds(0.4)
	var on2 := await _measure("on-2", trace)
	trace.set_process(false)
	await _seconds(0.4)
	var off2 := await _measure("off-2", trace)
	var on := (on1.x + on2.x) * 0.5
	var off := (off1.x + off2.x) * 0.5
	var cost := on - off
	print("PROBE trace cost: %.3f ms a frame (%.2f us per block read, 135 a frame)"
		% [cost, cost * 1000.0 / 135.0])
	print("PROBE trace share: %.1f%% of the frame it is in"
		% (100.0 * cost / maxf(on, 0.001)))
	quit(0)
