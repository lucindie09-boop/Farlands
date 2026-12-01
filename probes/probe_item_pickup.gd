extends SceneTree
## The half of the dropped-item node no other probe walks: the player taking a pile,
## the flight to the chest, and an item that lies there until its time is up.
##
## `src/godot_bindings/dropped_items*.cpp` rewritten this path from
## scripts/dropped_items.gd, and every other probe stands its bodies 3 cells away
## precisely so the pickup rule cannot fire. What is pinned here:
##
##   * a pile within the pickup radius, past PICKUP_DELAY, leaves `_items` and its
##     count lands in the inventory (the write only follows can_add_block);
##   * a flight exists in `_collecting` for the frame it was taken and its node is
##     freed at the end of COLLECT_TIME, so nothing is left in the world;
##   * a pile OLDER than LIFETIME is gone from `_items` and its node freed, and one
##     that is young stays.
##
## Run: Godot --headless --path . --script res://probes/probe_item_pickup.gd

const BLOCK := 1
const COUNT := 3
const PICKUP_WAIT := 3.0
const OVERDUE_WAIT := 2.0

var ok := true
var main: Node
var player: Node3D
var dropped: Node


func _fail(msg: String) -> void:
	ok = false
	print("PROBE FAIL: " + msg)


func _now() -> float:
	return float(Time.get_ticks_usec()) / 1_000_000.0


func _wait(seconds: float) -> void:
	var until := _now() + seconds
	while _now() < until:
		await process_frame


func _slot_total(block_id: int) -> int:
	var total := 0
	for slot in 12:
		if player.get_hotbar_slot_block_id(slot) == block_id:
			total += player.get_hotbar_slot_count(slot)
	for slot in 24:
		if player.get_inventory_slot_block_id(slot) == block_id:
			total += player.get_inventory_slot_count(slot)
	return total


func _initialize() -> void:
	_run()


func _run() -> void:
	var scene: PackedScene = load("res://Main.tscn")
	if scene == null:
		_fail("no Main.tscn")
		quit(1)
		return
	main = scene.instantiate()
	root.add_child(main)
	current_scene = main
	player = main.get_node_or_null("Player")
	dropped = main.get_node_or_null("DroppedItems")
	if player == null or dropped == null:
		_fail("Main.tscn has no Player or DroppedItems")
		quit(1)
		return
	for i in 120:
		await process_frame
	if not player.is_on_floor():
		_fail("the player never landed")
	player.clear_inventory()

	# --- the pickup, and the flight ------------------------------------------------
	var feet: Vector3 = player.global_position
	dropped.call("spawn_at", BLOCK, COUNT, feet + Vector3(0.0, 0.3, 0.0), 0.0)
	await process_frame
	if dropped._items.size() != 1:
		_fail("the pile did not spawn (%d rows)" % dropped._items.size())
		quit(1)
		return
	# Kept so the flight's own free can be checked rather than trusted.
	var taken_node: Node = dropped._items[0]["node"]
	var before := _slot_total(BLOCK)
	var picked_at := -1.0
	var had_flight := false
	var until := _now() + PICKUP_WAIT
	while _now() < until:
		await process_frame
		if picked_at < 0.0 and dropped._items.is_empty():
			picked_at = _now()
			had_flight = dropped._collecting.size() > 0
		if picked_at >= 0.0 and dropped._collecting.is_empty():
			break
	if picked_at < 0.0:
		_fail("the pile was never taken (still %d rows)" % dropped._items.size())
		print("PROBE item pickup: FAILED")
		quit(1)
		return
	if not had_flight:
		_fail("the pile left _items with no collect flight behind it")
	var got := _slot_total(BLOCK) - before
	if got != COUNT:
		_fail("the inventory gained %d, expected %d" % [got, COUNT])
	else:
		print("PROBE ok: %d went into the inventory" % got)
	await _wait(0.4)
	if is_instance_valid(taken_node):
		_fail("the collected node was never freed")
	else:
		print("PROBE ok: the collect flight freed its node")

	# --- an item that lies there until its time is up -------------------------------
	var far: Vector3 = player.global_position + Vector3(6.0, 0.5, 0.0)
	dropped.call("spawn_at", BLOCK, 1, far, 0.0)
	# Far enough apart that the merge pass cannot join them (MERGE_GAP is 0.5).
	dropped.call("spawn_at", BLOCK, 1, far + Vector3(0.0, 0.0, 3.0), 0.0)
	await process_frame
	if dropped._items.size() != 2:
		_fail("the two ageing piles did not spawn (%d rows)" % dropped._items.size())
		print("PROBE FAILED")
		quit(1)
		return
	var overdue_node: Node = dropped._items[0]["node"]
	dropped._items[0]["age"] = 299.5    # LIFETIME is 300
	dropped._items[1]["age"] = 1.0
	var gone_at := -1.0
	until = _now() + OVERDUE_WAIT
	while _now() < until:
		await process_frame
		if gone_at < 0.0 and dropped._items.size() == 1:
			gone_at = _now()
	if gone_at < 0.0:
		_fail("an item past LIFETIME was not removed (%d rows)" % dropped._items.size())
	elif dropped._items[0]["age"] >= 299.5:
		_fail("the wrong pile was removed")
	else:
		print("PROBE ok: the overdue pile left, the young one stayed")
	if is_instance_valid(overdue_node):
		_fail("the expired node was never freed")

	print("PROBE PASS" if ok else "PROBE FAILED")
	quit(0 if ok else 1)
