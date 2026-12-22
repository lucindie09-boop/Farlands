extends SceneTree
## Screenshots of the Tools page and the three makers it opens, so V1's
## `--tools-page` / `--skin-maker` / `--block-maker` / `--liquid-lab` shots can be
## compared against the real pages rather than described.
##
## Run: probes/run_probe.sh probes/probe_tools_shots.gd
## Output: user://tools_shots/<name>.png

const OUT := "user://tools_shots"

func _initialize() -> void:
	_run()

func _shot(name: String) -> void:
	var img: Image = root.get_texture().get_image()
	img.save_png("%s/%s.png" % [OUT, name])
	print("PROBE shot %s %dx%d" % [name, img.get_width(), img.get_height()])

func _frames(count: int) -> void:
	for i in range(count):
		await process_frame

func _run() -> void:
	DirAccess.make_dir_recursive_absolute(OUT)
	var main: Node3D = load("res://Main.tscn").instantiate()
	root.add_child(main)
	await _frames(60)

	var menu: Control = main.get_node("HUD/SettingsMenu")
	menu.call("_open")
	menu.call("open_tools_page")
	await _frames(10)
	_shot("tools")

	menu.call("_show_page", "skin_maker")
	await _frames(10)
	_shot("skin_maker")

	menu.call("_show_page", "block_maker")
	await _frames(10)
	_shot("block_maker")

	# The lab is its own overlay, not a page: the menu closes and ToolLoader makes it.
	var loader: Node = root.get_node_or_null("ToolLoader")
	if loader != null:
		menu.call("_close")
		loader.call("open_tool", "liquid_lab")
		await _frames(20)
		_shot("liquid_lab")
	else:
		print("PROBE FAIL: no ToolLoader autoload")

	print("PROBE done")
	quit(0)
