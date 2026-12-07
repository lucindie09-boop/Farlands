extends SceneTree
## The crosshair's sixteen properties, as the settings file sees them.
##
## They are not an API, they are the schema: the settings menu keeps them in
## `crosshair_defaults_` (src/godot_bindings/settings_menu.cpp), saves them under
## `gui/<name>` and restores them by name. A rename, a retype or a moved default
## silently resets every player's reticle, so each one is checked three ways here —
## the name exists in the settings menu's own default list, the node's default
## matches it, and a written value reads back with the same type.
##
## It also checks that the preview card's static call is still bound with the
## eighteen arguments the card passes.
##
##   probes/run_probe_shot.sh probes/probe_crosshair_props.gd

# name: [default from the settings menu's `crosshair_defaults_`, Variant type]
const SCHEMA := {
	"cross_enabled": [true, TYPE_BOOL],
	"cross_length": [9.0, TYPE_FLOAT],
	"cross_thickness": [2.0, TYPE_FLOAT],
	"cross_spacing": [0.0, TYPE_FLOAT],
	"cross_opacity": [1.0, TYPE_FLOAT],
	"cross_color": [Color(1.0, 1.0, 1.0, 1.0), TYPE_COLOR],
	"top_line_enabled": [true, TYPE_BOOL],
	"cross_rotation": [0.0, TYPE_FLOAT],
	"cross_contrast": [true, TYPE_BOOL],
	"dot_enabled": [false, TYPE_BOOL],
	"dot_size": [3.0, TYPE_FLOAT],
	"dot_opacity": [1.0, TYPE_FLOAT],
	"dot_color": [Color(1.0, 1.0, 1.0, 1.0), TYPE_COLOR],
	"dot_rotation": [0.0, TYPE_FLOAT],
	"dot_contrast": [false, TYPE_BOOL],
	"cross_dot_collision": [true, TYPE_BOOL],
}

# A second value of each type, to prove the setter reaches the value the getter reads.
const DISTINCT := {
	"cross_enabled": false,
	"cross_length": 4.5,
	"cross_thickness": 3.0,
	"cross_spacing": 2.0,
	"cross_opacity": 0.25,
	"cross_color": Color(0.1, 0.2, 0.3, 0.44),
	"top_line_enabled": false,
	"cross_rotation": 33.0,
	"cross_contrast": false,
	"dot_enabled": true,
	"dot_size": 5.0,
	"dot_opacity": 0.75,
	"dot_color": Color(0.4, 0.5, 0.6, 0.88),
	"dot_rotation": 12.5,
	"dot_contrast": true,
	"cross_dot_collision": false,
}

var ok := true


func _fail(msg: String) -> void:
	ok = false
	print("PROBE FAIL: " + msg)


func _initialize() -> void:
	_run()


# The top-level argument count of the first `marker` call in `text`, so the preview
# card and the binding cannot drift apart: it is called positionally.
func _call_arity(text: String, marker: String) -> int:
	var at := text.find(marker)
	if at < 0:
		return -1
	var i := text.find("(", at)
	if i < 0:
		return -1
	var depth := 0
	var args := 1
	while i < text.length():
		var c := text[i]
		if c == "(" or c == "[" or c == "{":
			depth += 1
		elif c == ")" or c == "]" or c == "}":
			depth -= 1
			if depth == 0:
				return args
		elif c == "," and depth == 1:
			args += 1
		i += 1
	return -1


func _read(path: String) -> String:
	var file := FileAccess.open(path, FileAccess.READ)
	if file == null:
		return ""
	return file.get_as_text()


func _run() -> void:
	var scene: PackedScene = load("res://Main.tscn")
	if scene == null:
		_fail("Main.tscn missing")
		quit(1)
		return
	var main: Node = scene.instantiate()
	root.add_child(main)
	await process_frame
	var node := main.get_node_or_null("HUD/Crosshair")
	if node == null:
		_fail("no HUD/Crosshair")
		quit(1)
		return

	# The scene instantiates the native class, not a Control carrying a script.
	if node.get_class() != "Crosshair":
		_fail("HUD/Crosshair is a %s, not the native Crosshair" % node.get_class())
	if node.get_script() != null:
		_fail("HUD/Crosshair still carries a script")

	# A fresh instance, not the scene's: once a frame has run, the settings menu has
	# already written the player's saved `gui/*` values onto the HUD node — which is
	# the schema working, but not the built-in defaults this probe compares against.
	var fresh: Node = ClassDB.instantiate("Crosshair")
	if fresh == null:
		_fail("Crosshair cannot be instantiated from ClassDB")
		quit(1)
		return

	# The menu's default list is the C++ side now: the same 16 names seed
	# `crosshair_defaults_`, and the menu reads them back from the node on `_ready`.
	var menu_source := _read("res://src/godot_bindings/settings_menu.cpp")
	if menu_source.is_empty():
		_fail("src/godot_bindings/settings_menu.cpp is unreadable")

	var checked := 0
	for name in SCHEMA:
		var default_value: Variant = SCHEMA[name][0]
		var kind: int = SCHEMA[name][1]
		if not name in fresh:
			_fail("%s is not a property of the node" % name)
			continue
		var live: Variant = fresh.get(name)
		if typeof(live) != kind:
			_fail("%s is type %d, the settings file expects %d" % [name, typeof(live), kind])
			continue
		if live != default_value:
			_fail("%s defaults to %s, the settings menu says %s" % [name, str(live), str(default_value)])
		# The menu both reads and writes it, so both sides have to answer.
		if menu_source.find("crosshair_defaults_[\"%s\"]" % name) < 0:
			_fail("%s is missing from the settings menu's crosshair_defaults_" % name)
		fresh.set(name, DISTINCT[name])
		var back: Variant = fresh.get(name)
		if typeof(back) != kind:
			_fail("setting %s changed its type to %d" % [name, typeof(back)])
		elif back != DISTINCT[name]:
			_fail("%s did not keep what was set (%s)" % [name, str(back)])
		else:
			checked += 1
		fresh.set(name, default_value)
		if fresh.get(name) != default_value:
			_fail("%s did not go back to its default" % name)

	# The preview card draws itself through the node's static; it passes the same
	# eighteen values positionally, so a changed signature would break the card.
	var arity := -1
	for method in ClassDB.class_get_method_list("Crosshair"):
		if String(method["name"]) == "draw_crosshair":
			var args: Array = method["args"]
			arity = args.size()
	if arity < 0:
		_fail("draw_crosshair is not bound on Crosshair")
	elif arity != 18:
		_fail("draw_crosshair takes %d arguments, the card passes 18" % arity)
	else:
		# The card is the native `CrosshairPreview` now, so its call is in the extension's
		# own source: the same eighteen values, in the same order, still have to line up.
		var card_source := _read("res://src/godot_bindings/crosshair_preview.cpp")
		var passed := _call_arity(card_source, "Crosshair::draw_crosshair(")
		if passed != 18:
			_fail("CrosshairPreview calls draw_crosshair with %d arguments" % passed)
		else:
			print("PROBE crosshair props draw_crosshair bound with %d arguments, card passes %d" % [arity, passed])

	# And that the call is accepted for real: a card shaped like the preview's, drawn
	# once, setting a flag after the static returns. A rejected argument aborts the
	# function, so the flag stays false.
	var card_script := GDScript.new()
	card_script.source_code = """extends Control
var drew := false
func _draw():
	Crosshair.draw_crosshair(self, 40, 40, true, 2, 9, 0, Color.WHITE, 1.0, true, true, 3,
		Color.WHITE, 1.0, 15.0, 30.0, true, false)
	drew = true
"""
	if card_script.reload() != OK:
		_fail("the card's probe script did not compile")
	else:
		var card := Control.new()
		card.set_script(card_script)
		card.size = Vector2(128, 128)
		root.add_child(card)
		card.queue_redraw()
		for i in 3:
			await process_frame
		if not bool(card.get("drew")):
			_fail("the preview card's draw_crosshair call did not complete")
		else:
			print("PROBE crosshair props the card's static call draws")
		card.queue_free()

	fresh.free()
	print("PROBE crosshair props result=%s round-tripped=%d/%d" % ["ok" if ok else "FAIL", checked, SCHEMA.size()])
	quit(0 if ok else 1)
