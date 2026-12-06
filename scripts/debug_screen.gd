extends Control

# F3 debug screen, in three sections -- Minecraft's own screen, split by what the
# numbers are about:
#
#   GENERAL      how the game is running: frame rate, body position, speed, the
#                world's clock, the biome under it and the render distance it is
#                streaming.
#   PERFORMANCE  what this process is spending on that frame: frame time, the
#                engine's own CPU cost of it and the rest of the frame, CPU and
#                GPU utilization, VRAM in use against the card's total, and the
#                engine's share of memory.
#   SPECS        what the machine is: CPU, GPU, RAM and the build's version.
#
# F3 shows it, F3 again hides it, and a launch starts with it hidden. Session
# state only, like the chunk borders: a debug readout is not a setting.
#
# Cadence, and why it is split this way:
#
#   GENERAL,     recomposed once per simulation tick (READOUT_INTERVAL, 20 times
#   PERFORMANCE  a second), which is as often as any of them can change: the
#                body's position, its speed, the OS counters and the memory gauge
#                are all still between two ticks, so a per-frame refresh would
#                repaint the same numbers 5 to 50 times over. A refresh that
#                lands between two ticks simply repeats the previous numbers.
#   FPS, frame   counted over a whole second and published once per window. A
#                shorter window is a jitter rather than a rate, and a longer one
#                reports a number from a second ago. The opening reading is the
#                engine's rolling average so the lines are not blank for that
#                first second.
#   SPECS        read once in _ready; hardware and build numbers cannot change
#                while the game runs.
#
# CPU and GPU utilization are the one thing Godot cannot report: Performance has
# no such monitor, and its TIME_PROCESS is a rolling average of the frame rather
# than a busy share. They come from the native SystemStats object this extension
# registers (src/debug/system_stats_*): GetSystemTimes and the PDH "GPU Engine"
# counters on Windows -- the counters Task Manager reads -- and /proc/stat plus
# the DRM busy file on Linux. The card's total video memory comes from the same
# object for the same reason: Godot reports what the engine has ALLOCATED, never
# the capacity to read it against. An older DLL without the binding leaves those
# rows at "-" rather than breaking the screen.
#
# The separate FPS counter is hidden while this is up: it sits in the same corner
# and this screen already reports the frame rate.
#
# P, while this is up, replaces the whole readout with the engine's own performance report
# (`ChunkManager.get_performance_report`): GENERAL, PERFORMANCE and SPECS all step aside for
# it, because while the report is up it is the whole reason F3 is open. P again, or F3, puts
# them back. Nothing calls the engine while that page is down -- which is the state the FPS
# label used to break by printing the report every 2 s.

const TOGGLE_ACTION := "toggle_debug_screen"
## P. Bound separately from `pose_clone_path` (also P) because the report is only the
## screen's key: the pose tool ignores its own while F3 is held.
const REPORT_ACTION := "toggle_perf_report"
## How often the panel asks for a new report, in seconds. The engine divides its
## chunks-per-second figure by this same interval (`2.0`, hardcoded in
## `src/engine/voxel_engine_report.cpp`), so asking at a different rate would make that
## one number lie; every call also resets the phase timers it averages over.
const REPORT_INTERVAL := 2.0
## Columns the report may be laid out in: the first against the left margin, the second
## against the right, so a two-column page reads across the whole screen instead of stopping
## in its middle. It is ~80 fixed-width lines of the engine's counters and a screen holds
## about 40 rows at the F3 size, so two is what `_layout_report` reaches at every GUI scale.
const REPORT_COLUMNS_MAX := 2
## Pieces a column can hold: a heading and its rows per section, one section per `--- ... ---`.
## Made up front rather than on demand, because a Label added this frame reports the minimum
## size of its empty self until the tree lays it out -- a page measured with those reads as
## fitting at any font, which is how a 78-line report once chose font 16 and clipped.
const REPORT_PARTS_MAX := 24

# The text in GUI units: 8 units is the settings menu's label size, small enough
# for the whole readout in the corner and a whole number of pixels at every GUI
# scale (the font is the project's own munro, so a fractional size resamples it).
const FONT_UNITS := 8.0
const OUTLINE_UNITS := 1.0
const MARGIN_UNITS := 3.0
# Between one section and the next, in units. The blank line is the section break;
# the heading above each one names it.
const SECTION_GAP_UNITS := 5.0

const FPS_WINDOW := 1.0

# PlayerSim steps at a fixed 20 ticks per second (AGENTS.md, Player physics), so
# the rows the body feeds are sampled at that rate.
const TICKS_PER_SECOND := 20.0

# Chunk width in blocks, so the render distance can also be read as the span of world it
# streams. It is the engine's own number (src/core/chunk_coords.hpp, a build constant:
# `scons CHUNK=16`), asked for where it is read rather than copied.

# The readouts the simulation feeds are sampled at its own rate, one refresh per
# tick. Every one of them is constant between two ticks.
const READOUT_INTERVAL := 1.0 / TICKS_PER_SECOND

const ROW_COLOR := Color(1, 1, 1, 1)
# Headings are dimmer than their rows: the section break has to read at a glance
# without competing with the numbers under it.
const HEADING_COLOR := Color(0.70, 0.74, 0.80, 1)
const OUTLINE_COLOR := Color(0, 0, 0, 0.85)

const FONT: Font = preload("res://assets/fonts/munro.ttf")

var _left_column: VBoxContainer
var _right_column: VBoxContainer

var _general_heading: Label
var _general_body: Label
var _performance_heading: Label
var _performance_body: Label
var _specs_heading: Label
var _specs_body: Label
# The report's own screen: one column per edge, each with a label, laid out by
# `_layout_report`. It is not a section of this readout that swaps text, because it needs the
# whole screen -- two columns at the F3 font size -- and the other sections are down while it
# is up.
var _report_columns: Array = []
# Each column is a stack of pieces rather than one label: a section's title is a heading of
# its own, drawn the way the F3 screen draws GENERAL and PERFORMANCE, with its rows under it.
# `_report_parts[i]` is column i's labels, reused by position so a refresh allocates nothing.
var _report_parts: Array = []
var _report_text := ""
var _report_open := false
var _report_timer := 0.0
var _report_build_ms := -1.0
var _report_build_max_ms := 0.0
# The font/column pairing the last layout search settled on, and the font the labels
# currently carry. The search is a dozen fills and measurements of the whole page (~93 ms
# on the 500-goblin world) and the panel runs it every 2 s, which is a hitch of its own.
var _report_font_size := 0
var _report_fit_columns := 0
var _report_fit_size := Vector2.ZERO
var _report_applied_font := 0

# The native CPU/GPU sampler, or null on a build without the binding.
var _stats: RefCounted = null

# SPECS, composed once.
var _cpu_line := ""
var _gpu_line := ""
var _ram_line := ""
var _version_line := ""

# GENERAL, refreshed every tick.
var _fps_line := ""
# PERFORMANCE: the frame time is published with the frame rate, the rest every
# tick.
var _frame_line := ""
var _memory_line := "Mem: -"
var _vram_line := "VRAM: -"
# Published with the frame rate, over the same window (see _close_window).
var _cpu_time_line := "CPU time: -"
var _gpu_time_line := "GPU time: -"
# The CPU half accumulates inside the window: the controller's process clock is
# read every frame and diffed, so the cost is of the frames that actually ran.
var _cpu_total_us := 0
var _cpu_count := 0
var _cpu_clock_seeded := false
var _cpu_ms_total := 0.0
var _cpu_samples := 0
# The GPU half: the engine's measured render time when the renderer reports one,
# accumulated over the same window. Zero reads mean no measurement (headless, or a
# driver without timestamps) and the row falls back to the frame remainder.
var _viewport_rid := RID()
var _gpu_measured_ms_total := 0.0
var _gpu_measured_samples := 0
# The body's speed, measured from its own motion rather than taken from the
# sim's velocity: flying moves the node straight to its new position and hands
# the sim a reset, so `get_velocity` reads 0 for the whole flight. Position over
# the wall clock between two readings covers flying, walking, a push, a respawn.
var _speed_from := Vector3.ZERO
var _speed_from_usec := 0
var _speed_measured := false
# The biome row, resampled only when the body crosses into another column.
var _biome_line := "Biome: -"
# Mobs DRAWN: every batch answers how many bodies it has in it, summed -- a body that is not in
# a batch (a preview, one drawn as its own nodes) is not a mob the crowd is drawing and is not
# counted. Resolved lazily and by GROUP: a batch is made on the first body's registration and
# lives under the root, and since a second mob arrived there is one per source mesh.
# The crowd's frame cost, diffed off each batch's own clock the way the CPU row is diffed off the
# controller's: two readings and the frames between them, PER BATCH and summed, because two
# batches do not share a frame counter.
var _crowd_line := "  Mob draw:     -"
## The crowd node, for the sleep policy's own count (`MobCrowd.asleep_count`).
var _mob_crowd: Node = null
var _crowd_prev := {}
var _crowd_seeded := false
# The bodies' own render-frame cost, diffed the same way off the crowd's clock. A clock of its own
# and not `Mob draw`: that row is the batch's pose call and its draw, this one is the per-body
# `_process` (the interpolation and the turn) that runs BEFORE the batch each frame. Physics is
# 60 Hz, so at 390 fps this is paid six or seven times for every payment of `Mob physics`.
var _process_line := "  Mob update:   -"
var _process_total_us := 0
var _process_count := 0
var _process_seeded := false
# The torch gather, diffed the same way and on the same clock: it walks every body each render frame
# to discover that only the torch-carriers changed anything, so it is a render-frame row of its own.
var _lights_line := "  Mob lights:   -"
## The native sleep policy's own row, and the pair of readings it is diffed from (`MobCrowd.sleep_usec`
## and how far its crowd had concentrated). Parked and awake counts ride on it because the pass is
## what moves them.
var _sleep_line := "  Sleep policy: -"
var _sleep_total_us := 0
var _sleep_frames := 0
var _sleep_seeded := false
var _lights_total_us := 0
var _lights_push_us := 0
var _lights_frames := 0
var _lights_seeded := false
## The node that gathers them (native `MobLights`), resolved lazily for the same reason the crowd is.
var _mob_lights: Node = null
# The physics tick's own clock -- ours, not the engine's. `TIME_PHYSICS_PROCESS` was the row here
# and it over-reports by about 2.4x: the same tick reads 1.68 ms from the monitor and 689 us from a
# clock around the tick's callbacks at 69 goblins, and 0.03 ms against 3 us with none. It is the same
# failure `TIME_PROCESS` had (8 ms inside a 3.50 ms frame) and it is retired the same way, by
# measuring the thing directly. A goblin's `_physics_process` (its sim step, its position write, the
# damage drain) is the half of a crowd's cost the batch's clock cannot see; this row is that half
# plus the player's and the engine's dispatch -- what a tick of the main thread actually costs.
var _physics_line := "Physics time: -"
## The marker pair the row is read from (see `TickClock`), alive only while the screen is, and the
## last completed window of them: one tick's time is too noisy to read at 20 refreshes a second, and
## half a second is ~30 ticks at the engine's 60.
var _tick_clock: Node = null
var _tick_end: Node = null
var _tick_window := 0.0
var _tick_ms := -1.0
var _biome_x := 2147483647
var _biome_z := 2147483647

var _player: Node3D = null
# The world's streaming radius, read from the node rather than a copy of it: the
# settings menu can change it mid-session.
var _chunk_manager: Node = null
var _fps_counter: CanvasItem = null
# Whether the FPS counter was visible when this screen was opened, so closing it
# restores what was there rather than assuming it should show.
var _fps_counter_was_visible := true

var _open := false
var _frames := 0
var _window := 0.0
var _frame_ms_total := 0.0
var _fps := 0
var _readout_timer := 0.0
var _last_scale := -1.0

## One tick's script callbacks, bracketed rather than read off a monitor: this node sits at the far
## negative end of the physics callback order and marks the start, `TickEnd` sits at the far positive
## end and marks the end, and everything that runs `_physics_process` in between -- every goblin, the
## player, the crowd, the engine's own dispatch -- is inside the difference. Priority rather than tree
## order because order is a property of who entered the tree first, which says nothing about a crowd
## spawned mid-session.
class TickClock extends Node:
	var start_us := 0

	func _ready() -> void:
		process_physics_priority = -2000

	func _physics_process(_delta: float) -> void:
		start_us = Time.get_ticks_usec()


class TickEnd extends Node:
	var clock: TickClock
	var total_us := 0
	var ticks := 0

	func _ready() -> void:
		process_physics_priority = 2000

	func _physics_process(_delta: float) -> void:
		if clock != null and clock.start_us > 0:
			total_us += Time.get_ticks_usec() - clock.start_us
			ticks += 1


func _ready() -> void:
	mouse_filter = Control.MOUSE_FILTER_IGNORE
	# Found relative to this node rather than by an absolute path: the counter is
	# the HUD sibling this screen replaces while it is up, and the player is the
	# HUD's own sibling (HUD -> Main -> Player), so a probe's fixture works too.
	_fps_counter = get_parent().get_node_or_null("FPSCounter") as CanvasItem
	var main := get_parent().get_parent()
	if main != null:
		_player = main.get_node_or_null("Player") as Node3D
		_chunk_manager = main.get_node_or_null("ChunkManager")
	# The GPU row's measurement has to be switched on for this viewport; the engine
	# answers 0 for a viewport nobody asked to measure, which is most of why it read
	# 0 here for so long (the other reason was --headless: a dummy driver has no GPU
	# timestamps to read).
	_viewport_rid = get_viewport().get_viewport_rid()
	RenderingServer.viewport_set_measure_render_time(_viewport_rid, true)
	_build_sections()
	# Before the SPECS lines: the RAM row carries the modules' own description,
	# which only the native object can read.
	_stats = _create_stats()
	_warm_stats()
	_build_specs_lines()
	_apply_scale()
	# The report is laid out to the screen, so a resize while it is up lays it out again.
	resized.connect(_layout_report)
	visible = false
	set_process(false)

func _unhandled_input(event: InputEvent) -> void:
	# The report key is this screen's while it is up, and never otherwise: with the
	# screen closed P is the pose debug tool's route planner. Consumed even with the
	# mouse released (chat over the screen), so nothing underneath reads it as well.
	if event.is_action_pressed(REPORT_ACTION) and not event.is_echo() and _open:
		get_viewport().set_input_as_handled()
		if Input.mouse_mode == Input.MOUSE_MODE_CAPTURED:
			set_report_open(not _report_open)
		return
	if not event.is_action_pressed(TOGGLE_ACTION) or event.is_echo():
		return
	# Gameplay only, like the other debug keys (chunk_borders.gd): with the mouse
	# released the key belongs to whatever is open.
	if Input.mouse_mode != Input.MOUSE_MODE_CAPTURED:
		return
	set_open(not _open)

func _process(delta: float) -> void:
	if not is_equal_approx(UIScale.value, _last_scale):
		_apply_scale()
	_frames += 1
	_window += delta
	_frame_ms_total += delta * 1000.0
	_sample_frame_costs()
	if _window >= FPS_WINDOW:
		_close_window()
	_tick_window += delta
	if _tick_window >= TICK_WINDOW:
		_tick_window = 0.0
		_sample_tick()
	_readout_timer += delta
	if _readout_timer >= READOUT_INTERVAL:
		# Subtract rather than zero, so the refresh keeps the tick rate's phase on
		# average instead of drifting a little later every frame. One refresh is
		# enough however late it is: two ticks in one frame is one visible step,
		# because the latest state is the only one there is to read.
		_readout_timer = maxf(_readout_timer - READOUT_INTERVAL, 0.0)
		_refresh()
	if _report_open:
		_report_timer += delta
		if _report_timer >= REPORT_INTERVAL:
			# Subtract rather than zero, like the readout's timer: the cadence keeps
			# its phase, and a late refresh is one refresh.
			_report_timer = maxf(_report_timer - REPORT_INTERVAL, 0.0)
			_refresh_report()

## How many seconds of ticks the physics row averages over.
const TICK_WINDOW := 0.5


## The last window's ticks as one number, and the markers readied for the next window.
func _sample_tick() -> void:
	if _tick_end == null or not is_instance_valid(_tick_end):
		return
	var ticks := int(_tick_end.get("ticks"))
	if ticks <= 0:
		return
	_tick_ms = float(_tick_end.get("total_us")) / float(ticks) / 1000.0
	_tick_end.set("total_us", 0)
	_tick_end.set("ticks", 0)


## Add or remove the two markers. Only while the screen is up: two nodes in the physics tick is
## nothing, but a clock nobody reads is still two nodes, and this screen is session state.
func _set_tick_clock(on: bool) -> void:
	if on:
		if _tick_clock != null and is_instance_valid(_tick_clock):
			return
		var tree := get_tree()
		if tree == null:
			return
		_tick_clock = TickClock.new()
		_tick_clock.name = "DebugTickClock"
		_tick_end = TickEnd.new()
		_tick_end.name = "DebugTickEnd"
		_tick_end.set("clock", _tick_clock)
		# Deferred: this runs from input, where the tree cannot take a new child right now.
		tree.root.add_child.call_deferred(_tick_clock)
		tree.root.add_child.call_deferred(_tick_end)
		return
	for node in [_tick_end, _tick_clock]:
		if node != null and is_instance_valid(node):
			node.queue_free()
	_tick_end = null
	_tick_clock = null
	_tick_ms = -1.0
	_tick_window = 0.0


## Toggle from code as well as from the key (a probe drives this).
func set_open(on: bool) -> void:
	if on == _open:
		return
	_open = on
	visible = on
	# The crowd times each body only while this screen is up: fourteen clock reads a body a frame is
	# not something a running game should pay for a readout nobody is looking at. FIRST, before the
	# clock nodes below: the screen can be opened on the title screen, where the crowd does not exist
	# yet, and one-shot wiring at open time then had nothing to wire -- every goblin row read "-" for
	# the rest of that session. `_refresh` re-asserts it too (`_ensure_profiling`).
	_ensure_profiling(on)
	set_process(on)
	_set_tick_clock(on)
	if _fps_counter != null:
		# The counter and this screen share the corner, and this screen reports
		# the frame rate: two readouts over one another is not a reading.
		if on:
			_fps_counter_was_visible = _fps_counter.visible
			_fps_counter.visible = false
		else:
			_fps_counter.visible = _fps_counter_was_visible
	if not on:
		# The report is a page of this screen, not a window of its own: closing F3
		# closes it, and from then nothing builds one.
		set_report_open(false)
		return
	# The current numbers, not the last ones from the previous time it was up.
	# The rate and frame time open on the engine's rolling average so the lines
	# are readings from the first frame; the first counted window replaces them.
	var engine_fps := maxf(float(Engine.get_frames_per_second()), 1.0)
	_fps = int(engine_fps)
	_fps_line = "FPS: %d" % _fps
	_frame_line = "Frame: %.2f ms" % (1000.0 / engine_fps)
	_frames = 0
	_window = 0.0
	_frame_ms_total = 0.0
	_readout_timer = 0.0
	# The CPU clock's baseline belongs to the screen: opening it again must not
	# count the hidden frames' work.
	_cpu_clock_seeded = false
	_crowd_seeded = false
	_crowd_prev.clear()
	_crowd_line = "  Mob draw:     -"
	# And the speed's: a baseline from before the screen closed would average the
	# time it was down into the next reading.
	_speed_measured = false
	_cpu_ms_total = 0.0
	_cpu_samples = 0
	_gpu_measured_ms_total = 0.0
	_gpu_measured_samples = 0
	_refresh()

func is_open() -> bool:
	return _open


func is_report_open() -> bool:
	return _report_open


## Show or hide the report, which is its own screen: GENERAL, PERFORMANCE and SPECS are what
## it is read INSTEAD of, so they go down while it is up and come back when it closes.
## Public like `set_open`, so a probe drives it the way the key does and F3's close can call it.
func set_report_open(on: bool) -> void:
	if on == _report_open:
		return
	_report_open = on
	if _left_column != null:
		_left_column.visible = not on
	if _right_column != null:
		_right_column.visible = not on
	for column in _report_columns:
		(column as CanvasItem).visible = on and column == _report_columns[0]
	_report_timer = 0.0
	if not on or _report_columns.is_empty():
		return
	_report_build_ms = -1.0
	_report_build_max_ms = 0.0
	# Seed the engine's window and throw the answer away: the first report covers the
	# time since the previous call, which on a session that never called it is the whole
	# session -- an average of the loading screen and the game.
	_call_report()
	# Throw that answer away, but lay the page out on the report that replaces it rather
	# than on a placeholder: the font/column pairing is cached from this layout, and one
	# sized to a single word makes the first refresh 2 s later re-run the whole search
	# (57 ms -- a spike of the panel's own, right after it opens).
	_refresh_report()


## One report, timed. Whether the hitch the old 2 s print caused was the build or the
## print is the question this page exists to answer.
func _call_report() -> String:
	if _chunk_manager == null or not _chunk_manager.has_method("get_performance_report"):
		return ""
	var began := Time.get_ticks_usec()
	var text := String(_chunk_manager.call("get_performance_report"))
	var spent := float(Time.get_ticks_usec() - began) / 1000.0
	_report_build_ms = spent
	_report_build_max_ms = maxf(_report_build_max_ms, spent)
	return text


func _refresh_report() -> void:
	if _report_columns.is_empty():
		return
	var text := _call_report()
	# The engine's report ends with a newline; an empty trailing line is a row the page would
	# have to pay for, and it is what decides the font size between one whole pixel and the next.
	text = text.rstrip("\n")
	_report_text = "engine not available" if text.is_empty() else \
		"Report build: %.2f ms (max %.2f)\n%s\n%s" % [
			_report_build_ms, _report_build_max_ms, text, _mob_block()]
	_layout_report()


## The script side of the report: the crowd's own frame, its bodies, its torch gather, its sleep
## policy and the physics tick they all run in. These were F3's PERFORMANCE rows; they are here
## because F3 is the glance and this page is where a number gets read properly. Every row prints
## every interval, with a `-` where its counters have nothing yet, so the page keeps its shape.
func _mob_block() -> String:
	var rows := PackedStringArray([
		_crowd_line, _process_line, _lights_line, _sleep_line, _physics_line,
		_asleep_line(), _goblin_line(), _goblin_split_line(),
	])
	return "--- Mobs ---\n" + "\n".join(rows) + "\n"


## Lay the whole report out on the screen: the widest split that fits, at the largest whole
## pixel size it fits at. The report is ~105 fixed-width lines against a screen that holds ~45,
## so that is two columns at every GUI scale (one only if two do not fit at any size); with the
## other sections down, this Control's own rect is the room.
func _layout_report() -> void:
	if _report_columns.is_empty() or _report_parts.is_empty():
		return
	var margin := MARGIN_UNITS * UIScale.value
	var gap := SECTION_GAP_UNITS * UIScale.value
	var usable := size - Vector2(2.0 * margin, 2.0 * margin)
	# Fixed slots: each column starts at its own x and may be one slot wide. A column sized by
	# its own longest line and anchored to the right edge slid left and right as the numbers
	# changed width -- the right column's whole block walked on every refresh. With a slot, both
	# columns read left to right from a fixed x and a line only shortens inside it.
	var slot := (usable.x - gap * float(REPORT_COLUMNS_MAX - 1)) / float(REPORT_COLUMNS_MAX)
	for i in _report_columns.size():
		var column: VBoxContainer = _report_columns[i]
		column.anchor_left = 0.0
		column.anchor_right = 0.0
		column.grow_horizontal = Control.GROW_DIRECTION_END
		column.visible = false
		column.offset_top = margin
		column.offset_bottom = margin
		column.offset_left = margin + (slot + gap) * float(i)
		column.offset_right = column.offset_left + slot
		# 0, not the section gap: a section's heading sits directly on its first row, exactly where
		# the title's own line sat before it was drawn as a heading.
		column.add_theme_constant_override("separation", 0)
	for i in _report_parts.size():
		_hide_report_parts(i)
	if _report_text.is_empty():
		return
	var screen_font := int(round(FONT_UNITS * UIScale.value))
	# Only the numbers in the report change between refreshes, so the pairing that fitted
	# last time is applied and measured once; the search below runs again only when that
	# pairing no longer fits (a section appeared, the screen or the GUI scale changed).
	var known := _report_font_size > 0 and _report_fit_columns > 0 and _report_fit_size == size
	if known:
		_fill_report(_report_font_size, _report_fit_columns)
		if _report_fits(usable, _report_fit_columns, gap):
			return
	# A miss means the text grew (a counter gained a digit): start at the pairing that
	# fitted last time instead of at the screen's largest font, so the search costs one
	# or two fills rather than a dozen. Anything larger was already too big for this text.
	# Widest first, THEN the largest font: the page is ~80 lines against a screen that holds
	# ~40, so one column only ever fits at a size nobody wants to read -- preferring the fewest
	# columns meant the search took one column at font 7 rather than two at font 8 and left the
	# right half of the screen empty. Two columns are used whenever they fit at any size, and
	# one only when even the smallest does not.
	var fitted := false
	for count in range(REPORT_COLUMNS_MAX, 0, -1):
		var top := screen_font
		if known and _report_fit_columns == count:
			top = _report_font_size
		# Down to 4: a report with a section open (the shard-lock block only prints while it is
		# contended) is taller, and a floor at 6 turned that transient into "nothing fits",
		# which clears the cache and re-runs the whole search on the next refresh.
		for candidate in range(top, 4, -1):
			_fill_report(candidate, count)
			if _report_fits(usable, count, gap):
				fitted = true
				_report_font_size = candidate
				_report_fit_columns = count
				_report_fit_size = size
				break
		if fitted:
			break
	if not fitted:
		# Nothing fits a small screen at a readable size: draw the smallest page and let it
		# clip. Left uncached: that pairing does not fit, so there is no fast path to take.
		_report_font_size = 0
		_report_fit_columns = 0
		_report_fit_size = Vector2.ZERO
		_fill_report(maxi(screen_font - 8, 6), REPORT_COLUMNS_MAX)


## Draw the report at one font size over `columns` columns, each starting on the section
## marker nearest its even share. A section's title is drawn as a heading (dimmer than its
## rows, its own dashes stripped) rather than as another row of text, so the page reads in
## stages the way the F3 screen does. Nothing is measured here: `_report_fits` measures what
## this drew, so the choice is made on the real text.
func _fill_report(font_size: int, columns: int) -> void:
	var lines := _report_text.split("\n")
	var starts := _report_column_starts(lines, columns)
	var outline := maxi(1, int(round(OUTLINE_UNITS * UIScale.value)))
	var restyled := font_size != _report_applied_font
	for i in _report_columns.size():
		var used := i < columns
		var from := 0
		var to := lines.size()
		if used and i > 0:
			from = starts[i - 1] if i - 1 < starts.size() else lines.size()
		if used and i < starts.size():
			to = starts[i]
		used = used and from < to
		if not used:
			_hide_report_parts(i)
			(_report_columns[i] as CanvasItem).visible = false
			continue
		(_report_columns[i] as CanvasItem).visible = true
		var part := 0
		for run in _report_runs(lines, from, to):
			var title: String = run[0]
			if not title.is_empty():
				part = _report_part(i, part, title, true, font_size, outline, restyled)
			var rows: Array = run[1]
			if not rows.is_empty():
				# The right-hand column is the mirror of the left: its rows are turned round so
				# each counter's name ends at the right wall and its numbers run out to the left
				# of it (see `_mirror_report_line`).
				var body := "\n".join(rows) if i == 0 else "\n".join(rows.map(_mirror_report_line))
				part = _report_part(i, part, body, false, font_size, outline, restyled)
		_hide_report_parts(i, part)
	_report_applied_font = font_size


## A column's lines in runs: each `--- Title ---` opens one and the rows under it belong to it.
## A column can open with rows before its first title -- the build line sits above the report's
## own heading -- and those are a run with no title.
func _report_runs(lines: PackedStringArray, from: int, to: int) -> Array:
	var runs: Array = []
	var title := ""
	var rows: Array = []
	for at in range(from, to):
		if _is_report_section(lines[at]):
			if not title.is_empty() or not rows.is_empty():
				runs.append([title, rows])
			title = _report_section_title(lines[at])
			rows = []
		else:
			rows.append(lines[at])
	if not title.is_empty() or not rows.is_empty():
		runs.append([title, rows])
	return runs


## `--- Render ---` as `Render`. The F3 headings carry no decoration; the colour is what says
## this line is a heading.
func _report_section_title(line: String) -> String:
	var title := line.strip_edges()
	for marker in ["===", "---"]:
		if title.begins_with(marker):
			title = title.substr(marker.length()).strip_edges()
		if title.ends_with(marker):
			title = title.substr(0, title.length() - marker.length()).strip_edges()
	return title


## `  process_total: avg=0.343ms max=0.343ms count=1` as
## `avg=0.343ms max=0.343ms count=1  process_total:`. The right-hand column is right-aligned,
## so turning a row round puts the counter's name against the right wall and its numbers to
## the left of it. The row keeps its own text; it only changes ends. A line with no name on it
## (no colon) is left as it is.
func _mirror_report_line(line: String) -> String:
	var cut := line.find(":")
	if cut <= 0:
		return line
	var title := line.substr(0, cut + 1).strip_edges()
	var value := line.substr(cut + 1).strip_edges()
	if value.is_empty():
		return title
	return value + "  " + title


## One piece of a column: a title or the rows under it. Pieces are reused by position, so a
## refresh allocates nothing; a new one is given the current font and outline as it is made.
func _report_part(column: int, part: int, text: String, heading: bool, font_size: int,
		outline: int, restyled: bool) -> int:
	var parts: Array = _report_parts[column]
	if part >= parts.size():
		# More pieces than the pool holds: the rest of this column is dropped rather than
		# measured on a label this frame invented.
		return parts.size()
	var label: Label = parts[part]
	label.visible = true
	var align := HORIZONTAL_ALIGNMENT_LEFT if column == 0 else HORIZONTAL_ALIGNMENT_RIGHT
	if label.horizontal_alignment != align:
		label.horizontal_alignment = align
	if label.text != text:
		label.text = text
	var color := HEADING_COLOR if heading else ROW_COLOR
	if label.get_theme_color("font_color") != color:
		label.add_theme_color_override("font_color", color)
	if restyled:
		# Re-applying the same override re-shapes the page for nothing, which is the other half
		# of the layout search's cost (see `_report_applied_font`).
		label.add_theme_font_size_override("font_size", font_size)
		label.add_theme_constant_override("outline_size", outline)
	return part + 1


func _hide_report_parts(column: int, from: int = 0) -> void:
	var parts: Array = _report_parts[column]
	for at in range(from, parts.size()):
		(parts[at] as Label).visible = false


## The line each column after the first starts on: that column's even share of the lines.
## The nearest `--- Section ---` marker within a couple of lines takes it, so a break usually
## lands between sections -- but balance wins over that. Splitting only at markers put the
## break wherever the nearest one happened to sit, and the sections are far from equal (the
## per-frame breakdown is a third of the page): one column held 25 rows and the other 53.
func _report_column_starts(lines: PackedStringArray, columns: int) -> PackedInt32Array:
	var starts := PackedInt32Array()
	var previous := 0
	for column in range(1, columns):
		var target := int(round(float(lines.size()) * float(column) / float(columns)))
		var low := maxi(target - 2, previous + 1)
		var high := mini(target + 2, lines.size() - 1)
		var best := clampi(target, previous + 1, lines.size() - 1)
		for at in range(low, high + 1):
			if _is_report_section(lines[at]):
				best = at
				break
		starts.append(best)
		previous = best
	return starts


func _is_report_section(line: String) -> bool:
	return line.begins_with("---") or line.begins_with("===")


## Whether what `_fill_report` drew fits the screen. Measured rather than estimated, because a
## Label's real line advance is a little taller than its font's height and 40 lines of that
## difference is the pixel a page clips by. A column is its pieces stacked, so its height is
## their sum and its width the widest of them.
func _report_fits(usable: Vector2, columns: int, gap: float) -> bool:
	var slot := (usable.x - gap * float(columns - 1)) / float(columns)
	for i in columns:
		var height := 0.0
		var column_width := 0.0
		for part in _report_parts[i]:
			var label: Label = part
			if not label.visible:
				continue
			var min_size: Vector2 = label.get_minimum_size()
			height += min_size.y
			column_width = maxf(column_width, min_size.x)
		if height > usable.y or column_width > slot:
			return false
	return true

# ---------------------------------------------------------------------------
# Sections
# ---------------------------------------------------------------------------

## GENERAL and PERFORMANCE stack on the left; SPECS hangs on the right edge. The
## two columns are containers rather than hand-placed labels, so a section's
## height follows its own text.
func _build_sections() -> void:
	_left_column = _make_column()
	_right_column = _make_column()
	# The right column is anchored to the screen's right edge and grows leftwards,
	# so its right-aligned rows share one edge however long each one is.
	_right_column.anchor_left = 1.0
	_right_column.anchor_right = 1.0
	_right_column.grow_horizontal = Control.GROW_DIRECTION_BEGIN

	_general_heading = _make_heading("GENERAL", false)
	_general_body = _make_body(false)
	_performance_heading = _make_heading("PERFORMANCE", false)
	_performance_body = _make_body(false)
	_specs_heading = _make_heading("SPECS", true)
	_specs_body = _make_body(true)
	_add_section(_left_column, _general_heading, _general_body)
	_add_section(_left_column, _performance_heading, _performance_body)
	_add_section(_right_column, _specs_heading, _specs_body)

	# The report's own screen: one column per edge, each with a label, hidden until P. The
	# second is anchored to the right edge and grows leftwards, like `_right_column`.
	for i in REPORT_COLUMNS_MAX:
		var column := VBoxContainer.new()
		column.mouse_filter = Control.MOUSE_FILTER_IGNORE
		column.add_theme_constant_override("separation", 0)
		if i > 0:
			column.anchor_left = 1.0
			column.anchor_right = 1.0
			column.grow_horizontal = Control.GROW_DIRECTION_BEGIN
		column.visible = false
		add_child(column)
		_report_columns.append(column)
		var parts: Array = []
		for slot in REPORT_PARTS_MAX:
			var label := _make_body(false)
			label.visible = false
			column.add_child(label)
			parts.append(label)
		_report_parts.append(parts)

func _make_column() -> VBoxContainer:
	var column := VBoxContainer.new()
	column.mouse_filter = Control.MOUSE_FILTER_IGNORE
	column.add_theme_constant_override("separation", 0)
	add_child(column)
	return column

## A heading and the rows under it are one section: their own container, so the
## gap between sections is the column's separation and the heading cannot drift
## away from its body.
func _add_section(column: VBoxContainer, heading: Label, body: Label) -> VBoxContainer:
	var section := VBoxContainer.new()
	section.mouse_filter = Control.MOUSE_FILTER_IGNORE
	section.add_theme_constant_override("separation", 0)
	section.add_child(heading)
	section.add_child(body)
	column.add_child(section)
	return section

func _make_heading(text: String, right_aligned: bool) -> Label:
	var label := _make_label(right_aligned)
	label.text = text
	label.add_theme_color_override("font_color", HEADING_COLOR)
	return label

func _make_body(right_aligned: bool) -> Label:
	var label := _make_label(right_aligned)
	label.add_theme_color_override("font_color", ROW_COLOR)
	return label

func _make_label(right_aligned: bool) -> Label:
	var label := Label.new()
	label.mouse_filter = Control.MOUSE_FILTER_IGNORE
	label.add_theme_font_override("font", FONT)
	label.add_theme_color_override("font_outline_color", OUTLINE_COLOR)
	label.horizontal_alignment = HORIZONTAL_ALIGNMENT_RIGHT if right_aligned else HORIZONTAL_ALIGNMENT_LEFT
	return label

func _all_labels() -> Array:
	return [_general_heading, _general_body, _performance_heading, _performance_body,
		_specs_heading, _specs_body]

## The FPS counter's own style, at this screen's smaller size: the project font,
## white rows under dimmer headings, everything in units times the GUI scale.
func _apply_scale() -> void:
	_last_scale = UIScale.value
	var scale_factor := UIScale.value
	var font_size := int(round(FONT_UNITS * scale_factor))
	var outline := maxi(1, int(round(OUTLINE_UNITS * scale_factor)))
	var margin := MARGIN_UNITS * scale_factor
	var gap := SECTION_GAP_UNITS * scale_factor
	for label in _all_labels():
		if label == null:
			continue
		label.add_theme_font_size_override("font_size", font_size)
		label.add_theme_constant_override("outline_size", outline)
	if _left_column != null:
		_left_column.offset_left = margin
		_left_column.offset_top = margin
		_left_column.offset_right = margin
		_left_column.offset_bottom = margin
		_left_column.add_theme_constant_override("separation", int(round(gap)))
	if _right_column != null:
		_right_column.offset_left = -margin
		_right_column.offset_right = -margin
		_right_column.offset_top = margin
		_right_column.offset_bottom = margin
		_right_column.add_theme_constant_override("separation", int(round(gap)))
	if not _report_columns.is_empty():
		for parts in _report_parts:
			for part in parts:
				(part as Label).add_theme_constant_override("outline_size", outline)
		_layout_report()

# ---------------------------------------------------------------------------
# Text
# ---------------------------------------------------------------------------

## The counters' first sample is the expensive one: it is where the OS builds
## their instance lists (375 ms measured on Windows, where the GPU engine counter
## has an instance per engine of every process). Paying it here, behind the
## loading screen, is the difference between F3 costing a frame and costing a
## third of a second; every later sample reuses what this built.
func _warm_stats() -> void:
	if _stats == null:
		return
	_stats.call("get_cpu_usage")
	_stats.call("get_vram_total")

func _create_stats() -> RefCounted:
	# ClassDB rather than a typed reference: the rows degrade to "-" when the
	# loaded DLL predates the binding, instead of the screen failing to compile.
	if not ClassDB.class_exists("SystemStats"):
		return null
	return ClassDB.instantiate("SystemStats") as RefCounted

## The hardware and build facts: read once, because none of them can change while
## the game runs.
func _build_specs_lines() -> void:
	var version := str(ProjectSettings.get_setting("application/config/version", ""))
	if version.is_empty():
		version = "dev"
	var engine_info := Engine.get_version_info()
	var engine_text := "%d.%d.%d" % [
		int(engine_info.get("major", 0)),
		int(engine_info.get("minor", 0)),
		int(engine_info.get("patch", 0)),
	]
	_version_line = "Version: Farlands %s (Godot %s)" % [version, engine_text]

	var cpu_name := OS.get_processor_name()
	if cpu_name.is_empty():
		cpu_name = "unknown"
	_cpu_line = "CPU: %dx %s" % [OS.get_processor_count(), cpu_name]

	var gpu_name := RenderingServer.get_video_adapter_name()
	var gpu_vendor := RenderingServer.get_video_adapter_vendor()
	if gpu_name.is_empty():
		_gpu_line = "GPU: unknown"
	elif gpu_vendor.is_empty() or gpu_name.contains(gpu_vendor):
		# Some drivers already put the vendor in the adapter name; showing it
		# twice reads as two cards.
		_gpu_line = "GPU: %s" % gpu_name
	else:
		_gpu_line = "GPU: %s (%s)" % [gpu_name, gpu_vendor]

	# Capacity in GB (the OS reports bytes, and "32 GB" is how RAM is sold), then
	# the modules' own description -- "DDR4-3200 (2x 16 GB)" -- from the firmware.
	var total_mb := float(OS.get_memory_info().get("physical", 0)) / (1024.0 * 1024.0)
	if total_mb <= 0.0:
		_ram_line = "RAM: -"
	else:
		_ram_line = "RAM: %d GB" % int(round(total_mb / 1024.0))
		if _stats != null:
			var spec := str(_stats.call("get_memory_spec"))
			if not spec.is_empty():
				_ram_line = "%s %s" % [_ram_line, spec]

	if _specs_body != null:
		_specs_body.text = "\n".join(
			PackedStringArray([_cpu_line, _gpu_line, _ram_line, _version_line]))

## One refresh of every value the machine feeds: the body's position and speed,
## the OS counters, the memory and VRAM gauges. Label.set_text is a no-op on equal
## text, so a tick that changed nothing costs the composition alone.
## The crowd's counters, switched on while this screen is up and off when it closes. Idempotent,
## and asserted from `_refresh` as well as from `set_open`, because the screen can be opened before
## the crowd exists (the title screen sits over the live world, and the crowd is made with the
## world): the readout then has nothing to show for itself until the next open. A crowd whose script
## has no `profiling` (an older one) is left alone rather than written to.
func _ensure_profiling(on: bool) -> void:
	var crowd := _resolve_mob_crowd()
	if crowd == null:
		return
	var value: Variant = crowd.get("profiling")
	if value == null:
		return
	if bool(value) != on:
		crowd.set("profiling", on)


func _refresh() -> void:
	if _general_body == null or _performance_body == null:
		return
	if _open:
		_ensure_profiling(true)
	var xyz := "XYZ: -"
	var speed := "Speed: -"
	if _player != null:
		var at := _player.global_position
		xyz = "XYZ: %.3f / %.3f / %.3f" % [at.x, at.y, at.z]
		speed = _speed_line_for(at)
		_update_biome(at)
	_crowd_line = _crowd_reading()
	_process_line = _process_reading()
	_lights_line = _lights_reading()
	_sleep_line = _sleep_reading()
	var step_ms := 1000.0 / float(maxi(Engine.physics_ticks_per_second, 1))
	_physics_line = "  World tick:   -" if _tick_ms < 0.0 else \
		"  World tick:   %.3f ms of a %.2f ms step" % [_tick_ms, step_ms]
	_general_body.text = "\n".join(
		PackedStringArray([_fps_line, xyz, speed, _clock_line(), _biome_line, _entities_line(),
			_render_line()]))
	_memory_line = _format_memory()
	_vram_line = _format_vram()
	_performance_body.text = "\n".join(PackedStringArray([
		_frame_line,
		_cpu_time_line,
		_gpu_time_line,
		_usage_line("CPU", "get_cpu_usage"),
		_usage_line("GPU", "get_gpu_usage"),
		_vram_line,
		_memory_line,
	]))

## The world's clock as HH:MM, straight from `day_time`: 0 is midnight and 0.5 noon, so
## the fraction is the day's position round 24 h. The day's length decides only how
## fast the hands move.
func _clock_line() -> String:
	if _chunk_manager == null:
		return "Time: -"
	var t := float(_chunk_manager.get("day_time"))
	if not is_finite(t):
		return "Time: -"
	# The nearest minute, wrapped: 0.35 is 504 minutes of a day but 503.99999 in
	# binary, and a day's last second rounds to midnight rather than to 24:00.
	var minutes := int(round(fposmod(t, 1.0) * 1440.0)) % 1440
	return "Time: %02d:%02d" % [int(floor(minutes / 60.0)), minutes % 60]

## The body's speed in blocks per second, from how far it moved since the previous
## reading over the wall clock between the two. Two samples make a reading, so the
## tick the screen opens on has nothing to divide and says so.
func _speed_line_for(at: Vector3) -> String:
	var now_usec := Time.get_ticks_usec()
	var elapsed := float(now_usec - _speed_from_usec) / 1000000.0
	var from := _speed_from
	var had_sample := _speed_measured
	_speed_from = at
	_speed_from_usec = now_usec
	_speed_measured = true
	if not had_sample or elapsed <= 0.0:
		return "Speed: -"
	return "Speed: %.2f blocks/s" % ((at - from).length() / elapsed)

## A native percentage, or "-" when the platform has no counter or the binding is
## not in the loaded DLL: an unknown reading must not look like an idle machine.
func _usage_line(prefix: String, method: String) -> String:
	if _stats == null:
		return "%s: -" % prefix
	var percent := float(_stats.call(method))
	if percent < 0.0:
		return "%s: -" % prefix
	return "%s: %d%%" % [prefix, int(round(percent))]

## One frame's CPU cost, for the one-second window: the controller's process
## clock is cumulative, so the frames since the last read are the difference over
## the frames that ran. A clock that went backwards has been reset (the perf
## report does that), and that read only seeds the new baseline.
func _sample_frame_costs() -> void:
	# GPU first: the measured value is the last completed frame's, and a renderer
	# without timestamp queries answers 0, which is not a frame that cost nothing.
	if _viewport_rid.is_valid():
		var gpu_ms := RenderingServer.viewport_get_measured_render_time_gpu(_viewport_rid)
		if gpu_ms > 0.0:
			_gpu_measured_ms_total += gpu_ms
			_gpu_measured_samples += 1
	if _chunk_manager == null or not _chunk_manager.has_method("get_process_clock"):
		return
	var clock: Dictionary = _chunk_manager.call("get_process_clock")
	var total_us := int(clock.get("total_us", 0))
	var count := int(clock.get("count", 0))
	var frames := count - _cpu_count
	var elapsed_us := total_us - _cpu_total_us
	_cpu_total_us = total_us
	_cpu_count = count
	var seeded := _cpu_clock_seeded
	_cpu_clock_seeded = true
	if not seeded or frames <= 0 or elapsed_us < 0:
		return
	_cpu_ms_total += (float(elapsed_us) / 1000.0) / float(frames)
	_cpu_samples += 1

## Frame rate, frame time, CPU time and the rest of the frame are one picture and
## are published together: a rate averaged over a second beside a cost from the
## last 50 ms would disagree with itself. The CPU side is the engine's own measured
## C++ work for the frame (the perf report's "process_total"); everything else in
## the frame is what the GPU and the script layer took, which is the row beside it.
func _close_window() -> void:
	var frames := maxi(_frames, 1)
	var frame_ms := _frame_ms_total / float(frames)
	_fps = int(round(float(_frames) / maxf(_window, 0.0001)))
	_fps_line = "FPS: %d" % _fps
	_frame_line = "Frame: %.2f ms" % frame_ms
	if _cpu_samples > 0:
		var cpu_ms := _cpu_ms_total / float(_cpu_samples)
		_cpu_time_line = "CPU time: %.3f ms" % cpu_ms
		if _gpu_measured_samples > 0:
			# The engine timed the GPU. Preferred: it is the card's own work, so a
			# vsynced frame does not report its idle as GPU time.
			_gpu_time_line = "GPU time: %.3f ms" % (
				_gpu_measured_ms_total / float(_gpu_measured_samples))
		else:
			# Nothing measured it, so the row is the frame less our C++ work -- the
			# GPU plus the script layer, and v-sync's idle wait along with them. The
			# suffix says so rather than letting the two look alike.
			_gpu_time_line = "GPU time: %.3f ms (est)" % maxf(frame_ms - cpu_ms, 0.0)
	_frames = 0
	_window = 0.0
	_frame_ms_total = 0.0
	_cpu_ms_total = 0.0
	_cpu_samples = 0
	_gpu_measured_ms_total = 0.0
	_gpu_measured_samples = 0

## The biome under the body, from the same estimator generation uses. Resampled
## only when the position crosses into another column: one sample is a whole
## column's climate and lattice work, far too heavy for a 20 Hz refresh.
func _update_biome(at: Vector3) -> void:
	if _chunk_manager == null or not _chunk_manager.has_method("get_biome_at"):
		_biome_line = "Biome: -"
		return
	var x := int(floor(at.x))
	var z := int(floor(at.z))
	if x == _biome_x and z == _biome_z:
		return
	_biome_x = x
	_biome_z = z
	_biome_line = "Biome: %s" % str(_chunk_manager.call("get_biome_at", x, z))

func _format_memory() -> String:
	var used_mb := Performance.get_monitor(Performance.MEMORY_STATIC) / (1024.0 * 1024.0)
	var total_mb := float(OS.get_memory_info().get("physical", 0)) / (1024.0 * 1024.0)
	if total_mb <= 0.0:
		return "Mem: %d MB" % int(round(used_mb))
	return "Mem: %d / %d MB (%d%%)" % [
		int(round(used_mb)),
		int(round(total_mb)),
		int(round(100.0 * used_mb / total_mb)),
	]

## Where an entity lives in the tree: a crowd body is in `goblin`, a stack lying on the ground is in
## `dropped_item`. Anything else that should be counted -- another mob, a projectile -- joins its
## own group and is listed here; the row counts them together and dedupes by instance.
const ENTITY_GROUPS := ["goblin", "dropped_item"]


## How many entities are alive, counted from the tree rather than from the batch. The batch's
## `used_slots` is the high-water mark of the slots it has drawn and never fell when a body died,
## which is what left the old `Mobs` row sitting at the spawn's peak for the rest of the session.
## A dead body is freed, so this count falls on the next readout.
func _entities_line() -> String:
	var tree := get_tree()
	if tree == null:
		return "Entities: -"
	var seen := {}
	for group in ENTITY_GROUPS:
		for node in tree.get_nodes_in_group(group):
			seen[node.get_instance_id()] = true
	return "Entities: %d" % seen.size()


## How many goblins the sleep policy has parked right now, against the crowd the batch is drawing
## -- a parked goblin is still drawn and still counted by `Mobs`, it just is not thinking, so the
## pair reads `Asleep: 37 / 100`. The count comes from the crowd's own counter (`note_asleep`),
## because the bodies report their own transitions and a walk of the group at readout rate would be
## the row measuring the screen.
## What the goblins' own physics costs, against the whole physics step and against the bodies that
## are actually awake. This is the number a probe cannot take: the probe's crowd stands on flat
## ground near nothing, and this one is in the world the player is in. `MobCrowd.profile_usec` is the
## last complete physics frame of `_physics_process` time; the per-body figure is that divided by the
## awake count. It includes the clock reads the measurement itself costs -- up to eight a body on a
## body that ticks and steers, so ~0.5-1 us a body, which is a couple of percent of the row and the
## price of being able to split it at all.
func _goblin_line() -> String:
	var crowd := _resolve_mob_crowd()
	if crowd == null:
		return "  Mob physics:  -"
	var total := int(crowd.get("profile_usec"))
	# Not a fault: the counters publish a WINDOW of frames, so the first refresh after the screen opens
	# (or after the crowd appears, which is the same moment on a title screen) has nothing in it yet.
	if total <= 0 and bool(crowd.get("profiling")):
		return "  Mob physics:  warming up"
	var parked := int(crowd.get("asleep_count"))
	var drawn := _batch_bodies()
	if drawn <= 0:
		drawn = parked
	var awake := maxi(drawn - parked, 0)
	if total <= 0:
		return "  Mob physics:  -"
	if awake <= 0:
		return "  Mob physics:  %d us" % total
	return "  Mob physics:  %d us (%.1f us x %d awake)" % [total, float(total) / float(awake), awake]


## The goblin row, split into the phases a body's frame is made of: the 20 Hz decision layer, the
## steering, the sim step with its position sample, and `rest` -- the crowd poll, the sleep test, a
## parked body's held frame and the damage drain. Absolute microseconds, so `tick + steer + step +
## rest` is the `Goblins` row above it; a parked body pays only `rest`, which is why a crowd with
## most of its bodies asleep still shows a total.
func _goblin_split_line() -> String:
	var crowd := _resolve_mob_crowd()
	if crowd == null:
		return "  Mob phases:   -"
	var total := int(crowd.get("profile_usec"))
	if total <= 0:
		return "  Mob phases:   -" if not bool(crowd.get("profiling")) else "  Mob phases:   warming up"
	var tick := int(crowd.get("profile_tick_usec"))
	var steer := int(crowd.get("profile_steer_usec"))
	var step := int(crowd.get("profile_step_usec"))
	var push := int(crowd.get("profile_push_usec"))
	var poll := int(crowd.get("profile_poll_usec"))
	var hold := int(crowd.get("profile_hold_usec"))
	var drain := int(crowd.get("profile_drain_usec"))
	var rest := maxi(total - tick - steer - step, 0)
	# One row, not four: the sub-boxes are parenthesised next to the phase they come out of, so the
	# whole split is one string that adds up in front of you -- tick = push + decide, and rest = poll
	# + hold + drain + gap, where `gap` is what the boundary clock reads themselves cost.
	return "  Mob phases:   tick %d (push %d / decide %d) / steer %d / step %d / rest %d (poll %d / hold %d / drain %d / gap %d) us" % [
		tick, push, maxi(tick - push, 0), steer, step, rest,
		poll, hold, drain, maxi(rest - poll - hold - drain, 0),
	]


func _asleep_line() -> String:
	var crowd := _resolve_mob_crowd()
	if crowd == null:
		return "  Asleep:       -"
	var parked := int(crowd.get("asleep_count"))
	var drawn := _batch_bodies()
	if drawn <= 0:
		return "  Asleep:       %d" % parked
	return "  Asleep:       %d / %d" % [parked, drawn]


## The crowd node, under the root and so not necessarily present at `_ready` (a world reload makes
## a new one): resolved again when the reference goes stale, and null for a world with no crowd.
func _resolve_mob_crowd() -> Node:
	if _mob_crowd != null and is_instance_valid(_mob_crowd):
		return _mob_crowd
	var tree := get_tree()
	_mob_crowd = tree.root.get_node_or_null("Main/MobCrowd") if tree != null else null
	return _mob_crowd


## Every mob's batch, made on the first body's registration and living under the root, so they may
## not exist at `_ready` and a world reload replaces them: resolved by group every reading, because
## a name only finds the first (`BodyBatch2` is the second mob's).
func _resolve_batches() -> Array:
	var tree := get_tree()
	if tree == null:
		return []
	var out := []
	for node in tree.get_nodes_in_group("body_batch"):
		if node != null and is_instance_valid(node) and node.has_method("used_slots"):
			out.append(node)
	return out


## The bodies every batch is drawing, summed: one batch per source mesh.
func _batch_bodies() -> int:
	var bodies := 0
	for batch in _resolve_batches():
		bodies += int(batch.call("used_slots"))
	return bodies


## The crowd's own body pass this frame -- each batch's pose call and its draw -- averaged over the
## frames since the previous reading, summed across batches and divided by the bodies they drew.
## This is the row that says whether a crowd's per-mob cost is the body or the mobs' own AI:
## measured from outside, the two are one number.
func _crowd_reading() -> String:
	var batches := _resolve_batches()
	if batches.is_empty():
		return "  Mob draw:     -"
	var frame_ms := 0.0
	var pose_ms := 0.0
	var draw_ms := 0.0
	var bodies := 0
	var measured := false
	var seeded := _crowd_seeded
	_crowd_seeded = true
	for batch in batches:
		if not batch.has_method("get_crowd_clock"):
			continue
		var clock: Dictionary = batch.call("get_crowd_clock")
		var key := int(batch.get_instance_id())
		var prev: Dictionary = _crowd_prev.get(key, {})
		_crowd_prev[key] = clock
		bodies += int(batch.call("used_slots"))
		if prev.is_empty() or not seeded:
			continue
		var frames := int(clock.get("count", 0)) - int(prev.get("count", 0))
		var elapsed_us := int(clock.get("total_us", 0)) - int(prev.get("total_us", 0))
		var elapsed_pose := int(clock.get("pose_us", 0)) - int(prev.get("pose_us", 0))
		var elapsed_draw := int(clock.get("draw_us", 0)) - int(prev.get("draw_us", 0))
		if frames <= 0 or elapsed_us < 0:
			continue
		frame_ms += (float(elapsed_us) / 1000.0) / float(frames)
		pose_ms += maxf(float(elapsed_pose), 0.0) / 1000.0 / float(frames)
		draw_ms += maxf(float(elapsed_draw), 0.0) / 1000.0 / float(frames)
		measured = true
	if not measured:
		return "  Mob draw:     -"
	if bodies <= 0:
		return "  Mob draw:     %.3f ms (pose %.3f / draw %.3f)" % [frame_ms, pose_ms, draw_ms]
	return "  Mob draw:     %.3f ms (pose %.3f / draw %.3f, %.1f us a body)" % [
		frame_ms, pose_ms, draw_ms, frame_ms * 1000.0 / float(bodies)]


## The bodies' own render-frame cost: every drawn body's `_process` (the position lerp and `_turn`),
## summed over the render frames between two readings. Per RENDER frame, not per physics frame -- it
## is the crowd's share of the frame the frame rate is measured on, and it is where a crowd's cost
## that the `Goblins` row cannot see lives. Parked bodies are in it: their pose is held but their
## lerp and turn still run.
func _process_reading() -> String:
	var crowd := _resolve_mob_crowd()
	if crowd == null:
		return "  Mob update:   -"
	var total_value: Variant = crowd.get("process_usec")
	var frame_value: Variant = crowd.get("process_frames")
	if total_value == null or frame_value == null:
		return "  Mob update:   -"
	var total := int(total_value)
	var frames := int(frame_value)
	var elapsed_us := total - _process_total_us
	var elapsed_frames := frames - _process_count
	_process_total_us = total
	_process_count = frames
	var seeded := _process_seeded
	_process_seeded = true
	if not seeded or elapsed_frames <= 0 or elapsed_us < 0:
		return "  Mob update:   -"
	var frame_ms := (float(elapsed_us) / 1000.0) / float(elapsed_frames)
	var bodies := _batch_bodies()
	if bodies <= 0:
		return "  Mob update:   %.3f ms" % frame_ms
	return "  Mob update:   %.3f ms (%.1f us x %d bodies)" % [
		frame_ms, frame_ms * 1000.0 / float(bodies), bodies]


## The torch gather's own render-frame cost: every goblin visited, both hands asked, the three
## arrays rebuilt and compared. Per RENDER frame, like the row above it, and read off the node's own
## cumulative clock so the two cannot disagree about what it means.
## `MobCrowd.sleep_usec` diffed between two readings and divided by the render frames between
## them: the whole crowd's sleep policy, which is one native call a physics frame (`MobSleep`), so
## the row is the crowd's own answer rather than a hundred script frames added up.
func _sleep_reading() -> String:
	var crowd := get_node_or_null("/root/Main/MobCrowd")
	if crowd == null or not crowd.has_method("get") or not bool(crowd.get("native_sleep")):
		_sleep_seeded = true
		return "  Sleep policy: - (per body)"
	var total_value: Variant = crowd.get("sleep_usec")
	var runs_value: Variant = crowd.get("sleep_runs")
	var frames := Engine.get_physics_frames()
	var total := int(total_value) if total_value != null else 0
	var runs := int(runs_value) if runs_value != null else 0
	var elapsed_us := total - _sleep_total_us
	var elapsed_frames := frames - _sleep_frames
	_sleep_total_us = total
	_sleep_frames = frames
	var seeded := _sleep_seeded
	_sleep_seeded = true
	if not seeded or elapsed_frames <= 0 or elapsed_us < 0:
		return "  Sleep policy: - (per body)"
	return "  Sleep policy: %.3f ms (%d runs, %d parked)" % [
		float(elapsed_us) / 1000.0 / float(elapsed_frames), runs,
		int(crowd.get("asleep_count"))]


func _lights_reading() -> String:
	var lights := _resolve_mob_lights()
	if lights == null:
		return "  Mob lights:   -"
	var total_value: Variant = lights.get("process_usec")
	var frame_value: Variant = lights.get("process_frames")
	if total_value == null or frame_value == null:
		return "  Mob lights:   -"
	var total := int(total_value)
	var frames := int(frame_value)
	var push_value: Variant = lights.get("push_usec")
	var push := int(push_value) if push_value != null else 0
	var elapsed_us := total - _lights_total_us
	var elapsed_push := push - _lights_push_us
	var elapsed_frames := frames - _lights_frames
	_lights_total_us = total
	_lights_push_us = push
	_lights_frames = frames
	var seeded := _lights_seeded
	_lights_seeded = true
	if not seeded or elapsed_frames <= 0 or elapsed_us < 0:
		return "  Mob lights:   -"
	# The push is shown apart from the gather: it is the half that rebuilds the padded arrays and
	# writes eight uniforms, and it is the half a throttle would save. `light spheres in frustum` is
	# the row's own qualifier -- how many carriers survived the sphere test on their BODY -- and it is
	# NOT a count of goblins on screen: a crowd just below a sky-facing frame passes all of them.
	var pass_value: Variant = lights.get("frustum_pass")
	var seen_value: Variant = lights.get("frustum_seen")
	return "  Mob lights:   %.3f ms (push %.3f, %d/%d light spheres in frustum)" % [
		(float(elapsed_us) / 1000.0) / float(elapsed_frames),
		maxf(float(elapsed_push), 0.0) / 1000.0 / float(elapsed_frames),
		int(pass_value) if pass_value != null else 0,
		int(seen_value) if seen_value != null else 0]


## The node that gathers the crowd's torches, under the root beside the crowd itself.
func _resolve_mob_lights() -> Node:
	if _mob_lights != null and is_instance_valid(_mob_lights):
		return _mob_lights
	var tree := get_tree()
	_mob_lights = tree.root.get_node_or_null("Main/MobLights") if tree != null else null
	return _mob_lights


## The streaming radius in the units it is set in (`ChunkManager.render_distance`,
## chunks) and in the blocks it covers, which is the scale the coordinates beside
## it are in.
func _render_line() -> String:
	if _chunk_manager == null:
		return "RD: -"
	var chunks := int(_chunk_manager.get("render_distance"))
	if chunks <= 0:
		return "RD: -"
	var width := 32
	if _chunk_manager != null and _chunk_manager.has_method("get_chunk_size"):
		width = int(_chunk_manager.call("get_chunk_size"))
	return "RD: %d chunks (%d blocks)" % [chunks, chunks * width]

## What the engine has on the card against what the card has, in MB and as its
## share of the card (the MEASURED allocation rather than a limit, so it can pass
## 100% when Godot spills into shared memory). The total comes from the native
## sampler because Godot has no capacity monitor; a build without it (or a
## platform that cannot say) shows the used figure alone, with no percentage to
## give it a scale against.
func _format_vram() -> String:
	var used_mb := Performance.get_monitor(Performance.RENDER_VIDEO_MEM_USED) / (1024.0 * 1024.0)
	var total_mb := -1.0
	if _stats != null:
		total_mb = float(_stats.call("get_vram_total"))
	return _vram_reading(used_mb, total_mb)

## The row from the two figures alone, so a probe can pin the format: `-` when
## nothing is allocated (the headless renderer keeps no video memory, which is
## nothing to measure rather than a card with nothing on it), the used figure
## alone when there is no capacity to compare it against, and otherwise the use as
## a share of the card beside it.
func _vram_reading(used_mb: float, total_mb: float) -> String:
	if used_mb <= 0.0:
		return "VRAM: -"
	if total_mb <= 0.0:
		return "VRAM: %d MB" % int(round(used_mb))
	return "VRAM: %d / %d MB (%d%%)" % [
		int(round(used_mb)),
		int(round(total_mb)),
		int(round(100.0 * used_mb / total_mb)),
	]
