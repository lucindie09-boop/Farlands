extends SceneTree
## The debug tools are no longer autoloads: `ToolLoader` makes each on first use.
## Four of them are native classes now, made with `memnew`; the goblin spawner is
## still a script (it is a body builder, not one of this extension's classes) and
## the lab is asked for as a script as well while its port is finished.
##
## The chunk-border overlay is the one with a key left (`toggle_chunk_borders`,
## pressed here the way the engine would); the lab and the pose clone are asked for
## by name, which is what the Tools page's button and the dummy's spawn egg do.
## Each must make exactly one node, in the tree, carrying its own class (or script),
## and a second ask must answer that node rather than make another.
##
##   probes/probe_tool_loader.gd

const NATIVE := {
	"pose_clone": &"PoseCloneDebug",
	"chunk_borders": &"ChunkBorders",
	"hitboxes": &"HitboxOverlay",
}
const SCRIPTED := {
	"liquid_lab": "res://scripts/liquid_texture_lab.gd",
}
const KEYED := "chunk_borders"
const KEY_ACTION := "toggle_chunk_borders"

var ok := true

func _initialize() -> void:
	_run()

func _check(condition: bool, message: String) -> void:
	if not condition:
		ok = false
	print("PROBE %s: %s" % ["ok" if condition else "FAIL", message])

func _right_native(tool: Node, klass: StringName, label: String) -> void:
	_check(is_instance_valid(tool) and tool.is_inside_tree(), "%s's node is in the tree" % label)
	_check(tool.get_script() == null and tool.is_class(klass),
		"%s's node is the native %s" % [label, klass])

func _right_scripted(tool: Node, path: String, label: String) -> void:
	_check(is_instance_valid(tool) and tool.is_inside_tree(), "%s's node is in the tree" % label)
	_check(tool.get_script() != null and tool.get_script().resource_path == path,
		"%s's node carries the right script" % label)

func _run() -> void:
	var loader := root.get_node_or_null("ToolLoader")
	_check(loader != null, "ToolLoader autoload is present")
	if loader == null:
		quit(1)
		return

	for tool_name in NATIVE:
		_check(not (loader.get("_created") as Dictionary).has(tool_name),
			"%s is not created before it is asked for" % tool_name)
		loader.call("open_tool", tool_name)
		await process_frame
		await process_frame
		var created: Dictionary = loader.get("_created")
		_check(created.has(tool_name), "%s was made by open_tool" % tool_name)
		if created.has(tool_name):
			_right_native(created[tool_name], NATIVE[tool_name], tool_name)
		_check(loader.call("open_tool", tool_name) == created.get(tool_name),
			"%s answers the same node twice, and makes no second one" % tool_name)

	for tool_name in SCRIPTED:
		loader.call("open_tool", tool_name)
		await process_frame
		await process_frame
		var created: Dictionary = loader.get("_created")
		_check(created.has(tool_name), "%s was made by open_tool" % tool_name)
		if created.has(tool_name):
			_right_scripted(created[tool_name], SCRIPTED[tool_name], tool_name)

	# The keyed tool: the engine's own press, which the loader hands over.
	Input.mouse_mode = Input.MOUSE_MODE_CAPTURED
	var event := InputEventAction.new()
	event.action = KEY_ACTION
	event.pressed = true
	Input.parse_input_event(event)
	await process_frame
	await process_frame
	var after_key: Dictionary = loader.get("_created")
	_check(after_key.has(KEYED), "%s spawned a node on its key" % KEYED)
	if after_key.has(KEYED):
		_right_native(after_key[KEYED], NATIVE[KEYED], KEYED)
	Input.parse_input_event(event)
	await process_frame
	_check((loader.get("_created") as Dictionary).size() == after_key.size(),
		"%s does not spawn twice" % KEYED)

	_check(loader.get_child_count() == NATIVE.size() + SCRIPTED.size(),
		"one node per tool under ToolLoader (%d)" % loader.get_child_count())
	quit(0 if ok else 1)
