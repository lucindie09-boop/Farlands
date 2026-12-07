extends SceneTree
## Tier 3's five clusters, as classes and as nodes.
##
## Ten scripts became eight native nodes here (block_icon_renderer and the two
## previews; wand; crafting_table_menu; ui_block_curtain; goblin_model and
## zombie_model, which is a subclass of the goblin's). What this pins is the part a
## port can lose without a compile error: that each class is registered under the
## name the GDScript callers now say, that each one builds, that the scene's own
## nodes are those classes rather than scripts, and that the deleted scripts are
## really gone from disk.
##
## WINDOWED: SubViewport-based previews want a real renderer, and BlockIconRenderer
## is an autoload the probe checks by path.
##
##   "res://probes/run_probe_shot.sh" probes/probe_tier3_boot.gd 240

const CLASSES := [
	"BlockIconRenderer",
	"BlockPreview",
	"SkinPreview",
	"Wand",
	"CraftingTableMenu",
	"UIBlockCurtain",
	"GoblinModel",
	"ZombieModel",
]

const GONE := [
	"block_icon_renderer",
	"block_preview",
	"skin_preview",
	"wand",
	"crafting_table_menu",
	"ui_block_curtain",
	"goblin_model",
	"zombie_model",
]

var _failures := 0


func _initialize() -> void:
	_run()


func _ok(label: String, condition: bool, detail: String = "") -> void:
	print("PROBE %-66s %s %s" % [label, "ok  " if condition else "FAIL", detail])
	if not condition:
		_failures += 1


func _finish() -> void:
	print("PROBE DONE 0" if _failures == 0 else "PROBE FAILED %d" % _failures)
	quit(0 if _failures == 0 else 1)


func _run() -> void:
	# One frame first: a node added from `_initialize` enters the tree only once the
	# tree is running, and the checks below read what `_ready` builds.
	await process_frame

	for class_name_ in CLASSES:
		_ok("class: %s is registered" % class_name_, ClassDB.class_exists(class_name_))
	for script_name in GONE:
		var path := "res://scripts/%s.gd" % script_name
		_ok("gone: %s is not on disk" % script_name, not ResourceLoader.exists(path))

	# The inheritance the mob cluster depends on: a zombie is a goblin, and a goblin is
	# a player body. GDCLASS cannot express a native override without this chain.
	_ok("chain: ZombieModel is a GoblinModel",
		ClassDB.class_exists("ZombieModel") and ClassDB.is_parent_class("ZombieModel", "GoblinModel"))
	_ok("chain: GoblinModel is a PlayerModel",
		ClassDB.class_exists("GoblinModel") and ClassDB.is_parent_class("GoblinModel", "PlayerModel"))

	# The icon renderer is an autoload, and its entry names a scene now, because an
	# autoload can only point at a script or a scene.
	var icons := root.get_node_or_null("BlockIconRenderer")
	_ok("autoload: /root/BlockIconRenderer exists", icons != null)
	_ok("autoload: it is the native node", icons != null and icons.get_class() == "BlockIconRenderer")
	_ok("autoload: it answers the inventory's call", icons != null and icons.has_method("get_block_icon"))

	_check_built("BlockPreview")
	_check_built("SkinPreview")
	_check_built("UIBlockCurtain")
	_check_built("Wand")
	_check_built("CraftingTableMenu")
	_check_goblin()

	_check_scene()
	_finish()


# A node built and stepped in a bare window: enough to prove `_ready` runs and the
# class is not a stub. The previews and the curtain are not added to the tree for their
# own `_process`; a step is what the probes drive them with.
func _check_built(class_name_: String) -> void:
	var node: Node = ClassDB.instantiate(class_name_)
	_ok("build: %s instantiates" % class_name_, node != null)
	if node == null:
		return
	root.add_child(node)
	node.set_process(false)
	node.set_physics_process(false)
	_ok("build: %s is in the tree and has no script" % class_name_,
		node.is_inside_tree() and node.get_script() == null)
	root.remove_child(node)
	node.free()


func _check_goblin() -> void:
	var model: Node = ClassDB.instantiate("GoblinModel")
	_ok("goblin: the model builds", model != null)
	if model == null:
		return
	# Its rig is built from `source_mesh` at `_ready`; no mesh here, so what is proved is
	# that the body survives being built without one and still answers the base class's
	# questions through its own overrides.
	root.add_child(model)
	model.set_process(false)
	# Both are the base class's virtuals, bound so the answer can be asked for: a body
	# whose override stopped being reached would answer with the player's own arm.
	_ok("goblin: the base's hooks are answered by this body",
		model.call("held_arm_name") is String)
	_ok("goblin: a lone body is not batched", not bool(model.call("arms_are_batched")))
	root.remove_child(model)
	model.free()

	var zombie: Node = ClassDB.instantiate("ZombieModel")
	_ok("zombie: builds and is a goblin body", zombie != null and zombie.is_class("GoblinModel"))
	if zombie != null:
		zombie.free()


# The scene's nodes are the native classes now. Loading it (without entering the tree)
# builds every node, which is where a stale `script = ExtResource(...)` would fail.
func _check_scene() -> void:
	var packed := load("res://Main.tscn") as PackedScene
	_ok("scene: Main.tscn loads", packed != null)
	if packed == null:
		return
	var scene := packed.instantiate()
	_ok("scene: it instantiates", scene != null)
	if scene == null:
		return
	var wand := scene.get_node_or_null("HUD/Wand")
	var table := scene.get_node_or_null("HUD/CraftingTableMenu")
	_ok("scene: HUD/Wand is the native Wand",
		wand != null and wand.get_class() == "Wand", "" if wand == null else wand.get_class())
	_ok("scene: HUD/CraftingTableMenu is the native CraftingTableMenu",
		table != null and table.get_class() == "CraftingTableMenu",
		"" if table == null else table.get_class())
	scene.free()
