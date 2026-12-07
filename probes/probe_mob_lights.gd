extends SceneTree
## The native MobLights gather: 100 goblins, 25 offhand torches, a ten-by-ten crowd
## round the player. It checks the carrier cache across a spawn, a removal and an
## emptied set, then checks the restored set's exact nearest four and prices the
## gather and the real `_process`.
##
## On 2026-12-01, with exactly 25 carriers, the same world and the same 5-7 x 200
## calls measured the GDScript gather at **74.97-79.04 us** (its `_process` at
## **65.68-70.18 us**) and native `MobLights` at **24.49-24.84 us** (**32.00-32.55
## us**), 3.0-3.2x and 2.0-2.2x.
## An earlier 49-carrier run (the spawn's random offhand roll left in) read
## 118.30 / 97.85 us script and 39.10 / 46.41 us native, the same ratio. The
## script was deleted after these numbers; the probe keeps the native half.
## Its own post-checks reading across runs was 25.6-38.0 us gather and
## 34.0-42.1 us process: use the paired numbers above for the speedup.
##
##   "$GODOT" --headless --path . --script res://probes/probe_mob_lights.gd
##
## Writes nothing and opens no window; exits non-zero if a check fails.

const MODEL_PATH := "res://assets/models/Goblin.obj"
const N := 100
const ROUNDS := 5
const CALLS := 200

func _initialize() -> void:
	_run()

func _spawn(main: Node, at: Vector3, mesh: Mesh, with_model: bool, torch: int) -> Node3D:
	var body := Goblin.new()
	body.name = "Goblin"
	body.add_to_group("goblin")
	body.position = at
	main.add_child(body)
	# A model is optional here: the older A/B ran bodies without one to price the gather
	# alone, and `with_model` is what is left of that arm now that the body is native.
	if with_model:
		var model := GoblinModel.new()
		model.name = "Model"
		model.set("source_mesh", mesh)
		body.add_child(model)
	body.set("_max_health", 1000000.0)
	body.set("_health", 1000000.0)
	body.set_physics_process(false)
	body.set_process(false)
	body.set("offhand_item", torch if torch > 0 else 0)
	return body

func _best(obj: Object, method: String, arg: float, calls: int) -> float:
	var best := 1e12
	for round_index in ROUNDS:
		var started := Time.get_ticks_usec()
		for i in calls:
			obj.call(method, arg)
		best = minf(best, float(Time.get_ticks_usec() - started) / float(calls))
	return best

func _step(lights: Node, count: int) -> void:
	for i in count:
		lights.call("_process_lights", 0.05)

func _sum(lights: Node, label: String, expected: int, bad: int) -> int:
	var seen := int(lights.get("frustum_seen"))
	var positions: PackedVector3Array = lights.get("_last_positions")
	var ids: PackedInt32Array = lights.get("_last_ids")
	if seen != expected:
		printerr("FAIL ", label, " carriers=", seen, " expected=", expected)
		bad += 1
	if positions.size() != ids.size() or positions.size() > MobLights.MAX_ENTITY_LIGHTS:
		printerr("FAIL ", label, " positions=", positions.size(), " ids=", ids.size())
		bad += 1
	return bad


## The nearest four torch hands by camera distance, computed from the same
## bodies' own position methods. Every carrier in this scene is inside the
## camera frustum (the probe asserts 25/25), so a frustum-filtered expected
## set would be this one.
func _expected_four(main: Node, torch: int) -> Dictionary:
	var camera: Camera3D = main.get_viewport().get_camera_3d()
	var entries: Array[Dictionary] = []
	for child in main.get_children():
		if not (child is Goblin):
			continue
		for hand in [["offhand_item", "get_offhand_position"], ["main_hand_item", "get_main_hand_position"]]:
			if int(child.get(hand[0])) != torch:
				continue
			var at: Vector3 = child.call(hand[1])
			entries.append({"id": torch, "at": at, "gap": at.distance_to(camera.global_position)})
	entries.sort_custom(func(a: Dictionary, b: Dictionary) -> bool:
		return float(a["gap"]) < float(b["gap"]))
	var positions := PackedVector3Array()
	var ids := PackedInt32Array()
	for i in mini(MobLights.MAX_ENTITY_LIGHTS, entries.size()):
		positions.append(entries[i]["at"])
		ids.append(entries[i]["id"])
	return {"positions": positions, "ids": ids}

func _run() -> void:
	DisplayServer.window_set_size(Vector2i(1280, 720))
	var main := (load("res://Main.tscn") as PackedScene).instantiate()
	root.add_child(main)
	current_scene = main
	var player := main.get_node_or_null("Player") as Node3D
	if player == null:
		printerr("FAIL no player")
		quit(1)
		return
	for i in 60:
		await process_frame
	var mesh: Mesh = load(MODEL_PATH)
	var with_model := true
	var torch := int(BlockTextures.get_block_id_by_name("torch"))
	if torch <= 0:
		printerr("FAIL no torch item")
		quit(1)
		return
	var bodies: Array[Node3D] = []
	for i in N:
		var at := player.global_position + Vector3(float(i % 10) * 0.75 - 3.4, 0.5, float(i / 10) * 0.75 - 3.4)
		bodies.append(_spawn(main, at, mesh, with_model, torch if i % 4 == 0 else 0))
	for i in 120:
		await process_frame

	var lights := main.get_node_or_null("MobLights")
	if lights == null or lights.get_class() != "MobLights":
		printerr("FAIL no native MobLights")
		quit(1)
		return
	var bad := 0
	if int(lights.get("process_frames")) <= 0:
		printerr("FAIL native _process never ran before it was disabled")
		bad += 1
	lights.set_process(false)
	_step(lights, 1)
	bad = _sum(lights, "initial", 25, bad)
	if not bool(lights.get("_pushed")):
		printerr("FAIL initial set not pushed")
		bad += 1

	# A body that enters after the first rebuild and carries a torch: the
	# node_added signal has to invalidate the crowd list, not a rescan alone.
	var extra := _spawn(main, player.global_position + Vector3(6, 0.5, 0), mesh, with_model, torch)
	_step(lights, 4)
	bad = _sum(lights, "new body", 26, bad)

	# A new carrier is found by the 10 Hz rescan.
	bodies[1].set("main_hand_item", torch)
	_step(lights, 4)
	bad = _sum(lights, "late main hand", 27, bad)

	# A body removed between rescans: node_removed invalidates the list and the
	# next rebuild drops it.
	extra.queue_free()
	await process_frame
	_step(lights, 4)
	bad = _sum(lights, "removed body", 26, bad)

	# Emptying every hand pushes exactly one empty set and then stops.
	for body in bodies:
		body.set("main_hand_item", 0)
		body.set("offhand_item", 0)
	var push_before := int(lights.get("push_usec"))
	var reached_empty := false
	for i in 16:
		_step(lights, 1)
		if (lights.get("_last_positions") as PackedVector3Array).is_empty():
			reached_empty = true
			break
	if not reached_empty:
		printerr("FAIL the empty set was never pushed")
		bad += 1
	var push_after_empty := int(lights.get("push_usec"))
	if push_after_empty <= push_before:
		printerr("FAIL empty set did not push (clock ", push_before, " -> ", push_after_empty, ")")
		bad += 1
	_step(lights, 1)
	if int(lights.get("push_usec")) != push_after_empty:
		printerr("FAIL the already-empty set was pushed again")
		bad += 1
	bad = _sum(lights, "empty", 0, bad)
	if int(lights.get("frustum_pass")) != 0:
		printerr("FAIL empty set has frustum pass")
		bad += 1

	# And restoring them pushes the lights again.
	for i in bodies.size():
		if i % 4 == 0:
			bodies[i].set("offhand_item", torch)
	_step(lights, 4)
	bad = _sum(lights, "restored", 25, bad)

	# The exact nearest four, not merely four torches: every hand in this
	# fixed camera view is in frustum (25/25), so the order is distance order.
	if int(lights.get("frustum_pass")) != 25:
		printerr("FAIL restored frustum pass=", int(lights.get("frustum_pass")), " expected=25")
		bad += 1
	var expected := _expected_four(main, torch)
	var got_positions: PackedVector3Array = lights.get("_last_positions")
	var got_ids: PackedInt32Array = lights.get("_last_ids")
	var want_positions: PackedVector3Array = expected["positions"]
	var want_ids: PackedInt32Array = expected["ids"]
	if want_positions.size() != 4 or got_positions.size() != want_positions.size():
		printerr("FAIL nearest four sizes: got=", got_positions.size(), " expected=", want_positions.size())
		bad += 1
	else:
		for i in want_positions.size():
			if got_positions[i].distance_to(want_positions[i]) > 0.001 or got_ids[i] != want_ids[i]:
				printerr("FAIL nearest four at ", i, ": got ", got_positions[i], " id ", got_ids[i], " expected ", want_positions[i], " id ", want_ids[i])
				bad += 1
				break

	var gather_us := _best(lights, "_process_lights", 1.0 / 120.0, CALLS)

	lights.set_process(true)
	var usec0 := int(lights.get("process_usec"))
	var frames0 := int(lights.get("process_frames"))
	for i in 120:
		await process_frame
	var usec1 := int(lights.get("process_usec"))
	var frames1 := int(lights.get("process_frames"))
	lights.set_process(false)
	var process_us := float(usec1 - usec0) / float(maxi(1, frames1 - frames0))
	if frames1 <= frames0:
		printerr("FAIL _process did not run")
		bad += 1

	print("PROBE mob_lights N=%d carriers=%d frustum_pass=%d gather_us=%.2f process_us=%.2f checks=%s" % [
		N, int(lights.get("frustum_seen")), int(lights.get("frustum_pass")), gather_us,
		process_us, "ok" if bad == 0 else "FAILED"])
	quit(0 if bad == 0 else 1)
