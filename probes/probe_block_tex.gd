extends SceneTree
func _initialize() -> void:
	_run()
func _frames(n: int) -> void:
	for i in range(n):
		await process_frame
func _run() -> void:
	var main: Node = load("res://Main.tscn").instantiate()
	root.add_child(main)
	await _frames(60)
	var loader: Node = root.get_node_or_null("ToolLoader")
	if loader:
		loader.call("ensure_lazy_autoloads")
		await _frames(5)
	var bm: Node = root.get_node_or_null("BlockManager")
	if bm == null:
		print("PROBE: BlockManager absent")
		quit(1); return
	var img: Image = bm.call("get_image")
	var vals := []
	for y in range(0,16,4):
		for x in range(0,16,4):
			vals.append(img.get_pixel(x,y).r8)
	print("PROBE image ", img.get_width(), "x", img.get_height(), " px=", vals)
	var tex = bm.call("get_texture")
	if tex:
		var ti: Image = tex.get_image()
		var tv := []
		for y in range(0,16,4):
			for x in range(0,16,4):
				tv.append(ti.get_pixel(x,y).r8)
		print("PROBE texture ", ti.get_width(), "x", ti.get_height(), " px=", tv)
	else:
		print("PROBE texture null")
	quit(0)
