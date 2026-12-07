extends SceneTree
## The native crosshair's redraw gate.
##
## The script redrew only when the drawn state moved: a hash of the size, the four
## menu flags and all sixteen settings decided it (`_draw_signature`). The port kept
## that gate term for term, so this probe checks the property that matters — a still
## reticle queues nothing, and a change queues exactly one redraw, not one per frame.
##
##   probes/run_probe_shot.sh probes/probe_crosshair_gate.gd
##
## The frame body is driven by hand (`step`) with the node's own processing off, so
## the count is the probe's and not the engine's.

const DEFAULTS := {
	"cross_enabled": true,
	"cross_length": 9.0,
	"cross_thickness": 2.0,
	"cross_spacing": 0.0,
	"cross_opacity": 1.0,
	"cross_color": Color(1.0, 1.0, 1.0, 1.0),
	"top_line_enabled": true,
	"cross_rotation": 0.0,
	"cross_contrast": true,
	"dot_enabled": false,
	"dot_size": 3.0,
	"dot_opacity": 1.0,
	"dot_color": Color(1.0, 1.0, 1.0, 1.0),
	"dot_rotation": 0.0,
	"dot_contrast": false,
	"cross_dot_collision": true,
}

var ok := true


func _fail(msg: String) -> void:
	ok = false
	print("PROBE FAIL: " + msg)


func _initialize() -> void:
	_run()


func _count(node: Node) -> int:
	return int(node.call("get_redraw_count"))


func _step(node: Node, times: int) -> int:
	var start := _count(node)
	for i in times:
		node.call("step", 0.016)
	return _count(node) - start


func _expect(label: String, got: int, want: int) -> void:
	if got == want:
		print("PROBE crosshair gate %-32s %d redraw(s)" % [label, got])
	else:
		_fail("%s: %d redraw(s), expected %d" % [label, got, want])


func _run() -> void:
	DisplayServer.window_set_size(Vector2i(1280, 720))
	var scene: PackedScene = load("res://Main.tscn")
	if scene == null:
		_fail("Main.tscn missing")
		quit(1)
		return
	var main: Node = scene.instantiate()
	root.add_child(main)
	for i in 2:
		await process_frame
	var hud := main.get_node_or_null("HUD")
	var node := main.get_node_or_null("HUD/Crosshair")
	var player := main.get_node_or_null("Player")
	if hud == null or node == null or player == null:
		_fail("no HUD/Crosshair or Player")
		quit(1)
		return
	# Nothing else runs a frame: the title layer re-flags `settings_open` every frame
	# while it is up, which would move the flag the gate is meant to watch.
	for child in main.get_children():
		if child != hud:
			(child as Node).process_mode = Node.PROCESS_MODE_DISABLED
	for child in hud.get_children():
		if child != node:
			(child as Node).process_mode = Node.PROCESS_MODE_DISABLED
	for i in 3:
		await process_frame
	for flag in ["chat", "inventory", "settings", "table_menu"]:
		player.call("set_%s_open" % flag, false)
	node.set_process(false)
	for key in DEFAULTS:
		node.set(key, DEFAULTS[key])
	node.call("step", 0.016)

	_expect("a still reticle, 30 frames", _step(node, 30), 0)
	node.set("cross_length", 6.0)
	_expect("one length change", _step(node, 1), 1)
	_expect("then 20 still frames", _step(node, 20), 0)
	node.set("cross_length", 6.0)
	_expect("setting the same value again", _step(node, 1), 0)
	node.set("cross_color", Color(1.0, 0.0, 0.0, 1.0))
	_expect("one colour change", _step(node, 1), 1)
	node.set("dot_enabled", true)
	_expect("the dot coming on", _step(node, 1), 1)
	_expect("a still reticle with a dot", _step(node, 10), 0)

	# The menu flags are part of the hash, so opening one is a redraw even though the
	# reticle is about to be hidden — that is what makes it come back on the frame the
	# menu closes.
	player.call("set_settings_open", true)
	_expect("a menu opening", _step(node, 1), 1)
	if not bool(node.call("is_blocked")):
		_fail("the node does not report itself blocked with the menu up")
	else:
		print("PROBE crosshair gate blocked while the menu is up")
	_expect("a hidden reticle, 10 frames", _step(node, 10), 0)
	player.call("set_settings_open", false)
	_expect("the menu closing", _step(node, 1), 1)
	player.call("set_chat_open", true)
	_expect("the chat opening", _step(node, 1), 1)
	player.call("set_chat_open", false)
	_expect("the chat closing", _step(node, 1), 1)

	print("PROBE crosshair gate result=%s redraws=%d" % ["ok" if ok else "FAIL", _count(node)])
	quit(0 if ok else 1)
