extends SceneTree
## The settings rail preview (docs/settings-menu.md): builds the real page with
## FARLANDS_SETTINGS_RAIL=1 and checks that it has one rail row and one pane per
## area, that exactly one area is shown, and that pressing another rail row moves
## the pane to it and still leaves exactly one shown.
##
##   probes/run_probe.sh probes/probe_settings_rail.gd
##
## `-- --off` is the control: the same page with the flag unset must have no rail
## rows and show all six areas, which is the one page it has always been.
##
##   probes/run_probe.sh probes/probe_settings_rail.gd -- --off

func _initialize() -> void:
	_run()

func _run() -> void:
	var rail := not OS.get_cmdline_user_args().has("--off")
	OS.set_environment("FARLANDS_SETTINGS_RAIL", "1" if rail else "")
	var main: Node3D = load("res://Main.tscn").instantiate()
	root.add_child(main)
	for i in range(40):
		await process_frame
	var menu: Control = main.get_node("HUD/SettingsMenu")
	menu.call("_show_page", "settings")
	for i in range(3):
		await process_frame
	var page: Control = menu.get("_pages")["settings"]
	var buttons: Array = []
	var panes: Array = []
	_collect(page, buttons, panes)
	var shown := _shown(panes)
	print("PROBE rail=%s buttons=%d panes=%d shown=%s" %
		[rail, buttons.size(), panes.size(), str(shown)])
	var ok := panes.size() == 6 and shown.size() == (1 if rail else 6)
	if rail:
		ok = ok and buttons.size() == 6
		if buttons.size() > 1:
			var target := String((buttons[1] as Control).get_meta("rail_area_name", ""))
			(buttons[1] as Button).pressed.emit()
			await process_frame
			await process_frame
			var after := _shown(panes)
			print("PROBE rail press=%s shown=%s owner=%s" %
				[target, str(after), str(menu.get("_rail_area"))])
			ok = ok and after.size() == 1 and target != "" and after.has(target) \
				and String(menu.get("_rail_area")) == target
	else:
		ok = ok and buttons.size() == 0
	print("PROBE rail=%s %s" % [rail, "PASS" if ok else "FAIL"])
	quit(0 if ok else 1)

# Every rail row and pane under the page, by the meta each one carries.
func _collect(node: Node, buttons: Array, panes: Array) -> void:
	if node.has_meta("rail_area"):
		buttons.append(node)
	if node.has_meta("rail_pane"):
		panes.append(node)
	for child in node.get_children():
		_collect(child, buttons, panes)

# Which panes are shown, as the heading the pane carries: a pane's first child
# is its area's heading row, and the heading is that row's first label.
func _shown(panes: Array) -> Array:
	var shown: Array = []
	for pane in panes:
		if not (pane as Control).visible:
			continue
		for child in (pane as Node).get_children():
			for grand in child.get_children():
				if grand is Label and grand.has_meta("is_heading"):
					shown.append(String((grand as Label).text))
					break
			break
	return shown
