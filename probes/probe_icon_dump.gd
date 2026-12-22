extends SceneTree
## Loads the real game (Main.tscn) so the BlockIconRenderer's SubViewport actually
## renders, then dumps its 192x192 icon captures for alpha-carrying blocks to
## user://icon_<id>.png for comparison with V1's lit-quad icons.
##
##   godot --path <project> --script res://probes/probe_icon_dump.gd

const IDS := [1, 2, 3, 8, 9, 18, 41, 131, 146, 147, 149, 158, 176]
var elapsed := 0.0
var dumped := false

func _initialize() -> void:
	root.add_child((load("res://Main.tscn") as PackedScene).instantiate())
	var main: Node = root.get_child(root.get_child_count() - 1)
	current_scene = main

func _process(delta: float) -> bool:
	elapsed += delta
	if elapsed > 18.0 and not dumped:
		dumped = true
		var r := root.get_node_or_null("/root/BlockIconRenderer")
		if r == null:
			print("PROBE FAIL: no BlockIconRenderer autoload")
			return true
		print("PROBE started=%s count=%s" % [r.call("is_started"), r.call("get_icon_count")])
		for id in IDS:
			var icon: Variant = r.call("get_block_icon", id)
			if icon == null or not (icon is Texture2D):
				print("PROBE icon %d: none yet" % id)
				continue
			var img: Image = (icon as Texture2D).get_image()
			var err := img.save_png("user://icon_%d.png" % id)
			var px := img.get_pixel(96, 96)
			print("PROBE icon %d: %dx%d save=%d centre=%s" % [id, img.get_width(), img.get_height(), err, str(px)])
	if elapsed > 24.0:
		return true
	return false
