extends SceneTree
## Rows that cannot do anything read dim (docs/settings-menu.md, "Rows that are off"):
## with the outline off, its colour, thickness, opacity and pulse rows are drawn darker;
## with the pulse off as well, the pulse's own three numbers are; the overlay's rows
## follow its switch the same way, and so do the dot's on the crosshair area.
##
## The rule is one alpha on the widget (`DEPENDENT_ALPHA`), and what this probe holds is
## the wiring, which is the part that can rot: the tag is a list of option names and the
## repaint runs on the switch's own press. A row that names a switch the press does not
## repaint sits at full brightness forever and looks adjustable.
##
## Every switch it presses is pressed back at the end; the values it changes are the
## player's settings.
##
##   probes/run_probe.sh probes/probe_settings_dependants.gd

const DIM := 0.55

func _initialize() -> void:
	_run()

func _run() -> void:
	var main: Node = load("res://Main.tscn").instantiate()
	root.add_child(main)
	for i in range(40):
		await process_frame
	var menu: Control = main.get_node("HUD/SettingsMenu")
	menu.call("_open")
	menu.call("_show_page", "settings")
	for i in range(8):
		await process_frame
	var page: Control = menu.get("_pages")["settings"]

	var outline := _find_option(page, "outline_enabled") as Button
	var pulse := _find_option(page, "outline_pulse_enabled") as Button
	var thickness := _find_option(page, "outline_thickness")
	var pulse_speed := _find_option(page, "outline_pulse_speed")
	var dot := _find_option(page, "dot_enabled") as Button
	var dot_size := _find_option(page, "dot_size")
	var ok := outline != null and pulse != null and thickness != null \
		and pulse_speed != null and dot != null and dot_size != null
	if not ok:
		print("PROBE FAIL missing a control: outline=%s pulse=%s thickness=%s speed=%s dot=%s dot_size=%s"
			% [str(outline), str(pulse), str(thickness), str(pulse_speed), str(dot), str(dot_size)])
		quit(1)
		return

	var start := {
		"outline": _val(menu, "outline_enabled"),
		"pulse": _val(menu, "outline_pulse_enabled"),
		"dot": _val(menu, "dot_enabled"),
	}
	# Everything off: the outline's own rows and the pulse's both read dim.
	_press_switch(menu, outline, "outline_enabled", false)
	_press_switch(menu, pulse, "outline_pulse_enabled", false)
	_press_switch(menu, dot, "dot_enabled", false)
	await process_frame
	_ok("the outline's rows are dim with the outline off",
		_alpha(thickness) == DIM, "thickness alpha %.2f, outline %s"
		% [_alpha(thickness), str(_val(menu, "outline_enabled"))])
	_ok("the pulse's rows are dim with the pulse off",
		_alpha(pulse_speed) == DIM, "speed alpha %.2f" % _alpha(pulse_speed))
	# The master switch stays bright; a switch under it is a row like any other, so the
	# pulse switch dims while the outline that would show it is off.
	_ok("the master switch stays bright, a child switch dims with it",
		_alpha(outline) == 1.0 and _alpha(pulse) == DIM,
		"outline %.2f, pulse %.2f" % [_alpha(outline), _alpha(pulse)])
	_ok("the dot's rows follow the dot's switch",
		_alpha(dot_size) == DIM, "dot size alpha %.2f" % _alpha(dot_size))

	# Outline on, pulse still off: the outline's rows come back, the pulse's do not.
	_press_switch(menu, outline, "outline_enabled", true)
	await process_frame
	_ok("the outline's rows brighten on its switch",
		_alpha(thickness) == 1.0 and _alpha(pulse_speed) == DIM
		and _alpha(pulse) == 1.0,
		"thickness %.2f, speed %.2f, pulse %.2f"
		% [_alpha(thickness), _alpha(pulse_speed), _alpha(pulse)])
	_press_switch(menu, pulse, "outline_pulse_enabled", true)
	await process_frame
	_ok("the pulse's rows brighten on its own switch",
		_alpha(pulse_speed) == 1.0, "speed alpha %.2f" % _alpha(pulse_speed))
	# Outline off with the pulse on: the pulse still draws nothing, so it dims too.
	_press_switch(menu, outline, "outline_enabled", false)
	await process_frame
	_ok("a row with two switches needs both",
		_alpha(pulse_speed) == DIM and _alpha(thickness) == DIM,
		"speed %.2f, thickness %.2f" % [_alpha(pulse_speed), _alpha(thickness)])

	_press_switch(menu, outline, "outline_enabled", bool(start["outline"]))
	_press_switch(menu, pulse, "outline_pulse_enabled", bool(start["pulse"]))
	_press_switch(menu, dot, "dot_enabled", bool(start["dot"]))
	await process_frame
	_ok("the rows go back to the brightness of their switch",
		_alpha(dot_size) == (1.0 if bool(start["dot"]) else DIM)
		and _alpha(thickness) == (1.0 if bool(start["outline"]) else DIM),
		"outline restored %s, thickness %.2f; dot restored %s, size %.2f"
		% [str(start["outline"]), _alpha(thickness), str(start["dot"]), _alpha(dot_size)])

	quit(0 if ok else 1)

# A control by the option name its maker stamped on it.
func _find_option(node: Node, field: String) -> Control:
	if node is Control and node.has_meta("option") \
			and String(node.get_meta("option")) == field:
		return node as Control
	for child in node.get_children():
		var found := _find_option(child, field)
		if found != null:
			return found
	return null

func _val(menu: Control, field: String) -> Variant:
	return menu.call("_block_outline_val", field) if field.begins_with("outline_") \
		else menu.call("_crosshair_val", field)

# A toggle from the page is pressed the way a click presses it, so the handler that
# writes the value and the one that repaints the rows both run.
func _press_switch(menu: Control, button: Button, field: String, value: bool) -> void:
	if bool(_val(menu, field)) != value:
		button.emit_signal("pressed")

func _alpha(control: Control) -> float:
	return snappedf(control.modulate.a, 0.01)

func _ok(label: String, passed: bool, detail: String) -> void:
	print("PROBE %-58s %s   %s" % [label, "ok  " if passed else "FAIL", detail])
