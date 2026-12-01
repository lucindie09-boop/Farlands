extends SceneTree
## What `AnimationTree` actually DOES with this body's three clips, as numbers.
##
## Stage 3 replaces the per-body tree with a native evaluation of the same pose, and the one thing
## that cannot be guessed is the arithmetic: `rest` and `run` are blended at the walk amount, and
## `idle` is ADDED over the result (`AnimationNodeAdd2`). For a quaternion, "added" could be a
## multiplication by the idle's absolute rotation, a multiplication by its delta from the rest
## pose, or a component sum; each reads as a plausible small hang, and only one of them is what the
## game has been drawing.
##
## The tree is left to play (no seeking: a tree seek is its own rabbit hole) with the blend at 0, so
## its output IS rest+idle at whatever the idle's clock has reached. The idle clip is then sampled
## across its whole cycle and each candidate rule is compared against that output, part by part,
## taking the best-matching time. A rule that cannot get near it is not the rule.
##
##   probes/run_probe_shot.sh probes/probe_pose_semantics.gd 120
##
## Prints on stderr as well as stdout, so a hang still shows how far it got. What it settled is
## recorded in `docs/mob-plan.md` item 7.

## A batched goblin deliberately drops its tree and clip player after the native pose
## pass installs, so the batch's no-frame control arm is used here: it keeps the
## ordinary rig and tree while leaving the native pose implementation untouched.
const MODEL_SCRIPT := "res://scripts/goblin_model.gd"
const MODEL_PATH := "res://assets/models/Goblin.obj"
const BLEND := "parameters/blend/blend_amount"
const ADD := "parameters/add/add_amount"
const PARTS := ["leg", "leg2", "torso", "arm", "arm2"]
const SAMPLES := 96


func _initialize() -> void:
	_run()


func _step(label: String) -> void:
	printerr("POSE-STEP ", label)


func _seconds(seconds: float) -> void:
	var t0 := Time.get_ticks_usec()
	while float(Time.get_ticks_usec() - t0) / 1_000_000.0 < seconds:
		await process_frame


func _rotation_track(clip: Animation, part: String) -> int:
	if clip == null:
		return -1
	for i in clip.get_track_count():
		if clip.track_get_type(i) != Animation.TYPE_ROTATION_3D:
			continue
		if String(clip.track_get_path(i)).get_file() == part:
			return i
	return -1


func _angle(a: Quaternion, b: Quaternion) -> float:
	var dot := absf(clampf(a.dot(b), -1.0, 1.0))
	return 2.0 * acos(dot)


func _run() -> void:
	OS.set_environment("FARLANDS_BATCH_FRAME", "0")
	_step("boot")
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
	while waited < 1200:
		await process_frame
		waited += 1
		if waited > 60 and player.is_on_floor():
			break
	_step("spawning")
	var body := Goblin.new()
	body.name = "Goblin"
	body.add_to_group("pose_clone")
	body.add_to_group("goblin")
	body.position = player.global_position + Vector3(0.0, 0.0, -3.0)
	main.add_child(body)
	var model := PlayerModel.new()
	model.name = "Model"
	model.set_script(load(MODEL_SCRIPT))
	model.set("source_mesh", load(MODEL_PATH) as Mesh)
	body.add_child(model)
	body.set("_max_health", 1000000.0)
	body.set("_health", 1000000.0)
	await _seconds(1.5)
	var tree := model.get("_tree") as AnimationTree
	var clip_player := model.get("_clip_player") as AnimationPlayer
	if tree == null or clip_player == null:
		print("PROBE FAIL: the body has no tree/clip player")
		quit(1)
		return
	var library := clip_player.get_animation_library("")
	var idle := library.get_animation("idle")
	var run := library.get_animation("run")
	var rest_q: Dictionary = model.get("_clip_rest")
	# The body's own `_process` off: the tree keeps stepping and nothing else writes the parts.
	model.set_process(false)
	_step("watching the idle over its whole cycle")
	tree.set(ADD, 1.0)
	tree.set(BLEND, 0.0)
	for i in 3:
		await process_frame
	# The idle's effect is small and periodic, so the moment that decides the rule is the one
	# where it is FURTHEST from the rest pose: there the candidate rules disagree most.
	var worst_total := -1.0
	var blended := {}
	var failures := 0
	for sample in 28:
		var candidate := {}
		var total := 0.0
		for part in PARTS:
			var node := model.find_child(part, true, false) as Node3D
			if node == null:
				continue
			candidate[part] = node.quaternion
			total += _angle(node.quaternion, rest_q.get(part, Quaternion.IDENTITY))
		if total > worst_total:
			worst_total = total
			blended = candidate
		await _seconds(0.15)
	print("PROBE pose clips: idle=%.4f s run=%.4f s; tree blend=%.1f add=%.1f"
		% [idle.length, run.length, float(tree.get(BLEND)), float(tree.get(ADD))])
	print("PROBE pose: sampled the idle over %.1f s, the deciding frame is %.2f deg off rest"
		% [idle.length, rad_to_deg(worst_total)])
	if worst_total < deg_to_rad(0.5):
		printerr("PROBE FAIL: the idle never moved the sampled parts")
		failures += 1

	# Candidate rules, each a function of the idle clip's own value at one time.
	var rules := {
		"rest * idle (absolute multiply)": func(r: Quaternion, i: Quaternion) -> Quaternion:
			return r * i,
		"rest * (idle * rest^-1) (delta multiply)": func(r: Quaternion, i: Quaternion) -> Quaternion:
			return r * (i * r.inverse()),
		"(idle * rest^-1) * rest (left delta)": func(r: Quaternion, i: Quaternion) -> Quaternion:
			return (i * r.inverse()) * r,
	}
	var winning_total := 1e9
	var winning_rule := ""
	for rule_name in rules:
		var rule: Callable = rules[rule_name]
		# ONE clip time has to explain every part at once: the idle's clock is shared, so a rule
		# that only fits part by part at five different instants is not the rule the tree uses.
		var best_total := 1e9
		var best_at := 0.0
		for s in SAMPLES:
			var at := idle.length * float(s) / float(SAMPLES)
			var total := 0.0
			for part in PARTS:
				var track := _rotation_track(idle, part)
				if track < 0 or not blended.has(part):
					continue
				var rest: Quaternion = rest_q.get(part, Quaternion.IDENTITY)
				var candidate: Quaternion = rule.call(rest, idle.rotation_track_interpolate(track, at))
				total += _angle(candidate.normalized(), (blended[part] as Quaternion).normalized())
			if total < best_total:
				best_total = total
				best_at = at
		print("PROBE rule %-42s total %.3f deg at t=%.2f s" % [rule_name, rad_to_deg(best_total), best_at])
		if best_total < winning_total:
			winning_total = best_total
			winning_rule = rule_name
	# And the idle's own keys, to say whether a clip value is a delta or an absolute pose.
	for part in PARTS:
		var track := _rotation_track(idle, part)
		if track < 0:
			continue
		print("PROBE idle key %-6s t=0 %s  t=1.0 %s  rest %s"
			% [part, str(idle.rotation_track_interpolate(track, 0.0)),
				str(idle.rotation_track_interpolate(track, 1.0)), str(rest_q.get(part))])
	# The tree's output has to be explained by at least one of the candidate readings of
	# `AnimationNodeAdd2`; this is the assertion behind the note in `docs/mob-plan.md`.
	print("PROBE pose: best rule '%s' fits at %.3f deg" % [winning_rule, rad_to_deg(winning_total)])
	if winning_total > deg_to_rad(0.05):
		printerr("PROBE FAIL: no candidate rule explains the tree's output")
		failures += 1
	print("PROBE pose semantics: %d failure(s)" % failures)
	quit(1 if failures > 0 else 0)
