extends SceneTree
## The settings page's section codes, after the LOD ladder moved from
## Render onto Advanced Rendering: each area's export has to describe the rows that area
## shows, and every code written before the move has to keep importing.
##
##   probes/run_probe.sh probes/probe_settings_codes.gd
##
## Three things are checked, and each is a fact a reader of the codes cannot see:
##
##   * The Advanced Rendering code (`FAR`) carries the LOD numbers now: export with one
##     set of values, change them, import, and they come back.
##   * The Render code (`FR`) no longer does: importing it leaves the LOD values alone,
##     while the rows it does show (fog, mipmap bias, God Ray quality) still travel.
##   * A code from either area as it was before the move still imports: an `FAR` payload
##     ending at the cloud spacing leaves the LOD values alone rather than zeroing them,
##     and a version-1 `FR` payload applies the LOD numbers it still has in the middle.
##
## Every check is a value the manager or the viewport reports - no rendered frame.

var _failures := 0


func _initialize() -> void:
	_run()


func _ok(label: String, condition: bool, detail: String = "") -> void:
	print("PROBE %-58s %s %s" % [label, "ok  " if condition else "FAIL", detail])
	if not condition:
		_failures += 1


func _run() -> void:
	var main: Node = load("res://Main.tscn").instantiate()
	root.add_child(main)
	for i in 40:
		await process_frame
	var menu: Node = main.get_node("HUD/SettingsMenu")
	var chunks: Node = main.get_node("ChunkManager")
	var overlay: Node = main.get_node("HUD/GodRaysOverlay")

	# What the world had, so the probe leaves the player's settings as it found them.
	var was_lod := int(chunks.get_lod_distance())
	var was_far_lod := int(chunks.get_far_lod_distance())
	var was_detail := float(chunks.get_lod_detail_level())
	var was_far_detail := float(chunks.get_far_lod_detail_level())

	# A: the values the code is exported with. B: what the world is changed to before the
	# import, so a field that came back is a field the code carried.
	_write_lod(chunks, 7, 9, 0.5, 0.25)
	var far_code: String = menu.call("_export_lighting_code")
	var far_bytes: PackedByteArray = menu.call("_decode_section_code", far_code, "FAR", 25)
	print("PROBE FAR payload=%d bytes" % far_bytes.size())
	_write_lod(chunks, 1, 3, 0.9, 0.75)
	var far_imported: bool = menu.call("_import_lighting_code", far_code)
	_ok("the Advanced Rendering code carries the LOD rows",
		far_imported and int(chunks.get_lod_distance()) == 7
		and int(chunks.get_far_lod_distance()) == 9
		and is_equal_approx(float(chunks.get_lod_detail_level()), 0.5)
		and is_equal_approx(float(chunks.get_far_lod_detail_level()), 0.25),
		"lod %d/%d detail %.2f/%.2f" % [int(chunks.get_lod_distance()),
			int(chunks.get_far_lod_distance()), float(chunks.get_lod_detail_level()),
			float(chunks.get_far_lod_detail_level())])

	# The same code as it was written before the move: the payload stops at the cloud
	# spacing, six bytes short. Its import must leave the LOD values where they are.
	var old_far: String = menu.call("_format_cs_code", "FAR",
		menu.call("_base32_encode", far_bytes.slice(0, far_bytes.size() - 9)))
	_write_lod(chunks, 11, 12, 0.4, 0.3)
	var old_far_imported: bool = menu.call("_import_lighting_code", old_far)
	_ok("a code written before the move still imports and leaves the LOD rows alone",
		old_far_imported and int(chunks.get_lod_distance()) == 11
		and int(chunks.get_far_lod_distance()) == 12
		and is_equal_approx(float(chunks.get_lod_detail_level()), 0.4),
		"lod %d/%d detail %.2f" % [int(chunks.get_lod_distance()),
			int(chunks.get_far_lod_distance()), float(chunks.get_lod_detail_level())])

	# Render: the rows it shows travel, and the LOD rows it no longer shows do not.
	_write_lod(chunks, 5, 6, 0.5, 0.5)
	chunks.set_fog_mode(1)
	chunks.set_mipmap_bias(-1.25)
	overlay.quality = 175
	var render_code: String = menu.call("_export_render_code")
	var render_bytes: PackedByteArray = menu.call("_decode_section_code", render_code, "FR", 5, 2)
	print("PROBE FR payload=%d bytes, version %d" % [render_bytes.size(), render_bytes[0]])
	_write_lod(chunks, 21, 22, 0.2, 0.15)
	chunks.set_fog_mode(3)
	chunks.set_mipmap_bias(0.75)
	overlay.quality = 100
	var render_imported: bool = menu.call("_import_render_code", render_code)
	_ok("the Render code no longer carries the LOD rows",
		render_imported and int(chunks.get_lod_distance()) == 21
		and int(chunks.get_far_lod_distance()) == 22,
		"after import lod %d/%d" % [int(chunks.get_lod_distance()),
			int(chunks.get_far_lod_distance())])
	_ok("and it still carries the rows it does show",
		int(chunks.get_fog_mode()) == 1 and is_equal_approx(float(chunks.get_mipmap_bias()), -1.25)
		and int(overlay.quality) == 175,
		"fog %d bias %.2f quality %d" % [int(chunks.get_fog_mode()),
			float(chunks.get_mipmap_bias()), int(overlay.quality)])

	# A version-1 Render code: the same payload with the LOD bytes in the middle, which is
	# where every code written before the move has them.
	var v1 := PackedByteArray()
	v1.append(1)
	v1.append(0)               # no switches, God Rays quality at its default
	v1.append(2)               # fog: linear
	v1.append(1)               # msaa: 2x
	v1.append(13)              # LOD distance
	v1.append(17)              # far LOD distance
	v1.append_array(menu.call("_pack_float16", 0.375, 0.125, 1.0, 1000.0))
	v1.append_array(menu.call("_pack_float16", 0.625, 0.125, 1.0, 1000.0))
	v1.append_array(menu.call("_pack_float16", 2.5, 0.0, 8.0, 100.0))   # bias 2.5 - 4.0
	var v1_code: String = menu.call("_format_cs_code", "FR", menu.call("_base32_encode", v1))
	_write_lod(chunks, 1, 1, 1.0, 1.0)
	var v1_imported: bool = menu.call("_import_render_code", v1_code)
	_ok("a version-1 Render code still applies the LOD numbers in its payload",
		v1_imported and int(chunks.get_lod_distance()) == 13
		and int(chunks.get_far_lod_distance()) == 17
		and is_equal_approx(float(chunks.get_lod_detail_level()), 0.375)
		and is_equal_approx(float(chunks.get_far_lod_detail_level()), 0.625)
		and is_equal_approx(float(chunks.get_mipmap_bias()), -1.5)
		and int(chunks.get_fog_mode()) == 2,
		"lod %d/%d detail %.3f/%.3f bias %.2f fog %d" % [int(chunks.get_lod_distance()),
			int(chunks.get_far_lod_distance()), float(chunks.get_lod_detail_level()),
			float(chunks.get_far_lod_detail_level()), float(chunks.get_mipmap_bias()),
			int(chunks.get_fog_mode())])

	# Put the world back the way it was found, and save that rather than the probe's values.
	_write_lod(chunks, was_lod, was_far_lod, was_detail, was_far_detail)
	chunks.set_mipmap_bias(0.1)
	menu.call("_save_settings")

	print("PROBE %s" % ("PASS" if _failures == 0 else "FAIL (%d)" % _failures))
	quit(0 if _failures == 0 else 1)


func _write_lod(chunks: Node, lod: int, far_lod: int, detail: float, far_detail: float) -> void:
	chunks.set_lod_distance(lod)
	chunks.set_far_lod_distance(far_lod)
	chunks.set_lod_detail_level(detail)
	chunks.set_far_lod_detail_level(far_detail)
