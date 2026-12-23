extends SceneTree
## Rotates the block maker's cube ~180 degrees and screenshots it, so the faces
## the default view never shows (the fill-light-only sides) can be measured.
## Run: probes/run_probe.sh probes/probe_block_cube_rot.gd

const OUT := "user://tools_shots"


func _initialize() -> void:
	_run()


func _frames(count: int) -> void:
	for i in range(count):
		await process_frame


func _motion(rel_x: float, pos: Vector2) -> void:
	var e := InputEventMouseMotion.new()
	e.relative = Vector2(rel_x, 0)
	e.position = pos
	Input.parse_input_event(e)


func _run() -> void:
	DirAccess.make_dir_recursive_absolute(OUT)
	var main: Node3D = load("res://Main.tscn").instantiate()
	root.add_child(main)
	await _frames(60)

	var menu: Control = main.get_node("HUD/SettingsMenu")
	menu.call("_open")
	menu.call("open_tools_page")
	await _frames(10)
	menu.call("_show_page", "block_maker")
	await _frames(10)

	var img0: Image = root.get_texture().get_image()
	img0.save_png("%s/block_maker.png" % OUT)
	print("PROBE shot block_maker %dx%d" % [img0.get_width(), img0.get_height()])

	# Press on empty preview space (top-left of the 400x360 box, off the cube),
	# then drag right: yaw_ -= dx * 0.35, so +520 px of drag turns ~182 degrees.
	var press := InputEventMouseButton.new()
	press.button_index = MOUSE_BUTTON_LEFT
	press.pressed = true
	press.position = Vector2(420, 190)
	press.global_position = Vector2(420, 190)
	Input.parse_input_event(press)
	await _frames(2)
	var pos := Vector2(420, 190)
	for i in 26:
		pos.x += 20
		_motion(20.0, pos)
		await _frames(1)
	var release := InputEventMouseButton.new()
	release.button_index = MOUSE_BUTTON_LEFT
	release.pressed = false
	release.position = pos
	release.global_position = pos
	Input.parse_input_event(release)
	await _frames(15)

	var img: Image = root.get_texture().get_image()
	img.save_png("%s/block_maker_rot.png" % OUT)
	print("PROBE shot block_maker_rot %dx%d" % [img.get_width(), img.get_height()])
	quit(0)
