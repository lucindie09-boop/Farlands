extends SceneTree
## The settings page's section shadows: one soft plate behind every section, on the
## inventory screen's own three numbers (its alpha, its 10-unit falloff and its
## 2-unit drop).
##
## Every check is a rectangle, a node order or a uniform - no rendered frame - so
## headless is enough:
##
##   probes/run_probe.sh probes/probe_settings_shadow.gd
##
## What it can see: a plate exists for each of the six areas, it is drawn before
## the rows it is behind, its shader is the section shadow and its three numbers
## are the inventory's, its section rect is exactly that section's union, its halo
## fits inside the clipped content box, and scrolling moves it with the section.
## What it cannot see: whether the plate reads well over the world - that is a
## rendered look, and the picture is the only proof of it.

const SHADOW_SHADER := "res://assets/shaders/section_shadow.gdshader"
const WANT_ALPHA := 0.3375
const WANT_BLUR := 10.0
const WANT_OFFSET := 2.0
const WANT_CORNER := 6.0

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
	var menu: Control = main.get_node("HUD/SettingsMenu")
	# Headless opens a 64x64 viewport, which leaves the content box no height at
	# all: the page would be checked with no box around it, and a box with no
	# height clips everything. Every check below is a relation between the section
	# rects, the plates and the box, so the fixture gives the menu a window's own
	# size instead of depending on a dummy display server.
	menu.set_anchors_preset(Control.PRESET_TOP_LEFT)
	menu.position = Vector2.ZERO
	menu.size = Vector2(1152.0, 648.0)
	menu.call("_open")
	menu.call("_show_page", "settings")
	for i in 8:
		await process_frame
	var page: Control = menu.get("_pages")["settings"]
	var u: float = menu.call("_ui_scale")

	var box: Panel = null
	for child in page.get_children():
		if child is Panel:
			box = child
			break
	var scroll: ScrollContainer = null
	var shadows: Array = []
	if box != null:
		for child in box.get_children():
			if child is ScrollContainer:
				scroll = child
			elif child.has_meta("section_shadow"):
				shadows.append(child)
	var body: VBoxContainer = null
	if scroll != null:
		for child in scroll.get_children():
			if child is VBoxContainer:
				body = child
				break
	if box == null or scroll == null or body == null:
		print("PROBE FAIL: no content box, scroll or body (box=%s scroll=%s body=%s)"
			% [str(box != null), str(scroll != null), str(body != null)])
		quit(1)
		return

	# The bar beside the rows is a pill on both its parts: half its own width at every
	# corner, so the track and the grabber are rounded rather than a grey line.
	var bar := scroll.get_v_scroll_bar()
	var track := bar.get_theme_stylebox("scroll") as StyleBoxFlat
	var grabber_style := bar.get_theme_stylebox("grabber") as StyleBoxFlat
	var pill := int(round(bar.size.x * 0.5))
	_ok("the scrollbar and its track are pills",
		track != null and grabber_style != null and pill > 0
		and track.corner_radius_top_left == pill and track.corner_radius_bottom_right == pill
		and grabber_style.corner_radius_top_left == pill
		and grabber_style.corner_radius_bottom_right == pill,
		"bar %.0f px, radii %d and %d" % [bar.size.x,
			track.corner_radius_top_left if track != null else -1,
			grabber_style.corner_radius_top_left if grabber_style != null else -1])

	# The page's sections, grouped the way the page built them: a heading row opens
	# one, and every following grid belongs to it until the next heading.
	var groups: Array = []
	var current: Array = []
	for child in body.get_children():
		# The gap above a section belongs to the next section's air, not to the
		# section above it: counting it would make that plate reach down into the
		# gap the next plate's halo reaches up into.
		if child.has_meta("section_gap"):
			continue
		if _has_heading(child):
			if not current.is_empty():
				groups.append(current)
			current = [child]
		else:
			current.append(child)
	if not current.is_empty():
		groups.append(current)
	print("PROBE sections=%d shadows=%d headings=%d"
		% [groups.size(), shadows.size(), _count_headings(body)])

	print("PROBE viewport=%s page=%s box=%s" % [str(root.get_visible_rect().size),
		str(page.size), str(box.get_global_rect())])
	_ok("one plate per section", shadows.size() == groups.size() and groups.size() == 6,
		"%d plates for %d sections" % [shadows.size(), groups.size()])
	_ok("the box clips its children", box.clip_contents)

	var box_rect := box.get_global_rect()
	var plates: Array = []
	for i in range(mini(shadows.size(), groups.size())):
		var shadow: ColorRect = shadows[i]
		var material := shadow.material as ShaderMaterial
		var section := _union(groups[i])
		var panel_pos := box_rect.position + shadow.position + Vector2(WANT_BLUR * u,
			WANT_BLUR * u)
		var panel := Rect2(panel_pos, Vector2(
			float(material.get_shader_parameter("panel_rect").z),
			float(material.get_shader_parameter("panel_rect").w)))
		var tag := "section %d" % i
		_ok(tag + ": drawn before the rows", shadow.get_index() < scroll.get_index(),
			"shadow %d, scroll %d" % [shadow.get_index(), scroll.get_index()])
		_ok(tag + ": the section shadow shader",
			material.shader != null and material.shader.resource_path == SHADOW_SHADER)
		_ok(tag + ": the inventory's alpha, blur and offset, and its own corner",
			is_equal_approx(float(material.get_shader_parameter("shadow_alpha")), WANT_ALPHA)
			and is_equal_approx(float(material.get_shader_parameter("blur_px")), WANT_BLUR * u)
			and is_equal_approx(float(material.get_shader_parameter("offset_px")),
				WANT_OFFSET * u)
			and is_equal_approx(float(material.get_shader_parameter("corner_px")),
				WANT_CORNER * u),
			"alpha %.4f blur %.1f offset %.1f corner %.1f" % [
				float(material.get_shader_parameter("shadow_alpha")),
				float(material.get_shader_parameter("blur_px")),
				float(material.get_shader_parameter("offset_px")),
				float(material.get_shader_parameter("corner_px"))])
		_ok(tag + ": the plate is that section's rect",
			panel.position.distance_to(section.position) <= 0.5
			and absf(panel.size.x - section.size.x) <= 0.5
			and absf(panel.size.y - section.size.y) <= 0.5,
			"plate %s section %s" % [str(panel), str(section)])
		var plate_rect := shadow.get_global_rect()
		# Sideways only: the box is wider than its rows by the halo, and the box
		# clips, so a halo cut at the left or right edge is the defect this checks.
		# Vertically the box is a window and a section below it is meant to be cut.
		_ok(tag + ": the halo fits the box's width",
			plate_rect.position.x >= box_rect.position.x - 0.5
			and plate_rect.end.x <= box_rect.end.x + 0.5,
			"plate %.0f..%.0f box %.0f..%.0f" % [plate_rect.position.x, plate_rect.end.x,
				box_rect.position.x, box_rect.end.x])
		_ok(tag + ": reaches blur above and blur + offset below",
			is_equal_approx(panel.position.y - plate_rect.position.y, WANT_BLUR * u)
			and is_equal_approx(plate_rect.end.y - panel.end.y,
				(WANT_BLUR + WANT_OFFSET) * u),
			"above %.1f below %.1f" % [panel.position.y - plate_rect.position.y,
				plate_rect.end.y - panel.end.y])
		plates.append(plate_rect)
		if i == 0:
			_ok(tag + ": the first plate's top is inside the box",
				plate_rect.position.y >= box_rect.position.y - 0.5,
				"plate top %.0f, box top %.0f" % [plate_rect.position.y, box_rect.position.y])
			print("PROBE section0 plate=%s panel=%s" % [str(plate_rect), str(panel)])

	# No two plates may meet: the section gap exists so each halo fades out before
	# the next one starts, and an overlap is the dark seam it is there to prevent.
	var overlaps := 0
	for i in range(1, plates.size()):
		var above: Rect2 = plates[i - 1]
		var below: Rect2 = plates[i]
		if above.intersects(below):
			overlaps += 1
			print("PROBE plates %d and %d overlap: %s %s"
				% [i - 1, i, str(above), str(below)])
		elif i == 1:
			print("PROBE air between plates 0 and 1: %.1f px" % (below.position.y - above.end.y))
	_ok("no two plates overlap", overlaps == 0, "%d plates, %d overlaps"
		% [plates.size(), overlaps])

	# The plate follows its section: scroll the page and both move together.
	if shadows.size() > 0 and groups.size() > 0:
		var first: ColorRect = shadows[0]
		var before := (box.get_global_rect().position + first.position
			+ Vector2(WANT_BLUR * u, WANT_BLUR * u))
		scroll.scroll_vertical = 300
		for i in 4:
			await process_frame
		var after := (box.get_global_rect().position + first.position
			+ Vector2(WANT_BLUR * u, WANT_BLUR * u))
		var moved := before.y - after.y
		var section := _union(groups[0])
		_ok("the plate follows the scroll",
			moved > 0.0 and absf(after.distance_to(section.position)) <= 0.5,
			"moved %.1f px, plate %s section %s" % [moved, str(after), str(section)])

	print("PROBE %s" % ("PASS" if _failures == 0 else "FAIL (%d)" % _failures))
	quit(0 if _failures == 0 else 1)


func _has_heading(row: Node) -> bool:
	for child in row.get_children():
		if child.has_meta("is_heading"):
			return true
	return false


func _count_headings(node: Node) -> int:
	var count := 1 if _has_heading(node) else 0
	for child in node.get_children():
		count += _count_headings(child)
	return count


## The rectangle a section covers: every node the page left at its top level for
## it, merged.
func _union(nodes: Array) -> Rect2:
	var rect := Rect2()
	var first := true
	for node in nodes:
		var control := node as Control
		if control == null or control.size.x <= 0.0 or control.size.y <= 0.0:
			continue
		var node_rect := control.get_global_rect()
		rect = node_rect if first else rect.merge(node_rect)
		first = false
	return rect
