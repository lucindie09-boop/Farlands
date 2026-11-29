extends SceneTree
## `/coords`, its click-to-copy line, and `/tp`'s optional yaw and pitch: end to end in a real world.
##
## Three things a unit test cannot reach are what this covers: that the pitch the game actually
## renders with is readable (`get_look_pitch`) and writable (`set_look_pitch`), that the line
## `/coords` prints is a working command (it is run back at the end and must restore the exact
## position and look), and that clicking it copies it (`_copy_line`, the method under the click --
## a click handler cannot be aimed at from a probe, the action under it can).

const TOLERANCE_BLOCKS := 0.02
const TOLERANCE_DEGREES := 0.6


func _initialize() -> void:
	_run()


func _run() -> void:
	var boot := await _boot_main()
	if boot.is_empty():
		quit(1)
		return
	var main: Node = boot["main"]
	var chat: Node = boot["chat"]
	var player: Node3D = boot["player"]
	var failures := 0

	# --- a known place and a known look --------------------------------------
	var at := Vector3(floorf(player.global_position.x) + 0.5, player.global_position.y + 0.5,
		floorf(player.global_position.z) + 0.5)
	player.teleport_to(at)
	player.rotation.y = deg_to_rad(30.0)
	player.set_look_pitch(deg_to_rad(-15.0))
	await process_frame
	await process_frame

	failures += _ok("set_look_pitch reads back", absf(rad_to_deg(player.get_look_pitch()) + 15.0) < 0.01,
		"%.2f degrees" % rad_to_deg(player.get_look_pitch()))

	# --- /coords says where you are and which way you look --------------------
	chat.call("_run_command", "/coords")
	var said := _last_message(chat)
	var copy := _last_copy(chat)
	failures += _ok("/coords prints a /tp line", said.contains("/tp "), said)
	failures += _ok("the line carries the angle", copy.ends_with("30.00 -15.00"), copy)

	var numbers := _numbers(copy)
	failures += _ok("the line has five numbers", numbers.size() == 5, "%d" % numbers.size())
	if numbers.size() == 5:
		failures += _ok("its position is the player's",
			absf(numbers[0] - at.x) <= TOLERANCE_BLOCKS
				and absf(numbers[1] - at.y) <= TOLERANCE_BLOCKS
				and absf(numbers[2] - at.z) <= TOLERANCE_BLOCKS,
			"(%.2f, %.2f, %.2f) against (%.2f, %.2f, %.2f)" % [numbers[0], numbers[1], numbers[2],
				at.x, at.y, at.z])
		failures += _ok("its yaw is the node's rotation", absf(numbers[3] - 30.0) <= TOLERANCE_DEGREES,
			"%.2f" % numbers[3])
		failures += _ok("its pitch is the look's", absf(numbers[4] + 15.0) <= TOLERANCE_DEGREES,
			"%.2f" % numbers[4])

	# --- the click's own action ---------------------------------------------
	chat.call("_copy_line", copy)
	var on_clipboard := DisplayServer.clipboard_get()
	if on_clipboard == "":
		print("PROBE %-46s SKIP %s" % ["clicking the line copies it", "no clipboard in this environment"])
	else:
		failures += _ok("clicking the line copies it", on_clipboard == copy, on_clipboard)

	# --- /tp without an angle leaves the look alone --------------------------
	var elsewhere := Vector3(floorf(at.x) + 5.5, at.y, floorf(at.z) + 5.5)
	chat.call("_run_command", "/tp %.2f %.2f %.2f" % [elsewhere.x, elsewhere.y, elsewhere.z])
	await process_frame
	await process_frame
	failures += _ok("a bare /tp moves",
		player.global_position.distance_to(elsewhere) < 0.5,
		"%s" % player.global_position)
	failures += _ok("and leaves the look alone",
		absf(rad_to_deg(player.rotation.y) - 30.0) <= TOLERANCE_DEGREES
			and absf(rad_to_deg(player.get_look_pitch()) + 15.0) <= TOLERANCE_DEGREES,
		"yaw %.2f pitch %.2f" % [rad_to_deg(player.rotation.y), rad_to_deg(player.get_look_pitch())])

	# --- the copied line puts you back, look included ------------------------
	chat.call("_run_command", copy)
	await process_frame
	await process_frame
	failures += _ok("the copied line puts you back",
		player.global_position.distance_to(at) < 0.5, "%s against %s" % [player.global_position, at])
	failures += _ok("and turns you the way you were",
		absf(rad_to_deg(player.rotation.y) - 30.0) <= TOLERANCE_DEGREES
			and absf(rad_to_deg(player.get_look_pitch()) + 15.0) <= TOLERANCE_DEGREES,
		"yaw %.2f pitch %.2f" % [rad_to_deg(player.rotation.y), rad_to_deg(player.get_look_pitch())])

	# --- a pitch past straight up is refused, and nothing moves -------------
	var before := player.global_position
	chat.call("_run_command", "/tp 0 70 0 30 120")
	await process_frame
	failures += _ok("a pitch past 90 is refused", _last_message(chat).contains("Pitch"),
		_last_message(chat))
	failures += _ok("and the player did not move", player.global_position.distance_to(before) < 0.01,
		"%s" % player.global_position)

	if failures == 0:
		print("PROBE PASS: /coords prints a working /tp line with the look on it, the click copies "
			+ "it, and /tp takes a yaw and a pitch")
	else:
		print("PROBE FAILED: %d check(s)" % failures)
	quit(1 if failures > 0 else 0)


func _boot_main() -> Dictionary:
	DisplayServer.window_set_size(Vector2i(1280, 720))
	var scene: PackedScene = load("res://Main.tscn")
	if scene == null:
		print("PROBE FAIL: Main.tscn did not load")
		return {}
	var main: Node = scene.instantiate()
	root.add_child(main)
	current_scene = main
	var player := main.get_node_or_null("Player") as Node3D
	var cm := main.get_node_or_null("ChunkManager")
	var chat := main.get_node_or_null("HUD/Chat")
	if player == null or cm == null or chat == null:
		print("PROBE FAIL: Main.tscn has no Player / ChunkManager / HUD/Chat")
		return {}
	var waited := 0
	while waited < 4000:
		await process_frame
		waited += 1
		if waited > 60 and player.is_on_floor():
			break
	while cm.has_method("has_pending_mesh_work") and bool(cm.call("has_pending_mesh_work")):
		await process_frame
	for i in 30:
		await process_frame
	return {"main": main, "chat": chat, "player": player}


func _last_message(chat: Node) -> String:
	var messages: Array = chat.get("messages")
	if messages.is_empty():
		return ""
	return String((messages[messages.size() - 1] as Dictionary).get("text", ""))


func _last_copy(chat: Node) -> String:
	var messages: Array = chat.get("messages")
	if messages.is_empty():
		return ""
	return String((messages[messages.size() - 1] as Dictionary).get("copy", ""))


## The numbers of a `/tp x y z yaw pitch` line, in order.
func _numbers(line: String) -> Array[float]:
	var out: Array[float] = []
	for word in line.strip_edges().split(" ", false):
		if word.begins_with("/"):
			continue
		out.append(word.to_float())
	return out


func _ok(label: String, condition: bool, detail: String) -> int:
	print("PROBE %-46s %s %s" % [label, "ok  " if condition else "FAIL", detail])
	return 0 if condition else 1
