extends SceneTree
## The hotbar's drawn panel and held-item name, at a fixed inventory and frame.
##
## Runs WINDOWED: `--headless` has the dummy renderer and no frame to read.
##
##   probes/run_probe_shot.sh probes/probe_hotbar_shot.gd
##
## It loads the real Main scene for the icon renderer, the block registry and the
## fonts, then hides the scene's own bar and draws a second native Hotbar over a
## STUB player. The real PlayerController and the inventory file are never
## touched: the bar reads only the stub's nine ids, counts and selection.
##
## The hash is the RGBA8 bytes of the 364x44 panel region at 1,280x720 and GUI
## scale 2. It was recorded from the GDScript original and then from the native
## node, byte for byte: **3846896669** (the earlier 3182462759 was against the
## live world; this one is on a black backing, which removes the last room). The
## name band above it has its own native regression hash, **2606350468**. A
## paired render's saved name images matched, but the script is gone, so that
## hash is not a script comparison and cannot be regenerated from a clean tree.
##
## The probe removes BlockIconRenderer and clears BlockIconArt's cache, so every
## slot takes the block-texture fallback. That is deliberate: the renderer's
## isometric batch begins on a 3-second fallback timer and a fixed frame count
## cannot tell whether it has landed, which made earlier versions hash different
## icon pixels from run to run. The game's rendered-icon path is checked by the
## icon probes, not by this layout gate.
##
## Exits non-zero on a mismatch.

const SIZE := Vector2i(1280, 720)
const PANEL := Rect2i(458, 676, 364, 44)
const NAME_BAND := Rect2i(400, 600, 480, 76)
const EXPECTED_PANEL_HASH := 3846896669
const EXPECTED_NAME_HASH := 2606350468
const IDS := [1, 2, 3, 4, 5, 6, 7, 8, 1]
const COUNTS := [64, 3, 1, 0, 10, 2, 5, 1, 12]
const SELECTED := 2


class PlayerStub:
	extends Node
	var selected := SELECTED
	var ids := IDS
	var counts := COUNTS

	func get_selected_hotbar_slot() -> int:
		return selected

	func get_hotbar_slot_block_id(slot: int) -> int:
		return ids[slot]

	func get_hotbar_slot_count(slot: int) -> int:
		return counts[slot]


func _initialize() -> void:
	_run()


func _run() -> void:
	DisplayServer.window_set_size(SIZE)
	# Pin the icon path. BlockIconRenderer starts its isometric pre-render on a
	# 3-second fallback; a fixed frame count can land before or after that and
	# hash different pixels. The probe always uses the block-texture fallback,
	# and clears the static art cache so no earlier draw can seed it.
	var renderer := root.get_node_or_null("BlockIconRenderer")
	if renderer != null:
		renderer.free()
	var art_script: GDScript = load("res://scripts/block_icon_art.gd")
	art_script._cache.clear()
	var scene: PackedScene = load("res://Main.tscn")
	if scene == null:
		print("PROBE hotbar shot FAIL: Main.tscn missing")
		quit(1)
		return
	var main := scene.instantiate()
	root.add_child(main)
	for i in 2:
		await process_frame
	var hud := main.get_node_or_null("HUD")
	var scene_bar := hud.get_node_or_null("Hotbar") as Control if hud != null else null
	if hud == null or scene_bar == null:
		print("PROBE hotbar shot FAIL: no HUD/Hotbar")
		quit(1)
		return

	for child in main.get_children():
		if child == hud:
			continue
		if child is WorldEnvironment:
			child.environment = null
		elif child is CanvasItem or child is Node3D:
			child.visible = false
	for child in hud.get_children():
		if child == scene_bar:
			continue
		if child is CanvasItem:
			child.visible = false
		elif child is Node:
			child.process_mode = Node.PROCESS_MODE_DISABLED
	scene_bar.visible = false

	# BlockTextures can cache a null while the texture pack is still resolving.
	# Wait for every id this probe draws, then clear BlockIconArt's static cache
	# so the scene bar's first-draw entries cannot survive as plain rectangles.
	for i in 300:
		var ready := true
		for block_id in [1, 2, 3, 4, 5, 6, 7, 8]:
			if BlockTextures.get_texture(block_id) == null:
				ready = false
				break
		if ready:
			break
		await process_frame
	art_script._cache.clear()

	# Both regions are hashed against black: the world behind a transparent
	# icon corner or rounded panel edge would otherwise move the hash with the
	# frame, not with the bar.
	var panel_backing := ColorRect.new()
	panel_backing.name = "PanelBacking"
	panel_backing.position = Vector2(PANEL.position)
	panel_backing.size = Vector2(PANEL.size)
	panel_backing.color = Color.BLACK
	panel_backing.mouse_filter = Control.MOUSE_FILTER_IGNORE
	hud.add_child(panel_backing)
	var name_backing := ColorRect.new()
	name_backing.name = "NameBacking"
	name_backing.position = Vector2(NAME_BAND.position)
	name_backing.size = Vector2(NAME_BAND.size)
	name_backing.color = Color.BLACK
	name_backing.mouse_filter = Control.MOUSE_FILTER_IGNORE
	hud.add_child(name_backing)

	var stub := PlayerStub.new()
	stub.name = "HotbarProbePlayer"
	main.add_child(stub)
	var bar: Control = ClassDB.instantiate("Hotbar")
	bar.name = "ProbeHotbar"
	hud.add_child(bar)
	bar.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
	for i in 2:
		await process_frame
	bar.set("player_controller", stub)

	var ui_scale := root.get_node_or_null("UIScale")
	if ui_scale != null:
		ui_scale.call("set_scale", 2.0)
	bar.call("_announce_selection", SELECTED)
	bar.queue_redraw()
	for i in 40:
		await process_frame

	var image: Image = root.get_texture().get_image()
	if image == null:
		print("PROBE hotbar shot FAIL: no frame")
		quit(1)
		return
	image.convert(Image.FORMAT_RGBA8)
	var panel_image := image.get_region(PANEL)
	var panel_hash := hash(panel_image.get_data())
	var name_image := image.get_region(NAME_BAND)
	var name_hash := hash(name_image.get_data())
	DirAccess.make_dir_recursive_absolute("user://hotbar_shots")
	panel_image.save_png("user://hotbar_shots/hotbar_panel.png")
	name_image.save_png("user://hotbar_shots/hotbar_name.png")
	print("PROBE hotbar shot size=%s panel_hash=%d name_hash=%d panel_expected=%d name_expected=%d"
		% [bar.size, panel_hash, name_hash, EXPECTED_PANEL_HASH, EXPECTED_NAME_HASH])
	quit(0 if panel_hash == EXPECTED_PANEL_HASH and name_hash == EXPECTED_NAME_HASH else 1)
