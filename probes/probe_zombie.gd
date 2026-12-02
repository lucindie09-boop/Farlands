extends SceneTree
## Headless check that a second mob is DATA, not a second goblin: the zombie is spawned
## through the same tool the Tools page's buttons and `/summon` use, on the same native body,
## and its own entry in data/mobs.json decides its numbers, its behaviour profile, its model
## and its loot table.
##
## The registry halves are already pinned by `tests/test_mob_*.cpp`; what those cannot show is
## that a real body, built by the real spawner, reads them by the name the spawner wrote on it.
## So the assertions are the four things that name a mob:
##
##   - its DROPS: the `zombie` table -- the one with the stick in it -- and never the goblin
##     ear the goblin's table can leave, nor the torch a goblin may spawn holding (equipment is
##     its entry's too, so a zombie comes empty-handed);
##   - its NUMBERS: ten hearts, a harder blow, a taller body and a slower walk than the goblin,
##     all from its `data/mobs.json` entry;
##   - its PROFILE: `zombie_pursuer` -- a pursuer and nothing else, so no stroll and no loot
##     -- and it HUNTS: on the tick, the player it can see becomes its target with no hit,
##     which the goblin (that only waits to be hit) must not do;
##   - its MODEL: the zombie's own six-surface mesh on the shared rig, wearing its own skin,
##     with its head on top at two blocks.
##
## ...and this is also the only probe that has TWO mobs' crowds in a world at once: the tool
## spawns a zombie and a goblin in the real world, and the two batches they make have to be two
## nodes with two skins, each drawing one body.
##
## ...and then the same tool with no name still makes a goblin, which is what keeps the
## refactor from turning every spawn into a zombie, while `spawn_many(2, "zombie")` -- the
## call `/summon zombie 2` makes -- has to make zombies.
##
## The drops half runs in the real world (Main.tscn): item ids come up with the world's own
## controller, and so does the dropped-item node a death leaves its pile in. It goes FIRST on
## purpose -- a body whose entry names an offhand item (the goblin, and not the zombie) asks
## `BlockTextures` for its id the moment it enters a tree, and a stub body before the world is
## up would build that lookup against empty registries for the rest of the process (the
## identity half spawns a goblin as well). The identity half then runs in `probes/goblin_probe_world.gd`'s stub,
## which is enough for a body's numbers and rig.
##
##   probes/probe_zombie.gd   (Godot --headless --path <project> --script res://probes/probe_zombie.gd)

const TOOL_PATH := "res://scripts/goblin_spawn.gd"
const PLAYER_AT := Vector3(11.5, 64.0, -20.0)
## Its limbs are centred on z 0.094, so the model is shifted by this much onto the body's
## origin (scripts/goblin_spawn.gd's own "zombie" entry).
const ZOMBIE_OFFSET := Vector3(0.0, 0.0, -0.094)
const PARTS := ["arm", "arm2", "head", "leg", "leg2", "torso"]

var ok := true


func _initialize() -> void:
	_run()


func _fail(msg: String) -> void:
	ok = false
	print("PROBE FAIL: " + msg)


func _run() -> void:
	await _loot_half()
	await _identity_half()
	print("PROBE PASS" if ok else "PROBE FAILED")
	quit(0 if ok else 1)


## The skin a batched model's branch was built with: its own material's albedo, which is what
## the whole crowd drawn through that branch wears.
func _batch_skin(model: Node3D) -> String:
	var material: ShaderMaterial = model.get("_batch_material")
	if material == null:
		return ""
	var texture := material.get_shader_parameter("albedo_texture") as Texture2D
	return str(texture.resource_path) if texture != null else ""


## The top surface of a column, as the feet position standing on it.
func _surface(cm: Node, around: Vector3) -> Vector3:
	var x := floori(around.x)
	var z := floori(around.z)
	var y := floori(around.y) + 24
	while y > 0:
		if cm.get_block(x, y, z) != 0:
			return Vector3(float(x) + 0.5, float(y + 1), float(z) + 0.5)
		y -= 1
	return Vector3.INF


## A dead zombie's pile is its own table's, in the world the game actually runs.
func _loot_half() -> void:
	var main: Node = (load("res://Main.tscn") as PackedScene).instantiate()
	root.add_child(main)
	current_scene = main
	var walker := main.get_node_or_null("Player") as Node3D
	var cm := main.get_node_or_null("ChunkManager")
	var dropped := main.get_node_or_null("DroppedItems")
	if walker == null or cm == null or dropped == null:
		_fail("the world has no Player, ChunkManager or DroppedItems")
		main.queue_free()
		return
	var waited := 0
	while waited < 4000:
		await process_frame
		waited += 1
		if waited > 60 and walker.is_on_floor():
			break

	# The ids the shipped registry gives the names the two tables state.
	var stick := BlockTextures.get_block_id_by_name("stick")
	var pebble := BlockTextures.get_block_id_by_name("pebble")
	var coin := BlockTextures.get_block_id_by_name("silver_coin")
	var ear := BlockTextures.get_block_id_by_name("goblin_ear")
	print("PROBE item ids stick=%d pebble=%d silver_coin=%d goblin_ear=%d"
		% [stick, pebble, coin, ear])
	if stick <= 0 or pebble <= 0 or coin <= 0 or ear <= 0:
		_fail("an item name does not resolve")
		main.queue_free()
		return

	# The table, rolled without a body: only its own names, and the stick every time.
	var seen := {}
	for i in 300:
		var rolled_stick := false
		for drop in LootTables.roll("zombie"):
			var id := int(drop["block_id"])
			seen[id] = true
			if id == stick:
				rolled_stick = true
			if id != stick and id != pebble and id != coin:
				_fail("the zombie table rolled id %d, which is not its own" % id)
		if not rolled_stick:
			_fail("a zombie table roll had no stick in it")
	print("PROBE zombie table rolls ids %s" % str(seen.keys()))
	if not seen.has(stick):
		_fail("the zombie table never rolled its stick")
	if seen.has(ear):
		_fail("the zombie table rolled the goblin's ear")

	# ...and a real body, dying, reads that same table rather than a name written in the C++.
	var feet := _surface(cm, walker.global_position + Vector3(2.0, 0.0, 0.0))
	if feet == Vector3.INF:
		_fail("no ground beside the player to die on")
	else:
		var corpse := Goblin.new()
		corpse.name = "Zombie"
		corpse.set("mob_type", "zombie")
		corpse.add_to_group("zombie")
		corpse.position = feet
		main.add_child(corpse)
		corpse.set("_idle_ticks", 1000000)
		# Equipment is the mob's entry too: the goblin's quarter-chance torch is its own line
		# in data/mobs.json, not a constant every body rolls, so a zombie spawns empty-handed.
		if int(corpse.get("offhand_item")) != 0:
			_fail("the zombie spawned holding id %d" % int(corpse.get("offhand_item")))
		for i in 4:
			await process_frame
		corpse.call("take_damage", 20.0)
		for i in 4:
			await process_frame
		var ids := []
		var sticks := 0
		for pile in dropped.call("get_items"):
			var id := int(pile["block_id"])
			ids.append(id)
			if id == stick:
				sticks += int(pile["count"])
			if id != stick and id != pebble and id != coin:
				_fail("the dead zombie dropped id %d, which is not in its table" % id)
		print("PROBE zombie dropped %s" % str(ids))
		if ids.is_empty():
			_fail("a dead zombie left no pile")
		if sticks < 1 or sticks > 2:
			_fail("the dead zombie left %d sticks, not 1 to 2" % sticks)

	# --- Two mobs' crowds, two batches ------------------------------------------------------
	# The batch is one node per source mesh now, so a zombie and a goblin side by side must make
	# two of them, each drawing its own one body and wearing its own skin -- the goblin drawn
	# with the zombie's picture (or the second mob sharing the first's MultiMesh) is exactly the
	# kind of regression one mob alone cannot show.
	var tool: Node = load(TOOL_PATH).new()
	main.add_child(tool)
	# The CROWD path, not the crosshair one: it needs no aim ray (the player looks at the sky
	# in a fresh world) and it is the same `_make_mob` either way. One zombie, one goblin, so
	# each batch below has exactly one body in it.
	var made_zombie := int(tool.call("spawn_many", 1, "zombie"))
	var made_goblin := int(tool.call("spawn_many", 1))
	if made_zombie != 1 or made_goblin != 1:
		_fail("the crowd spawner made %d zombies and %d goblins, not one of each"
			% [made_zombie, made_goblin])
	for i in 8:
		await process_frame
	var batches := []
	for node in get_nodes_in_group("body_batch"):
		if node != null and node.has_method("used_slots"):
			batches.append(node)
	print("PROBE batches=%d" % batches.size())
	if batches.size() != 2:
		_fail("the two mobs made %d batches, not 2" % batches.size())
	for batch in batches:
		if int(batch.call("used_slots")) != 1:
			_fail("a batch of one mob's crowd draws %d bodies, not 1" % int(batch.call("used_slots")))
	var zombie_model: Node3D = null
	for body in get_nodes_in_group("zombie"):
		if body.get_node_or_null(NodePath("Model")) != null:
			zombie_model = body.get_node_or_null(NodePath("Model")) as Node3D
			break
	var goblin_model: Node3D = null
	for body in get_nodes_in_group("goblin"):
		if str(body.get("mob_type")) != "goblin":
			continue
		if body.get_node_or_null(NodePath("Model")) != null:
			goblin_model = body.get_node_or_null(NodePath("Model")) as Node3D
			break
	if zombie_model == null or goblin_model == null:
		_fail("a spawned mob has no Model")
	else:
		if int(zombie_model.get("_batch_slot")) < 0:
			_fail("the zombie's model is not in a batch")
		if int(goblin_model.get("_batch_slot")) < 0:
			_fail("the goblin's model is not in a batch")
		var zombie_skin := _batch_skin(zombie_model)
		var goblin_skin := _batch_skin(goblin_model)
		print("PROBE batch skins zombie=%s goblin=%s" % [zombie_skin, goblin_skin])
		if not zombie_skin.ends_with("zombie.png"):
			_fail("the zombie's batch wears \"%s\"" % zombie_skin)
		if not goblin_skin.ends_with("Goblin.png"):
			_fail("the goblin's batch wears \"%s\"" % goblin_skin)
	tool.queue_free()

	current_scene = null
	main.queue_free()
	for i in 3:
		await process_frame


## A body built by the real spawn tool, in a stub world: its numbers, its profile and its rig.
func _identity_half() -> void:
	# The rig's NODES and MESHES are what this half reads. The native batch deliberately drops
	# the tree, so the control arm that skips it is what keeps them inspectable.
	OS.set_environment("FARLANDS_BATCH_FRAME", "0")
	# The world's loader read these at startup; the stub world below has no loader, so the pair
	# is loaded here as well -- which also makes the numbers below a statement about the shipped
	# files rather than about a fallback constant.
	if not MobBehaviors.load("res://data/mobs.json", "res://data/behaviors.json"):
		_fail("the shipped mobs/behaviours pair did not load (%s)" % MobBehaviors.last_error())
		return

	var world := Node3D.new()
	world.name = "Main"
	root.add_child(world)
	current_scene = world
	var player := Node3D.new()
	player.name = "Player"
	player.position = PLAYER_AT
	world.add_child(player)
	var chunk_manager := Node.new()
	chunk_manager.name = "ChunkManager"
	chunk_manager.set_script(load("res://probes/goblin_probe_world.gd"))
	world.add_child(chunk_manager)
	# The world has to be IN the tree before a node added to it can ask for the tree: a tool
	# made during `_initialize` is not inside one until the first frame has run.
	await process_frame

	var tool: Node = load(TOOL_PATH).new()
	root.add_child(tool)
	tool.call("spawn", "zombie")
	await process_frame

	var body := world.get_node_or_null("Zombie") as Node3D
	if body == null:
		_fail("the tool's zombie spawn made no Zombie")
		return
	if not (body is Goblin):
		_fail("the zombie body is not the native Goblin body")
	if str(body.get("mob_type")) != "zombie":
		_fail("the body's mob_type is \"%s\", not \"zombie\"" % body.get("mob_type"))
	for group in ["pose_clone", "goblin", "zombie"]:
		if not body.is_in_group(group):
			_fail("the zombie is not in the \"%s\" group" % group)
	if int(body.get("offhand_item")) != 0:
		_fail("the zombie spawns holding id %d" % int(body.get("offhand_item")))

	# --- Its numbers are its data/mobs.json entry -------------------------------------------
	# Ten hearts, a harder blow, a taller body and a slower walk than the goblin's six, two,
	# 1.4375 and 0.30 -- no constant in the body matches a zombie, so a missing entry would
	# show up as the goblin's numbers here.
	if not is_equal_approx(body.call("get_max_health"), 20.0):
		_fail("max health %.1f, expected 20" % body.call("get_max_health"))
	if not is_equal_approx(body.call("get_health"), 20.0):
		_fail("health %.1f, expected the full 20" % body.call("get_health"))
	if not is_equal_approx(float(body.get("_damage")), 3.0):
		_fail("damage %.1f, expected 3" % float(body.get("_damage")))
	if not is_equal_approx(float(body.get("_body_height")), 2.0):
		_fail("body height %.2f, expected 2.0" % float(body.get("_body_height")))
	if not is_equal_approx(float(body.get("_movement_speed")), 0.23):
		_fail("speed %.2f, expected 0.23" % float(body.get("_movement_speed")))

	# --- Its profile is bound by its own entry ------------------------------------------------
	if str(body.get("_behavior")) != "zombie_pursuer":
		_fail("the body runs \"%s\", not zombie_pursuer" % body.get("_behavior"))
	var profile: Dictionary = MobBehaviors.for_mob("zombie")
	if profile.is_empty():
		_fail("the shipped pair binds no zombie")
	else:
		var activity: Array = profile.get("activity", [])
		print("PROBE zombie profile=%s disposition=%s activity=%s"
			% [profile.get("name", ""), profile.get("disposition", ""), str(activity)])
		if str(profile.get("name", "")) != "zombie_pursuer":
			_fail("the zombie resolves to profile \"%s\"" % profile.get("name", ""))
		if not activity.has("pursuer") or activity.has("ambient") or activity.has("looter"):
			_fail("a zombie's activity is %s, not just the pursuer" % str(activity))
		var reactions: Dictionary = profile.get("reactions", {})
		if bool((reactions.get("flee", {}) as Dictionary).get("enabled", true)):
			_fail("a zombie's profile still has a run-away")
		if bool(reactions.get("call_for_help", true)):
			_fail("a zombie's profile calls for help")
		# The acquisition half: a hostile body that only waits to be hit is a body a player can
		# stand next to unharmed, which is what a zombie must not be.
		if not bool(reactions.get("hunts", false)):
			_fail("a zombie's profile does not hunt")
		var goblin_profile: Dictionary = MobBehaviors.for_mob("goblin")
		var goblin_reactions: Dictionary = goblin_profile.get("reactions", {})
		if bool(goblin_reactions.get("hunts", true)):
			_fail("the goblin's profile hunts too; that would change the goblin")

	# --- It takes a player it can see, before being hit ---------------------------------------
	# `_update_enemy` is the tick's own entry point. This stub's ray is clear and the player
	# stands 14.5 blocks away (inside the zombie's 35), so a hunting body has to make it the
	# target with no hit involved. The goblin below must NOT: that difference is `hunts`.
	body.call("_update_enemy", 2)
	var hunter_target := body.get("_enemy") as Node3D
	if hunter_target != player:
		_fail("the zombie did not take the player it can see (enemy=%s)" % str(hunter_target))

	# --- Its model: the zombie's mesh, its own skin, its own six parts -----------------------
	var model := body.get_node_or_null(NodePath("Model")) as Node3D
	if model == null:
		_fail("no Model child under the zombie body")
	else:
		if not model.position.is_equal_approx(ZOMBIE_OFFSET):
			_fail("model offset %s, expected %s" % [model.position, ZOMBIE_OFFSET])
		var skin := model.call("_skin_albedo") as Texture2D
		if skin == null or not str(skin.resource_path).ends_with("zombie.png"):
			_fail("the model wears \"%s\", not zombie.png"
				% (skin.resource_path if skin != null else "<no skin>"))
		var actual := []
		var top := -INF
		for node in model.call("rig_parts"):
			var mi := node as MeshInstance3D
			if mi == null or mi.mesh == null:
				continue
			actual.append(str(mi.name))
			# The mesh is in the part's own space with the pivot taken out, and the node
			# stands at that pivot, so the two add up to the model space the body is at.
			top = maxf(top, mi.position.y + (mi.mesh as Mesh).get_aabb().end.y)
		actual.sort()
		if actual != PARTS:
			_fail("rig_parts() is %s, expected %s" % [str(actual), str(PARTS)])
		print("PROBE zombie rig=%s top=%.2f" % [str(actual), top])
		if not is_equal_approx(top, 2.0):
			_fail("the rig's top is %.2f blocks, expected the model's own 2.0" % top)

	# --- The same tool with no name still makes a goblin --------------------------------------
	tool.call("spawn")
	await process_frame
	var goblin := world.get_node_or_null("Goblin") as Node3D
	if goblin == null:
		_fail("the tool's default spawn made no Goblin")
	else:
		if str(goblin.get("mob_type")) != "goblin":
			_fail("the default spawn is \"%s\", not a goblin" % goblin.get("mob_type"))
		if str(goblin.get("_behavior")) != "goblin_pack":
			_fail("the default spawn runs \"%s\", not goblin_pack" % goblin.get("_behavior"))
		if not is_equal_approx(goblin.call("get_max_health"), 12.0):
			_fail("the default spawn has %.1f health, not a goblin's 12"
				% goblin.call("get_max_health"))
		# ...and the goblin does not hunt: the same tick, the same visible player, and it keeps
		# waiting to be hit, as it always has.
		goblin.call("_update_enemy", 2)
		if goblin.get("_enemy") != null:
			_fail("the goblin took a target on sight; only a hunting profile does")

	# --- `/summon zombie 2`'s own call: the count travels with the mob -------------------------
	var made := int(tool.call("spawn_many", 2, "zombie"))
	await process_frame
	if made != 2:
		_fail("spawn_many(2, \"zombie\") made %d bodies, not 2" % made)
	var zombies := 0
	for node in get_nodes_in_group("zombie"):
		zombies += 1
		if str(node.get("mob_type")) != "zombie":
			_fail("a summoned crowd body is \"%s\"" % node.get("mob_type"))
	print("PROBE zombie crowd=%d" % zombies)
	if zombies != 3:
		_fail("the zombie group holds %d bodies, not 3" % zombies)
