extends SceneTree
## Checks the title screen and the block-curtain transition.
##
## The curtain is measured in real physics frames, because its whole claim is that
## the ENGINE decides the motion: a sheet of rigid bodies falls, collides, piles up
## and goes to sleep, and only then does the screen hold still and swap. So the
## probe asks the bodies what happened — how many spun, whether any are stacked on
## another, whether any interpenetrate, whether every one of them is asleep — and
## times the hold itself rather than a constant.
##
## The live half boots the real scene against the real world and asks the menu
## layer what it did to the player, the HUD and the settings menu.
##
## Run: bash probes/run_probe.sh probes/probe_menu.gd

# Loaded at run time, not preloaded: a preload compiles before the autoloads exist,
# and a script that names the UIScale singleton cannot compile that early. The curtain
# is no longer one of these: it is the native `UIBlockCurtain` class now.
var Title: GDScript

var ok := true


func _initialize() -> void:
	_run()


func _check(condition: bool, message: String) -> void:
	if condition:
		print("PROBE ok: ", message)
	else:
		ok = false
		print("PROBE FAIL: ", message)


func _run() -> void:
	Title = load("res://scripts/title_screen.gd")
	await _check_title_scrim()
	await _check_title_rows()
	await _check_update_log()
	await _check_world_page()
	await _check_curtain()
	await _check_curtain_fuse()
	await _check_curtain_skip()
	await _check_curtain_fade()
	await _check_live_menu()
	print("PROBE menu ", "passed" if ok else "FAILED")
	quit(0 if ok else 1)


## The scrim is one plate, so there are seven things to check: it is dark where the labels
## start, it is gone a little past the buttons, it is gone everywhere else, it is a gradient
## rather than a handful of tones, that gradient carries per-square noise, squares lift off it
## and travel right while the holes heal behind them, and the screen's still-plate form stops the
## wind without touching the noise. The tone checks matter because a plate held flat and dropped over a short
## tail has two tones plus two or three cells of tail, which reads as a blob of four colours;
## the noise is checked PER SQUARE rather than on the ramp, because the ramp by construction
## cannot vary down a column.
func _check_title_scrim() -> void:
	var title: Control = Title.new()
	root.add_child(title)
	await process_frame
	title.size = Vector2(1920, 1080)
	title._layout()
	# The autoload by look-up, not by name: this script compiles before autoloads exist,
	# so naming `UIScale` here would fail to compile the probe itself.
	var ui: Node = root.get_node_or_null("UIScale")
	var s: float = float(ui.get("value")) if ui != null else 1.0
	var column_end: float = (title._margin + Title.COLUMN) * s
	var reach: float = (title._margin + Title.COLUMN + Title.PLATE_TAIL) * s
	_check(title._scrim_shade(0.0) >= 0.5,
		"the plate is darkest at the left edge (%.2f)" % title._scrim_shade(0.0))
	_check(title._scrim_shade(title._margin * s) >= 0.35,
		"the labels start on the plate (%.2f)" % title._scrim_shade(title._margin * s))
	_check(title._scrim_shade(reach + 2.0) <= 0.01,
		"the plate is gone a little past the buttons (%.0f px)" % reach)
	_check(title._scrim_shade(960.0) <= 0.01, "the middle of the screen is undarkened")
	_check(title._scrim_shade(1900.0) <= 0.01, "the right edge is undarkened")
	# One sample per drawn square, which is what the eye gets: a plate with a short tail has
	# four of them and a ramp has two dozen.
	var cell: float = title._cell_size()
	var tones := {}
	var sample := cell * 0.5
	while sample < reach:
		tones[snappedf(title._scrim_shade(sample), 0.001)] = true
		sample += cell
	_check(tones.size() >= 10,
		"the plate is a gradient, not a handful of tones (%d over %.0f px)" % [tones.size(), reach])
	var lightens := true
	var last: float = title._scrim_shade(0.0)
	var probe_x := 0.0
	while probe_x < reach:
		probe_x += 4.0
		var now: float = title._scrim_shade(probe_x)
		if now > last + 0.001:
			lightens = false
		last = now
	_check(lightens, "the plate only ever lightens towards the world")

	# The noise is per square, so the question is whether neighbouring squares actually
	# differ. A plate that only ramps has one tone per column, and no amount of sampling
	# inside a column finds a second one - so a 6 x 6 block of plate is thirty-six squares
	# and should be close to thirty-six tones, not six.
	var block_tones := {}
	for row in range(10, 16):
		for col in range(2, 8):
			block_tones[snappedf(title._cell_alpha(col, row), 0.001)] = true
	_check(block_tones.size() >= 24,
		"the plate carries per-square noise (%d tones in a 6x6 block)" % block_tones.size())
	var column_tones := {}
	for row in range(10, 20):
		column_tones[snappedf(title._cell_alpha(3, row), 0.001)] = true
	_check(column_tones.size() >= 6,
		"the noise varies down a column too (%d tones)" % column_tones.size())

	# The wind: squares leave the plate to the right and the plate heals behind them. The probe
	# steps the same `_process` the screen runs, so what it measures is the real timing.
	title._lifted.clear()
	title._healing.clear()
	for i in range(40):
		title._process(1.0 / 30.0)
	_check(not title._lifted.is_empty(),
		"squares lift off the plate (%d in the air)" % title._lifted.size())
	if not title._lifted.is_empty():
		var lift: Dictionary = title._lifted.values()[0]
		var at_start: Vector2 = lift["origin"] + lift["velocity"] * float(lift["age"])
		title._process(0.1)
		var at_now: Vector2 = lift["origin"] + lift["velocity"] * float(lift["age"])
		_check(at_now.x > at_start.x + 1.0,
			"a lifted square travels to the right (%.0f px)" % (at_now.x - at_start.x))
		_check(absf(lift["velocity"].y) > 0.0, "the wind is not perfectly level")
	for i in range(60):
		title._process(1.0 / 30.0)
	_check(not title._healing.is_empty(),
		"the plate heals behind it (%d fading back in)" % title._healing.size())

	# The still-plate form keeps the noise and stops the wind.
	title._motion = false
	title._lifted.clear()
	title._healing.clear()
	for i in range(60):
		title._process(1.0 / 30.0)
	_check(title._lifted.is_empty(), "the still plate leaves the wind out")
	_check(not title._jitter.is_empty(), "the still plate keeps the noise")
	title._motion = true
	title.queue_free()
	await process_frame


## The rows are the game's own button, and the one thing this screen adds is the colour each
## one turns while it is current. A stylebox tint is a MULTIPLY of the texture's own fill, so
## the check multiplies it back: what the button draws is the hex the screen means, not a
## modulate near it. It also pins the empty focus box, because Godot draws that stylebox OVER
## the state's, and a filled one would hide the press without failing anything else.
func _check_title_rows() -> void:
	var title: Control = Title.new()
	root.add_child(title)
	await process_frame
	# In column order: the primary action, the two modes, Settings, Quit. Five is the
	# documented ceiling for this screen (docs/main-menu.md).
	var wanted := [Color("68944e"), Color("54907a"), Color("6f6a8c"), Color("5b7391"),
		Color("934d47")]
	var labels := ["PLAY", "SINGLEPLAYER", "MULTIPLAYER", "SETTINGS", "QUIT"]
	_check(title._buttons.size() == labels.size(),
		"the column is %d rows: %s" % [labels.size(), _labels(title)])
	for i in range(mini(title._buttons.size(), labels.size())):
		_check(String(title._buttons[i].text) == labels[i],
			"row %d is %s (%s)" % [i, labels[i], title._buttons[i].text])
	var fill: Color = Title.BUTTON_FILL
	var drop: float = Title.PRESSED_DARKEN
	for i in range(title._buttons.size()):
		var btn: Button = title._buttons[i]
		var hover := btn.get_theme_stylebox("hover") as StyleBoxTexture
		var got := Color(hover.modulate_color.r * fill.r, hover.modulate_color.g * fill.g,
			hover.modulate_color.b * fill.b)
		_check(got.is_equal_approx(wanted[i]),
			"%s turns its own colour (%s)" % [btn.text, got.to_html(false)])
		var down := btn.get_theme_stylebox("pressed") as StyleBoxTexture
		var pressed := Color(down.modulate_color.r * fill.r, down.modulate_color.g * fill.g,
			down.modulate_color.b * fill.b)
		var darker := Color(wanted[i].r * drop, wanted[i].g * drop, wanted[i].b * drop)
		_check(pressed.is_equal_approx(darker), "%s presses darker than it hovers" % btn.text)
		_check(btn.get_theme_stylebox("focus") is StyleBoxEmpty,
			"%s has no focus fill to cover its press" % btn.text)

	# The light is on the right-hand cards' frames and nowhere else. It crossed the rows and then the
	# wordmark, and both were taken off: a 40-unit face takes the whole band and reads as a texture,
	# and a title has to read as a word before it is allowed to be lit. The check is that neither can
	# come back by accident - a Control under a row, or a material on the label - because both look
	# like "a subtle addition" in a diff and both are visible motion over the thing being read.
	title.size = Vector2(1920, 1080)
	title._layout()
	var on_rows := 0
	for btn in title._buttons:
		for child in btn.get_children():
			var mat := (child as CanvasItem).material as ShaderMaterial if child is CanvasItem else null
			if mat != null and mat.shader == Title.SHEEN_SCRIPT.SHEEN:
				on_rows += 1
	_check(on_rows == 0, "no row carries the light (%d found)" % on_rows)
	_check(title._wordmark.material == null, "the wordmark is not lit (it has a material)")
	title.queue_free()
	await process_frame


## The cover: real bodies, real collisions, a real settle, then hold and swap.
func _labels(title: Control) -> String:
	var out := PackedStringArray()
	for btn in title._buttons:
		out.append(String(btn.text))
	return ", ".join(out)


## The patch card is the last card of the right-hand rail: the supplied 240 x 100 artwork at one
## art pixel per unit, with the heading and version on the guide's marks and the changelog's
## entries in its body. The checks are that it exists under the friends card, that its rect is the
## artwork's, and that every entry fits the body it is drawn into.
func _check_update_log() -> void:
	var title: Control = Title.new()
	root.add_child(title)
	await process_frame
	title.size = Vector2(1920, 1080)
	title.open(true, 12345, "0.1", Color(1.0, 0.76, 0.42), true,
		[{"name": "MY WORLD", "seed": 12345, "when": int(Time.get_unix_time_from_system()) - 7200}])
	# `open` re-takes the size from the viewport, which in a headless run is 64 x 64. The
	# screen's real geometry is the one the window sets, so set it after opening.
	title.size = Vector2(1920, 1080)
	title._layout()
	# The autoload by look-up, not by name, for the same reason as the scrim check.
	var ui: Node = root.get_node_or_null("UIScale")
	var s: float = maxf(float(ui.get("value")) if ui != null else 1.0, 1.0)
	var rect: Rect2 = title._log_rect
	_check(rect.size.x > 0.0, "the update log has a card (%.0f x %.0f)" % [rect.size.x, rect.size.y])
	# The column starts just under the wordmark's underline. At 62 units of air the band read
	# as a missing row, so the gap is bounded here rather than left to the constant alone.
	var underline_y: float = title._mark_rule_y * s
	var gap: float = title._rows_y * s - underline_y
	# Bounded by ONE ROW, not by a taste number: the failure this guards is a band wide enough to
	# read as a row someone forgot, and a row is the only thing that can say what that width is.
	# Since the rule hangs under the word's baseline the gap is often the column's own floor
	# (`FIRST_ROW`), not the 14 units above it, so a tight pixel bound would fail on a tall window.
	_check(gap > 0.0 and gap < Title.ROW_H * s,
		"the column starts under the wordmark, not a row's width down (%.0f px gap, one row is %.0f)"
		% [gap, Title.ROW_H * s])
	# The gap above is measured from the rule's TOP edge, so a rule that grew into it would hide
	# inside that number. It is four bands plus a rim now, and the bands are a bevel: the lit edge
	# has to be the top one, or the rule reads as a groove somebody turned upside down.
	var rule_bottom: float = (title._mark_rule_y + Title.RULE_BAND * 4.0) * s + Title.RULE_EDGE * s
	_check(rule_bottom <= title._rows_y * s,
		"the rule's bands and rim end above the first row (%.1f vs %.1f)"
		% [rule_bottom, title._rows_y * s])
	_check(Title.RULE_HI.get_luminance() > Title.RULE_FACE.get_luminance()
		and Title.RULE_FACE.get_luminance() > Title.RULE_LOW.get_luminance()
		and Title.RULE_LOW.get_luminance() > Title.RULE_SHADE.get_luminance(),
		"the rule's four tones go light to dark, like a bevel and not a groove")
	# The wordmark is sized to the column, so the check is an EDGE against an edge rather than a
	# font size: what the title is for is that its right edge is the buttons' right edge. The
	# width is measured off the font at the size the label was given, which is what it will draw.
	var mark_px := int(round(title._wordmark.get_theme_font_size("font_size")))
	# Measured off the face the label DRAWS with, not the house constant: `_wordmark_size` measures
	# the same way, and a candidate font is the case where the two could come apart - measuring
	# Munro while drawing something else fits the column to the wrong word.
	var mark_face: Font = title._wordmark.get_theme_font("font")
	var mark_w: float = mark_face.get_string_size(title._wordmark.text,
		HORIZONTAL_ALIGNMENT_LEFT, -1, mark_px).x
	var mark_right: float = title._wordmark.position.x + mark_w
	var buttons_right: float = (title._margin + Title.COLUMN) * s
	_check(absf(mark_right - buttons_right) <= 2.0,
		"the wordmark reaches the buttons' right edge (%.1f vs %.1f)" % [mark_right, buttons_right])
	# One white face and no shadow: the border is copies of the word, not a shadow of it, which is
	# why `font_shadow_color` stays at its transparent default.
	_check(title._wordmark.get_theme_color("font_shadow_color").a == 0.0,
		"the wordmark's font shadow is off")
	# The border: the word again, in black, one copy per direction, drawn UNDER the white one. Each
	# copy is checked against the direction it stands for, so what is pinned is the geometry - eight
	# directions, one border out, on whole device pixels - rather than "there are some black labels".
	var border_px: float = Title.WORDMARK_BORDER * s
	var copies: Array[Label] = []
	for child in title.get_children():
		if child is Label and String(child.text) == title._wordmark.text and child != title._wordmark:
			copies.append(child)
	_check(copies.size() == Title.WORDMARK_BORDER_DIRS.size(),
		"the word is bordered by one copy per direction (%d of %d)" % [
			copies.size(), Title.WORDMARK_BORDER_DIRS.size()])
	var behind := 0
	var black := 0
	var same_size := 0
	var dirs_hit := {}
	var worst := 0.0
	for copy in copies:
		if copy.get_index() < title._wordmark.get_index():
			behind += 1
		if copy.get_theme_color("font_color").to_html(false) == "000000":
			black += 1
		if copy.get_theme_font_size("font_size") == mark_px:
			same_size += 1
		var offset: Vector2 = copy.position - title._wordmark.position
		var best := INF
		var hit := -1
		for i in range(Title.WORDMARK_BORDER_DIRS.size()):
			var dir: Vector2 = Vector2(Title.WORDMARK_BORDER_DIRS[i])
			var want := Vector2(roundf(dir.x * border_px), roundf(dir.y * border_px))
			if (offset - want).length() < best:
				best = (offset - want).length()
				hit = i
		worst = maxf(worst, best)
		if not dirs_hit.has(hit):
			dirs_hit[hit] = 0
		dirs_hit[hit] += 1
	_check(behind == copies.size(), "every border copy is drawn behind the word (%d)" % behind)
	_check(black == copies.size(), "the border is black (%d of %d)" % [black, copies.size()])
	_check(same_size == copies.size(),
		"the border is the word's own size, not a bigger one (%d of %d at %d px)" % [
			same_size, copies.size(), mark_px])
	_check(dirs_hit.size() == Title.WORDMARK_BORDER_DIRS.size() and worst <= 0.51,
		"one copy per direction, one border out (worst %.2f px off of %.0f)" % [worst, border_px])
	# The border is drawn inside the air the letters keep: half the gap from each side is all there
	# is, and past it the word fuses into one black mass (the 3-unit version did).
	_check(Title.WORDMARK_BORDER * 2.0 < Title.WORDMARK_GAP,
		"the border fits in the air between the letters (%.1f of %.1f units)" % [
			Title.WORDMARK_BORDER * 2.0, Title.WORDMARK_GAP])
	_check(title._wordmark.position.x - border_px >= 0.0,
		"the border stays on screen (left edge %.0f px)" % (title._wordmark.position.x - border_px))
	_check(not title._log_entries.is_empty(),
		"the log lists the build's entries (%d)" % title._log_entries.size())
	# The card is the BOTTOM of the right-hand rail: under the friends card, in the right-hand
	# half and clear of the column. The two cards above it are fixed artwork, so its height is its
	# own content's and its edges are the only thing keeping it on the grid.
	_check(rect.position.x > title.size.x * 0.5, "the card is in the right-hand half")
	_check(rect.position.y > title.size.y * 0.5,
		"the card is the bottom of the rail (top %.0f)" % rect.position.y)
	var column_right: float = (title._margin + Title.COLUMN) * s
	_check(rect.position.x >= column_right,
		"the card sits right of the column (%.0f >= %.0f)" % [rect.position.x, column_right])
	_check(absf(rect.end.x - (title.size.x - title._margin * s)) <= 0.01,
		"the card's right edge is on the margin (%.0f)" % rect.end.x)
	# The patch card is the last card of the right-hand stack: the profile card is on the
	# wordmark's line, the friends card under it and the patch card under that, one cell apart.
	var profile: Rect2 = title._profile_rect
	_check(absf(profile.position.y - title._wordmark_y * s) <= title._cell,
		"the profile card's top is on the wordmark's line (%.0f)" % profile.position.y)
	_check(absf(profile.end.x - (title.size.x - title._margin * s)) <= title._cell,
		"the profile card's right edge is on the margin (%.0f)" % profile.end.x)
	_check(absf(profile.size.x - Title.PROFILE_CARD_W * s) <= 0.01,
		"the profile card is its artwork's width, at the buttons' scale (%.0f)" % profile.size.x)
	_check(absf(profile.size.y - Title.PROFILE_CARD_H * s) <= 0.01,
		"and its artwork's height (%.0f)" % profile.size.y)
	var friends_rect: Rect2 = title._friends_rect
	_check(rect.position.y >= friends_rect.end.y,
		"the patch card is the last card of the stack (%.0f >= %.0f)" % [rect.position.y,
			friends_rect.end.y])
	_check(rect.position.y - friends_rect.end.y <= title._cell * 2.0,
		"they are one stack, not two islands (%.0f apart)" % (rect.position.y
			- friends_rect.end.y))
	_check(absf(rect.size.x - Title.LOG_CARD_W * s) <= 0.01,
		"the patch card is its artwork's width, at the buttons' scale (%.0f)" % rect.size.x)
	_check(absf(rect.size.y - Title.LOG_CARD_H * s) <= 0.01,
		"and its artwork's height (%.0f)" % rect.size.y)
	var body := int(Title.LOG_BODY_UNITS * s)
	var widest := 0.0
	for entry in title._log_entries:
		widest = maxf(widest, Title.MUNRO_FONT.get_string_size(String(entry),
			HORIZONTAL_ALIGNMENT_LEFT, -1, body).x)
	var room: float = rect.size.x - (Title.LOG_TEXT_X + 8.0) * s
	_check(widest <= room, "every entry fits the art's body (%.0f of %.0f)" % [widest, room])
	var last: float = Title.LOG_FIRST_BASELINE \
		+ float(title._log_entries.size() - 1) * Title.LOG_LINE_H
	_check(last <= Title.LOG_CARD_H - 8.0,
		"the entries end inside the art (%.0f of %.0f)" % [last, Title.LOG_CARD_H])

	# The words sit on the guide's two marks: `WHAT'S NEW` at x 28, the version ending on x 227.
	_check(absf(Title.LOG_TITLE_AT.x - 28.0) <= 0.01
		and absf(Title.LOG_VERSION_RIGHT - 227.0) <= 0.01,
		"the heading and version are on the guide's marks (%.0f, %.0f)" % [
			Title.LOG_TITLE_AT.x, Title.LOG_VERSION_RIGHT])

	# The profile card: the artwork at one art pixel per unit, with the four things it cannot
	# know drawn into its own boxes - the face in the HEAD box, the name and state at the guide's
	# marks, and three real Buttons whose labels sit on the art's icon bands. The numbers come
	# from `assets/textures/gui/PlayerCardGuide.png`; this checks the drawing against them.
	_check(title._profile_rows.size() == Title.PROFILE_ROWS.size(),
		"the profile card has %d rows" % title._profile_rows.size())
	var head_box := Rect2(profile.position + Title.PROFILE_HEAD.position * s,
		Title.PROFILE_HEAD.size * s)
	_check(profile.encloses(head_box), "the skin head fits the artwork's HEAD box")
	_check(is_equal_approx(Title.PROFILE_HEAD.size.x, Title.PROFILE_HEAD.size.y),
		"the HEAD box is square, so the 8x8 face is not stretched")
	_check(absf(head_box.position.x - profile.position.x - 12.0 * s) <= 0.5
		and absf(head_box.position.y - profile.position.y - 10.0 * s) <= 0.5,
		"the head is on the guide's box (%.1f, %.1f)" % [
			head_box.position.x - profile.position.x,
			head_box.position.y - profile.position.y])
	for i in range(title._profile_rows.size()):
		var row: Button = title._profile_rows[i]
		_check(row.visible and row is Button, "row %d is a live button" % i)
		_check(String(row.text) == String(Title.PROFILE_ROWS[i][0]),
			"row %d is %s" % [i, row.text])
		var inside: Rect2 = Rect2(row.position, row.size)
		_check(profile.encloses(inside), "row %d sits inside the card" % i)
		# The art's icons are 8-unit squares on y 51..58, 67..74 and 82..89, so the rows march at
		# 15.5 units; a label on its icon is the whole point of the guide's marks.
		var icon_centre := profile.position.y + (54.5 + 15.5 * float(i)) * s
		_check(absf(row.position.y + row.size.y * 0.5 - icon_centre) <= 1.0,
			"row %d is centred on its icon (%.1f of %.1f)" % [i,
				row.position.y + row.size.y * 0.5, icon_centre])
		var label_x: float = row.position.x + 6.0 * s
		_check(absf(label_x - (profile.position.x + 30.0 * s)) <= 0.5,
			"row %d's label starts on the guide's mark (%.0f)" % [
				i, label_x - profile.position.x])
	title._on_profile_row(1)
	_check(String(title._footer.text).contains("CAPE"),
		"a profile row answers in the footer: %s" % title._footer.text)
	title._process(Title.NOTE_SECONDS + 0.1)
	_check(String(title._footer.text).contains("v0.1"), "the answer clears itself")

	# The friends card is the middle card of the right-hand rail: its own 240 x 180 artwork at one
	# art pixel per unit, under the profile card and above the log, right-aligned to the margin.
	# Its controls sit on the art's own boxes, which is what the constants are for.
	var friends: Rect2 = title._friends_rect
	_check(friends.size.x > 0.0, "the friends card has a rect (%.0f x %.0f)" % [friends.size.x,
		friends.size.y])
	_check(friends.position.x > title.size.x * 0.5, "it is in the right-hand column")
	_check(absf(friends.end.x - profile.end.x) <= 0.01,
		"it shares the profile card's right edge (%.0f)" % friends.end.x)
	_check(absf(friends.size.x - Title.FRIENDS_CARD_W * s) <= 0.01,
		"it is its artwork's width, at the buttons' scale (%.0f)" % friends.size.x)
	_check(absf(friends.size.y - Title.FRIENDS_CARD_H * s) <= 0.01,
		"and its artwork's height (%.0f)" % friends.size.y)
	_check(friends.position.y >= profile.end.y,
		"it sits under the profile card (%.0f >= %.0f)" % [friends.position.y, profile.end.y])
	_check(friends.position.y - profile.end.y <= title._cell * 2.0,
		"one stack, not two islands (%.0f apart)" % (friends.position.y - profile.end.y))
	# The words start where the guide's red bars do: `FRIENDS` at x 28, the search text at x 24
	# (the field's 14-unit inset after its box's x 10) and `Add Friend` six units after the plus.
	_check(absf(Title.FRIENDS_TITLE_AT.x - 28.0) <= 0.01,
		"the header label starts on the guide's mark (%.0f)" % Title.FRIENDS_TITLE_AT.x)
	_check(absf(Title.FRIENDS_STATUS_RIGHT - 219.0) <= 0.01,
		"the state ends on the guide's mark (%.0f, clear of the dot at 223)" % (
			Title.FRIENDS_STATUS_RIGHT))
	var field_box: Rect2 = title._friends_box(Title.FRIENDS_SEARCH_BOX)
	var field_inset: float = (title._friends_search.get_theme_stylebox("normal")
		as StyleBoxFlat).content_margin_left
	_check(absf(title._friends_search.position.x + field_inset
		- (friends.position.x + 24.0 * s)) <= 0.5,
		"the search text starts on the guide's mark (%.1f)" % (
			title._friends_search.position.x + field_inset - friends.position.x))
	var field_rect := Rect2(title._friends_search.position, title._friends_search.size)
	_check(title._friends_search.visible
		and field_rect.position.is_equal_approx(field_box.position)
		and absf(field_rect.size.x - field_box.size.x) <= 0.5
		and absf(field_rect.size.y - (field_box.size.y + s)) <= 0.5,
		"the search field is on the art's box, one unit taller for its baseline")
	_check(title._friends_tabs.size() == Title.FRIENDS_TABS.size(),
		"it has the three tabs (%d)" % title._friends_tabs.size())
	for i in range(title._friends_tabs.size()):
		var tab: Button = title._friends_tabs[i]
		var seg: Rect2 = title._friends_box(Rect2(
			Title.FRIENDS_TAB_BOX.position + Vector2(Title.FRIENDS_TAB_STEP * float(i), 0.0),
			Title.FRIENDS_TAB_BOX.size))
		_check(tab.visible and seg.encloses(Rect2(tab.position, tab.size)),
			"tab %d (%s) is on its art segment" % [i, tab.text])
		_check(absf(tab.position.x - seg.position.x) <= 0.5
			and absf(tab.size.x - seg.size.x) <= 0.5,
			"tab %d covers its segment's width" % i)
		_check(tab.alignment == HORIZONTAL_ALIGNMENT_CENTER,
			"tab %d centres its label" % i)
	var add_box: Rect2 = title._friends_box(Title.FRIENDS_ADD_BOX)
	var add_inset: float = (title._friends_add.get_theme_stylebox("normal")
		as StyleBoxFlat).content_margin_left
	_check(title._friends_add.visible and title._friends_add.text == "Add Friend",
		"Add Friend is a real control (%s)" % title._friends_add.text)
	_check(add_box.encloses(Rect2(title._friends_add.position, title._friends_add.size)),
		"Add Friend is on the art's pill")
	_check(absf(title._friends_add.position.x + add_inset
		- (friends.position.x + 110.0 * s)) <= 0.5,
		"its label starts six units after the art's plus (%.1f)" % (
			title._friends_add.position.x + add_inset - friends.position.x))
	# A tab switch is state, not a screen: the panel stays, the list under it changes.
	title._on_friends_tab(1)
	_check(title._friends_tab == 1, "a tab press moves the panel to that tab")
	title._on_friends_tab(0)
	title._friends_add.pressed.emit()
	_check(String(title._footer.text).contains("MULTIPLAYER"),
		"Add Friend says why it cannot work: %s" % title._footer.text)
	title._process(Title.NOTE_SECONDS + 0.1)

	# The file names the running build, or the card is advertising another one.
	var version := String(ProjectSettings.get_setting("application/config/version", "dev"))
	_check(title._log_version == version,
		"the log's version matches the build (%s / %s)" % [title._log_version, version])

	# The same light on the three cards, which is the other half of it: one surface per card, on the
	# card's own rect, and confined to two texels of frame - light across a card's inside would wash
	# the entries out. These nodes sit over the profile and friends controls, so the pointer has to
	# pass through them or those rows stop answering.
	_check(title._card_sheen.size() == 3,
		"each right-hand card carries a sheen (%d)" % title._card_sheen.size())
	var cards := [title._profile_rect, title._friends_rect, title._log_rect]
	var on_card := 0
	var framed := 0
	var pass_through := 0
	for i in range(mini(cards.size(), title._card_sheen.size())):
		var light: Control = title._card_sheen[i]
		var want: Rect2 = cards[i]
		if light.visible and light.position.is_equal_approx(want.position) \
				and light.size.is_equal_approx(want.size):
			on_card += 1
		if light.mouse_filter == Control.MOUSE_FILTER_IGNORE:
			pass_through += 1
		var mat := light.material as ShaderMaterial
		if mat != null and float(mat.get_shader_parameter("ring_width")) >= 2.0 * s:
			framed += 1
	_check(on_card == 3, "the sheen is on each card's own rect (%d of 3)" % on_card)
	_check(pass_through == 3, "the cards' sheen lets the pointer through (%d of 3)"
		% pass_through)
	_check(framed == 3, "the card's light is on its frame, not its face (%d of 3)" % framed)
	title._motion = false
	title._layout()
	var card_out := 0
	for light in title._card_sheen:
		if not light.visible:
			card_out += 1
	_check(card_out == 3, "Reduce Motion puts the cards' light out (%d of 3)" % card_out)
	title._motion = true
	title._layout()
	title.queue_free()
	await process_frame


## The world list is a page of the title screen: SINGLEPLAYER swaps the column, one row per
## save plus BACK, and the footer becomes the selected world's detail instead of the launch's
## seed. Escape is the same gesture as BACK, and a picked world is the layer's business.
func _check_world_page() -> void:
	var title: Control = Title.new()
	root.add_child(title)
	await process_frame
	title.size = Vector2(1920, 1080)
	var world := {"name": "MY WORLD", "seed": 12345,
		"when": int(Time.get_unix_time_from_system()) - 7200}
	title.open(true, 12345, "0.1", Color(1.0, 0.76, 0.42), true, [world])
	title.size = Vector2(1920, 1080)
	title._layout()

	title._on_singleplayer()
	_check(title._page == Title.PAGE_WORLDS, "Singleplayer opens the world list")
	_check(title._buttons.size() == 2, "the list is one world and Back (%s)" % _labels(title))
	if title._buttons.size() == 2:
		_check(String(title._buttons[0].text) == "MY WORLD", "the world row is named")
		_check(String(title._buttons[1].text) == "BACK", "Back is the last row")
	_check(String(title._footer.text).contains("seed 12345"),
		"the footer is the selected world's detail: %s" % title._footer.text)
	_check(String(title._footer.text).contains("2 h ago"),
		"the detail says when it was last saved: %s" % title._footer.text)
	_check(title._buttons[0].has_focus(), "the world row holds focus on the list")

	# The quit row does not exist on this page, so arming it must do nothing rather than
	# index the list's rows.
	title._on_quit()
	_check(not title._quit_armed, "Quit is not armed on a page with no Quit row")

	# A picked world is the same signal as the primary action.
	var hits := [0]
	title.world_chosen.connect(func(): hits[0] += 1)
	title._on_world(0)
	_check(hits[0] == 1, "picking a world asks the layer to enter it")
	title._on_world(7)
	_check(hits[0] == 1, "a world index that is not there does nothing")

	title._on_back()
	_check(title._page == Title.PAGE_TITLE, "Back returns to the title")
	_check(title._buttons.size() == 5, "the title column is back to five rows")
	_check(String(title._footer.text).contains("v0.1"),
		"the footer returns to the launch's own status: %s" % title._footer.text)

	# Multiplayer answers in the footer, and the answer expires on its own.
	title._on_multiplayer()
	_check(String(title._footer.text).contains("MULTIPLAYER"),
		"Multiplayer says it is not here: %s" % title._footer.text)
	title._process(Title.NOTE_SECONDS + 0.1)
	_check(String(title._footer.text).contains("v0.1"),
		"the note clears itself: %s" % title._footer.text)

	# Escape is the same gesture as Back.
	title._on_singleplayer()
	var esc := InputEventAction.new()
	esc.action = "ui_cancel"
	esc.pressed = true
	title._unhandled_key_input(esc)
	_check(title._page == Title.PAGE_TITLE, "Escape leaves the world list")

	# A first run with no save still has a page, and it says so.
	var empty: Control = Title.new()
	root.add_child(empty)
	await process_frame
	empty.size = Vector2(1920, 1080)
	empty.open(false, null, "0.1", Color(1.0, 0.76, 0.42), true, [])
	empty.size = Vector2(1920, 1080)
	empty._layout()
	empty._on_singleplayer()
	_check(empty._buttons.size() == 2 and String(empty._buttons[0].text) == "NO WORLDS YET",
		"no saves reads as no worlds: %s" % _labels(empty))
	empty.queue_free()
	title.queue_free()
	await process_frame



## The curtain's lattice, as the native class sizes it (`kGridCols`), and the two phases a
## waiting probe polls for: the fall has ended, and the blast is on its way out.
const CURTAIN_GRID_COLS := 12
const CURTAIN_PHASE_COVER := 1
const CURTAIN_PHASE_HOLD := 2
const CURTAIN_PHASE_REVEAL := 5

func _check_curtain() -> void:
	var curtain: Control = UIBlockCurtain.new()
	root.add_child(curtain)
	# One frame before sizing: `_ready` runs on the first idle frame, and it sets the
	# node's own size from the viewport. Sizing and playing before it runs is a race
	# the probe would lose silently, with the whole process loop switched off.
	await process_frame
	curtain.size = Vector2(1920, 1080)
	_check(not curtain.is_active(), "the wall starts idle")

	var hits := [0]
	curtain.covered.connect(func(): hits[0] += 1)
	curtain.play_cover(false)
	# The sheet is the grid across and a screenful of rows down, plus one row past the
	# bottom edge it starts above.
	_check(curtain.get_body_count() >= CURTAIN_GRID_COLS * 7
			and curtain.get_body_count() % CURTAIN_GRID_COLS == 0,
		"the sheet is a whole number of blocks wide, a screenful deep (%d)"
			% curtain.get_body_count())

	# Tumble, sampled while they are still in the air.
	for i in range(10):
		await physics_frame
	var states: Array = curtain.body_states()
	var spun := 0
	for state in states:
		if absf(float(state.rotation)) > 0.02:
			spun += 1
	_check(spun > states.size() / 3,
		"the blocks tumble as they fall (%d of %d)" % [spun, states.size()])

	# The pile settles when the engine says so, not when a timer says so: the phase leaves
	# the cover on its own, once the blocks have stopped moving.
	var started := Time.get_ticks_msec()
	while curtain.get_phase() == CURTAIN_PHASE_COVER and Time.get_ticks_msec() - started < 10000:
		await physics_frame
	var settle_seconds := float(Time.get_ticks_msec() - started) / 1000.0
	_check(curtain.get_phase() == CURTAIN_PHASE_HOLD, "the pile settles")
	_check(settle_seconds >= 0.3 and settle_seconds < 5.0,
		"the fall decided the timing: %.2f s to settle" % settle_seconds)

	# Collision, measured rather than assumed: at least one block is resting on another,
	# and no two are driven into each other. The overlap test is a real separating-axis
	# check, because the pile is free: two blocks side by side in the same row are
	# legitimately level, so "close in y" says nothing on its own.
	var side: float = curtain.get_side()
	var landed: Array = curtain.body_states()
	# A block is drawn at the cell size and collides at a little less than it; the overlap
	# test has to be made of the collider, or every resting neighbour reads as interpenetrating.
	var collider: float = float(landed[0].collider) if not landed.is_empty() else side
	var stacked := 0
	var deepest := -INF
	for i in range(landed.size()):
		for j in range(i + 1, landed.size()):
			var overlap := _overlap_depth(landed[i], landed[j], collider)
			deepest = maxf(deepest, overlap)
			var a: Vector2 = landed[i].position
			var b: Vector2 = landed[j].position
			if absf(a.x - b.x) <= side * 0.5 and overlap <= 0.0:
				var dy := absf(a.y - b.y)
				if dy > side * 0.8 and dy < side * 1.2:
					stacked += 1
	_check(stacked > 0, "blocks rest on blocks (%d stacked pairs)" % stacked)
	# A hard landing is allowed to squash the solver a little - the blocks are black on
	# black, so a few pixels of overlap is invisible - but not to merge them: more than a
	# sixth of a block means the pile is being driven through itself.
	_check(deepest <= collider * 0.15,
		"no two blocks are driven into each other (deepest %.1f px of %.0f)" % [deepest, collider])

	# The hold: the pile must stand still while the wall closes.
	var standing: Array = curtain.body_states()
	for i in range(12):
		await physics_frame
	_check(curtain.get_phase() == CURTAIN_PHASE_HOLD, "still holding after the settle")
	var moved := 0.0
	var now: Array = curtain.body_states()
	for i in range(mini(now.size(), standing.size())):
		var before: Vector2 = standing[i].position
		var after: Vector2 = now[i].position
		moved = maxf(moved, (after - before).length())
	_check(moved < 0.5, "no block moves during the hold (worst %.2f px)" % moved)

	# The squares swell until the viewport is covered, so the size is measured rather than
	# assumed: it is whatever this pile needed.
	var settled_at := Time.get_ticks_msec()
	while not curtain.is_sealed() and Time.get_ticks_msec() - settled_at < 2500:
		await physics_frame
	var sealed_in := float(Time.get_ticks_msec() - settled_at) / 1000.0
	_check(curtain.is_sealed(),
		"the wall closes while it holds (%.2f s in, squares at %.2f)"
		% [sealed_in, curtain.get_draw_scale()])
	_check(curtain.get_draw_scale() > 1.0, "it closed by swelling, not by reaching the ceiling")

	# Filling the screen, exactly: every scanline across the viewport, not a sample grid.
	# A sampled check is what passed a wall with a visible hairline in it.
	var exact: Dictionary = curtain.scanline_coverage(1.0, 0.2)
	_check(int(exact.gaps) == 0 and exact.ratio >= 0.99999,
		"the wall covers every scanline before the swap (%d gaps, %.4f)" % [int(exact.gaps), exact.ratio])

	while hits[0] == 0 and Time.get_ticks_msec() - settled_at < 4000:
		await physics_frame
	var hold_seconds := float(Time.get_ticks_msec() - settled_at) / 1000.0
	_check(hits[0] == 1, "the cover emits covered once (%d)" % hits[0])
	_check(hold_seconds >= 0.5, "the wall stood still for %.2f s before the swap" % hold_seconds)
	_check(curtain.is_grid_up(), "the pile is replaced by a lattice before the drop")

	# Reveal: the lattice drops out of frame.
	var revealed := [0]
	curtain.revealed.connect(func(): revealed[0] += 1)
	curtain.play_reveal()
	var reveal_at := Time.get_ticks_msec()
	while revealed[0] == 0 and Time.get_ticks_msec() - reveal_at < 4000:
		await physics_frame
	_check(revealed[0] == 1, "reveal emits revealed once (%d)" % revealed[0])
	_check(float(Time.get_ticks_msec() - reveal_at) / 1000.0 <= 2.0,
		"the pile falls out of frame (%.2f s)" % (float(Time.get_ticks_msec() - reveal_at) / 1000.0))
	_check(not curtain.visible and curtain.body_states().is_empty(),
		"the curtain hides itself and frees the bodies")
	curtain.queue_free()


## The transition cannot strand itself: the cover has to arrive without anyone touching
## anything, and within a bounded beat of the wall going up. The sabotage arm this check
## used to run - moving the pile off screen where no swell could ever cover - went with the
## script's body list; what is left is the timing half, which is what the player feels.
func _check_curtain_fuse() -> void:
	var curtain: Control = UIBlockCurtain.new()
	root.add_child(curtain)
	await process_frame
	curtain.size = Vector2(1280, 720)
	var hits := [0]
	curtain.covered.connect(func(): hits[0] += 1)
	curtain.play_cover(false)
	var started := Time.get_ticks_msec()
	var covered_in := -1.0
	while hits[0] == 0 and Time.get_ticks_msec() - started < 12000:
		await physics_frame
		covered_in = float(Time.get_ticks_msec() - started) / 1000.0
	_check(hits[0] == 1, "the wall covers with no input (%.2f s)" % covered_in)
	_check(curtain.is_grid_up(), "the covered wall hands over to the lattice")
	_check(hits[0] == 1 and covered_in <= 8.0, "the beat is bounded (%.2f s)" % covered_in)
	curtain.play_reveal()
	var reveal_at := Time.get_ticks_msec()
	while curtain.visible and Time.get_ticks_msec() - reveal_at < 4000:
		await physics_frame
	_check(not curtain.visible, "the reveal still ends it")
	curtain.queue_free()
	await process_frame


## Separating-axis overlap of two rotated squares: how far one is inside the
## other, in pixels. Negative means they are apart.
func _overlap_depth(a: Dictionary, b: Dictionary, side: float) -> float:
	var right_a := Vector2.RIGHT.rotated(float(a.rotation))
	var down_a := Vector2.DOWN.rotated(float(a.rotation))
	var right_b := Vector2.RIGHT.rotated(float(b.rotation))
	var down_b := Vector2.DOWN.rotated(float(b.rotation))
	var axes := [right_a, down_a, right_b, down_b]
	var delta: Vector2 = b.position - a.position
	var depth := INF
	for axis in axes:
		var ra: float = (absf(axis.dot(right_a)) + absf(axis.dot(down_a))) * side * 0.5
		var rb: float = (absf(axis.dot(right_b)) + absf(axis.dot(down_b))) * side * 0.5
		depth = minf(depth, ra + rb - absf(delta.dot(axis)))
	return depth


## Skip is the escape hatch, and it is thrown rather than cut: the wall goes up at once
## and comes apart away from where the player pressed.
func _check_curtain_skip() -> void:
	var curtain: Control = UIBlockCurtain.new()
	root.add_child(curtain)
	await process_frame
	curtain.size = Vector2(1280, 720)
	var hits := [0]
	var revealed := [0]
	curtain.covered.connect(func(): hits[0] += 1)
	curtain.revealed.connect(func(): revealed[0] += 1)
	curtain.play_cover(false)
	# Pressed while the sheet is still falling: the case that used to skip with nothing
	# on screen to throw.
	for i in range(4):
		await physics_frame
	var press := Vector2(320.0, 240.0)
	curtain.skip(press)
	_check(hits[0] == 1, "skip emits covered at once (%d)" % hits[0])
	_check(curtain.get_phase() == CURTAIN_PHASE_REVEAL and curtain.is_grid_up(),
		"skip raises the whole wall and starts throwing it")
	var thrown: int = curtain.get_cell_count()
	_check(thrown > 12, "the blast is the wall, not a few blocks (%d)" % thrown)
	for i in range(8):
		await process_frame
	var away := 0
	for cell in curtain.cell_states():
		var home: Vector2 = Vector2(float(cell.x), float(cell.y)) \
			+ Vector2(float(cell.size), float(cell.size)) * 0.5
		var offset: Vector2 = cell.offset
		if ((home + offset) - press).length() > (home - press).length() + 2.0:
			away += 1
	_check(away >= thrown * 9 / 10,
		"the blocks fly away from the press (%d of %d)" % [away, thrown])
	var started := Time.get_ticks_msec()
	while revealed[0] == 0 and Time.get_ticks_msec() - started < 3000:
		await process_frame
	_check(revealed[0] == 1, "the blast finishes the transition")
	_check(float(Time.get_ticks_msec() - started) / 1000.0 <= 1.6,
		"the blast is quick (%.2f s)" % (float(Time.get_ticks_msec() - started) / 1000.0))
	_check(not curtain.visible, "the curtain hides itself after the blast")
	curtain.queue_free()


## The curtain's fade form draws no bodies at all and fades both ways, holding the same
## beat. The Reduce Motion setting that used to reach it is gone (the transition now
## always runs its blocks), but the path is still the module's own API and is pinned
## here so it does not rot while nothing calls it.
func _check_curtain_fade() -> void:
	var curtain: Control = UIBlockCurtain.new()
	root.add_child(curtain)
	await process_frame
	curtain.size = Vector2(1920, 1080)
	var hits := [0, 0]
	curtain.covered.connect(func(): hits[0] += 1)
	curtain.revealed.connect(func(): hits[1] += 1)
	curtain.play_cover(true)
	var started := Time.get_ticks_msec()
	while hits[0] == 0 and Time.get_ticks_msec() - started < 3000:
		await physics_frame
	_check(hits[0] == 1 and curtain.get_body_count() == 0,
		"the fade form covers with no bodies")
	_check(float(Time.get_ticks_msec() - started) / 1000.0 >= 0.5,
		"the fade form holds the same beat")
	curtain.play_reveal()
	started = Time.get_ticks_msec()
	while hits[1] == 0 and Time.get_ticks_msec() - started < 3000:
		await physics_frame
	_check(hits[1] == 1, "the fade form reveals by fading back")
	curtain.queue_free()


## The live half: boot the real scene, then drive the menu the way a player does.
func _check_live_menu() -> void:
	var main: Node = (load("res://Main.tscn") as PackedScene).instantiate()
	root.add_child(main)
	current_scene = main
	await process_frame
	await process_frame

	var menu: Node = root.get_node_or_null("MenuLayer")
	_check(menu != null, "the menu layer autoload exists")
	if menu == null:
		return
	await process_frame
	await process_frame

	var player: Node = main.get_node("Player")
	var hotbar: Node = main.get_node("HUD/Hotbar")
	var title: Control = menu._title
	_check(title != null and title.visible, "the title screen is up at boot")
	_check(player.is_settings_open(), "the title freezes the player")
	_check(not hotbar.visible, "the title hides the hotbar")
	var viewport: Vector2 = root.get_visible_rect().size
	_check(title.size == viewport,
		"the title fills the viewport (%.0f x %.0f of %.0f x %.0f)" % [
			title.size.x, title.size.y, viewport.x, viewport.y])

	var primary := String(title._buttons[0].text)
	var has_world: bool = title.has_world()
	_check(primary == ("CONTINUE" if has_world else "PLAY"),
		"the primary action names the save state: %s (world=%s)" % [primary, has_world])
	var live_seed = menu._current_seed()
	_check(String(title._footer.text).contains("seed %d" % int(live_seed)) if live_seed != null
		else String(title._footer.text).contains("new world"),
		"the footer names the world: %s" % title._footer.text)
	_check(title._buttons[0].has_focus(), "the primary action holds focus on open")


	# Quit is two presses: the first arms the row, and it disarms on its own.
	title._on_quit()
	_check(String(title._buttons[title._quit_index].text).begins_with("QUIT?"),
		"the first Quit press only arms it: %s" % title._buttons[title._quit_index].text)
	title._process(3.0)
	_check(String(title._buttons[title._quit_index].text) == "QUIT",
		"an armed Quit disarms itself")

	# Settings hands the screen over and comes back to the title.
	menu._on_settings()
	await process_frame
	await process_frame
	var settings: Node = menu._settings_menu
	_check(settings != null and settings.is_open, "Settings opens the existing menu")
	_check(not title.visible, "the title steps back behind Settings")
	if settings != null:
		settings._close()
	await process_frame
	await process_frame
	_check(title.visible, "closing Settings returns to the title")
	_check(player.is_settings_open(), "the player is still frozen after Settings")

	# Start: cover, release, reveal.
	menu._on_start()
	var started := Time.get_ticks_msec()
	while menu._busy and Time.get_ticks_msec() - started < 12000:
		await process_frame
	_check(not menu._busy, "the transition finished")
	_check(not player.is_settings_open(), "Play hands the player control back")
	_check(hotbar.visible, "Play restores the hotbar")
	_check(not title.visible, "the title is gone after Play")
	_check(not menu._curtain.visible, "the curtain is gone after the reveal")
	_check_quit_wired()
	# Free the menu's own nodes before quitting as well: they live under the
	# autoload, and a quit from a coroutine leaves a CanvasLayer's children to be
	# reported as leaked at exit, which looks like a defect in the probe.
	menu.queue_free()
	main.queue_free()
	await process_frame
	await process_frame


## Quit is the one action not exercised above: assert the wiring exists instead of
## clicking it, which would end the probe before it reported.
func _check_quit_wired() -> void:
	var menu: Node = root.get_node_or_null("MenuLayer")
	_check(menu._title.quit_pressed.get_connections().size() > 0, "Quit is wired to the layer")
