#ifndef FARLANDS_GODOT_BINDINGS_DEBUG_FORMAT_HPP
#define FARLANDS_GODOT_BINDINGS_DEBUG_FORMAT_HPP

#include <godot_cpp/variant/packed_string_array.hpp>
#include <godot_cpp/variant/string.hpp>

#include <cstdarg>
#include <cstdio>

// The readouts are fixed-shape text: "%.2f ms", "%02d:%02d", "%.1f us a body". godot-cpp's
// String has `num` (one number) and `format` (a placeholder with default float printing), and
// neither can say how many decimals a row wants, so the script's own `%` formatting is kept.
// Every format string in this port is one the GDScript had, copied as it stood.
//
// The buffer is one ROW: 512 chars is several times the longest line the screen prints. A
// multi-kilobyte page (the engine's report) is concatenated, not formatted through this.
[[nodiscard]] inline godot::String debug_fmt(const char* format, ...) {
    char buffer[512];
    va_list args;
    va_start(args, format);
    const int written = std::vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    if (written <= 0) {
        return godot::String();
    }
    return godot::String(buffer);
}

// The screen's rows are composed as a list and joined once: "\n".join(rows) in the script.
[[nodiscard]] inline godot::String debug_join(const godot::PackedStringArray& rows) {
    return godot::String("\n").join(rows);
}

#endif // FARLANDS_GODOT_BINDINGS_DEBUG_FORMAT_HPP
