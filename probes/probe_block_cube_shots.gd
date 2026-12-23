extends SceneTree
## Screenshots of the block maker's cube at two yaws, with the lazy BlockManager
## autoload ensured first so the preview binds the real texture.
## Run: probes/run_probe_shot.sh probes/probe_block_cube_shots.gd

const OUT := "user://tools_shots"


func _initialize() -> void:
	_run()


func _frames(count: int) -> void:
	for i in range(count):
		await process_frame


func _shot(name: String) -> void:
	var img: Image = root.get_texture().get_image()
	img.save_png("%s/%s.png" % [OUT, name])
	print("PROBE shot %s" % name)


func _drag(dx_total: float) -> void:
	var press := InputEventMouseButton.new()
	press.button_index = MOUSE_BUTTON_LEFT
	press.pressed = true
	press.position = Vector2(420, 190)
	press.global_position = Vector2(420, 190)
	Input.parse_input_event(press)
	await _frames(2)
	var pos := Vector2(420, 190)
	var steps := int(abs(dx_total) / 20.0)
	var dir := 20.0 if dx_total > 0 else -20.0
	for i in steps:
		pos.x += dir
		var e := InputEventMouseMotion.new()
		e.relative = Vector2(dir, 0)
		e.position = pos
		Input.parse_input_event(e)
		await _frames(1)
	var release := InputEventMouseButton.new()
	release.button_index = MOUSE_BUTTON_LEFT
	release.pressed = false
	release.position = pos
	release.global_position = pos
	Input.parse_input_event(release)
	await _frames(15)


func _run() -> void:
	DirAccess.make_dir_recursive_absolute(OUT)
	var main: Node3D = load("res://Main.tscn").instantiate()
	root.add_child(main)
	await _frames(60)
	var loader: Node = root.get_node_or_null("ToolLoader")
	if loader:
		loader.call("ensure_lazy_autoloads")
		await _frames(10)
	var menu: Control = main.get_node("HUD/SettingsMenu")
	menu.call("_open")
	menu.call("open_tools_page")
	await _frames(10)
	menu.call("_show_page", "block_maker")
	await _frames(15)
	await _shot("cube_default")
	# yaw_ -= dx*0.35 per px; +520 px turns ~182 deg.
	await _drag(520.0)
	await _shot("cube_rot")
	quit(0)
