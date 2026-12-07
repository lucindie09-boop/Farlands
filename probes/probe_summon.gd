extends SceneTree
## `/summon <mob> [amount]`, end to end: the real command, typed at the real chat node, in the real
## world.
##
## The command's own answers are all readable from outside it -- the count of `goblin` bodies and the
## line the chat appended -- so this boots `Main.tscn`, calls `_run_command` on `HUD/Chat`, and counts
## what appeared. Three things a unit test cannot reach are what it is for: that the tool loader can
## make the goblin tool from the chat (the pause menu's Spawn Goblin button is the only other caller),
## that the grid finds ground in a GENERATED world rather than a fixture, and that the names are
## case-insensitive (`/summon GOBLIN 5`).
##
## It deliberately does not test the 500 cap: the clamp is one `mini()` and testing it would spawn
## five hundred goblins.

## The native model class every spawned body carries (both were model scripts before the
## port; the spawn tool names the class in its MOBS table now).
const GOBLIN_MODEL := "GoblinModel"
## ...and the second mob's, which is what makes it a different body rather than a renamed one.
const ZOMBIE_MODEL := "ZombieModel"

## The crowd the first case asks for. `-- --count=100` is the size a `/summon goblin 100` makes:
## the default stays small so the probe is quick, and the flag is for checking the real thing.
var crowd := 20


func _initialize() -> void:
	for arg in OS.get_cmdline_user_args():
		if arg.begins_with("--count="):
			crowd = maxi(1, int(arg.trim_prefix("--count=")))
	_run()


func _run() -> void:
	var boot := await _boot_main()
	if boot.is_empty():
		quit(1)
		return
	var main: Node = boot["main"]
	var chat: Node = boot["chat"]
	var failures := 0

	# --- the ordinary case ----------------------------------------------------
	var before := _count(main)
	chat.call("_run_command", "/summon goblin %d" % crowd)
	var after := _count(main)
	var made := after - before
	failures += _ok("a goblin crowd arrives", made > 0, "%d bodies" % made)
	failures += _ok("the chat says how many", _last_message(chat).contains("Summoned"), _last_message(chat))
	failures += _ok("it made the whole crowd", made == crowd, "%d of %d" % [made, crowd])
	failures += _ok("every one is a goblin body, not scenery",
		_group_has_model(main, GOBLIN_MODEL), "%d in the group" % after)

	# --- it is a crowd, not one body pinned on the player ---------------------
	failures += _ok("they stand apart", _spread(main) > 2.0, "%.1f blocks across" % _spread(main))

	# --- the names are case-insensitive --------------------------------------
	before = _count(main)
	chat.call("_run_command", "/summon GOBLIN 5")
	made = _count(main) - before
	failures += _ok("/summon GOBLIN 5 works", made > 0, "%d bodies" % made)
	before = _count(main)
	chat.call("_run_command", "/summon GoBlIn 1")
	failures += _ok("/summon GoBlIn 1 works", _count(main) - before == 1, "%d bodies" % (_count(main) - before))

	# --- what it refuses ------------------------------------------------------
	before = _count(main)
	chat.call("_run_command", "/summon dragon 5")
	failures += _ok("an unknown mob makes nothing", _count(main) == before, _last_message(chat))
	failures += _ok("and says so", _last_message(chat).contains("Unknown mob"), _last_message(chat))
	before = _count(main)
	chat.call("_run_command", "/summon goblin 0")
	failures += _ok("an amount of 0 makes nothing", _count(main) == before, _last_message(chat))
	before = _count(main)
	chat.call("_run_command", "/summon")
	failures += _ok("no arguments shows the usage", _last_message(chat).contains("Usage"), _last_message(chat))
	failures += _ok("and makes nothing", _count(main) == before, "%d bodies" % (_count(main) - before))

	# --- the second mob, through the same command ----------------------------
	# Last, so its bodies cannot disturb the goblin counts above: they join the same `goblin`
	# group (the punch and /clearmobs read it) and would otherwise be counted as a crowd.
	var zombies_before := _count_group(main, "zombie")
	chat.call("_run_command", "/summon zombie 2")
	var made_zombies := _count_group(main, "zombie") - zombies_before
	failures += _ok("/summon zombie 2 makes zombies", made_zombies == 2, "%d bodies" % made_zombies)
	failures += _ok("the chat says how many", _last_message(chat).contains("Summoned"), _last_message(chat))
	failures += _ok("they are zombie bodies on the zombie model",
		_group_is_mob(main, "zombie", ZOMBIE_MODEL),
		"%d in the group" % _count_group(main, "zombie"))

	if failures == 0:
		print("PROBE PASS: /summon <mob> [amount] spawns a crowd around the player, by name and "
			+ "insensitively, and refuses what it does not know")
	else:
		print("PROBE FAILED: %d check(s)" % failures)
	quit(1 if failures > 0 else 0)


## `Main.tscn` on its own, the HUD's chat node, and the player standing on generated ground.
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
	# The world has to have its ground meshed and lit before a column can be asked what it is:
	# `get_block` answers `Unknown` for a chunk that is not resident.
	while cm.has_method("has_pending_mesh_work") and bool(cm.call("has_pending_mesh_work")):
		await process_frame
	for i in 60:
		await process_frame
	return {"main": main, "chat": chat, "cm": cm}


func _count(main: Node) -> int:
	var found := 0
	for node in main.get_tree().get_nodes_in_group("goblin"):
		if main.is_ancestor_of(node):
			found += 1
	return found


## Every node in one mob's own group: the mob_type its body was built with, and the model script
## that mob's spawner entry names. The `goblin` group holds both kinds, so the mob's own group is
## the one to count.
func _group_is_mob(main: Node, mob: String, model_class: String) -> bool:
	var found := 0
	for node in main.get_tree().get_nodes_in_group(mob):
		if not main.is_ancestor_of(node):
			continue
		if str(node.get("mob_type")) != mob:
			return false
		var model: Node = node.get_node_or_null("Model")
		if model == null or not model.is_class(model_class):
			return false
		found += 1
	return found > 0


func _count_group(main: Node, group: String) -> int:
	var found := 0
	for node in main.get_tree().get_nodes_in_group(group):
		if main.is_ancestor_of(node):
			found += 1
	return found


func _group_has_model(main: Node, model_class: String) -> bool:
	for node in main.get_tree().get_nodes_in_group("goblin"):
		if not main.is_ancestor_of(node):
			continue
		var model: Node = node.get_node_or_null("Model")
		if model == null or not model.is_class(model_class):
			return false
	return _count(main) > 0


## How far apart the crowd is, centre to centre, on the widest axis: a crowd on one block is 0.
func _spread(main: Node) -> float:
	var lo := Vector3.INF
	var hi := -Vector3.INF
	for node in main.get_tree().get_nodes_in_group("goblin"):
		if not main.is_ancestor_of(node) or not (node is Node3D):
			continue
		var at: Vector3 = (node as Node3D).global_position
		lo = lo.min(at)
		hi = hi.max(at)
	if lo.x == INF:
		return 0.0
	return maxf(hi.x - lo.x, hi.z - lo.z)


func _last_message(chat: Node) -> String:
	var messages: Array = chat.get("messages")
	if messages.is_empty():
		return ""
	return String((messages[messages.size() - 1] as Dictionary).get("text", ""))


func _ok(label: String, condition: bool, detail: String) -> int:
	print("PROBE %-46s %s %s" % [label, "ok  " if condition else "FAIL", detail])
	return 0 if condition else 1
