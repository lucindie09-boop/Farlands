extends SceneTree
## The crosshair's drawn reticle, state by state, as a hash of the frame.
##
## Runs WINDOWED: `--headless` has the dummy renderer and no frame to read.
##
##   probes/run_probe_shot.sh probes/probe_crosshair_shot.gd
##
## It loads the real Main scene for the HUD node and the real PlayerController for
## the four menu flags, then hides everything except the crosshair and puts a black
## backing behind it, so the hash follows the reticle and nothing else. The
## contrast shader samples the screen texture, and over black that is fixed too.
##
## Each state sets the node's own properties, waits for the redraw, and hashes the
## 128-unit square around the centre of the screen. The values in EXPECTED were
## recorded from the GDScript original (scripts/crosshair.gd) and must be
## reproduced byte for byte by the native node.
##
## Exits non-zero on any mismatch.

const SIZE := Vector2i(1280, 720)
const REGION_HALF := 64

# name, properties to set, and whether a menu is open for this state.
const STATES := [
	{"name": "default", "props": {}},
	{"name": "plain", "props": {"cross_contrast": false}},
	{"name": "dot", "props": {"dot_enabled": true}},
	{"name": "dot_free", "props": {"dot_enabled": true, "cross_dot_collision": false, "cross_contrast": false}},
	{"name": "gap", "props": {"cross_spacing": 4.0, "cross_contrast": false}},
	{"name": "no_top", "props": {"top_line_enabled": false, "cross_contrast": false}},
	{"name": "long", "props": {"cross_length": 12.0, "cross_contrast": false}},
	{"name": "thick", "props": {"cross_thickness": 4.0, "cross_contrast": false}},
	{"name": "faint", "props": {"cross_opacity": 0.5, "cross_contrast": false}},
	{"name": "red", "props": {"cross_color": Color(1.0, 0.0, 0.0, 1.0), "cross_contrast": false}},
	{"name": "rot15", "props": {"cross_rotation": 15.0, "cross_contrast": false}},
	{"name": "rot45_dot", "props": {"cross_rotation": 45.0, "dot_enabled": true, "dot_rotation": 30.0,
		"cross_contrast": false}},
	{"name": "dot_only", "props": {"cross_enabled": false, "dot_enabled": true, "cross_contrast": false}},
	{"name": "empty", "props": {"cross_enabled": false, "dot_enabled": false}},
	{"name": "dot_big", "props": {"dot_enabled": true, "dot_size": 5.0, "dot_opacity": 0.5,
		"dot_color": Color(0.0, 0.0, 1.0, 1.0), "cross_contrast": false}},
	{"name": "marker_dot", "props": {"dot_enabled": true, "dot_contrast": true}},
	{"name": "blocked", "props": {}, "blocked": true},
]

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

# Recorded from scripts/crosshair.gd, in STATES order.
const EXPECTED := [
	3572821558,  # default: contrast marker mode, which is the shipped look
	2542872460,  # plain
	1644623725,  # dot
	1137974688,  # dot_free
	4036786743,  # gap
	2389569337,  # no_top
	2031011182,  # long
	2087395237,  # thick
	1764386753,  # faint
	1876838225,  # red
	1890283917,  # rot15
	99377883,    # rot45_dot
	1272664667,  # dot_only
	16559968,    # empty: the backing alone
	1058997576,  # dot_big
	526320907,   # marker_dot
	16559968,    # blocked: hidden, so the backing alone
	3572821558,  # size320x180: the same pixels on a smaller viewport
	3572821558,  # size1920x1080: and on a larger one — screen pixels, not UI
]


func _initialize() -> void:
	_run()


func _reset(node: Node) -> void:
	for key in DEFAULTS:
		node.set(key, DEFAULTS[key])


func _capture(size: Vector2i) -> int:
	var image: Image = root.get_texture().get_image()
	if image == null:
		return 0
	image.convert(Image.FORMAT_RGBA8)
	var half := mini(REGION_HALF, mini(size.x / 2 - 2, size.y / 2 - 2))
	var region := Rect2i(size / 2 - Vector2i(half, half), Vector2i(half * 2, half * 2))
	return hash(image.get_region(region).get_data())


func _run() -> void:
	DisplayServer.window_set_size(SIZE)
	var scene: PackedScene = load("res://Main.tscn")
	if scene == null:
		print("PROBE crosshair shot FAIL: Main.tscn missing")
		quit(1)
		return
	var main := scene.instantiate()
	root.add_child(main)
	for i in 2:
		await process_frame
	var hud := main.get_node_or_null("HUD")
	var node := main.get_node_or_null("HUD/Crosshair")
	var player := main.get_node_or_null("Player")
	if hud == null or node == null or player == null:
		print("PROBE crosshair shot FAIL: no HUD/Crosshair or Player")
		quit(1)
		return
	# Nothing but the reticle: the world, every other HUD child and the title
	# layer go away, and a black sheet sits behind the one node being hashed.
	# Everything outside the HUD stops processing as well as drawing: the title
	# layer re-flags `settings_open` every frame, and that flag hides the reticle.
	for child in main.get_children():
		if child == hud:
			continue
		(child as Node).process_mode = Node.PROCESS_MODE_DISABLED
		if child is CanvasItem:
			(child as CanvasItem).visible = false
	for child in hud.get_children():
		if child != node and child is CanvasItem:
			(child as CanvasItem).visible = false
	var backing := ColorRect.new()
	backing.name = "CrosshairBacking"
	backing.position = Vector2.ZERO
	backing.size = Vector2(SIZE)
	# Not black: the contrast marker mode is `abs(background - colour)`, which over
	# black is the colour itself and would hash identically to the plain reticle.
	backing.color = Color(0.15, 0.55, 0.85, 1.0)
	backing.mouse_filter = Control.MOUSE_FILTER_IGNORE
	hud.add_child(backing)
	hud.move_child(backing, 0)
	# The reticle follows the screen: the node has to cover it.
	(node as Control).set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	if player.has_method("set_settings_open"):
		player.call("set_settings_open", false)
	for i in 4:
		await process_frame

	var got: Array = []
	for state in STATES:
		_reset(node)
		for key in state["props"]:
			node.set(key, state["props"][key])
		var blocked: bool = bool(state.get("blocked", false))
		player.call("set_chat_open", blocked)
		for key2 in ["inventory", "settings", "table_menu"]:
			var setter := "set_%s_open" % key2
			if player.has_method(setter):
				player.call(setter, false)
		(node as CanvasItem).queue_redraw()
		for i in 3:
			await process_frame
		got.append(_capture(SIZE))
		print("PROBE crosshair shot %-14s hash=%d" % [state["name"], got[got.size() - 1]])
	player.call("set_chat_open", false)

	# The reticle is drawn in SCREEN pixels, so the two other sizes are their own
	# hashes rather than a scaled copy of the first.
	for size in [Vector2i(320, 180), Vector2i(1920, 1080)]:
		DisplayServer.window_set_size(size)
		for i in 6:
			await process_frame
		_reset(node)
		(node as CanvasItem).queue_redraw()
		for i in 3:
			await process_frame
		var h := _capture(size)
		got.append(h)
		print("PROBE crosshair shot size%dx%d hash=%d" % [size.x, size.y, h])

	var ok := got.size() == EXPECTED.size()
	if ok:
		for i in got.size():
			if int(got[i]) != int(EXPECTED[i]):
				ok = false
				print("PROBE crosshair shot MISMATCH %d got=%d expected=%d" % [i, got[i], EXPECTED[i]])
	print("PROBE crosshair shot result=%s hashes=%s" % ["ok" if ok else "MISMATCH", str(got)])
	quit(0 if ok else 1)
