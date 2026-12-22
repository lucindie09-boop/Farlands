extends SceneTree
## One screenshot of the pause menu's settings page, for chrome comparison with V1.
const OUT := "user://tools_shots"
func _initialize() -> void:
	DirAccess.make_dir_recursive_absolute(OUT)
	var main: Node3D = load("res://Main.tscn").instantiate()
	root.add_child(main)
	for i in range(60):
		await process_frame
	var menu: Control = main.get_node("HUD/SettingsMenu")
	menu.call("_open")
	menu.call("_show_page", "settings")
	for i in range(10):
		await process_frame
	var img: Image = root.get_texture().get_image()
	img.save_png("%s/settings.png" % OUT)
	print("PROBE shot settings")
	quit(0)
