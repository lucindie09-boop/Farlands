extends SceneTree
## What the native hotbar's frame body costs, as a number.
##
## The bar's `_process` has nothing to draw on a still inventory: it compares nine
## slots, checks the name and pop clocks, and asks the two empty effects whether
## they are still moving. That is the part a game pays every frame, so it is timed
## directly rather than inferred from a whole frame, whose world streaming is an
## order of magnitude louder. `step` is the bound frame body because a native
## `_process` is a virtual and cannot be called by name from GDScript.
##
## Same shape as `probe_viewmodel_cost.gd`: 3,000 calls x 7 rounds, best and median
## microseconds a call, after the scene has settled. The comparison that matters is
## recorded in `docs/gui-notes.md`: with the GDScript original in the same Main
## scene and the same PlayerController, 5.42/5.45 us; native 1.38/1.39 us.
##
## Run: Godot --headless --path <project> --script res://probes/probe_hotbar_cost.gd

const CALLS := 3000
const ROUNDS := 7

var _hotbar: Node = null


func _initialize() -> void:
	_run()


func _measure() -> Array:
	var samples: Array[float] = []
	for round_index in ROUNDS:
		var started := Time.get_ticks_usec()
		for i in CALLS:
			_hotbar.call("step", 1.0 / 60.0)
		samples.append(float(Time.get_ticks_usec() - started) / float(CALLS))
	samples.sort()
	return [samples[0], samples[ROUNDS / 2]]


func _run() -> void:
	var scene: PackedScene = load("res://Main.tscn")
	if scene == null:
		print("PROBE hotbar cost FAIL: Main.tscn missing")
		quit(1)
		return
	var main := scene.instantiate()
	root.add_child(main)
	for i in 4:
		await process_frame
	_hotbar = main.get_node_or_null("HUD/Hotbar")
	if _hotbar == null or not _hotbar.has_method("step"):
		print("PROBE hotbar cost FAIL: HUD/Hotbar is not the native Hotbar")
		quit(1)
		return
	var player := main.get_node_or_null("Player")
	if player == null:
		print("PROBE hotbar cost FAIL: Player missing")
		quit(1)
		return
	# A no-op step would still be fast. Disable the engine's own _process for one
	# call, reset the scan marker, and require the call to find the real slot.
	var was_processing := _hotbar.is_processing()
	_hotbar.set_process(false)
	_hotbar.set("_last_selected", -1)
	_hotbar.call("step", 1.0 / 60.0)
	var scanned := int(_hotbar.get("_last_selected")) == int(player.call("get_selected_hotbar_slot"))
	_hotbar.set_process(was_processing)
	if not scanned:
		print("PROBE hotbar cost FAIL: step did not scan the selected slot")
		quit(1)
		return
	var times := _measure()
	print("PROBE hotbar cost min %.2f us, median %.2f us over %d calls x %d rounds"
		% [times[0], times[1], CALLS, ROUNDS])
	quit(0)
