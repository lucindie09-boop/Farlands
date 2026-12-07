extends SceneTree
## The two HUD helpers the native hotbar used to load by path and call through
## `Object::call`: what an item is called on screen, and the pixels an icon comes
## apart into.
##
## Every value in EXPECTED was recorded from the GDScript originals
## (scripts/item_names.gd, scripts/block_icon_art.gd) before they were deleted, with
## the same Main scene loaded, so the native classes have to answer word for word and
## byte for byte: the held-item label and the inventory's tooltip must agree, and a
## spent stack must shatter into the same pixels from any surface.
##
##   probes/run_probe_shot.sh probes/probe_hud_helpers.gd
##
## Windowed because BlockIconRenderer's isometric icons are what the pixels are read
## from, and it is a drawing node.

const IDS := [0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 20, 40, 60, 100, 250, 999, -3]

# id -> what the GDScript helper answered. "" is "no such item".
const NAMES := {
	0: "",
	1: "Stone",
	2: "Dirt",
	3: "Grass",
	4: "Sand",
	5: "Surface Water",
	6: "Water",
	7: "Oak Log",
	8: "Leaves",
	9: "Bedrock",
	10: "Mud",
	20: "Cactus",
	40: "Gold Ore",
	60: "Stone Wall W",
	100: "Holly Slab Top",
	250: "Block 250",
	999: "Block 999",
	-3: "",
}

const TITLES := [
	["oak planks", "Oak Planks"],
	["stone", "Stone"],
	["", ""],
	["a  b", "A B"],
	["torch_blue", "Torch_blue"],
	["AIR", "AIR"],
]

# id -> [mask hash, colours hash] of its 16x16 icon, as hash() of the packed arrays.
const PIXELS := {
	1: [2235699611, 3351209929],
	2: [2235699611, 241962509],
	3: [2235699611, 4035835268],
	5: [2235699611, 329787739],
	8: [2235699611, 3598575892],
	20: [2235699611, 1216888292],
	60: [2235699611, 3351209929],
	100: [2235699611, 453563107],
}

# slot, scale, and where the art's box lands.
const ICON_RECTS := [
	[Rect2(10, 20, 40, 30), 2.0, Rect2(14, 19, 32, 32)],
	[Rect2(0, 0, 16, 16), 1.0, Rect2(0, 0, 16, 16)],
	[Rect2(3.5, 7.5, 39.0, 21.0), 1.5, Rect2(11, 6, 24, 24)],
]

var ok := true


func _fail(msg: String) -> void:
	ok = false
	print("PROBE FAIL: " + msg)


func _initialize() -> void:
	_run()


func _run() -> void:
	var scene: PackedScene = load("res://Main.tscn")
	if scene == null:
		_fail("Main.tscn missing")
		quit(1)
		return
	var main: Node = scene.instantiate()
	root.add_child(main)
	for i in 2:
		await process_frame

	for id in IDS:
		var got := String(ItemNames.display_name(main, id))
		var want: String = NAMES[id]
		if got != want:
			_fail("name of id %d is [%s], the script answered [%s]" % [id, got, want])
	print("PROBE hud helpers names %d checked" % IDS.size())

	for pair in TITLES:
		var got := String(ItemNames.title_case(pair[0]))
		if got != pair[1]:
			_fail("title_case([%s]) is [%s], the script answered [%s]" % [pair[0], got, pair[1]])
	print("PROBE hud helpers titles %d checked" % TITLES.size())

	for id in PIXELS:
		var pixels: Dictionary = BlockIconArt.pixels(id)
		var mask := hash(pixels["mask"])
		var colours := hash(pixels["colours"])
		var want: Array = PIXELS[id]
		if pixels["art"] != Vector2i(16, 16):
			_fail("icon of id %d is on a %s grid, not 16x16" % [id, str(pixels["art"])])
		if mask != want[0] or colours != want[1]:
			_fail("icon of id %d hashes mask=%d colours=%d, the script answered %d/%d" %
				[id, mask, colours, want[0], want[1]])
	print("PROBE hud helpers pixels %d checked" % PIXELS.size())

	for entry in ICON_RECTS:
		var got: Rect2 = BlockIconArt.icon_rect(entry[0], entry[1])
		if got != entry[2]:
			_fail("icon_rect(%s, %s) is %s, the script answered %s" %
				[str(entry[0]), str(entry[1]), str(got), str(entry[2])])
	print("PROBE hud helpers icon rects %d checked" % ICON_RECTS.size())

	# The node that used to load both scripts by path is still here, and its own probe
	# (probe_hotbar_shot.gd) hashes the held-item label it draws and the icons in its
	# slots — that is the other half of this port.
	if main.get_node_or_null("HUD/Hotbar") == null:
		_fail("no HUD/Hotbar: the caller of both helpers is missing")
	else:
		print("PROBE hud helpers HUD/Hotbar is present")

	print("PROBE hud helpers result=%s" % ["ok" if ok else "FAIL"])
	quit(0 if ok else 1)
