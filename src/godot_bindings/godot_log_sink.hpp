#pragma once

namespace VoxelEngine {

// Points farlands::LogSink at the engine's own printers, so a core file converted
// onto the base types can log without a godot:: include.
//
// It exists because of a measured order: block_types_internal.hpp was almost
// convertible (a 24-line header, one function, two names) except that its
// implementation builds eleven WARN_PRINT/ERR_PRINT messages by concatenating
// godot::String with literals. Every string-carrying core file hits the same wall,
// so this is the one small piece that unblocks them all -- a core file says what
// happened through farlands::active_log_sink(), and where that text goes is the
// host's business.
void install_godot_log_sink();

} // namespace VoxelEngine
