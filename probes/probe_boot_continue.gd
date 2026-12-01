extends SceneTree

const TIMEOUT_MS := 15000

func _initialize() -> void:
	_run()


func _fail(message: String) -> void:
	print("PROBE boot_continue FAIL: " + message)
	quit(1)


func _wait_until(condition: Callable) -> bool:
	var deadline := Time.get_ticks_msec() + TIMEOUT_MS
	while not bool(condition.call()):
		if Time.get_ticks_msec() > deadline:
			return false
		await process_frame
	return true


func _run() -> void:
	var packed := load("res://Boot.tscn") as PackedScene
	if packed == null:
		_fail("Boot.tscn did not load")
		return
	var boot := packed.instantiate()
	root.add_child(boot)
	current_scene = boot
	var menu := root.get_node_or_null("MenuLayer")
	if menu == null:
		_fail("MenuLayer is missing")
		return
	var started := Time.get_ticks_msec()
	if not await _wait_until(func() -> bool: return bool(menu.get("_title_up"))):
		_fail("title never opened")
		return
	if menu.get("_player") != null:
		_fail("the world was already bound; the held-press path was not exercised")
		return
	var title_ms := Time.get_ticks_msec() - started
	menu._on_start()
	if not bool(menu.get("_start_pending")):
		_fail("a start press while the world loads was not held")
		return
	if not await _wait_until(func() -> bool: return menu.get("_player") != null):
		_fail("world never bound")
		return
	var world_ms := Time.get_ticks_msec() - started
	if not await _wait_until(func() -> bool:
			return not bool(menu.get("_start_pending")) \
				and not bool(menu.get("_busy")) \
				and not bool(menu.get("_title").visible)):
		_fail("the held press never completed its transition")
		return
	var elapsed := Time.get_ticks_msec() - started
	print("PROBE boot_continue PASS title_ms=%d world_ms=%d transition_done_ms=%d"
		% [title_ms, world_ms, elapsed])
	quit(0)
