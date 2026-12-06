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
## are the inventory's, its section rect is exactly that section's union, the rows are
## centred in the pane, its halo fits inside the clipped content box, and scrolling
## moves it with the section. The pane's own top and bottom edge is a mask: a one-pixel
## texture whose alpha fades at both ends, which the rows and the plates are clipped by,
## so both dissolve at the edge instead of being cut off at its rectangle.
## It also sees the section column beside the pane: one button per area in the page's
## order, the column right of the scrollbar on the sections' own soft plate, every
## label inside its button, a press landing that area at the top of the pane, and
## exactly one lit button that follows the pane when it is scrolled by hand. Above the
## pane sits the search field, centred over it: typing in it hides every row whose own
## name does not hold the text while the plates refit to what is left. The menu's own
## backdrop is checked as well: the inventory's 35% scrim, its vignette shader over that
## scrim and under the pages, and the world blurred by the same pass on open and handed
## back on close.
## What it cannot see: whether the plate reads well over the world, or whether the
## jump row reads as navigation rather than six more settings - those are rendered
## looks, and the picture is the only proof of them.

const SHADOW_SHADER := "res://assets/shaders/section_shadow.gdshader"
const WANT_ALPHA := 0.3375
const WANT_BLUR := 10.0
const WANT_OFFSET := 2.0
const WANT_CORNER := 6.0
const WANT_FADE := 12.0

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
	var fade: TextureRect = null
	var scroll: ScrollContainer = null
	var shadows: Array = []
	if box != null:
		for child in box.get_children():
			if child.has_meta("pane_fade"):
				fade = child
	if fade != null:
		for child in fade.get_children():
			if child is ScrollContainer:
				scroll = child
			elif child.has_meta("section_shadow"):
				shadows.append(child)
	# The rows sit in a margin container inside the scroll: the scroll's own rect is the
	# pane's, so its clip lands where the fade has already finished.
	var body: VBoxContainer = null
	if scroll != null:
		for row_wrap in scroll.get_children():
			for child in row_wrap.get_children():
				if child is VBoxContainer:
					body = child
					break
			if body != null:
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

	# The screen behind the menu is the inventory's treatment rather than a flat black
	# wash: a 35% scrim, the inventory's own vignette above it and under the pages, and
	# the world blurred by the same registry pass at the same strength.
	var scrim: ColorRect = null
	for child in menu.get_children():
		if child is ColorRect and (child as ColorRect).material == null:
			scrim = child
			break
	var vignette := menu.get_node_or_null("MenuVignette") as ColorRect
	_ok("the menu's scrim is the inventory's 35% black",
		scrim != null and is_equal_approx(scrim.color.a, 0.35)
		and scrim.color.r + scrim.color.g + scrim.color.b == 0.0,
		"scrim %s" % (str(scrim.color) if scrim != null else "-"))
	var vignette_material: ShaderMaterial = null
	if vignette != null:
		vignette_material = vignette.material as ShaderMaterial
	_ok("the vignette is the inventory's shader, start and alpha",
		vignette_material != null and vignette_material.shader != null
		and vignette_material.shader.resource_path
			== "res://assets/shaders/inventory_vignette.gdshader"
		and is_equal_approx(float(vignette_material.get_shader_parameter("vignette_start")), 0.62)
		and is_equal_approx(float(vignette_material.get_shader_parameter("vignette_alpha")), 0.30),
		"start %.2f alpha %.2f" % [
			float(vignette_material.get_shader_parameter("vignette_start")) if vignette_material else -1.0,
			float(vignette_material.get_shader_parameter("vignette_alpha")) if vignette_material else -1.0])
	_ok("the vignette sits over the scrim and under the page",
		vignette != null and scrim != null
		and vignette.get_index() == scrim.get_index() + 1
		and page.get_index() > vignette.get_index(),
		"scrim %d, vignette %d, page %d" % [
			scrim.get_index() if scrim != null else -1,
			vignette.get_index() if vignette != null else -1, page.get_index()])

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
	print("PROBE scroll=%s body=%s bar=%s" % [str(scroll.get_global_rect()),
		str(body.get_global_rect()), str(scroll.get_v_scroll_bar().get_global_rect())])
	_ok("one plate per section", shadows.size() == groups.size() and groups.size() == 6,
		"%d plates for %d sections" % [shadows.size(), groups.size()])
	_ok("the box clips its children", box.clip_contents)

	# The pane's edge: an alpha gradient clips the rows and plates, so a row scrolling
	# under the top or bottom of the pane dissolves rather than being cut at the box's
	# rectangle. The gradient is read off the texture itself, because a mask is built from
	# the node's own pixels and a shader on it could only paint over them.
	var fade_image: Image = null
	if fade != null and fade.texture != null:
		fade_image = fade.texture.get_image()
	var fade_ok: bool = fade != null and fade_image != null
	if fade_ok:
		fade_ok = fade.clip_children == CanvasItem.CLIP_CHILDREN_ONLY \
			and absf(float(fade_image.get_width()) - fade.size.x) <= 1.0 \
			and absf(float(fade_image.get_height()) - fade.size.y) <= 1.0
	var fade_texture_desc := "-"
	if fade_image != null:
		fade_texture_desc = "%dx%d" % [fade_image.get_width(), fade_image.get_height()]
	_ok("the pane fades at its top and bottom edge", fade_ok,
		"mask %s, mode %d, texture %s, pane %.0f px" % [
			"present" if fade != null else "missing",
			fade.clip_children if fade != null else -1,
			fade_texture_desc, fade.size.y if fade != null else -1.0])
	var fade_last := 0
	if fade_ok:
		var band := int(round(WANT_FADE * u))
		var last := fade_image.get_height() - 1
		fade_last = last
		# Sampled through the rows, not at the texture's first column: the bar's columns
		# are deliberately left opaque, and they sit at the far right.
		var x := fade_image.get_width() / 2
		var edge_top := fade_image.get_pixel(x, 0).a
		var edge_bottom := fade_image.get_pixel(x, last).a
		var inside := fade_image.get_pixel(x, last / 2).a
		var full := fade_image.get_pixel(x, band).a
		var half := fade_image.get_pixel(x, int(round(band * 0.5))).a
		_ok("the gradient is clear at both ends, full a band inside and ramps between",
			edge_top <= 0.01 and edge_bottom <= 0.01 and full >= 0.99 and inside >= 0.99
			and half > 0.35 and half < 0.65,
			"alpha top %.2f bottom %.2f at %d px %.2f at %d px %.2f middle %.2f"
			% [edge_top, edge_bottom, band, full, int(round(band * 0.5)), half, inside])
	if fade_ok and scroll != null:
		# The bar spans the pane's whole height, so fading it would draw a track that
		# stopped short at both ends while the rows beside it still had content.
		var fade_origin := fade.get_global_rect().position
		var bar_mid := scroll.get_v_scroll_bar().get_global_rect().get_center().x
		var bar_x := clampi(int(round(bar_mid - fade_origin.x)), 0, fade_image.get_width() - 1)
		_ok("the scrollbar is not faded with the rows",
			fade_image.get_pixel(bar_x, 0).a >= 0.99
			and fade_image.get_pixel(bar_x, fade_last).a >= 0.99,
			"bar at %d of %d, alpha top %.2f bottom %.2f" % [bar_x,
				fade_image.get_width(), fade_image.get_pixel(bar_x, 0).a,
				fade_image.get_pixel(bar_x, fade_last).a])
	_ok("the rows, the plates and the scroll are the mask's children",
		fade != null and scroll != null and scroll.get_parent() == fade
		and not shadows.is_empty() and shadows[0].get_parent() == fade,
		"fade %d, %d plates, scroll under %s" % [fade.get_index() if fade != null else -1,
			shadows.size(), str(scroll.get_parent().name) if scroll != null else "-"])

	var box_rect := box.get_global_rect()
	# The rows are the pane: a bar counted in the padding as well as in the scroll pushes
	# every plate off the centre, which reads as the whole page sitting left of the title.
	var off_centre := 0
	for group in groups:
		var section_rect := _union(group)
		if section_rect.size.x > 0.0 and absf(section_rect.get_center().x - box_rect.get_center().x) > 0.5:
			off_centre += 1
	_ok("the rows are centred in the pane", off_centre == 0,
		"%d of %d sections off centre (pane centre %.0f, first row centre %.0f)"
		% [off_centre, groups.size(), box_rect.get_center().x,
			_union(groups[0]).get_center().x])
	# The scroll's own clip is what cuts a row off, so it has to land on the pane's edge,
	# where the mask has faded the row to nothing. Inset instead, it cut rows 28 px inside
	# the pane at full opacity, and a row left with its hard bevel edge under the fade.
	var scroll_rect := scroll.get_global_rect()
	_ok("the scroll's clip is the pane's edge",
		absf(scroll_rect.position.y - box_rect.position.y) <= 0.5
		and absf(scroll_rect.end.y - box_rect.end.y) <= 0.5,
		"scroll %.0f..%.0f, pane %.0f..%.0f" % [scroll_rect.position.y, scroll_rect.end.y,
			box_rect.position.y, box_rect.end.y])
	_ok("the rows start clear of the fade band",
		body.get_global_rect().position.y - box_rect.position.y >= WANT_FADE * u - 0.5,
		"first row %.0f px into the pane, band %.0f px"
		% [body.get_global_rect().position.y - box_rect.position.y, WANT_FADE * u])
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

	# The section buttons beside the pane: one per area, in the page's order, each
	# carrying the area's own name, standing in one column to the right of the
	# scrollbar on the sections' own soft plate, and pressing one puts that area at
	# the top of the pane instead of the reader dragging to find it.
	var jump_col: Control = null
	for child in page.get_children():
		if child.has_meta("section_jumps"):
			jump_col = child
			break
	var jump_buttons: Array = []
	if jump_col != null:
		for child in jump_col.get_children():
			if child is Button:
				jump_buttons.append(child)
	var section_names: Array = []
	for group in groups:
		for node in group:
			var heading_text: String = _heading_text(node)
			if heading_text != "":
				section_names.append(heading_text)
	var jump_labels: Array = []
	for btn in jump_buttons:
		jump_labels.append(String((btn as Button).text))
	_ok("one jump button per section, in the page's order",
		jump_col != null and jump_labels == section_names,
		"%d buttons: %s" % [jump_labels.size(), str(jump_labels)])

	if jump_col != null and not jump_buttons.is_empty():
		var col_rect := jump_col.get_global_rect()
		var bar_rect := bar.get_global_rect()
		var page_rect := page.get_global_rect()
		_ok("the buttons stand to the right of the scrollbar",
			col_rect.position.x >= bar_rect.end.x + 0.5
			and col_rect.position.x >= box_rect.end.x + 0.5
			and col_rect.end.x <= page_rect.end.x + 0.5,
			"column %.0f..%.0f, bar ends %.0f, box ends %.0f, page ends %.0f"
			% [col_rect.position.x, col_rect.end.x, bar_rect.end.x, box_rect.end.x,
				page_rect.end.x])
		_ok("the column starts at the pane's top edge and fits beside it",
			absf(col_rect.position.y - box_rect.position.y) <= 0.5
			and col_rect.end.y <= box_rect.end.y + 0.5,
			"column %.0f..%.0f, pane %.0f..%.0f" % [col_rect.position.y, col_rect.end.y,
				box_rect.position.y, box_rect.end.y])
		# The settings themselves are what the page centres: the column stands in the
		# margin to the pane's right rather than moving the pane off the centre line.
		_ok("the pane is centred on the page",
			absf(box_rect.get_center().x - page_rect.get_center().x) <= 1.0,
			"pane %.0f..%.0f, page centre %.0f" % [box_rect.position.x, box_rect.end.x,
				page_rect.get_center().x])

		# The column's own plate is the sections' one: the same shader and the same
		# three numbers, placed exactly around the column and drawn behind the pane.
		var plate: ColorRect = null
		for child in page.get_children():
			if child.has_meta("section_jump_shadow"):
				plate = child
				break
		var plate_material: ShaderMaterial = null
		if plate != null:
			plate_material = plate.material as ShaderMaterial
		_ok("the column stands on the sections' soft plate",
			plate_material != null and plate_material.shader != null
			and plate_material.shader.resource_path == SHADOW_SHADER
			and is_equal_approx(float(plate_material.get_shader_parameter("shadow_alpha")),
				WANT_ALPHA)
			and is_equal_approx(float(plate_material.get_shader_parameter("blur_px")),
				WANT_BLUR * u)
			and is_equal_approx(float(plate_material.get_shader_parameter("offset_px")),
				WANT_OFFSET * u)
			and is_equal_approx(float(plate_material.get_shader_parameter("corner_px")),
				WANT_CORNER * u),
			"alpha %.4f blur %.1f offset %.1f corner %.1f" % [
				float(plate_material.get_shader_parameter("shadow_alpha")) if plate_material else -1.0,
				float(plate_material.get_shader_parameter("blur_px")) if plate_material else -1.0,
				float(plate_material.get_shader_parameter("offset_px")) if plate_material else -1.0,
				float(plate_material.get_shader_parameter("corner_px")) if plate_material else -1.0])
		_ok("the column's plate is drawn behind the pane",
			plate != null and plate.get_index() < box.get_index(),
			"plate %d, pane %d" % [plate.get_index() if plate != null else -1,
				box.get_index()])
		var plate_rect := plate.get_global_rect() if plate != null else Rect2()
		var panel_rect := Rect2()
		if plate_material != null:
			panel_rect = Rect2(plate_rect.position + Vector2(WANT_BLUR * u, WANT_BLUR * u),
				Vector2(float(plate_material.get_shader_parameter("panel_rect").z),
					float(plate_material.get_shader_parameter("panel_rect").w)))
		_ok("the column's plate is the column's own rect",
			plate != null and panel_rect.position.distance_to(col_rect.position) <= 0.5
			and absf(panel_rect.size.x - col_rect.size.x) <= 0.5
			and absf(panel_rect.size.y - col_rect.size.y) <= 0.5,
			"plate %s column %s" % [str(panel_rect), str(col_rect)])
		# The shader measures in the node's own pixels, so the uniform has to be the
		# node's size: the default (1920x1080) draws the plate as a hard bar in the
		# node's corner, which is a look no rectangle check above would notice.
		var shader_rect: Vector2 = (plate_material.get_shader_parameter("rect_size")
			if plate_material != null else Vector2.ZERO)
		_ok("the column's plate measures the plate's own size",
			plate != null and shader_rect.distance_to(plate.size) <= 0.5
			and absf(shader_rect.x - col_rect.size.x - 2.0 * WANT_BLUR * u) <= 0.5
			and absf(shader_rect.y - col_rect.size.y
				- (2.0 * WANT_BLUR + WANT_OFFSET) * u) <= 0.5,
			"rect_size %s, node %s, column %.0fx%.0f px" % [str(shader_rect),
				str(plate.size if plate != null else Vector2.ZERO), col_rect.size.x,
				col_rect.size.y])
		# `button.png`'s four-texel cap is each button's own edge, so a label is
		# inside its button only when the text plus two caps fits the width.
		var clipped := 0
		for btn in jump_buttons:
			var button := btn as Button
			var text_px := button.get_theme_font("font").get_string_size(button.text,
				HORIZONTAL_ALIGNMENT_LEFT, -1, button.get_theme_font_size("font_size")).x
			if button.size.x < text_px + 8.0 * u:
				clipped += 1
		_ok("every label fits inside its button", clipped == 0, "%d of %d clipped"
			% [clipped, jump_buttons.size()])

		# Sky is the fourth area and sits in the middle of the page, so landing it
		# needs a real scroll and is not the pane's own clamp at the bottom.
		var index := 3
		jump_buttons[index].pressed.emit()
		for i in 4:
			await process_frame
		var landed := _union(groups[index])
		var pane_top := scroll.get_global_rect().position.y
		_ok("pressing a button skips the pane to its section",
			scroll.scroll_vertical > 0
			and absf(landed.position.y - (pane_top + WANT_BLUR * u)) <= 2.0,
			"scrolled %d px, heading at %.0f, pane top %.0f" % [scroll.scroll_vertical,
				landed.position.y, pane_top])
		jump_buttons[0].pressed.emit()
		for i in 4:
			await process_frame
		_ok("the first button returns the pane to the top", scroll.scroll_vertical == 0,
			"scrolled %d px" % scroll.scroll_vertical)

		# The row answers where you are as well as where a press takes you: the six
		# buttons are one toggle group, so exactly one is lit, and it is the section
		# under the pane's top edge - the same rule a jump stops by.
		var lit := _lit_buttons(jump_buttons)
		_ok("the section at the top of the pane is the lit button", lit == [0],
			"lit %s at scroll %d" % [str(lit), scroll.scroll_vertical])

		# By hand: a drag into the second section moves the light with it, which is
		# the case a jump cannot cover.
		var pane := scroll.get_global_rect()
		scroll.scroll_vertical = int(round(_union(groups[1]).position.y - pane.position.y
			+ 40.0))
		for i in 4:
			await process_frame
		lit = _lit_buttons(jump_buttons)
		_ok("a hand scroll moves the lit button with the pane",
			lit == [1] and scroll.scroll_vertical > 0,
			"lit %s at scroll %d" % [str(lit), scroll.scroll_vertical])
		scroll.scroll_vertical = 0
		for i in 4:
			await process_frame

	# The search field between the title and the section row: the skin maker's naming
	# box, the pane's own width, and typing in it hides every row whose own name does
	# not hold the text.
	var search: LineEdit = null
	var title_label: Label = null
	for child in page.get_children():
		if child is LineEdit:
			search = child
		elif child.has_meta("page_title"):
			title_label = child
	var field_rect := search.get_global_rect() if search != null else Rect2()
	_ok("the search field sits between the title and the pane",
		search != null and title_label != null
		and field_rect.position.y >= title_label.get_global_rect().end.y - 0.5
		and field_rect.end.y <= box_rect.position.y - 4.0 * u + 0.5,
		"field %s, pane starts %.0f" % [str(field_rect), box_rect.position.y])
	_ok("the field is centred over the pane",
		search != null and absf(field_rect.get_center().x - box_rect.get_center().x) <= 0.5,
		"field centre %.0f, pane centre %.0f" % [field_rect.get_center().x,
			box_rect.get_center().x])
	# A slider's row plus a sixth - 172.5 units - so it is a control on the page rather than
	# a lid over the pane.
	_ok("the field is a slider's row and a sixth wide",
		search != null and absf(field_rect.size.x - 172.5 * u) <= 1.0,
		"field %.0f px, expected %.0f px" % [field_rect.size.x, 172.5 * u])
	_ok("the field's text is centred",
		search != null and search.alignment == HORIZONTAL_ALIGNMENT_CENTER,
		"alignment %d" % (search.alignment if search != null else -1))
	# The page's own 8-unit label, and still inside the field's 20 units.
	_ok("the field's text is the page's own label size",
		search != null and search.get_theme_font_size("font_size") == int(round(8.0 * u))
			and search.get_theme_font_size("font_size") < int(round(20.0 * u)),
		"font %d px in a %.0f px field (min %.0f)" % [
			search.get_theme_font_size("font_size") if search != null else -1,
			field_rect.size.y, search.get_combined_minimum_size().y if search != null else -1])

	var rows_before := _search_nodes(body).size()
	var query := "outline"
	if search != null:
		search.text = query
		search.text_changed.emit(query)
	for i in 4:
		await process_frame
	var shown_names: Array = []
	for node in _search_nodes(body):
		if (node as Control).visible:
			shown_names.append(String(node.get_meta("search_text")))
	var every_name_matches := true
	for row_name in shown_names:
		if not String(row_name).contains(query):
			every_name_matches = false
	_ok("typing filters the rows by their own names",
		search != null and not shown_names.is_empty() and shown_names.size() < rows_before
		and every_name_matches,
		"%d of %d rows: %s" % [shown_names.size(), rows_before, str(shown_names)])

	# A filtered page has different sections, so every plate has to be put back on
	# what its section now covers - and at least one of them gets shorter.
	var refit := 0
	var shorter := 0
	var plate_gone := 0
	for i in range(mini(shadows.size(), groups.size())):
		var shadow: ColorRect = shadows[i]
		# A section the filter emptied has no plate left at all - the heading went
		# with its rows - so there is nothing to place it on and the check is that
		# the plate is gone, not that it was moved.
		if not shadow.visible:
			if _union(groups[i]).size.y <= 0.0:
				plate_gone += 1
			continue
		var material := shadow.material as ShaderMaterial
		var panel := Rect2(box_rect.position + shadow.position
			+ Vector2(WANT_BLUR * u, WANT_BLUR * u), Vector2(
			float(material.get_shader_parameter("panel_rect").z),
			float(material.get_shader_parameter("panel_rect").w)))
		var section := _union(groups[i])
		if panel.position.distance_to(section.position) <= 0.5 \
				and absf(panel.size.x - section.size.x) <= 0.5 \
				and absf(panel.size.y - section.size.y) <= 0.5:
			refit += 1
		if panel.size.y < (plates[i] as Rect2).size.y - 0.5:
			shorter += 1
	_ok("the plates refit the filtered page",
		refit + plate_gone == groups.size() and shorter > 0,
		"%d of %d plates refit, %d gone with their sections, %d shorter" % [refit,
			groups.size(), plate_gone, shorter])

	if search != null:
		search.text = ""
		search.text_changed.emit("")
	for i in 4:
		await process_frame
	_ok("clearing the field puts every row back",
		_visible_search_rows(body) == rows_before,
		"%d of %d rows shown" % [_visible_search_rows(body), rows_before])

	# A search that matches nothing: the headings have nothing under them, so they go
	# with the rows - their plates go with them, since a plate follows what is drawn -
	# and the pane says so in one line of its own. Clearing puts all of it back.
	var empty_line: Label = box.get_meta("search_empty_label", null)
	if search != null:
		search.text = "zzzz"
		search.text_changed.emit("zzzz")
	for i in 4:
		await process_frame
	var structures := _visible_structures(body)
	_ok("a search with no match takes the headings with the rows and says so",
		_visible_search_rows(body) == 0 and structures == 0
		and empty_line != null and empty_line.visible,
		"%d rows, %d structures, line %s" % [_visible_search_rows(body), structures,
			"shown" if empty_line != null and empty_line.visible else "hidden"])
	var line_rect := empty_line.get_global_rect() if empty_line != null else Rect2()
	_ok("the line is drawn inside the pane",
		line_rect.size.x > 0.0 and line_rect.size.y > 0.0
		and box.get_global_rect().encloses(line_rect),
		"line %s in pane %s" % [str(line_rect), str(scroll.get_global_rect())])
	if search != null:
		search.text = ""
		search.text_changed.emit("")
	for i in 4:
		await process_frame
	_ok("clearing puts the headings back and the line away",
		_visible_structures(body) > 0 and not (empty_line != null and empty_line.visible)
		and _visible_search_rows(body) == rows_before,
		"%d structures, %d rows" % [_visible_structures(body), _visible_search_rows(body)])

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

	# The world behind the menu is blurred by the inventory's own pass, and handed back
	# with the world's numbers when the menu closes - the world may have the blur on for
	# its own reasons and the menu must not overwrite that.
	var overlay := menu.get_node_or_null("/root/Main/HUD/ShaderOverlay")
	if overlay != null:
		var world_on := bool(overlay.call("is_enabled", "blur"))
		var world_amount := float(overlay.call("get_value", "blur", "blur_amount"))
		var world_radius := float(overlay.call("get_value", "blur", "blur_radius"))
		# The menu is open already (the checks above needed a laid-out page), and it
		# saved its own blur state on the way in: close it first, or the next `_open`
		# is the no-op of an already-open menu.
		menu.call("_close")
		for i in 3:
			await process_frame
		overlay.call("set_value", "blur", "blur_amount", 0.2)
		overlay.call("set_value", "blur", "blur_radius", 1.8)
		overlay.call("set_enabled", "blur", true)
		menu.call("_open")
		for i in 3:
			await process_frame
		var opened := bool(overlay.call("is_enabled", "blur")) \
			and is_equal_approx(float(overlay.call("get_value", "blur", "blur_amount")), 0.6) \
			and is_equal_approx(float(overlay.call("get_value", "blur", "blur_radius")), 1.4)
		menu.call("_close")
		for i in 3:
			await process_frame
		var handed_back := bool(overlay.call("is_enabled", "blur")) \
			and is_equal_approx(float(overlay.call("get_value", "blur", "blur_amount")), 0.2) \
			and is_equal_approx(float(overlay.call("get_value", "blur", "blur_radius")), 1.8)
		_ok("opening blurs the world as the inventory does, closing hands it back",
			opened and handed_back, "opened %s handed back %s" % [str(opened), str(handed_back)])
		# A switch pressed while the menu is open is the player's: turning Screen Blur off
		# on the Shaders page and then closing must leave it off. Handing back the switch
		# the menu borrowed the pass with is what used to turn it on again.
		menu.call("_open")
		for i in 3:
			await process_frame
		menu.call("_show_page", "shaders")
		for i in 4:
			await process_frame
		var blur_switch := _find_button(menu, "Screen Blur")
		_ok("the Shaders page has the Screen Blur switch", blur_switch != null)
		if blur_switch != null:
			blur_switch.emit_signal("pressed")
			for i in 3:
				await process_frame
			var off_in_menu := not bool(overlay.call("is_enabled", "blur"))
			menu.call("_close")
			for i in 3:
				await process_frame
			_ok("a Screen Blur switch turned off in the menu stays off when it closes",
				off_in_menu and not bool(overlay.call("is_enabled", "blur")),
				"off in the menu %s, after the close %s"
				% [str(off_in_menu), str(overlay.call("is_enabled", "blur"))])
		# `_close` saves the menu's settings, which saves whatever the world's blur
		# was at that moment: put the world's own state back before leaving, so the
		# probe does not leave the player's settings changed.
		overlay.call("set_value", "blur", "blur_amount", world_amount)
		overlay.call("set_value", "blur", "blur_radius", world_radius)
		overlay.call("set_enabled", "blur", world_on)
		menu.call("_save_settings")

	print("PROBE %s" % ("PASS" if _failures == 0 else "FAIL (%d)" % _failures))
	quit(0 if _failures == 0 else 1)


# A button on a page by the start of its text: a shader row's switch reads
# "Screen Blur: On", and the label is part of the button's own text.
func _find_button(node: Node, prefix: String) -> Button:
	if node is Button and String((node as Button).text).begins_with(prefix):
		return node as Button
	for child in node.get_children():
		var found := _find_button(child, prefix)
		if found != null:
			return found
	return null


func _has_heading(row: Node) -> bool:
	for child in row.get_children():
		if child.has_meta("is_heading"):
			return true
	return false


## The indices of the jump buttons that are lit. One ButtonGroup can light exactly
## one of them, so a list longer than that is itself the defect.
## Every row the page tagged with its own name, visible or not.
func _search_nodes(node: Node, out: Array = []) -> Array:
	if node.has_meta("search_text"):
		out.append(node)
	for child in node.get_children():
		_search_nodes(child, out)
	return out


## How many pieces of section chrome - headings, cards and the gaps between them -
## the pane is still showing.
func _visible_structures(body: Node) -> int:
	var count := 0
	for child in body.get_children():
		if not (child.has_meta("heading") or child.has_meta("area_card")
				or child.has_meta("section_gap")):
			continue
		if (child as CanvasItem).visible:
			count += 1
	return count


## How many of those rows the pane is showing.
func _visible_search_rows(body: Node) -> int:
	var shown := 0
	for node in _search_nodes(body):
		if (node as Control).visible:
			shown += 1
	return shown


func _lit_buttons(buttons: Array) -> Array:
	var lit: Array = []
	for i in range(buttons.size()):
		if (buttons[i] as Button).button_pressed:
			lit.append(i)
	return lit


## The text of the heading a section node holds, or "" for a node that is not one.
func _heading_text(row: Node) -> String:
	for child in row.get_children():
		if child.has_meta("is_heading"):
			return String((child as Label).text)
	return ""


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
		# Hidden is not covered: a filtered page still carries the rows' nodes, and
		# a plate follows only what is drawn.
		if control == null or not control.visible or control.size.x <= 0.0 \
				or control.size.y <= 0.0:
			continue
		var node_rect := control.get_global_rect()
		rect = node_rect if first else rect.merge(node_rect)
		first = false
	return rect
