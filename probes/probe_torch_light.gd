extends SceneTree
## Headless check that a torch moves the block light, and that breaking it puts the
## light back where it was.
##
## The item -> block -> item path is `probe_torch_place.gd`'s job. What changed under
## it is the light: the propagator now speaks an interface (`LightRemeshTarget`)
## instead of holding the mesh manager, so a world edit still has to reach the light
## array and come back out of `ChunkManager::get_light_at`. This writes the torch
## block straight through `set_block` -- the same map write a placement makes -- and
## samples the light on both sides of it.
##
## Light spreads over frames through the streaming updater, so each sample waits for
## the total to stop changing rather than for a frame count.
##
## Run (restores the world it edits):
##   godot --headless --path . -s probes/probe_torch_light.gd

var main: Node3D
var cm: Node
var ok := true

func _fail(msg: String) -> void:
	ok = false
	print("PROBE FAIL: " + msg)

func _initialize() -> void:
	_run()

## Sum of the four light channels over a set of cells, through the same accessor
## the game's item lighting uses.
func _light_total(cells: Array) -> float:
	var total := 0.0
	for c in cells:
		var l: Vector4 = cm.get_light_at(c.x, c.y, c.z)
		total += l.x + l.y + l.z
	return total

## Wait until the sampled light stops moving, then return the total.
func _settle(cells: Array) -> float:
	var last := -1.0
	for i in 240:
		await process_frame
		var total := _light_total(cells)
		if is_equal_approx(total, last):
			return total
		last = total
	return last

func _run() -> void:
	var scene: PackedScene = load("res://Main.tscn")
	if scene == null:
		_fail("Main.tscn missing")
		quit(1)
		return
	main = scene.instantiate()
	root.add_child(main)
	await process_frame
	await process_frame
	await process_frame

	cm = main.get_node_or_null("ChunkManager")
	if cm == null:
		_fail("ChunkManager missing")
		quit(1)
		return

	var torch := BlockTextures.get_block_id_by_name("light_torch")
	if torch <= 0:
		_fail("no light_torch block in the registry")
		quit(1)
		return

	# A column near the spawn: first solid block from above, so the torch stands on
	# the ground in open air rather than inside terrain.
	var x := 0
	var z := 0
	var ground_y := -1
	for y in range(320, 0, -1):
		if cm.get_block(x, y, z) != 0:
			ground_y = y
			break
	if ground_y < 0:
		_fail("no solid ground under (%d, %d)" % [x, z])
		quit(1)
		return
	var cell := Vector3i(x, ground_y + 2, z)
	if cm.get_block(cell.x, cell.y, cell.z) != 0:
		_fail("the cell above the ground at %s is not air" % [cell])
		quit(1)
		return
	print("probe: ground at y=%d, torch cell %s, block id %d" % [ground_y, cell, torch])

	# The torch itself, the air above it, and a cell two blocks to the side: if the
	# light reaches only the torch's own cell the propagation is not running.
	var samples := [
		cell,
		Vector3i(cell.x, cell.y + 1, cell.z),
		Vector3i(cell.x + 2, cell.y, cell.z),
	]

	# Before: whatever the spawn already has. It is NOT zero -- the player carries a
	# light, so the cell is lit before the torch exists. That is why the check below
	# is a rise and a return to this exact number, not "dark then lit".
	var before := await _settle(samples)
	var before_torch: Vector4 = cm.get_light_at(cell.x, cell.y, cell.z)
	print("probe: before place, block light at the cell %.3f (r=%.3f) -- the spawn's own light" % [before, before_torch.x])

	# Place.
	cm.set_block(cell.x, cell.y, cell.z, torch)
	if cm.get_block(cell.x, cell.y, cell.z) != torch:
		_fail("the torch did not land at %s" % [cell])
		quit(1)
		return
	var placed := await _settle(samples)
	var at_torch: Vector4 = cm.get_light_at(cell.x, cell.y, cell.z)
	var above: Vector4 = cm.get_light_at(cell.x, cell.y + 1, cell.z)
	var beside: Vector4 = cm.get_light_at(cell.x + 2, cell.y, cell.z)
	print("probe: after place, block light %.3f total; at torch r=%.3f, above r=%.3f, two away r=%.3f"
		% [placed, at_torch.x, above.x, beside.x])
	if placed <= before + 0.01:
		_fail("placing the torch did not raise the light: %.3f before, %.3f after" % [before, placed])
	if at_torch.x <= before_torch.x:
		_fail("the torch's own cell is no brighter than it was empty (%.3f -> %.3f)"
			% [before_torch.x, at_torch.x])
	if above.x <= 0.001:
		_fail("the torch's light did not reach the cell above it")
	if beside.x <= 0.001:
		_fail("the torch's light did not reach two blocks away")
	if beside.x >= at_torch.x:
		_fail("light two blocks away (%.3f) is not dimmer than at the torch (%.3f)"
			% [beside.x, at_torch.x])

	# Break: the world edit that removes it must take the light with it.
	cm.set_block(cell.x, cell.y, cell.z, 0)
	if cm.get_block(cell.x, cell.y, cell.z) != 0:
		_fail("the torch survived the break at %s" % [cell])
		quit(1)
		return
	var after := await _settle(samples)
	var after_torch: Vector4 = cm.get_light_at(cell.x, cell.y, cell.z)
	print("probe: after break, block light %.3f total; at the empty cell r=%.3f" % [after, after_torch.x])
	if after_torch.x > 0.001:
		_fail("the block light at the broken cell is still %.3f" % after_torch.x)
	if absf(after - before) > 0.01:
		_fail("light did not return to where it started: %.3f before, %.3f after" % [before, after])

	if ok:
		print("PROBE PASS: the torch lit %s and breaking it restored the light" % [cell])
	else:
		print("PROBE FAIL: see the lines above")
	quit(0 if ok else 1)
