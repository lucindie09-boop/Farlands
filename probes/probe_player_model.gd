extends SceneTree
## Checks that Main.tscn's third-person body is present and comes up: the native
## PlayerModel node from assets/models/player_model.tscn, its player.glb child, its
## six parts with meshes and materials at body size, the skin, the UV overlay's next
## pass going on every surface and off again, and the scene's own rule that third
## person reveals it. It also strips the body from a fresh Main and
## checks the controller stands it back up from the same scene.
##
## It exists because the controller only WARNS when the node is missing, and the
## instance vanished silently once when it was a uid reference: the editor dropped
## it on the next save, and nothing failed -- the game simply had no body in third
## person. The body is the native scene now, so it has no script to lose; the
## controller's reparent is still the proof it resolved, because it moves the node
## under a ModelPivot it creates itself, while a node it never found stays put.
##
## Run: Godot --headless --path <project> --script res://probes/probe_player_model.gd
## Exits non-zero when any check fails, so it is safe to put in a script or a gate.

var failures := 0

func _initialize() -> void:
	_run()

func _check(ok: bool, what: String) -> void:
	if ok:
		print("PROBE player_model ok: " + what)
		return
	failures += 1
	print("PROBE player_model FAIL: " + what)
	push_error("probe_player_model: " + what)

func _run() -> void:
	var scene: PackedScene = load("res://Main.tscn")
	if scene == null:
		_check(false, "Main.tscn loads")
		_summary()
		return
	var main: Node = scene.instantiate()
	root.add_child(main)
	await process_frame
	await process_frame

	var player := main.get_node_or_null("Player")
	_check(player != null, "Player exists")
	var model: Node = player.find_child("PlayerModel", true, false) if player != null else null
	if model == null:
		_check(false, "Player has a PlayerModel node (Main.tscn: instance assets/models/player_model.tscn "
			+ "as Player/PlayerModel)")
		_summary()
		return
	_check(true, "Player has a PlayerModel node")

	_check(model.get_class() == "PlayerModel", "it is the native PlayerModel class ('%s')"
		% model.get_class())
	_check(model.get_script() == null, "the body carries no script (the native class is the node)")
	_check(model.scene_file_path == "res://assets/models/player_model.tscn",
		"it is the player_model.tscn instance ('%s')" % model.scene_file_path)
	var body: Node = model.get_node_or_null("Model")
	_check(body != null and body.scene_file_path == "res://assets/models/player.glb",
		"player.glb is its child ('%s')" % (body.scene_file_path if body != null else "missing"))
	# The controller reparents what it found; anything else means it did not find
	# this node and warned instead.
	var parent := model.get_parent()
	_check(parent != null and parent.name == "ModelPivot",
		"the controller resolved it and reparented it under ModelPivot ('%s')"
			% (parent.name if parent != null else "no parent"))

	# The rig's contract, not "every MeshInstance3D under the model": an empty
	# HeldItem is a MeshInstance3D with no mesh on purpose, and counting it made
	# this check fail on a perfectly good body. rig_parts() names the six drawn parts.
	var parts: Array = model.call("rig_parts")
	# Before the loop, not inside it: a zero-part regression must still make this
	# check fail rather than silently skipping it.
	_check(parts.size() == 6, "the rig exposes its six drawn parts (%d)" % parts.size())
	var measured := 0
	var bare := 0
	var untextured := 0
	var aabb := AABB()
	for node in parts:
		var part := node as MeshInstance3D
		if part == null or part.mesh == null:
			bare += 1
			continue
		var textured := part.get_surface_override_material(0) != null \
			or part.material_override != null \
			or (part.mesh.get_surface_count() > 0 and part.mesh.surface_get_material(0) != null)
		if not textured:
			untextured += 1
		var box: AABB = part.global_transform * part.get_aabb()
		aabb = box if measured == 0 else aabb.merge(box)
		measured += 1
	_check(measured > 0, "it has mesh parts with meshes (%d of %d)" % [measured, parts.size()])
	_check(bare == 0, "every part carries its mesh (%d without)" % bare)
	_check(untextured == 0, "every part has a material (%d without)" % untextured)
	_check(measured > 0 and aabb.size.length() > 0.5,
		"the body is at the player and body-sized (%.2f x %.2f x %.2f blocks)"
			% [aabb.size.x, aabb.size.y, aabb.size.z])
	_check(aabb.size.y > 1.0, "it is body-height (%.2f blocks)" % aabb.size.y)

	var skin: Variant = model.get("skin_texture")
	_check(skin is Texture2D, "the skin texture loads")
	if skin is Texture2D:
		var size: Vector2 = (skin as Texture2D).get_size()
		_check(size.x > 0.0 and size.y > 0.0, "the skin has pixels (%dx%d)" % [int(size.x), int(size.y)])

	# The overlay is a next pass the body sets on its own surfaces, and the Skin Maker's
	# cells view is what turns it on. Nothing else covers this wiring, and it is a line a
	# compiler-only portability fix touched: the pass has to be one material on every
	# surface, and clearing it has to leave none behind.
	var overlay: Material = null
	var surfaces := 0
	var carried := 0
	var shared := true
	model.call("set_uv_overlay", true)
	for node in parts:
		var part := node as MeshInstance3D
		if part == null or part.mesh == null:
			continue
		for surface in part.mesh.get_surface_count():
			surfaces += 1
			var material: Material = part.get_surface_override_material(surface)
			if material == null:
				material = part.mesh.surface_get_material(surface)
			var next_pass: Material = material.next_pass if material != null else null
			if next_pass == null:
				continue
			carried += 1
			if overlay == null:
				overlay = next_pass
			elif next_pass != overlay:
				shared = false
	_check(surfaces > 0, "the body has surfaces to carry the overlay (%d)" % surfaces)
	_check(carried == surfaces, "set_uv_overlay(true) puts a next pass on every surface (%d of %d)"
		% [carried, surfaces])
	_check(overlay is ShaderMaterial, "the next pass is the overlay's shader material")
	_check(overlay is ShaderMaterial and overlay.get_shader_parameter("cells") == 64.0,
		"it is the cells overlay")
	_check(shared, "every surface wears the one overlay, not a material a surface")
	model.call("set_uv_overlay", false)
	var left := 0
	for node in parts:
		var part := node as MeshInstance3D
		if part == null or part.mesh == null:
			continue
		for surface in part.mesh.get_surface_count():
			var material: Material = part.get_surface_override_material(surface)
			if material == null:
				material = part.mesh.surface_get_material(surface)
			if material != null and material.next_pass != null:
				left += 1
	_check(left == 0, "set_uv_overlay(false) clears it again (%d left)" % left)

	_check(not model.visible, "it starts hidden, as the scene sets it for first person")
	if player != null and player.has_method("set_third_person"):
		player.call("set_third_person", true)
		await process_frame
		await process_frame
		_check(model.visible, "third person reveals it")
		player.call("set_third_person", false)
		await process_frame
		_check(not model.visible, "back to first person hides it again")
	else:
		_check(false, "Player binds set_third_person")

	# The fallback is the reason this probe exists. Strip the body from a fresh
	# scene BEFORE it enters the tree, then let PlayerController._ready() find
	# nothing and rebuild it from player_model.tscn.
	main.free()
	await process_frame
	await _check_rebuilt_body(scene)
	_summary()

func _check_rebuilt_body(scene: PackedScene) -> void:
	var stripped: Node = scene.instantiate()
	var stripped_player := stripped.get_node_or_null("Player")
	var removed: Node = stripped_player.get_node_or_null("PlayerModel") if stripped_player != null else null
	if removed != null:
		removed.free()
	root.add_child(stripped)
	await process_frame
	await process_frame
	var rebuilt: Node = stripped_player.find_child("PlayerModel", true, false) if stripped_player != null else null
	_check(rebuilt != null, "a missing body is rebuilt from player_model.tscn")
	if rebuilt == null:
		stripped.free()
		return
	_check(rebuilt.get_class() == "PlayerModel", "the rebuilt body is the native class ('%s')"
		% rebuilt.get_class())
	_check(rebuilt.get_script() == null, "the rebuilt body carries no script")
	_check(rebuilt.scene_file_path == "res://assets/models/player_model.tscn",
		"the rebuilt body is the player_model.tscn instance ('%s')" % rebuilt.scene_file_path)
	var parent := rebuilt.get_parent()
	_check(parent != null and parent.name == "ModelPivot",
		"the rebuilt body joins the controller's ModelPivot ('%s')"
			% (parent.name if parent != null else "no parent"))
	var rebuilt_scale: Vector3 = rebuilt.transform.basis.get_scale()
	_check(absf(rebuilt_scale.x - 0.05625) < 0.0001 and absf(rebuilt_scale.z - 0.05625) < 0.0001,
		"the rebuilt body keeps the scene's scale (%.5f, %.5f)" % [rebuilt_scale.x, rebuilt_scale.z])
	_check(not rebuilt.visible, "the rebuilt body starts hidden")
	stripped.free()

func _summary() -> void:
	if failures == 0:
		print("PROBE player_model summary: the third-person body is in the scene and comes up")
		quit(0)
		return
	print("PROBE player_model summary: %d check(s) failed -- the third-person body is missing or broken" % failures)
	push_error("probe_player_model: %d check(s) failed" % failures)
	quit(1)
