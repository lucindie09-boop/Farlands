extends Node
## Frame-spike logger for hunting a periodic hitch. Toggled by `/spikes`; off by default and costs
## nothing while off (the node is freed).
##
## A frame is a spike when it takes more than 1.6x the running median AND at least 1 ms more. For
## each one it writes a line to `user://spikes.log` with what could explain it:
##   gap     seconds since the previous spike (the number to look at: do they cluster at ~1 s?)
##   phys    physics steps that ran inside this render frame (2+ is a catch-up burst)
##   solve   whether the crowd's mutual-push solve ran this frame, and its microseconds
##   cr_*    the crowd's per-bucket microseconds for the last window (needs crowd profiling, which
##           this turns on while it runs and restores on stop)
##   proc/ph the engine's own process / physics process time for the previous frame
##   mem     change in static memory since the last frame (a big drop = a free burst)
##   objs    change in object count since the last frame (a big jump = a spawn/free burst)
## `/spikes off` writes a summary: how many spikes, and the gaps between them.

const LOG_PATH := "user://spikes.log"
const WINDOW := 180
const RATIO := 1.6
const MIN_EXTRA_MS := 1.0

var _times := PackedFloat32Array()
var _median := 0.0
var _frame := 0
var _last_usec := 0
var _last_spike_sec := -1.0
var _start_sec := 0.0
var _last_phys := 0
var _last_solves := 0
var _last_solve_usec := 0
var _last_mem := 0.0
var _last_objs := 0.0
var _gaps: Array[float] = []
var _spikes := 0
var _file: FileAccess = null
var _crowd: Node = null
var _crowd_was_profiling := false


func _ready() -> void:
	_file = FileAccess.open(LOG_PATH, FileAccess.WRITE)
	_start_sec = Time.get_ticks_msec() / 1000.0
	_last_usec = Time.get_ticks_usec()
	_last_phys = Engine.get_physics_frames()
	_crowd = get_tree().root.get_node_or_null("Main/MobCrowd")
	if _crowd != null:
		_crowd_was_profiling = bool(_crowd.get("profiling"))
		_crowd.set("profiling", true)
		_last_solves = int(_crowd.get("push_solves"))
		_last_solve_usec = int(_crowd.get("solve_usec"))
	_write("# spike log: threshold %.1fx median and +%.1f ms; goblins: %d" % [
		RATIO, MIN_EXTRA_MS, get_tree().get_nodes_in_group("goblin").size()])


func _process(_delta: float) -> void:
	var now := Time.get_ticks_usec()
	var ms := float(now - _last_usec) / 1000.0
	_last_usec = now
	_frame += 1
	var phys := Engine.get_physics_frames()
	var phys_steps := phys - _last_phys
	_last_phys = phys
	var mem := float(Performance.get_monitor(Performance.MEMORY_STATIC))
	var objs := float(Performance.get_monitor(Performance.OBJECT_COUNT))

	if _times.size() < WINDOW:
		_times.append(ms)
	else:
		_times[_frame % WINDOW] = ms
	if _frame % 15 == 0 and _times.size() >= 30:
		var sorted := _times.duplicate()
		sorted.sort()
		_median = sorted[sorted.size() / 2]

	var solves := 0
	var solve_us := 0
	if _crowd != null and is_instance_valid(_crowd):
		var s := int(_crowd.get("push_solves"))
		var u := int(_crowd.get("solve_usec"))
		solves = s - _last_solves
		solve_us = u - _last_solve_usec
		_last_solves = s
		_last_solve_usec = u

	if _median > 0.0 and ms > _median * RATIO and ms - _median >= MIN_EXTRA_MS:
		var t := Time.get_ticks_msec() / 1000.0 - _start_sec
		var gap := t - _last_spike_sec if _last_spike_sec >= 0.0 else -1.0
		_last_spike_sec = t
		_spikes += 1
		if gap >= 0.0:
			_gaps.append(gap)
		var line := "t=%.2f gap=%.2f frame=%.2fms (median %.2f) phys=%d solve=%d/%dus" % [
			t, gap, ms, _median, phys_steps, solves, solve_us]
		if _crowd != null and is_instance_valid(_crowd):
			line += " cr_tick=%s steer=%s step=%s push=%s poll=%s hold=%s drain=%s awake=%d" % [
				_crowd.get("profile_tick_usec"), _crowd.get("profile_steer_usec"),
				_crowd.get("profile_step_usec"), _crowd.get("profile_push_usec"),
				_crowd.get("profile_poll_usec"), _crowd.get("profile_hold_usec"),
				_crowd.get("profile_drain_usec"),
				get_tree().get_nodes_in_group("goblin").size() - int(_crowd.get("asleep_count"))]
		line += " proc=%.2fms ph=%.2fms mem=%+.0fKB objs=%+d" % [
			float(Performance.get_monitor(Performance.TIME_PROCESS)) * 1000.0,
			float(Performance.get_monitor(Performance.TIME_PHYSICS_PROCESS)) * 1000.0,
			(mem - _last_mem) / 1024.0, int(objs - _last_objs)]
		_write(line)
	_last_mem = mem
	_last_objs = objs


func _write(line: String) -> void:
	if _file != null:
		_file.store_line(line)
		_file.flush()


## The summary `/spikes off` shows and appends to the log.
func summary() -> String:
	if _gaps.is_empty():
		return "%d spike(s), too few for a pattern. Log: %s" % [_spikes, ProjectSettings.globalize_path(LOG_PATH)]
	var sorted := _gaps.duplicate()
	sorted.sort()
	var text := "%d spikes; gap min %.2f / median %.2f / max %.2f s. Log: %s" % [
		_spikes, sorted[0], sorted[sorted.size() / 2], sorted[sorted.size() - 1],
		ProjectSettings.globalize_path(LOG_PATH)]
	_write("# " + text)
	return text


func _exit_tree() -> void:
	if _crowd != null and is_instance_valid(_crowd):
		_crowd.set("profiling", _crowd_was_profiling)
	_file = null
