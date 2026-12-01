extends SceneTree
## The hotbar's drawn panel, at a fixed inventory and a fixed frame.
##
## Runs WINDOWED: `--headless` has the dummy renderer and no frame to read.
##
##   probes/run_probe_shot.sh probes/probe_hotbar_shot.gd
##
## Loads the real Main scene, fills all nine slots with a known inventory, selects
## slot 2 (grass), and hides everything except the bar and the black frame behind
## it. The hash is the RGBA8 bytes of the 364x44 panel region at 1,280x720 and GUI
## scale 2. It was recorded from the GDScript original and then from the native
## node, byte for byte: **3182462759**.
##
## Forty frames is not padding. `BlockIconArt.texture` asks the icon renderer for
## its isometric renders, and before it has settled the same inventory draws
## different icon pixels from run to run; at forty frames both nodes are stable.
##
## The probe puts the player's hotbar back the way it found it before quitting:
## the player writes the inventory at exit.
##
## Exits non-zero on a mismatch.

const SIZE := Vector2i(1280, 720)
const PANEL := Rect2i(458, 676, 364, 44)
const EXPECTED_HASH := 3182462759
const IDS := [1, 2, 3, 4, 5, 6, 7, 8, 1]
const COUNTS := [64, 3, 1, 0, 10, 2, 5, 1, 12]
const SELECTED := 2


func _initialize() -> void:
	_run()


func _run() -> void:
	DisplayServer.window_set_size(SIZE)
	var scene: PackedScene = load("res://Main.tscn")
	if scene == null:
		print("PROBE hotbar shot FAIL: Main.tscn missing")
		quit(1)
		return
	var main := scene.instantiate()
	root.add_child(main)
	for i in 2:
		await process_frame
	var player := main.get_node_or_null("Player")
	var hud := main.get_node_or_null("HUD")
	var hotbar := hud.get_node_or_null("Hotbar") as Control if hud != null else null
	if player == null or hotbar == null:
		print("PROBE hotbar shot FAIL: no Player or HUD/Hotbar")
		quit(1)
		return

	var saved: Array = []
	for i in 9:
		saved.append([player.get_hotbar_slot_block_id(i), player.get_hotbar_slot_count(i)])
	var saved_selected: int = player.get_selected_hotbar_slot()

	for child in main.get_children():
		if child == hud:
			continue
		if child is WorldEnvironment:
			child.environment = null
		elif child is CanvasItem or child is Node3D:
			child.visible = false
	for child in hud.get_children():
		if child == hotbar:
			continue
		if child is CanvasItem:
			child.visible = false
		elif child is Node:
			child.process_mode = Node.PROCESS_MODE_DISABLED

	var ui_scale := root.get_node_or_null("UIScale")
	if ui_scale != null:
		ui_scale.call("set_scale", 2.0)
	for i in 9:
		player.set_hotbar_slot(i, IDS[i], COUNTS[i])
	player.select_hotbar_slot(SELECTED)
	hotbar.call("_announce_selection", SELECTED)
	hotbar.queue_redraw()
	for i in 40:
		await process_frame

	var image: Image = root.get_texture().get_image()
	if image == null:
		print("PROBE hotbar shot FAIL: no frame")
		quit(1)
		return
	image.convert(Image.FORMAT_RGBA8)
	var bar_image := image.get_region(PANEL)
	var image_hash := hash(bar_image.get_data())
	DirAccess.make_dir_recursive_absolute("user://hotbar_shots")
	bar_image.save_png("user://hotbar_shots/hotbar.png")
	print("PROBE hotbar shot %dx%d hash=%d (expected %d)"
		% [bar_image.get_width(), bar_image.get_height(), image_hash, EXPECTED_HASH])

	# Leave the player's own inventory alone: the player writes it at exit.
	for i in 9:
		player.set_hotbar_slot(i, saved[i][0], saved[i][1])
	player.select_hotbar_slot(saved_selected)
	quit(0 if image_hash == EXPECTED_HASH else 1)
