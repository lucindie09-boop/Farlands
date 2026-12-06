extends Control

@onready var player_controller = get_node("/root/Main/Player")

const MUNRO_FONT: Font = preload("res://assets/fonts/munro.ttf")

const MAX_MESSAGES = 100
const LOG_FONT_SIZE = 20
const INPUT_FONT_SIZE = 22
const INPUT_HEIGHT = 40.0
const INPUT_WIDTH_RATIO = 1.0
const H_MARGIN = 8.0
const COLOR_SYSTEM = Color(1.0, 0.85, 0.4)
const COLOR_PLAYER = Color.WHITE
const COLOR_ERROR = Color(1.0, 0.45, 0.45)
const COLOR_SUCCESS = Color(0.6, 0.95, 0.6)
# Only for a DLL without get_biome_search_radius: ring 54 of a 16-block walk is
# 864 blocks, the last ring the search's 12,000-probe budget covers in full.
const BIOME_SEARCH_RADIUS_FALLBACK := 864

var is_open = false
var messages: Array = []  # Array of {text: String, color: Color, spot: Vector3}
# Where each clickable line was drawn last, in this Control's coordinates, with the
# place it sends you: Array of {rect: Rect2, spot: Vector3}. Filled by _draw, the
# only place that knows the wrap; a click reads both from the same entry, so a line
# added or scrolled since the last draw cannot be confused with another.
var _click_spots: Array = []
# Lines that COPY their payload instead of sending the player somewhere: Array of {rect, text}.
# A message carries one when `_add_message` was given a `copy`, which is only `/coords` today.
var _copy_spots: Array = []
var _scroll_offset: float = 0.0  # Pixels scrolled back into chat history (0 = newest)
var _history: Array[String] = []
var _history_index = -1
var _input_edit: LineEdit = null
var _ghost_label: Label = null
var _completion_matches: Array[String] = []
var _completion_index = -1
var _completing = false
var _ghost_text: String = ""
var _pulse_time: float = 0.0
var _completion_word_start: int = -1  # Track where the completion word started
var _completion_original_word: String = ""  # Remember the original word before completion
var _tab_held: bool = false
var _tab_hold_time: float = 0.0
var _tab_cycle_delay: float = 0.1875
var _up_held: bool = false
var _up_hold_time: float = 0.0

const COMMANDS := ["/help", "/give", "/tp", "/up", "/coords", "/fly", "/time", "/locatebiome", "/summon", "/clearmobs", "/spikes", "/paste", "/clearchat", "/clearinv", "/version", "/genstats", "/squish", "/texturepack", "/testicons"]
## `/summon`'s mobs, by the name the command takes (lower-cased), to the ToolLoader tool that makes
## one. Every mob is the SAME tool (`scripts/goblin_spawn.gd`, registered as "goblin", the first
## mob it could spawn), and the command hands that tool the name it was asked for: the body's
## data/mobs.json entry decides everything else, so nothing in this file knows what a goblin is.
const MOBS := {"goblin": "goblin", "zombie": "goblin"}
## The most one `/summon` will make. A few hundred is already a stress test; a typo asking for ten
## thousand is a frozen window, because every body is built and posed on the frame the command runs.
const SUMMON_MAX := 500
const BIOME_NAMES := ["ocean", "hills", "plains"]
# A build bigger than this is refused rather than written. This is a guard
# against a file that is not a building at all (a corrupted size field turns into
# a million-cell plan), not a budget: real builds get past it. The first write is
# still one pass, so a paste of a few hundred thousand cells does hitch for a
# moment while it lands; the cells whose chunks are missing are written later as
# those chunks generate, which is what keeps the hitch from also being a hole.
const PASTE_MAX_CELLS := 2000000
const PASTE_KEYWORDS := ["undo", "fluids", "gaps", "air", "strict"]
# The times /time set accepts, in the order a day reaches them. day_time 0 is midnight
# and 0.5 noon (DayNightCycle: the sun's elevation is sin((time - 0.25) * 2*PI), so it
# stands on the horizon at 0.25 and 0.75). day and night are one step past those two
# horizons, which is why day is the 0.35 a world opens on and night is its mirror.
const TIME_OF_DAY := {"dawn": 0.25, "day": 0.35, "noon": 0.5, "dusk": 0.75, "night": 0.85, "midnight": 0.0}
const TIME_VERBS := ["set", "speed"]

# Thousands separators. The generation counts run to seven and eight digits, and
# an unformatted run of digits is how a wrong one goes unnoticed.
func _fmt_count(n: int) -> String:
	var digits := str(absi(n))
	var out := ""
	var placed := 0
	for i in range(digits.length() - 1, -1, -1):
		out = digits[i] + out
		placed += 1
		if placed % 3 == 0 and i > 0:
			out = "," + out
	return "-" + out if n < 0 else out

# A share of a few million: one decimal is enough to read the big ones, and the
# small ones keep a second so 0.3% and 0.03% do not both print as "0.0%".
func _pct(part: int, whole: int) -> String:
	if whole <= 0:
		return "0%"
	var ratio := 100.0 * float(part) / float(whole)
	if ratio >= 1.0:
		return "%.1f%%" % ratio
	return "%.2f%%" % ratio

# A speed multiplier: 2x, 0.5x, 12000x. String.num drops the decimals that are not
# there; only the ".0" of a whole number is left to drop here.
func _fmt_speed(v: float) -> String:
	return String.num(v, 3).trim_suffix(".0")

# The minutes into a day for a clock time -- the same HH:MM the F3 screen prints -- or -1
# when the text is not one. 1,440 to a day because a day is 24 hours however long it takes,
# which is what makes the two agree.
func _clock_minutes(text: String) -> int:
	var bits := text.split(":")
	if bits.size() != 2 or not bits[0].is_valid_int() or not bits[1].is_valid_int():
		return -1
	var hours := bits[0].to_int()
	var minutes := bits[1].to_int()
	if hours < 0 or hours > 23 or minutes < 0 or minutes > 59:
		return -1
	return hours * 60 + minutes

# What /time set accepts, in the form the hints and usage lines show it. The six names
# come from the map above, so a seventh needs to be added in one place.
func _time_forms() -> String:
	return "<%s|HH:MM>" % "|".join(TIME_OF_DAY.keys())

func _chat_scale() -> float:
	return 1.0  # Chat is not affected by the global GUI scale

# Where a build file is looked for, in order: as an exact path, then by name in a
# schematics folder (the project's, then the user's), then in the project and user
# roots. A bare name is tried with the extension left off, since both formats are
# recognised by their contents rather than their name.
# Where build files live and how a name opens them is shared with the wand's
# menu, so it lives in one place (schematic_files.gd) rather than here.
const SchematicFiles := preload("res://scripts/schematic_files.gd")

func _resolve_paste_path(file_name: String) -> String:
	return SchematicFiles.resolve(file_name)

# The build files the folders hold, for /paste list and for tab completion.
func _list_schematic_files() -> Array[String]:
	return SchematicFiles.list()

func _apply_input_layout():
	var sc := _chat_scale()
	_input_edit.offset_left = (H_MARGIN * sc)
	_input_edit.offset_right = -(H_MARGIN * sc)
	_input_edit.offset_bottom = -(H_MARGIN * sc)
	_input_edit.offset_top = -(INPUT_HEIGHT * sc) - (H_MARGIN * sc)
	_input_edit.add_theme_font_size_override("font_size", int(INPUT_FONT_SIZE * sc))
	_ghost_label.add_theme_font_size_override("font_size", int(INPUT_FONT_SIZE * sc))

func _ready():
	mouse_filter = Control.MOUSE_FILTER_IGNORE
	_input_edit = LineEdit.new()
	_input_edit.max_length = 256
	_input_edit.placeholder_text = "Type a message or command..."
	_input_edit.add_theme_font_override("font", MUNRO_FONT)
	_input_edit.add_theme_color_override("font_color", Color.WHITE)
	_input_edit.add_theme_color_override("font_placeholder_color", Color(1, 1, 1, 0.45))
	_input_edit.add_theme_color_override("caret_color", Color.WHITE)
	_input_edit.caret_blink = true
	_input_edit.caret_blink_interval = 0.5
	var box := StyleBoxFlat.new()
	box.bg_color = Color(0, 0, 0, 0.55)
	box.corner_radius_top_left = 4
	box.corner_radius_top_right = 4
	box.corner_radius_bottom_left = 4
	box.corner_radius_bottom_right = 4
	box.content_margin_left = 12.0
	box.content_margin_right = 12.0
	box.content_margin_top = 6.0
	box.content_margin_bottom = 6.0
	_input_edit.add_theme_stylebox_override("normal", box)
	_input_edit.add_theme_stylebox_override("focus", box)
	_input_edit.text_submitted.connect(_on_text_submitted)
	_input_edit.text_changed.connect(_on_text_changed)
	add_child(_input_edit)
	_input_edit.set_anchors_preset(Control.PRESET_BOTTOM_LEFT)
	_input_edit.anchor_right = INPUT_WIDTH_RATIO
	_input_edit.visible = false
	
	# Ghost label for inline autocomplete suggestions
	_ghost_label = Label.new()
	_ghost_label.add_theme_font_override("font", MUNRO_FONT)
	_ghost_label.add_theme_color_override("font_color", Color(1, 1, 1, 0.3))
	_ghost_label.mouse_filter = Control.MOUSE_FILTER_IGNORE
	_ghost_label.set_anchors_preset(Control.PRESET_TOP_LEFT)
	_ghost_label.offset_left = 0
	_ghost_label.offset_top = 0
	_ghost_label.offset_right = 0
	_ghost_label.offset_bottom = 0
	_ghost_label.visible = false
	add_child(_ghost_label)
	_apply_input_layout()
	
	_add_message("Welcome! Type /help for a list of commands.", COLOR_SYSTEM)

func _process(delta):
	_poll_pending_paste()
	_poll_biome_search()
	if is_open and not _ghost_text.is_empty():
		_pulse_time += delta
		var pulse_alpha = 0.25 + 0.15 * sin(_pulse_time * 3.0)
		_ghost_label.add_theme_color_override("font_color", Color(1, 1, 1, pulse_alpha))
	
	# Handle tab hold auto-cycling
	if _tab_held and not _completion_matches.is_empty():
		_tab_hold_time += delta
		if _tab_hold_time >= _tab_cycle_delay:
			_perform_tab_cycle(true)  # Forward cycle
			_tab_hold_time = 0.0
	
	# Handle up arrow hold auto-cycling
	if _up_held and not _completion_matches.is_empty():
		_up_hold_time += delta
		if _up_hold_time >= _tab_cycle_delay:
			_perform_tab_cycle(true)  # Forward cycle
			_up_hold_time = 0.0

# /locatebiome's walk, off the frame. A probe is a whole column's climate and
# surface (~0.3 ms) and a far answer is thousands of them, so the search gets a
# generator of its own (ChunkManager.make_biome_search) and a thread, and answers
# into the chat when it lands instead of freezing the frame it was typed on. One
# at a time, so two answers cannot arrive out of order.
var _search_thread: Thread = null
var _search: RefCounted = null
var _search_name := ""
var _search_radius := 0
var _search_started_usec := 0
# The line the search announced itself with, which its answer replaces: one
# command is one line of chat, not a "looking" line left above the result.
var _search_line := ""

func _start_biome_search(chunk_manager: Node, biome_name: String, cx: int, cz: int,
		radius: int) -> void:
	if _search_thread != null:
		_add_message("Still looking for %s - one at a time." % _search_name, COLOR_ERROR)
		return
	var search: RefCounted = chunk_manager.call("make_biome_search")
	if search == null:
		# A DLL without the search object: the same answer, asked for on the frame.
		_report_biome_search(chunk_manager.find_biome(biome_name, cx, cz, radius), biome_name, radius)
		return
	_search_name = biome_name
	_search_radius = radius
	_search = search
	_search_started_usec = Time.get_ticks_usec()
	_search_thread = Thread.new()
	# The search only reads its own generator: no scene tree, no world state.
	_search_thread.start(func(): return search.call("find", biome_name, cx, cz, radius))
	_search_line = "Looking for the nearest %s..." % biome_name
	_add_message(_search_line, COLOR_SYSTEM)

func _poll_biome_search() -> void:
	if _search_thread == null or _search_thread.is_alive():
		return
	var result: Dictionary = _search_thread.wait_to_finish()
	_search_thread = null
	_search = null
	_report_biome_search(result, _search_name, _search_radius)

func _report_biome_search(result: Dictionary, biome_name: String, radius: int) -> void:
	var text := ""
	var color := COLOR_SUCCESS
	var spot := Vector3.INF
	if bool(result.get("found", false)):
		spot = Vector3(float(result["x"]), float(result["y"]), float(result["z"]))
		text = "The nearest %s is at (%d, %d, %d). Click to teleport." % [
			biome_name, int(spot.x), int(spot.y), int(spot.z)]
	else:
		if bool(result.get("gave_up", false)):
			# The walk stopped at its probe budget rather than the radius: there may
			# be one further out, so the answer says how far it looked.
			text = "Could not find %s nearby - the search gave up after %d blocks." % [
				biome_name, int(result.get("searched", 0))]
		else:
			text = "Could not find %s within %d blocks." % [biome_name, radius]
		color = COLOR_ERROR
	_replace_announcement(text, color, spot)

## The announcement line becomes the answer. A line that /clearchat or the history
## cap took away while the search ran cannot be brought back, and the answer is
## posted instead.
func _replace_announcement(text: String, color: Color, spot: Vector3) -> void:
	var announcement := _search_line
	_search_line = ""
	if not announcement.is_empty():
		for i in range(messages.size() - 1, -1, -1):
			if messages[i].text == announcement:
				messages[i] = {"text": text, "color": color, "spot": spot}
				_scroll_offset = 0.0
				queue_redraw()
				return
	_add_message(text, color, spot)

func _exit_tree() -> void:
	# A search still running is told to stop before it is joined: every probe checks
	# the flag, so quitting or changing worlds waits a fraction of one probe rather
	# than the rest of the walk. The search owns its generator, so abandoning it is
	# free.
	if _search_thread != null:
		if _search != null:
			_search.call("cancel")
		_search_thread.wait_to_finish()
		_search_thread = null
		_search = null

# A paste that had to wait for chunks reports when it is done. The report is
# consumed by whoever asks for it, so this announces each finished paste once
# however many frames it took.
func _poll_pending_paste() -> void:
	var chunk_manager := get_node_or_null("/root/Main/ChunkManager")
	if chunk_manager == null:
		return
	var finished: Dictionary = chunk_manager.take_paste_completion()
	if finished.is_empty():
		return
	var cells := int(finished.get("cells", 0))
	var seconds := float(finished.get("waiting_ms", 0.0)) / 1000.0
	if bool(finished.get("abandoned", false)):
		var left := int(finished.get("leftover_cells", 0))
		_add_message("Paste gave up waiting after %.1fs: %d cells written, %d not placed" % [seconds, cells, left], COLOR_ERROR)
	else:
		_add_message("Paste finished: %d cells in %d chunks (waited %.1fs for chunks to generate)" % [cells, int(finished.get("chunks", 0)), seconds], COLOR_SUCCESS)

func _input(event):
	if not is_open:
		if player_controller.is_inventory_open() or player_controller.is_settings_open():
			return
		if event.is_action_pressed("toggle_chat"):
			_open_chat()
			get_viewport().set_input_as_handled()
		elif event is InputEventKey and event.pressed and not event.is_echo() \
				and event.keycode == KEY_SLASH:
			_open_chat("/")
			get_viewport().set_input_as_handled()
		return
	# Chat is open: only Esc closes it. T and / keep typing their characters.
	if event.is_action_pressed("ui_cancel"):
		_close_chat()
		get_viewport().set_input_as_handled()
		return
	if event is InputEventMouseButton and event.pressed:
		match event.button_index:
			MOUSE_BUTTON_WHEEL_UP:
				_scroll_chat(1)
				get_viewport().set_input_as_handled()
			MOUSE_BUTTON_WHEEL_DOWN:
				_scroll_chat(-1)
				get_viewport().set_input_as_handled()
	if event is InputEventKey and event.pressed and not event.is_echo():
		match event.keycode:
			KEY_TAB:
				_tab_held = true
				_tab_hold_time = 0.0
				_on_tab()
				get_viewport().set_input_as_handled()
			KEY_UP:
				# If we have active completions, cycle forward through them (same as tab)
				if not _completion_matches.is_empty():
					_up_held = true
					_up_hold_time = 0.0
					_perform_tab_cycle(true)  # Forward cycle
					get_viewport().set_input_as_handled()
				else:
					_history_back()
					get_viewport().set_input_as_handled()
			KEY_DOWN:
				# If we have active completions, cycle backwards through them
				if not _completion_matches.is_empty():
					_perform_tab_cycle(false)  # Backward cycle
					get_viewport().set_input_as_handled()
				else:
					_history_forward()
					get_viewport().set_input_as_handled()
	elif event is InputEventKey and not event.pressed:
		match event.keycode:
			KEY_TAB:
				_tab_held = false
				_tab_hold_time = 0.0
			KEY_UP:
				_up_held = false
				_up_hold_time = 0.0

func _open_chat(initial_text: String = ""):
	is_open = true
	mouse_filter = Control.MOUSE_FILTER_STOP
	_apply_input_layout()
	_reset_completion()
	_scroll_offset = 0.0
	_input_edit.visible = true
	_input_edit.text = initial_text
	_input_edit.caret_column = initial_text.length()
	_ghost_label.visible = true
	_pulse_time = 0.0
	player_controller.set_chat_open(true)
	_input_edit.grab_focus()
	queue_redraw()
	_update_ghost_text()

func _close_chat():
	is_open = false
	mouse_filter = Control.MOUSE_FILTER_IGNORE
	_scroll_offset = 0.0
	_input_edit.visible = false
	_ghost_label.visible = false
	_ghost_text = ""
	_input_edit.release_focus()
	player_controller.set_chat_open(false)
	_history_index = -1
	queue_redraw()

func _on_text_changed(_new_text: String):
	if _completing:
		_update_ghost_text()
		return
	# Always reset completion when text changes to avoid stale matches
	_reset_completion()
	_update_ghost_text()

func _reset_completion():
	_completion_matches = []
	_completion_index = -1
	_completion_word_start = -1
	_completion_original_word = ""
	_tab_held = false
	_tab_hold_time = 0.0
	_up_held = false
	_up_hold_time = 0.0
	_ghost_text = ""
	_ghost_label.text = ""
	_ghost_label.visible = false

func _update_ghost_text():
	if not is_open:
		return
	
	var text := _input_edit.text
	var caret := _input_edit.caret_column
	var word_start := (text.rfind(" ", caret - 1) + 1) if caret > 0 else 0
	var word := text.substr(word_start, caret - word_start)
	var prefix := text.substr(0, word_start)
	
	# Don't show autocomplete if text is completely empty
	if text.is_empty():
		_ghost_text = ""
		_ghost_label.text = ""
		_ghost_label.visible = false
		return
	
	# Position ghost label to align right after the caret
	# Use the same font and size as LineEdit for accurate positioning
	var font := MUNRO_FONT
	var font_size := int(INPUT_FONT_SIZE * _chat_scale())
	
	# Calculate text width up to caret position
	var text_before_caret := text.substr(0, caret)
	var text_width := font.get_string_size(text_before_caret, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size).x
	
	# Account for LineEdit's internal padding (content_margin from StyleBox)
	var content_margin_left := 12.0
	var content_margin_top := 6.0
	
	# Position the ghost label exactly where the caret is
	_ghost_label.position.x = (H_MARGIN * _chat_scale()) + content_margin_left + text_width
	_ghost_label.position.y = _input_edit.position.y + content_margin_top
	
	# Check if we should show parameter hints for commands
	if word.is_empty() and not prefix.is_empty():
		var parts := prefix.split(" ", false)
		if parts.size() > 0:
			var cmd := parts[0].to_lower()
			var param_hint := _get_command_param_hint(cmd, parts)
			if not param_hint.is_empty():
				_ghost_text = param_hint
				_ghost_label.text = _ghost_text
				_ghost_label.visible = true
				return
	
	# If we have active completion matches (from tab cycling), use them
	if not _completion_matches.is_empty():
		# Show the current indexed match as ghost suggestion
		var current_match := _completion_matches[_completion_index]
		if current_match.length() > word.length():
			_ghost_text = current_match.substr(word.length())
			_ghost_label.text = _ghost_text
			_ghost_label.visible = true
		else:
			# Word is already complete, don't show ghost text
			_ghost_text = ""
			_ghost_label.text = ""
			_ghost_label.visible = false
			return
	else:
		# No active completion - get fresh matches based on current text
		var matches := _tab_candidates(prefix, word)
		if matches.is_empty():
			_ghost_text = ""
			_ghost_label.text = ""
			_ghost_label.visible = false
			return
		
		# Store matches for tab cycling and track word start
		_completion_matches = matches
		_completion_index = 0
		_completion_word_start = word_start
		_completion_original_word = word
		
		# Show the first match as ghost suggestion, but only if it's longer than current word
		var first_match := matches[0]
		if first_match.length() > word.length():
			_ghost_text = first_match.substr(word.length())
			_ghost_label.text = _ghost_text
			_ghost_label.visible = true
		else:
			# Word is already complete, don't show ghost text
			_ghost_text = ""
			_ghost_label.text = ""
			_ghost_label.visible = false
			return

func _get_command_param_hint(cmd: String, parts: Array) -> String:
	var arg_count := parts.size()
	match cmd:
		"/give":
			if arg_count == 1:
				return "<block>"
			elif arg_count >= 2:
				return "[count]"
		"/tp":
			if arg_count == 1:
				return "<x>"
			elif arg_count == 2:
				return "<y>"
			elif arg_count == 3:
				return "<z>"
			elif arg_count == 4:
				return "[yaw]"
			return "[pitch]"
		"/fly":
			if arg_count == 1:
				return "[speed]"
		"/time":
			if arg_count == 1:
				return "set <when> | speed [multiplier]"
			var verb := str(parts[1]).to_lower()
			if arg_count == 2 and verb == "set":
				return _time_forms()
			if arg_count == 2 and verb == "speed":
				return "[multiplier]"
			return ""
		"/locatebiome":
			if arg_count == 1:
				return "<biome>"
		"/summon":
			if arg_count == 1:
				return "<mob>"
			return "[amount]"
		"/up":
			if arg_count == 1:
				return "[distance]"
			return ""
		"/paste":
			if arg_count == 1:
				return "<file> [fluids] [gaps] [air] [strict] | undo | list"
			if arg_count >= 2:
				return "fluid|gap|air|strict"
		"/texturepack":
			if arg_count == 1:
				return "<name>"
		"/genstats":
			if arg_count == 1:
				return "[reset]"
			return ""
		"/squish":
			if arg_count == 1:
				return "[on|off|slice <n>|span <n>]"
			if arg_count == 2:
				return "<n>"
			return ""
		"/spikes":
			return "[on|off]" if arg_count == 1 else ""
		"/help", "/clearmobs", "/clearchat", "/clearinv", "/version":
			# These commands take no arguments
			return ""
		_:
			return ""
	return ""

func _on_tab():
	_perform_tab_cycle(true)

func _perform_tab_cycle(forward: bool):
	var text := _input_edit.text
	var caret := _input_edit.caret_column
	var word_start := (text.rfind(" ", caret - 1) + 1) if caret > 0 else 0
	var word := text.substr(word_start, caret - word_start)
	var prefix := text.substr(0, word_start)

	# If we're showing a parameter hint (no word to complete), start cycling through completions
	if word.is_empty() and not prefix.is_empty():
		var param_matches := _tab_candidates(prefix, word)
		if not param_matches.is_empty():
			# Initialize completion cycling
			_completion_matches = param_matches
			_completion_index = 0
			_completion_word_start = word_start
			_completion_original_word = word
			
			# Insert the first completion
			var first_completion := param_matches[0]
			_completing = true
			_input_edit.text = text + first_completion
			_input_edit.caret_column = word_start + first_completion.length()
			_completing = false
			_ghost_text = ""
			_ghost_label.text = ""
			_ghost_label.visible = false
		return

	var matches := _completion_matches
	if matches.is_empty():
		matches = _tab_candidates(prefix, word)
		if matches.is_empty():
			return
		_completion_matches = matches
		_completion_index = 0
		_completion_word_start = word_start
		_completion_original_word = word

	# If we have ghost text showing, accept it (complete the word)
	if not _ghost_text.is_empty():
		_completing = true
		_input_edit.text = text + _ghost_text + text.substr(caret)
		_input_edit.caret_column = caret + _ghost_text.length()
		_completing = false
		# Don't reset completion - allow cycling through other options
		_ghost_text = ""
		_ghost_label.text = ""
		_ghost_label.visible = false
		return

	# No ghost text - cycle through available matches based on original word
	if forward:
		_completion_index = (_completion_index + 1) % matches.size()
	else:
		_completion_index = (_completion_index - 1 + matches.size()) % matches.size()
	var completion := matches[_completion_index]
	
	# Find where the current completed word ends to remove it before adding new one
	# We need to find the end of whatever is currently at word_start
	var current_word_end := text.find(" ", word_start)
	if current_word_end == -1:
		current_word_end = text.length()
	
	var text_after_completion := text.substr(current_word_end)
	var new_text := prefix + completion + text_after_completion
	
	_completing = true
	_input_edit.text = new_text
	_input_edit.caret_column = _completion_word_start + completion.length()
	_completing = false
	_ghost_text = ""
	_ghost_label.text = ""
	_ghost_label.visible = false

func _tab_candidates(prefix: String, word: String) -> Array[String]:
	var out: Array[String] = []
	if prefix.is_empty():
		for c in COMMANDS:
			if c.begins_with(word):
				out.append(c)
	else:
		var parts := prefix.split(" ", false)
		if parts.size() == 1 and parts[0].to_lower() == "/give":
			for b in BlockTextures.get_block_names():
				if b.begins_with(word):
					out.append(b)
		elif parts.size() == 1 and parts[0].to_lower() == "/locatebiome":
			for b in BIOME_NAMES:
				if b.begins_with(word):
					out.append(b)
		elif parts.size() == 1 and parts[0].to_lower() == "/summon":
			for m in MOBS.keys():
				if String(m).begins_with(word):
					out.append(String(m))
		elif parts.size() == 1 and parts[0].to_lower() == "/time":
			for v in TIME_VERBS:
				if v.begins_with(word):
					out.append(v)
		elif parts.size() == 2 and parts[0].to_lower() == "/time" and parts[1].to_lower() == "set":
			for t in TIME_OF_DAY.keys():
				if t.begins_with(word):
					out.append(t)
		elif parts.size() >= 1 and parts[0].to_lower() == "/paste" and parts.size() > 1:
			for keyword in PASTE_KEYWORDS:
				if keyword.begins_with(word):
					out.append(keyword)
	# For other parameters, return empty so we can show parameter hints instead
	return out

func _longest_common_prefix(words: Array[String]) -> String:
	if words.is_empty():
		return ""
	var lcp := words[0]
	for w in words:
		while not w.begins_with(lcp):
			lcp = lcp.substr(0, lcp.length() - 1)
			if lcp.is_empty():
				break
		if lcp.is_empty():
			break
	return lcp

func _on_text_submitted(text: String):
	var trimmed := text.strip_edges()
	_input_edit.clear()
	if trimmed.is_empty():
		_close_chat()
		return
	_history.append(trimmed)
	if _history.size() > 64:
		_history.remove_at(0)
	_history_index = -1
	if trimmed.begins_with("/"):
		_run_command(trimmed)
	else:
		_add_message(trimmed, COLOR_PLAYER)
	_close_chat()

func _history_back():
	if _history.is_empty():
		return
	_history_index = mini(_history_index + 1, _history.size() - 1)
	_input_edit.text = _history[_history.size() - 1 - _history_index]
	_input_edit.caret_column = _input_edit.text.length()

func _history_forward():
	if _history_index < 0:
		return
	_history_index -= 1
	if _history_index < 0:
		_input_edit.text = ""
		return
	_input_edit.text = _history[_history.size() - 1 - _history_index]
	_input_edit.caret_column = _input_edit.text.length()

func _run_command(raw: String):
	var parts := raw.split(" ", false)
	var cmd := parts[0].to_lower()
	match cmd:
		"/help":
			_add_message("/give <block> [count] - add blocks to your inventory", COLOR_SYSTEM)
			_add_message("/tp <x> <y> <z> [yaw] [pitch] - teleport to a position, optionally facing an angle in degrees", COLOR_SYSTEM)
			_add_message("/up [distance] - rise [distance] blocks (1 by default) and leave one glass block under your feet", COLOR_SYSTEM)
			_add_message("/coords - your position and look as a /tp line; click it to copy", COLOR_SYSTEM)
			_add_message("/fly [speed] - toggle flying (optional speed multiplier)", COLOR_SYSTEM)
			_add_message("/time set %s - jump to a time of day" % _time_forms(), COLOR_SYSTEM)
			_add_message("/time speed [multiplier] - read or set how fast the day passes (1 = a 20 min day)", COLOR_SYSTEM)
			_add_message("/locatebiome <biome> - find the nearest biome (ocean/hills/plains); click the answer to teleport there", COLOR_SYSTEM)
			_add_message("/summon <mob> [amount] - spawn mobs around you (mob: %s; amount 1-%d)"
				% [", ".join(MOBS.keys()), SUMMON_MAX], COLOR_SYSTEM)
			_add_message("/clearmobs - remove every mob in the world", COLOR_SYSTEM)
			_add_message("/spikes [on|off] - log frame spikes to user://spikes.log", COLOR_SYSTEM)
			_add_message("/paste <file> [fluids] [gaps] [air] [strict] - place a build file", COLOR_SYSTEM)
			_add_message("/paste undo - put the last paste back, /paste list - show the build files", COLOR_SYSTEM)
			_add_message("/clearchat - clear the chat", COLOR_SYSTEM)
			_add_message("/clearinv - clear your inventory", COLOR_SYSTEM)
			_add_message("/version - show the engine version", COLOR_SYSTEM)
			_add_message("/texturepack [name] - list packs, activate one, or clear with 'off'", COLOR_SYSTEM)
			_add_message("/testicons - test block icon rendering (saves to user://)", COLOR_SYSTEM)
		"/summon":
			if parts.size() < 2:
				_add_message("Usage: /summon <mob> [amount]", COLOR_ERROR)
				return
			var mob := parts[1].to_lower()
			if not MOBS.has(mob):
				_add_message("Unknown mob: %s (try: %s)" % [parts[1], ", ".join(MOBS.keys())], COLOR_ERROR)
				return
			var amount := 1
			if parts.size() >= 3:
				amount = int(parts[2].to_float())
				if amount <= 0:
					_add_message("Amount must be at least 1.", COLOR_ERROR)
					return
			amount = mini(amount, SUMMON_MAX)
			var loader := get_node_or_null("/root/ToolLoader")
			if loader == null:
				_add_message("Nothing to summon with: the tool loader is not up.", COLOR_ERROR)
				return
			var tool: Node = loader.open_tool(MOBS[mob])
			if tool == null or not tool.has_method("spawn_many"):
				_add_message("This build cannot summon a %s." % mob, COLOR_ERROR)
				return
			var made := int(tool.call("spawn_many", amount, mob))
			if made <= 0:
				_add_message("No room around you for a %s." % mob, COLOR_ERROR)
			elif made < amount:
				_add_message("Summoned %d %s (%d had nowhere to stand)" % [made, mob, amount - made], COLOR_SUCCESS)
			else:
				_add_message("Summoned %d %s" % [made, mob], COLOR_SUCCESS)
		"/spikes":
			var existing := get_tree().root.get_node_or_null("SpikeLogger")
			var want_on: bool = existing == null
			if parts.size() >= 2:
				want_on = parts[1] == "on"
			if want_on and existing == null:
				var logger := Node.new()
				logger.name = "SpikeLogger"
				logger.set_script(load("res://scripts/spike_logger.gd"))
				get_tree().root.add_child(logger)
				_add_message("Spike logging on. Run /spikes off to stop and see the summary.", COLOR_SUCCESS)
			elif not want_on and existing != null:
				_add_message(String(existing.call("summary")), COLOR_SUCCESS)
				existing.queue_free()
			else:
				_add_message("Spike logging is already %s." % ("on" if want_on else "off"), COLOR_SYSTEM)
		"/clearmobs":
			# The crowd's own group: `goblin_spawn` puts every body it builds in it, so this is the
			# list a summon adds to and no mob's node path has to be known here. Each body leaves its
			# batch slot on `_exit_tree`, which is where the crowd drops it.
			var mobs := get_tree().get_nodes_in_group("goblin")
			if mobs.is_empty():
				_add_message("No mobs to clear.", COLOR_SYSTEM)
				return
			for mob in mobs:
				mob.queue_free()
			_add_message("Cleared %d mob%s" % [mobs.size(), "" if mobs.size() == 1 else "s"], COLOR_SUCCESS)
		"/give":
			if parts.size() < 2:
				_add_message("Usage: /give <block> [count]", COLOR_ERROR)
				return
			var block_id := BlockTextures.get_block_id_by_name(parts[1])
			if block_id <= 0:
				_add_message("Unknown block: %s" % parts[1], COLOR_ERROR)
				return
			if BlockTextures.is_hidden(block_id):
				_add_message("Unknown block: %s" % parts[1], COLOR_ERROR)
				return
			var count := 1
			if parts.size() >= 3:
				count = int(parts[2].to_float())
				if count <= 0:
					_add_message("Count must be at least 1.", COLOR_ERROR)
					return
			if player_controller.give_block(block_id, count):
				_add_message("Gave you %d x %s" % [count, parts[1]], COLOR_SUCCESS)
			else:
				_add_message("Inventory is full.", COLOR_ERROR)
		"/tp":
			if parts.size() < 4:
				_add_message("Usage: /tp <x> <y> <z> [yaw] [pitch]", COLOR_ERROR)
				return
			var x := parts[1].to_float()
			var y := parts[2].to_float()
			var z := parts[3].to_float()
			if not (is_finite(x) and is_finite(y) and is_finite(z)):
				_add_message("Invalid coordinates.", COLOR_ERROR)
				return
			# The angle is read BEFORE the move, so a typo in it leaves the player where he was
			# instead of half-teleporting him.
			var facing := ""
			var yaw := 0.0
			var pitch := 0.0
			var turn := parts.size() >= 5
			if turn:
				yaw = parts[4].to_float()
				pitch = parts[5].to_float() if parts.size() >= 6 else 0.0
				if not (is_finite(yaw) and is_finite(pitch)):
					_add_message("Invalid yaw or pitch (degrees).", COLOR_ERROR)
					return
				if absf(pitch) > 90.0:
					_add_message("Pitch is degrees, -90 straight down to 90 straight up.", COLOR_ERROR)
					return
			player_controller.teleport_to(Vector3(x, y, z))
			if turn:
				# The yaw IS the node's rotation (the mouse turns it with `rotate_y`); the pitch is
				# the controller's own, clamped to the same +/-90 the mouse is.
				player_controller.rotation.y = deg_to_rad(yaw)
				player_controller.set_look_pitch(deg_to_rad(pitch))
				facing = " facing yaw %d pitch %d" % [int(wrapf(yaw, -180.0, 180.0)), int(pitch)]
			_add_message("Teleported to (%d, %d, %d)%s" % [int(x), int(y), int(z), facing], COLOR_SUCCESS)
		"/coords":
			# The line is the whole command, angle included, so clicking it and pasting gives you
			# back exactly where you stood and which way you looked.
			var at: Vector3 = player_controller.global_position
			var look_yaw := wrapf(rad_to_deg(player_controller.rotation.y), -180.0, 180.0)
			var look_pitch := rad_to_deg(player_controller.get_look_pitch())
			var line := "/tp %.2f %.2f %.2f %.2f %.2f" % [at.x, at.y, at.z, look_yaw, look_pitch]
			_add_message("You are at %s - click to copy" % line, COLOR_SYSTEM, Vector3.INF, line)
		"/up":
			# A step up that leaves something to stand on: how far to rise (one block by default) and
			# one glass block under the new feet, so a climb through open air is one command rather than
			# a bridge. A cell that already holds a block is left alone: glass through a wall is not what
			# "up" means, and the message says nothing was placed.
			var rise := 1.0
			if parts.size() >= 2:
				rise = parts[1].to_float()
				if not is_finite(rise) or rise <= 0.0:
					_add_message("Distance must be a positive number of blocks.", COLOR_ERROR)
					return
			var chunk_manager := get_node_or_null("/root/Main/ChunkManager")
			if chunk_manager == null:
				_add_message("World not available.", COLOR_ERROR)
				return
			var glass := BlockTextures.get_block_id_by_name("glass")
			var from: Vector3 = player_controller.global_position
			var to := from + Vector3(0.0, rise, 0.0)
			player_controller.teleport_to(to)
			# The cell whose TOP face is the floor the new position stands on: the feet rest on a
			# block's surface, so the block underneath them is one whole block down from them.
			var cell_x := floori(to.x)
			var cell_y := floori(to.y) - 1
			var cell_z := floori(to.z)
			if glass <= 0 or int(chunk_manager.get_block(cell_x, cell_y, cell_z)) != 0:
				_add_message("Rose %.1f blocks (that cell is taken, so nothing was placed)" % rise, COLOR_SYSTEM)
				return
			chunk_manager.set_block(cell_x, cell_y, cell_z, glass)
			_add_message("Rose %.1f blocks, glass at (%d, %d, %d)" % [rise, cell_x, cell_y, cell_z], COLOR_SUCCESS)
		"/fly":
			const BASE_FLY_SPEED := 10.0
			if parts.size() >= 2:
				var speed_multiplier := parts[1].to_float()
				if not is_finite(speed_multiplier) or speed_multiplier <= 0:
					_add_message("Speed must be a positive number.", COLOR_ERROR)
					return
				var old_speed: float = player_controller.get_fly_speed()
				var new_speed := BASE_FLY_SPEED * speed_multiplier
				player_controller.set_fly_speed(new_speed)
				if not player_controller.get_fly_mode():
					player_controller.set_fly_mode(true)
					_add_message("Flight enabled (speed: %.1fx)" % speed_multiplier, COLOR_SUCCESS)
				else:
					_add_message("Fly speed set to %.1fx (was %.1fx)" % [speed_multiplier, old_speed / BASE_FLY_SPEED], COLOR_SUCCESS)
			else:
				player_controller.set_fly_mode(not player_controller.get_fly_mode())
				_add_message("Flight %s" % ("enabled" if player_controller.get_fly_mode() else "disabled"), COLOR_SUCCESS)
		"/time":
			var chunk_manager := get_node_or_null("/root/Main/ChunkManager")
			if chunk_manager == null:
				_add_message("World not available.", COLOR_ERROR)
				return
			var verb := parts[1].to_lower() if parts.size() >= 2 else ""
			if verb == "set":
				if parts.size() < 3:
					_add_message("Usage: /time set %s" % _time_forms(), COLOR_ERROR)
					return
				var when := parts[2].to_lower()
				if TIME_OF_DAY.has(when):
					chunk_manager.set("day_time", TIME_OF_DAY[when])
					_add_message("Time set to %s (day_time %.2f)" % [when, float(TIME_OF_DAY[when])], COLOR_SUCCESS)
					return
				var minutes := _clock_minutes(when)
				if minutes < 0:
					_add_message("Unknown time: %s (%s, or a clock time like 07:30)" % [parts[2], ", ".join(TIME_OF_DAY.keys())], COLOR_ERROR)
					return
				chunk_manager.set("day_time", float(minutes) / 1440.0)
				_add_message("Time set to %02d:%02d" % [int(floor(minutes / 60.0)), minutes % 60], COLOR_SUCCESS)
				return
			if verb == "speed":
				# Both ends of the range come from the engine (the cycle's own constant and
				# set_duration's floor), so neither is restated here.
				var base := float(chunk_manager.get_default_day_duration())
				var duration := float(chunk_manager.get("day_duration"))
				if parts.size() < 3:
					_add_message("Day speed %sx: a full day takes %.1fs. /time speed <multiplier> to change it." % [_fmt_speed(base / duration), duration], COLOR_SYSTEM)
					return
				var multiplier := parts[2].to_float()
				if not is_finite(multiplier) or multiplier <= 0.0:
					_add_message("Speed must be a positive number.", COLOR_ERROR)
					return
				# Refused rather than left to set_duration's clamp: the message would then
				# name a day the request did not ask for.
				var shortest := float(chunk_manager.get_min_day_duration())
				var fastest := base / shortest
				if multiplier > fastest:
					_add_message("The fastest day is %sx: the engine's shortest day is %.2fs." % [_fmt_speed(fastest), shortest], COLOR_ERROR)
					return
				chunk_manager.set("day_duration", base / multiplier)
				_add_message("Day speed %sx: a full day takes %.1fs (was %.1fs)." % [_fmt_speed(multiplier), base / multiplier, duration], COLOR_SUCCESS)
				return
			_add_message("Usage: /time set %s | /time speed [multiplier]" % _time_forms(), COLOR_ERROR)
		"/locatebiome":
			if parts.size() < 2:
				_add_message("Usage: /locatebiome <biome>", COLOR_ERROR)
				return
			var biome_name := parts[1].to_lower()
			if not biome_name in BIOME_NAMES:
				_add_message("Unknown biome: %s (ocean, hills, plains)" % parts[1], COLOR_ERROR)
				return
			var chunk_manager := get_node_or_null("/root/Main/ChunkManager")
			if chunk_manager == null:
				_add_message("World not available.", COLOR_ERROR)
				return
			var pos: Vector3 = player_controller.global_position
			# Ask for what the search can actually walk: a larger radius only
			# makes its give-up message disagree with the number it searched.
			var radius := BIOME_SEARCH_RADIUS_FALLBACK
			if chunk_manager.has_method("get_biome_search_radius"):
				radius = int(chunk_manager.call("get_biome_search_radius"))
			_start_biome_search(chunk_manager, biome_name, int(pos.x), int(pos.z), radius)
		"/paste":
			if parts.size() < 2:
				_add_message("Usage: /paste <file> [fluids] [gaps] [air] [strict]", COLOR_ERROR)
				_add_message("       /paste undo - put the last paste back", COLOR_ERROR)
				_add_message("       /paste list - show the build files in the schematics folders", COLOR_ERROR)
				_add_message("The build's bottom corner goes where you are looking.", COLOR_SYSTEM)
				return
			var chunk_manager := get_node_or_null("/root/Main/ChunkManager")
			if chunk_manager == null:
				_add_message("World not available.", COLOR_ERROR)
				return
			if parts[1].to_lower() == "list":
				var files := _list_schematic_files()
				if files.is_empty():
					_add_message("No build files found (put them in res://schematics/ or user://schematics/).", COLOR_ERROR)
					return
				_add_message("%d build file%s:" % [files.size(), "" if files.size() == 1 else "s"], COLOR_SYSTEM)
				for file_name in files:
					_add_message("  %s" % file_name, COLOR_SYSTEM)
				return
			if parts[1].to_lower() == "undo":
				var undone: Dictionary = chunk_manager.undo_paste()
				if undone.get("ok", false):
					_add_message("Paste undone: %d cells restored in %d chunks." % [int(undone.get("cells", 0)), int(undone.get("chunks", 0))], COLOR_SUCCESS)
					# A build wide enough to reach past the streaming frontier can
					# have cells whose chunk was evicted since the paste. They are
					# still in the record, so another /paste undo finishes it.
					var stuck := int(undone.get("unloaded", 0))
					if stuck > 0:
						_add_message("  %d cells could not be reached: their chunk is not loaded. Run /paste undo again." % stuck, COLOR_ERROR)
				else:
					_add_message("Nothing to undo.", COLOR_ERROR)
				return

			# Options are plain words so the command stays typeable.
			var fluids := false
			var replace_solid := true
			var write_air := false
			var substitutes := true
			for i in range(2, parts.size()):
				match parts[i].to_lower():
					"fluids": fluids = true
					"gaps": replace_solid = false
					"air": write_air = true
					"strict": substitutes = false
					_:
						_add_message("Unknown option: %s (fluids, gaps, air, strict)" % parts[i], COLOR_ERROR)
						return

			var path := _resolve_paste_path(parts[1])
			if path == "":
				_add_message("No such file: %s (try /paste list; looked in the project and user://, and in their schematics folders)" % parts[1], COLOR_ERROR)
				return
			var bytes := FileAccess.get_file_as_bytes(path)
			if bytes.is_empty():
				_add_message("Could not read %s" % path, COLOR_ERROR)
				return

			# Anchor on the block the crosshair is against, so where you look is
			# where the corner goes; standing on nothing, use your own feet.
			var anchor := Vector3i(player_controller.global_position.floor())
			var aim: Dictionary = chunk_manager.raycast_from_camera(6.0)
			if aim.get("success", false):
				var spot: Vector3 = aim.get("place_position", player_controller.global_position)
				anchor = Vector3i(spot.floor())

			var options := {
				"fluids": fluids,
				"replace_solid": replace_solid,
				"write_air": write_air,
				"substitutes": substitutes,
				"max_cells": PASTE_MAX_CELLS,
			}
			var result: Dictionary = chunk_manager.paste_schematic(bytes, anchor.x, anchor.y, anchor.z, options)
			if not result.get("ok", false):
				_add_message("Paste failed: %s" % result.get("error", "unknown error"), COLOR_ERROR)
				return

			_add_message("Pasted %s (%dx%dx%d, %s) at %d, %d, %d" % [parts[1], int(result.get("file_width", 0)), int(result.get("file_height", 0)), int(result.get("file_length", 0)), result.get("format", "unknown format"), anchor.x, anchor.y, anchor.z], COLOR_SUCCESS)
			_add_message("  %d cells written, %d stand-ins, %d chunks" % [int(result.get("cells", 0)), int(result.get("substituted", 0)), int(result.get("chunks", 0))], COLOR_SYSTEM)
			if int(result.get("covered", 0)) > 0:
				_add_message("  %d cells left alone (gaps only)" % int(result.get("covered", 0)), COLOR_SYSTEM)
			# Liquids land either way: still by default (the block the sea is made
			# of, which never ticks, so a pasted lake does not run downhill), or as
			# the live source the `fluids` word asks for.
			var stilled := int(result.get("stilled", 0))
			if stilled > 0:
				_add_message("  %d liquid cells placed still (add \"fluids\" to place the running kind)" % stilled, COLOR_SYSTEM)
			# Cells whose chunk was not loaded are not dropped: the engine asks for
			# those chunks (ahead of the normal streaming, which would never
			# generate the sky above a build) and writes the cells as they arrive.
			var waiting := int(result.get("pending_cells", 0))
			if waiting > 0:
				_add_message("  %d cells are waiting for %d chunk%s to generate" % [waiting, int(result.get("queued_chunks", 0)), "" if int(result.get("queued_chunks", 0)) == 1 else "s"], COLOR_SYSTEM)
				_add_message("  they will land as those chunks load; /paste undo cancels the rest", COLOR_SYSTEM)
			var left_out := int(result.get("skipped", 0)) + int(result.get("unknown", 0)) + int(result.get("declined_fluid", 0)) + int(result.get("declined_substitute", 0)) + int(result.get("unresolved", 0))
			if left_out > 0:
				_add_message("  %d cells have no counterpart here (unknown %d, skipped %d, liquids %d)" % [left_out, int(result.get("unknown", 0)), int(result.get("skipped", 0)), int(result.get("declined_fluid", 0))], COLOR_SYSTEM)
			_add_message("  /paste undo to put it back", COLOR_SYSTEM)
		"/clearchat":
			messages.clear()
			_add_message("Chat cleared.", COLOR_SYSTEM)
		"/clearinv":
			player_controller.clear_inventory()
			_add_message("Inventory cleared.", COLOR_SUCCESS)
		"/version":
			# The stamp is here so "which build am I testing?" is answerable in one command:
			# a GDExtension is NOT hot-reloaded, so whatever loaded this library keeps
			# running it until the game (and the editor, which holds its own copy) restarts.
			var engine := get_node_or_null("/root/Main/ChunkManager")
			var stamp := "unknown build"
			if engine != null and engine.has_method("engine_build_stamp"):
				stamp = engine.engine_build_stamp()
			_add_message("Farlands - Godot 4 + C++ GDExtension (%s)" % stamp, COLOR_SYSTEM)
		"/squish":
			# Test toggle: compress the whole vertical relief into a kept region of
			# chunk slices (one by default), so a column has that region instead of a
			# full-height band of them. The point is measuring horizontal generation
			# without the vertical axis (see worldgen/terrain_squish.hpp) -- it is not
			# a world type, and it is not persisted. The world is regenerated so the
			# change is visible at once.
			var chunk_manager := get_node_or_null("/root/Main/ChunkManager")
			if chunk_manager == null:
				_add_message("World not available.", COLOR_ERROR)
				return
			# This build's own chunk size and slice count (src/core/chunk_coords.hpp is a
			# build constant: `scons CHUNK=16`, see docs/debugging.md), so the numbers
			# this command prints are the ones the world actually has.
			var chunk_w: int = int(chunk_manager.get_chunk_size())
			var slices: int = int(chunk_manager.get_world_slices())
			if parts.size() >= 3 and parts[1].to_lower() == "slice":
				var slice := parts[2].to_int()
				if slice < 0 or slice >= slices:
					_add_message("Slice must be 0-%d (the world is %d chunks tall)." % [slices - 1, slices], COLOR_ERROR)
					return
				chunk_manager.set_squish_slice(slice)
				_add_message("Squish slice %d: terrain compressed into y %d-%d. Regenerating." % [slice, slice * chunk_w, slice * chunk_w + chunk_w - 1], COLOR_SUCCESS)
			elif parts.size() >= 3 and parts[1].to_lower() == "span":
				# The kept region's height in slices: 1 is the one-chunk squish, 8 is
				# a 256-block world. Clamped here the same way the engine clamps it,
				# so the message names the span that will actually generate.
				var span := parts[2].to_int()
				if span < 1 or span > slices:
					_add_message("Span must be 1-%d slices (1 = one chunk, 8 = 256 blocks)." % slices, COLOR_ERROR)
					return
				chunk_manager.set_squish_span(span)
				var from_slice: int = chunk_manager.get_squish_slice()
				var effective: int = mini(span, slices - from_slice)
				_add_message("Squish span %d slices: terrain compressed into y %d-%d. Regenerating." % [effective, from_slice * chunk_w, from_slice * chunk_w + effective * chunk_w - 1], COLOR_SUCCESS)
			else:
				var on: bool = not chunk_manager.get_squish_enabled()
				if parts.size() >= 2:
					match parts[1].to_lower():
						"on":
							on = true
						"off":
							on = false
						_:
							_add_message("Usage: /squish [on|off|slice <n>|span <n>]", COLOR_ERROR)
							return
				chunk_manager.set_squish_enabled(on)
				if on:
					var bottom: int = chunk_manager.get_squish_slice() * chunk_w
					var span: int = chunk_manager.get_squish_span()
					_add_message("Squish ON: terrain compressed into %d slice(s), y %d-%d. Regenerating." % [span, bottom, bottom + span * chunk_w - 1], COLOR_SUCCESS)
				else:
					_add_message("Squish OFF: normal terrain. Regenerating.", COLOR_SUCCESS)
			chunk_manager.clear_editor_chunks()
			return
		"/genstats":
			# What the generation sweep actually spends its per-frame check budget
			# on. The candidate list spans the whole world height while only a
			# column's near-surface band can ever generate, so most entries are
			# rejected â€” these numbers say how many and why, rather than leaving that
			# to be inferred from the list size. Session totals are dominated by the
			# initial load, so the rolling window is the part that describes flying.
			var chunk_manager := get_node_or_null("/root/Main/ChunkManager")
			if chunk_manager == null:
				_add_message("ChunkManager not found.", COLOR_ERROR)
				return
			if parts.size() >= 2 and parts[1].to_lower() == "reset":
				chunk_manager.reset_generation_stats()
				_add_message("Generation counters reset.", COLOR_SYSTEM)
				return
			var g: Dictionary = chunk_manager.get_generation_stats()
			var checks := int(g.get("checks", 0))
			var gens := int(g.get("generations", 0))
			var frames := int(g.get("frames", 0))
			_add_message("gen: %s frames, RD %d, sweep list %s chunks over %s columns, %s cursor resets, %s complete sweeps" % [_fmt_count(frames), int(g.get("render_distance", 0)), _fmt_count(int(g.get("candidate_offsets", 0))), _fmt_count(int(g.get("candidate_columns", 0))), _fmt_count(int(g.get("cursor_resets", 0))), _fmt_count(int(g.get("sweeps_completed", 0)))], COLOR_SYSTEM)
			_add_message("  sweep: %s checks in %s ms (avg %.3f, max %.3f) -> %s generated (%s), %s reached the filter" % [_fmt_count(checks), _fmt_count(int(g.get("total_ms", 0.0))), float(g.get("avg_ms", 0.0)), float(g.get("max_ms", 0.0)), _fmt_count(gens), _pct(gens, checks), _fmt_count(int(g.get("band_pass", 0)))], COLOR_SYSTEM)
			var rejected := int(g.get("reject_loaded", 0)) + int(g.get("reject_above", 0)) + int(g.get("reject_below", 0)) + int(g.get("reject_oob", 0))
			_add_message("  rejected %s of %s (%s): loaded %s (%s), above content %s (%s), below band %s (%s), out of bounds %s" % [_fmt_count(rejected), _fmt_count(checks), _pct(rejected, checks), _fmt_count(int(g.get("reject_loaded", 0))), _pct(int(g.get("reject_loaded", 0)), checks), _fmt_count(int(g.get("reject_above", 0))), _pct(int(g.get("reject_above", 0)), checks), _fmt_count(int(g.get("reject_below", 0))), _pct(int(g.get("reject_below", 0)), checks), _fmt_count(int(g.get("reject_oob", 0)))], COLOR_SYSTEM)
			# Candidates the walk passed over WITHOUT spending a check, because the
			# lock-free filter said the chunk is already being generated. These are
			# the checks that now go to terrain that does not exist yet.
			if int(g.get("reject_inflight", 0)) > 0:
				_add_message("  in flight: %s candidates skipped without the lock, so those checks went to candidates that were not already on their way" % _fmt_count(int(g.get("reject_inflight", 0))), COLOR_SYSTEM)
			# Columns whose band was already complete are skipped whole by the walk, so
			# this is the part of the list that costs nothing: if `skipped` climbs while
			# `checks` stays flat, the walk is no longer re-confirming built terrain.
			_add_message("  columns: %s found fully built when their band was read, %s skipped by the walk" % [_fmt_count(int(g.get("columns_built", 0))), _fmt_count(int(g.get("columns_skipped", 0)))], COLOR_SYSTEM)
			if int(g.get("generate_refused", 0)) > 0:
				_add_message("  %s passed every filter and were still refused (in flight, or the worker queue is full)" % _fmt_count(int(g.get("generate_refused", 0))), COLOR_SYSTEM)
			# The chunk-selection priority: a chunk that installed with terrain queued
			# its 4 horizontal neighbours, drained before the ring walk through the
			# same filters. skipped = already here or already in flight; refused =
			# offered again next frame.
			_add_message("  chain: %s offered (%s seeds), %s generated, %s skipped, %s refused (vertical: %s offered, %s generated)" % [_fmt_count(int(g.get("chain_offered", 0))), _fmt_count(int(g.get("chain_seeds", 0))), _fmt_count(int(g.get("chain_generations", 0))), _fmt_count(int(g.get("chain_skipped", 0))), _fmt_count(int(g.get("chain_refused", 0))), _fmt_count(int(g.get("chain_vertical_offered", 0))), _fmt_count(int(g.get("chain_vertical_generated", 0)))], COLOR_SYSTEM)
			# Two separate costs, and the split is the point: building the list is pure
			# bookkeeping (cheap), while reading a column's band is a chunk height range
			# over its lattice (~235 us cold), which is why it is spent on a per-frame
			# budget nearest-first instead of all at once in the frame the list is built.
			_add_message("  list rebuilds: %s in %s ms (max %.2f); bands read: %s in %s ms (max %.2f/frame)" % [_fmt_count(int(g.get("rebuilds", 0))), _fmt_count(int(g.get("total_rebuild_ms", 0.0))), float(g.get("max_rebuild_ms", 0.0)), _fmt_count(int(g.get("band_reads", 0))), _fmt_count(int(g.get("total_band_ms", 0.0))), float(g.get("max_band_ms", 0.0))], COLOR_SYSTEM)
			# The budget is checked after every column, so a frame cannot overshoot by
			# more than one column: a fat frame that read ONE column was taken away from
			# this thread by something else, a fat frame that read thousands is a budget
			# that is not bounding anything.
			if float(g.get("max_band_ms", 0.0)) > 5.0:
				_add_message("  worst band frame read %s columns; its slowest single column was %.2f ms (slowest cold bound read %.2f ms)" % [_fmt_count(int(g.get("max_band_columns", 0))), float(g.get("max_band_column_ms", 0.0)), float(g.get("max_cold_bounds_ms", 0.0))], COLOR_SYSTEM)
				# The split inside that slowest column: the bounds read, the resident
				# check (ONE shard acquisition for the whole column, then lock-free
				# probes), and the slowest SINGLE acquisition of the session. Whatever
				# is left over is neither â€” which is this thread being taken away.
				_add_message("  that column spent %.2f ms on its bounds read and %.2f ms on its resident check (slowest single column lock %.2f ms)" % [float(g.get("max_band_bounds_ms", 0.0)), float(g.get("max_band_resident_ms", 0.0)), float(g.get("max_contains_ms", 0.0))], COLOR_SYSTEM)
			# The same band reads split by where the answer came from: a worker that
			# derived it early, or this thread. `cold bounds` is the number the
			# prefetch exists to drive to zero, and `waited on` is the rest of its
			# answers (still in flight, or for terrain that has since changed).
			var pf_published := int(g.get("prefetch_published", 0))
			if pf_published > 0 or int(g.get("prefetch_requested", 0)) > 0:
				_add_message("  column bounds: %s taken from a worker, %s derived here; %s requested, %s answers published, %s stale, %s dropped, %s still out" % [_fmt_count(int(g.get("prefetch_taken", 0))), _fmt_count(int(g.get("cold_bounds", 0))), _fmt_count(int(g.get("prefetch_requested", 0))), _fmt_count(pf_published), _fmt_count(int(g.get("prefetch_stale", 0))), _fmt_count(int(g.get("prefetch_dropped", 0))), _fmt_count(int(g.get("prefetch_outstanding", 0)))], COLOR_SYSTEM)
			# Band SHAPE, not just the candidate_offsets/candidate_columns mean: the
			# histogram says whether most bands are a couple of slices or most of the
			# world, and the installs below say what the ±32-block pad actually bought.
			# Read together: a fat top bucket plus pad-only installs that came back
			# empty is generations spent on padding.
			var band_hist: PackedInt32Array = g.get("band_size_hist", PackedInt32Array())
			if band_hist.size() >= 8:
				_add_message("  band shape (non-fill columns): 0=%s, 1=%s, 2-3=%s, 4-7=%s, 8-15=%s, 16-23=%s, 24-31=%s, 32=%s; tallest %s slices" % [_fmt_count(band_hist[0]), _fmt_count(band_hist[1]), _fmt_count(band_hist[2]), _fmt_count(band_hist[3]), _fmt_count(band_hist[4]), _fmt_count(band_hist[5]), _fmt_count(band_hist[6]), _fmt_count(band_hist[7]), _fmt_count(int(g.get("band_max_slices", 0)))], COLOR_SYSTEM)
			if int(g.get("fill_columns_read", 0)) > 0:
				_add_message("  fill columns (inside radius %d): %s read, %s band slices in total" % [8, _fmt_count(int(g.get("fill_columns_read", 0))), _fmt_count(int(g.get("fill_band_slices", 0)))], COLOR_SYSTEM)
			var installs := int(g.get("installs_total", 0))
			if installs > 0:
				var above := int(g.get("installs_above_top", 0))
				var below := int(g.get("installs_below_land", 0))
				var in_range := int(g.get("installs_in_range", 0))
				var unknown := int(g.get("installs_bounds_unknown", 0))
				_add_message("  installs: %s total, %s empty (%s)" % [_fmt_count(installs), _fmt_count(int(g.get("installs_empty", 0))), _pct(int(g.get("installs_empty", 0)), installs)], COLOR_SYSTEM)
				_add_message("    above column top: %s, %s of them empty; below land: %s, %s empty; inside [land, top]: %s, %s empty; bounds unknown: %s" % [_fmt_count(above), _pct(int(g.get("installs_above_top_empty", 0)), above), _fmt_count(below), _pct(int(g.get("installs_below_land_empty", 0)), below), _fmt_count(in_range), _pct(int(g.get("installs_in_range_empty", 0)), in_range), _fmt_count(unknown)], COLOR_SYSTEM)
				var pad_only_empty := int(g.get("installs_above_top_empty", 0)) + int(g.get("installs_below_land_empty", 0))
				_add_message("    generations the ±32 pad paid for and got nothing: %s (%s of installs)" % [_fmt_count(pad_only_empty), _pct(pad_only_empty, installs)], COLOR_SYSTEM)
			if int(g.get("urgent_requested", 0)) > 0:
				_add_message("  pending requests (pastes): %s asked for, %s generated" % [_fmt_count(int(g.get("urgent_requested", 0))), _fmt_count(int(g.get("urgent_generated", 0)))], COLOR_SYSTEM)
			var window_frames := int(g.get("window_frames", 0))
			if window_frames > 0:
				var window_checks := int(g.get("window_checks", 0))
				_add_message("  last %d frames: %s checks (%.1f/frame), %s generated (%s)" % [window_frames, _fmt_count(window_checks), float(window_checks) / float(window_frames), _fmt_count(int(g.get("window_generations", 0))), _pct(int(g.get("window_generations", 0)), window_checks)], COLOR_SYSTEM)
			_add_message("  /genstats reset to zero them", COLOR_SYSTEM)
		"/texturepack":
			if parts.size() >= 2 and parts[1] in ["off", "clear", ""]:
				player_controller.set_active_texture_pack("")
				BlockTextures.invalidate_cache()
				_refresh_icon_ui()
				_add_message("Texture pack cleared (built-in textures)", COLOR_SYSTEM)
			elif parts.size() >= 2:
				if player_controller.set_active_texture_pack(parts[1]):
					BlockTextures.invalidate_cache()
					_refresh_icon_ui()
					_add_message("Texture pack activated: %s" % parts[1], COLOR_SUCCESS)
				else:
					_add_message("Unknown texture pack: %s (use /texturepack to list)" % parts[1], COLOR_ERROR)
			else:
				var packs: PackedStringArray = player_controller.get_installed_pack_names()
				if packs.is_empty():
					_add_message("No texture packs installed (check user://packs/). Built-in textures active.", COLOR_SYSTEM)
				else:
					_add_message("Installed texture packs:", COLOR_SYSTEM)
					for p in packs:
						_add_message("  - %s" % p, COLOR_SYSTEM)
					_add_message("Use /texturepack <name> to activate, /texturepack off to clear.", COLOR_SYSTEM)
		"/testicons":
			var renderer = get_node_or_null("/root/BlockIconRenderer")
			if renderer == null:
				_add_message("BlockIconRenderer not found!", COLOR_ERROR)
			else:
				renderer.test_render_icons()
				_add_message("Block icon test complete. Check user:// for saved PNG files.", COLOR_SUCCESS)
		_:
			_add_message("Unknown command: %s (type /help)" % parts[0], COLOR_ERROR)

func _refresh_icon_ui():
	for node_path in ["/root/Main/HUD/Hotbar", "/root/Main/HUD/Inventory"]:
		var node := get_node_or_null(node_path)
		if node and node is Control:
			node.queue_redraw()

# `spot` is where a click on the line sends the player; Vector3.INF (the default)
# means the line is just text. A message with one says so in its own words.
## `copy` makes the line clickable-to-copy: the click puts `copy` on the clipboard instead of
## teleporting (which is what a `spot` does). `/coords` is the one command that uses it, and the
## payload it copies is a whole `/tp` line, so the paste is the command.
func _add_message(text: String, color: Color, spot := Vector3.INF, copy := ""):
	messages.append({"text": text, "color": color, "spot": spot, "copy": copy})
	if messages.size() > MAX_MESSAGES:
		messages.remove_at(0)
	_scroll_offset = 0.0
	queue_redraw()

## A line with a place in it is a link: clicking it teleports there and closes the
## chat, so the click ends in gameplay rather than in the text box. Only the open
## chat takes the mouse, which is also the only time a line can be aimed at.
func _gui_input(event: InputEvent) -> void:
	if not is_open or not (event is InputEventMouseButton):
		return
	var click := event as InputEventMouseButton
	if not click.pressed or click.button_index != MOUSE_BUTTON_LEFT:
		return
	for spot in _copy_spots:
		if (spot.rect as Rect2).has_point(click.position):
			accept_event()
			_copy_line(String(spot.text))
			return
	for spot in _click_spots:
		if (spot.rect as Rect2).has_point(click.position):
			accept_event()
			player_controller.teleport_to(spot.spot)
			_close_chat()
			return


## Put a line on the clipboard and say so. One place the click and the probe both call: a click
## handler cannot be aimed at from a probe, the action under it can.
func _copy_line(text: String) -> void:
	DisplayServer.clipboard_set(text)
	_add_message("Copied: %s" % text, COLOR_SUCCESS)

func _chat_total_height() -> float:
	var wrap_width := maxf(size.x - (H_MARGIN * _chat_scale()) * 2.0, 1.0)
	var total := 0.0
	for m in messages:
		total += MUNRO_FONT.get_multiline_string_size(
				m.text, HORIZONTAL_ALIGNMENT_LEFT, wrap_width, int(LOG_FONT_SIZE * _chat_scale())).y
	return total

func _chat_max_scroll() -> float:
	var view_height := size.y - (INPUT_HEIGHT * _chat_scale()) - (H_MARGIN * _chat_scale()) - 10.0
	return maxf(_chat_total_height() - view_height, 0.0)

func _scroll_chat(direction: int):
	# direction: +1 = wheel up (older history), -1 = wheel down (newer)
	_scroll_offset += direction * MUNRO_FONT.get_height(int(LOG_FONT_SIZE * _chat_scale()))
	_scroll_offset = clampf(_scroll_offset, 0.0, _chat_max_scroll())
	queue_redraw()

func _draw():
	if messages.is_empty():
		return
	_click_spots.clear()
	_copy_spots.clear()
	var wrap_width := maxf(size.x - (H_MARGIN * _chat_scale()) * 2.0, 1.0)
	var shadow := Color(0.09, 0.09, 0.09)
	# Newest message at the bottom (closest to the input box), older ones
	# stacked above it, Minecraft-style. Long text wraps onto extra lines.
	# draw_multiline_string's pos is the baseline of the FIRST line, so place
	# the first line up by the wrapped height so the bottom line stays in the
	# same spot the old single-line text used.
	var line_height := MUNRO_FONT.get_height(int(LOG_FONT_SIZE * _chat_scale()))
	var bottom_y := size.y - (INPUT_HEIGHT * _chat_scale()) - (H_MARGIN * _chat_scale()) - 10.0
	var heights: Array[float] = []
	heights.resize(messages.size())
	var total_height := 0.0
	for i in range(messages.size()):
		var h := MUNRO_FONT.get_multiline_string_size(
				messages[i].text, HORIZONTAL_ALIGNMENT_LEFT, wrap_width, int(LOG_FONT_SIZE * _chat_scale())).y
		heights[i] = h
		total_height += h
	# Scrolling shifts the whole stack down to reveal older messages above.
	_scroll_offset = clampf(_scroll_offset, 0.0, maxf(total_height - bottom_y, 0.0))
	var cursor := bottom_y + _scroll_offset  # Bottom-line baseline of the newest message
	for i in range(messages.size() - 1, -1, -1):
		var h := heights[i]
		var m = messages[i]
		var first_baseline := cursor - h + line_height
		# Cull messages outside the visible chat area
		var block_top := first_baseline - MUNRO_FONT.get_ascent(int(LOG_FONT_SIZE * _chat_scale()))
		var block_bottom := cursor + MUNRO_FONT.get_descent(int(LOG_FONT_SIZE * _chat_scale()))
		if block_top <= bottom_y and block_bottom >= 0.0:
			draw_multiline_string(MUNRO_FONT, Vector2((H_MARGIN * _chat_scale()) + 1, first_baseline + 1), m.text,
					HORIZONTAL_ALIGNMENT_LEFT, wrap_width, int(LOG_FONT_SIZE * _chat_scale()), -1, shadow)
			draw_multiline_string(MUNRO_FONT, Vector2((H_MARGIN * _chat_scale()), first_baseline), m.text,
					HORIZONTAL_ALIGNMENT_LEFT, wrap_width, int(LOG_FONT_SIZE * _chat_scale()), -1, m.color)
			if m.spot != Vector3.INF:
				_click_spots.append({
					"rect": Rect2(H_MARGIN * _chat_scale(), block_top, wrap_width, block_bottom - block_top),
					"spot": m.spot,
				})
			elif String(m.get("copy", "")) != "":
				_copy_spots.append({
					"rect": Rect2(H_MARGIN * _chat_scale(), block_top, wrap_width, block_bottom - block_top),
					"text": m.get("copy", ""),
				})
		cursor -= h
