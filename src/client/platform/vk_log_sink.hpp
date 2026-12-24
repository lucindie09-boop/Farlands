#ifndef FARLANDS_VK_LOG_SINK_HPP
#define FARLANDS_VK_LOG_SINK_HPP

// The core's log seam, answered for V1.
//
// `src/core/base_types.hpp` gives the core a sink (`install_log_sink`) and a default that drops
// every line, because the host decides where a diagnostic goes. The extension installs a Godot
// sink (`src/godot_bindings/godot_log_sink.cpp`), so inside the game a bad shape, recipe or save
// line reaches the editor. V1 has no engine to print through and installed nothing, so every one
// of those lines was dropped: a shape that could not be read, or a recipe that named a block the
// table does not hold, failed silently.
//
// This is that sink for V1: the console, in the `[v1]` shape every other line of a run has.

namespace vk1 {
namespace detail {

// Installs the console sink for the rest of the run. Call it once, before the first table is
// read: a data file's own diagnostics are part of what a run says.
void install_console_log_sink();

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_LOG_SINK_HPP
