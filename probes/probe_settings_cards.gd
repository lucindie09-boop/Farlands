extends SceneTree
## The settings card preview (docs/settings-menu.md): builds the real page with
## FARLANDS_SETTINGS_RAIL=1 and checks the shape it is for -- six cards, each
## naming its area and saying in one line what that area holds, and rows whose
## name and control stand in separate columns.
##
## The row split is pinned for a reason, not for looks: a slider's value used to
## live in a centred label ON the track, so the thumb was drawn through the
## digits. Here the value is a label in its own column past the track's end, and
## that is what the last check measures.
##
##   probes/run_probe.sh probes/probe_settings_cards.gd
##
## `-- --off` is the control: with the flag unset the page must still be today's
## -- no cards, its six category headings, and its sliders unsplit.

func _initialize() -> void:
	_run()

func _run() -> void:
	var preview := not OS.get_cmdline_user_args().has("--off")
	OS.set_environment("FARLANDS_SETTINGS_RAIL", "1" if preview else "")
	var main: Node3D = load("res://Main.tscn").instantiate()
	root.add_child(main)
	for i in range(40):
		await process_frame
	var menu: Control = main.get_node("HUD/SettingsMenu")
	# The menu has to be OPEN: a hidden page is never laid out, and every check
	# below reads a laid-out rectangle.
	menu.call("_open")
	menu.call("_show_page", "settings")
	for i in range(8):
		await process_frame
	var page: Control = menu.get("_pages")["settings"]
	var cards: Array = []
	var headings: Array = []
	var row_labels: Array = []
	_collect(page, "area_card", cards)
	_collect(page, "is_heading", headings)
	_collect(page, "card_row_label", row_labels)
	print("PROBE preview=%s cards=%d headings=%d rows=%d" %
		[str(preview), cards.size(), headings.size(), row_labels.size()])

	var ok := true
	if preview:
		ok = cards.size() == 6 and row_labels.size() > 0
		for card in cards:
			var title := _first_text(card, "is_heading")
			var blurb := _first_text(card, "card_blurb")
			if title == "" or blurb == "":
				print("PROBE card title=%s blurb=%s" % [title, blurb])
				ok = false
		# One row's numbers, so a pass says what the columns actually are and not
		# only that they do not overlap.
		var row0: Control = (row_labels[0] as Node).get_parent()
		var row0_control := _row_control(row0)
		if row0_control != null:
			print("PROBE row0 name=%s control=%s" %
				[str((row_labels[0] as Control).get_global_rect()),
				str(row0_control.get_global_rect())])
		var sliders := 0
		for label in row_labels:
			var cell: Node = (label as Node).get_parent()
			var control: Control = _row_control(cell)
			if control == null:
				print("PROBE row has no control: %s" % (label as Label).text)
				ok = false
				continue
			# The name's column ends before the control's begins: the label is not
			# drawn on top of what it names.
			var name_rect: Rect2 = (label as Control).get_global_rect()
			var control_rect: Rect2 = control.get_global_rect()
			if name_rect.size.x <= 0.0 or control_rect.size.x <= 0.0 \
					or name_rect.end.x > control_rect.position.x + 0.5:
				print("PROBE label over control: %s name=%s control=%s" %
					[(label as Label).text, str(name_rect), str(control_rect)])
				ok = false
			if control.has_meta("slider"):
				sliders += 1
				if not _slider_value_past_track(control):
					print("PROBE slider value not past its track: %s"
						% (label as Label).text)
					ok = false
				elif sliders == 1:
					var track := control.get_child(0).get_child(0) as Control
					var value := control.get_child(0).get_child(1) as Control
					print("PROBE slider0 %s track=%s value=%s" %
						[(label as Label).text, str(track.get_global_rect()),
						str(value.get_global_rect())])
		print("PROBE sliders=%d" % sliders)
		ok = ok and sliders > 0
	else:
		# The shipped page: no cards, its six headings, and a slider whose value is
		# still the centred label over its track. This arm is what says the preview
		# flag is the only difference between the two pages.
		var unsplit := 0
		for box in _boxes(page):
			var slider := box.get_meta("slider", null) as HSlider
			var value := box.get_meta("value_label", null) as Label
			if slider == null or value == null:
				continue
			if box.get_child_count() == 2 and box.get_child(0) == slider \
					and box.get_child(1) == value:
				unsplit += 1
		print("PROBE unsplit sliders=%d" % unsplit)
		ok = cards.size() == 0 and headings.size() == 6 and unsplit > 0
	print("PROBE preview=%s %s" % [str(preview), "PASS" if ok else "FAIL"])
	quit(0 if ok else 1)

# Every node under `node` carrying `meta`'s flag.
func _collect(node: Node, meta: String, out: Array) -> void:
	if node.has_meta(meta):
		out.append(node)
	for child in node.get_children():
		_collect(child, meta, out)

# A card's title, or the line under it, by the meta that marks the label.
func _first_text(node: Node, meta: String) -> String:
	if node is Label and node.has_meta(meta):
		return String((node as Label).text)
	for child in node.get_children():
		var found := _first_text(child, meta)
		if found != "":
			return found
	return ""

# A card row is [name label][control, its reset] -- the control the name names.
func _row_control(cell: Node) -> Control:
	if cell == null or cell.get_child_count() < 2:
		return null
	var right := cell.get_child(1)
	if right == null or right.get_child_count() == 0:
		return null
	return right.get_child(0) as Control

# The value label sits past the track's right end: the thumb, which travels the
# track's length, can never be drawn over the digits.
func _slider_value_past_track(box: Control) -> bool:
	if box.get_child_count() != 1:
		return false
	var inner := box.get_child(0)
	if inner.get_child_count() != 2:
		return false
	var track := inner.get_child(0) as Control
	var value := inner.get_child(1) as Label
	if track == null or value == null:
		return false
	return value.get_global_rect().position.x >= track.get_global_rect().end.x - 0.5

# Every slider box on the page: the control a slider row hands to its cell.
func _boxes(node: Node, out: Array = []) -> Array:
	if node.has_meta("slider"):
		out.append(node)
	for child in node.get_children():
		_boxes(child, out)
	return out
