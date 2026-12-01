extends SceneTree
## The native hotbar's input through Godot's real dispatch.
##
## The drop probes call _drop_selected directly, so they do not prove the bar is
## registered for input. This one adds a bare native Hotbar to the root, pushes
## real wheel events at the Window, and requires the stub selection to move and
## wrap. It then sends real Q, echo-Q and Ctrl+Q key events through a minimal
## Main/Player/Camera/DroppedItems tree and requires exactly one unit, no unit
## on the echo, and the whole stack on Ctrl. It also opens each UI guard in turn
## and requires the event to be ignored while it is open.
##
## Run: Godot --headless --path <project> --script res://probes/probe_hotbar_input.gd

const SLOTS := 9

class PlayerStub:
	extends Node
	var selected := 2
	var inventory_open := false
	var chat_open := false
	var settings_open := false

	func get_selected_hotbar_slot() -> int:
		return selected

	func select_hotbar_slot(slot: int) -> void:
		selected = slot

	func is_inventory_open() -> bool:
		return inventory_open

	func is_chat_open() -> bool:
		return chat_open

	func is_settings_open() -> bool:
		return settings_open

	var ids := [1, 1, 1, 1, 1, 1, 1, 1, 1]
	var counts := [0, 0, 0, 0, 0, 0, 0, 0, 0]

	func get_hotbar_slot_block_id(slot: int) -> int:
		return ids[slot]

	func get_hotbar_slot_count(slot: int) -> int:
		return counts[slot]

	func set_hotbar_slot(slot: int, block_id: int, count: int) -> void:
		ids[slot] = block_id
		counts[slot] = count


var _failures := 0


func _initialize() -> void:
	_run()


func _check(name: String, got: int, want: int) -> void:
	if got == want:
		print("PASS ", name)
		return
	_failures += 1
	print("FAIL ", name, ": got ", got, " want ", want)


func _q(ctrl: bool, echo := false) -> void:
	var event := InputEventKey.new()
	event.keycode = KEY_Q
	event.physical_keycode = KEY_Q
	event.pressed = true
	event.ctrl_pressed = ctrl
	event.echo = echo
	Input.parse_input_event(event)
	await process_frame


func _wheel(down: bool) -> void:
	var event := InputEventMouseButton.new()
	event.button_index = MOUSE_BUTTON_WHEEL_DOWN if down else MOUSE_BUTTON_WHEEL_UP
	event.pressed = true
	event.position = Vector2(640, 360)
	Input.parse_input_event(event)
	await process_frame


func _run() -> void:
	var stub := PlayerStub.new()
	stub.name = "InputProbePlayer"
	root.add_child(stub)
	var bar: Control = ClassDB.instantiate("Hotbar")
	bar.name = "InputProbeHotbar"
	root.add_child(bar)
	bar.size = Vector2(1280, 720)
	bar.visible = true
	await process_frame
	bar.set("player_controller", stub)

	await _wheel(true)
	_check("wheel down advances", stub.selected, 3)
	await _wheel(false)
	_check("wheel up goes back", stub.selected, 2)
	stub.selected = SLOTS - 1
	await _wheel(true)
	_check("wheel down wraps", stub.selected, 0)
	stub.selected = 0
	await _wheel(false)
	_check("wheel up wraps", stub.selected, SLOTS - 1)

	for guard in ["inventory_open", "chat_open", "settings_open"]:
		stub.selected = 2
		stub.set(guard, true)
		await _wheel(true)
		_check("wheel ignored while " + guard, stub.selected, 2)
		stub.set(guard, false)

	# --- Q and Ctrl+Q through the same real dispatch ---------------------------
	# The drop probes call _drop_selected directly; this is the only check that
	# the drop_item branch, the echo guard and the Ctrl modifier are wired. A
	# minimal tree means the real Main scene and its Player are never loaded.
	# Id 1 is stone in data/block_definitions.json; the minimal tree has no
	# ChunkManager to load the registry.
	var stone := 1
	var q_main := Node.new()
	q_main.name = "Main"
	root.add_child(q_main)
	var q_stub := PlayerStub.new()
	q_stub.name = "Player"
	q_main.add_child(q_stub)
	var camera := Camera3D.new()
	camera.name = "Camera3D"
	q_main.add_child(camera)
	camera.current = true
	var dropped: Node = ClassDB.instantiate("DroppedItems")
	dropped.name = "DroppedItems"
	q_main.add_child(dropped)
	var q_bar: Control = ClassDB.instantiate("Hotbar")
	q_bar.name = "QProbeHotbar"
	root.add_child(q_bar)
	await process_frame
	q_bar.size = Vector2(1280, 720)
	q_stub.ids[0] = stone
	q_stub.counts[0] = 5
	q_stub.selected = 0

	await _q(false)
	_check("Q drops one", int(q_stub.counts[0]), 4)
	await _q(false, true)
	_check("echo Q drops nothing", int(q_stub.counts[0]), 4)
	await _q(true)
	_check("Ctrl+Q drops the stack", int(q_stub.counts[0]), 0)
	q_stub.counts[0] = 5
	q_stub.inventory_open = true
	await _q(false)
	_check("Q ignored while inventory_open", int(q_stub.counts[0]), 5)
	q_stub.inventory_open = false

	print("PROBE hotbar input: %s" % ("PASS" if _failures == 0 else "FAIL"))
	quit(0 if _failures == 0 else 1)
