extends SceneTree
## The native hotbar's wheel through Godot's real _input dispatch.
##
## The drop probes call _drop_selected directly, so they do not prove the bar is
## registered for input. This one adds a bare native Hotbar to the root, pushes
## real InputEventMouseButton wheel events at the Window, and requires the stub
## player's selection to move and wrap. It also opens each UI guard in turn and
## requires the wheel to be ignored while it is open.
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

	func get_hotbar_slot_block_id(slot: int) -> int:
		return 1

	func get_hotbar_slot_count(slot: int) -> int:
		return 1


var _failures := 0


func _initialize() -> void:
	_run()


func _check(name: String, got: int, want: int) -> void:
	if got == want:
		print("PASS ", name)
		return
	_failures += 1
	print("FAIL ", name, ": got ", got, " want ", want)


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

	print("PROBE hotbar input: %s" % ("PASS" if _failures == 0 else "FAIL"))
	quit(0 if _failures == 0 else 1)
