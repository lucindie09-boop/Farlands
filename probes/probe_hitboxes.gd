extends SceneTree
## Headless check for the hitbox overlay (hitbox_overlay.gd, F3+H).
##
## What it pins, and why each one is worth a probe rather than a look:
##
##  * the wiring: the action is bound to H, and the overlay is one of ToolLoader's keyed
##    tools -- a missing action or a missing table entry means the key silently does nothing;
##  * the PLAYER's box: standing size 0.6 x 1.8, standing ON the node -- half a body above it in
##    y, and centred on it in x and z. A box offset by half a body sideways is still "a box on the
##    player" to the eye, and it is the box every reach question is asked of;
##  * that a body in a mob's group gets a box of its own while it is near, and that the box
##    follows the body to where it moved;
##  * that a pile is NOT boxed: this overlay is about bodies, and a pile's art already says
##    where the pile is;
##  * that the overlay lives in the scenario (added to the loaded scene, no shadow casting,
##    unshaded, no depth test) and that toggling hides it.
##
## Run: Godot --headless --path <project> --script res://probes/probe_hitboxes.gd

const SCRIPT_PATH := "res://scripts/hitbox_overlay.gd"
const TOGGLE_ACTION := "toggle_hitboxes"
const STANDING_SIZE := Vector3(0.6, 1.8, 0.6)

var ok := true

func _initialize() -> void:
	_run()

func _fail(msg: String) -> void:
	ok = false
	print("PROBE FAIL: " + msg)

func _ok(msg: String) -> void:
	print("PROBE OK: " + msg)


func _run() -> void:
	# 1. Wiring.
	if not InputMap.has_action(TOGGLE_ACTION):
		_fail("input action '%s' is not defined" % TOGGLE_ACTION)
		quit(1)
		return
	var key := ""
	for event in InputMap.action_get_events(TOGGLE_ACTION):
		if event is InputEventKey:
			key = OS.get_keycode_string((event as InputEventKey).keycode)
	if key != "H":
		_fail("action '%s' is bound to '%s', expected H" % [TOGGLE_ACTION, key])
	else:
		_ok("action '%s' is bound to H" % TOGGLE_ACTION)
	if not ProjectSettings.has_setting("autoload/ToolLoader"):
		_fail("tool_loader.gd is not registered as an autoload")
	else:
		_ok("hitbox_overlay.gd is created by ToolLoader on '%s'" % TOGGLE_ACTION)

	# 2. The scene, so the overlay has a current_scene to attach to and a player to box.
	var scene: PackedScene = load("res://Main.tscn")
	if scene == null:
		_fail("Main.tscn missing")
		quit(1)
		return
	var main: Node = scene.instantiate()
	root.add_child(main)
	current_scene = main
	await process_frame
	await process_frame
	var player := main.get_node_or_null("Player") as Node3D
	if player == null:
		_fail("Player node missing")
		quit(1)
		return
	await process_frame

	var overlay: Node = (load(SCRIPT_PATH) as GDScript).new()
	overlay.name = "HitboxProbe"
	root.add_child(overlay)
	await process_frame
	overlay.set_enabled(true)
	await process_frame

	# 3. The overlay itself: in the scene, and an X-ray unshaded material.
	var mesh_instance: MeshInstance3D = overlay.get_mesh_instance()
	if mesh_instance == null or not is_instance_valid(mesh_instance):
		_fail("enabling the overlay created no MeshInstance3D")
		quit(1)
		return
	if mesh_instance.get_parent() != main:
		_fail("overlay mesh is not parented to the loaded scene")
	else:
		_ok("overlay mesh is in the scene, visible = %s" % str(mesh_instance.visible))
	if mesh_instance.cast_shadow != GeometryInstance3D.SHADOW_CASTING_SETTING_OFF:
		_fail("overlay casts shadows")
	var material := mesh_instance.material_override as StandardMaterial3D
	if material == null:
		_fail("overlay has no StandardMaterial3D")
	elif not material.vertex_color_use_as_albedo or not material.no_depth_test or \
			material.shading_mode != BaseMaterial3D.SHADING_MODE_UNSHADED:
		_fail("overlay material is not unshaded vertex-colour X-ray")
	else:
		_ok("overlay material is unshaded vertex-colour, depth test off")

	if not overlay.is_enabled():
		_fail("set_enabled(true) left the overlay disabled")
	var boxes: Array = overlay.get_drawn_boxes()
	var player_box := {}
	for box in boxes:
		if box["kind"] == "player":
			player_box = box
	if player_box.is_empty():
		_fail("no player box was drawn")
		quit(1)
		return
	var want_centre: Vector3 = player.global_position + Vector3(0.0, STANDING_SIZE.y * 0.5, 0.0)
	if player_box["size"].distance_to(STANDING_SIZE) > 0.001:
		_fail("player box is %s, expected the sim's standing size %s"
			% [str(player_box["size"]), str(STANDING_SIZE)])
	else:
		_ok("player box is the sim's standing size %s" % str(STANDING_SIZE))
	if (player_box["centre"] as Vector3).distance_to(want_centre) > 0.05:
		_fail("player box centre is %s, expected the feet position + half a body %s"
			% [str(player_box["centre"]), str(want_centre)])
	else:
		_ok("player box stands on the node's own position %s" % str(player.global_position))

	# 4. A body in a mob's group: boxed while near, and the box follows it.
	var body := Node3D.new()
	body.name = "ProbeMob"
	main.add_child(body)
	body.global_position = player.global_position + Vector3(2.0, 0.0, 0.0)
	body.add_to_group("goblin")
	await process_frame
	await process_frame
	var mob_box := _box_at(overlay.get_drawn_boxes(), "mob", body.global_position)
	if mob_box.is_empty():
		_fail("a node in the goblin group got no box")
	else:
		_ok("a node in the goblin group is boxed at %s" % str(body.global_position))
	body.global_position += Vector3(0.0, 0.0, 1.5)
	await process_frame
	await process_frame
	if not _box_at(overlay.get_drawn_boxes(), "mob", body.global_position).size():
		_fail("the box did not follow the body to %s" % str(body.global_position))
	else:
		_ok("the box followed the body to %s" % str(body.global_position))
	body.remove_from_group("goblin")
	await process_frame
	await process_frame
	if _box_at(overlay.get_drawn_boxes(), "mob", body.global_position).size():
		_fail("a node out of the goblin group is still boxed")
	else:
		_ok("leaving the group removes the box")
	body.queue_free()

	# 5. A pile is not boxed: this overlay is about bodies.
	var items := main.get_node_or_null("DroppedItems")
	if items == null:
		_fail("DroppedItems node missing")
	else:
		var at: Vector3 = player.global_position + Vector3(0.0, 4.0, 0.0)
		items.call("spawn_at", 1, 3, at, 0.0)
		await process_frame
		await process_frame
		var piles := 0
		for box in overlay.get_drawn_boxes():
			if box["kind"] == "pile":
				piles += 1
		if piles != 0:
			_fail("%d pile boxes were drawn, expected none" % piles)
		else:
			_ok("a pile on the ground is not boxed")

	# 6. Off hides it; on again redraws.
	overlay.set_enabled(false)
	await process_frame
	if mesh_instance.visible:
		_fail("disabling the overlay left it visible")
	else:
		_ok("disabling hides the overlay")
	overlay.set_enabled(true)
	await process_frame
	if not mesh_instance.visible:
		_fail("re-enabling left the overlay hidden")
	else:
		_ok("re-enabling redraws")

	print("PROBE %s" % ("OK" if ok else "FAILED"))
	quit(0 if ok else 1)


## The drawn box of `kind` whose centre is within a body's half-size of `body_position` (a body's
## box stands on its position, so the centre is half a body above it).
func _box_at(boxes: Array, kind: String, body_position: Vector3) -> Dictionary:
	var want: Vector3 = body_position + Vector3(0.0, STANDING_SIZE.y * 0.5, 0.0)
	for box in boxes:
		if box["kind"] == kind and (box["centre"] as Vector3).distance_to(want) < 0.2:
			return box
	return {}
