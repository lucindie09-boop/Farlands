#ifndef FARLANDS_GODOT_BINDINGS_NAV_TRACE_INTERNAL_HPP
#define FARLANDS_GODOT_BINDINGS_NAV_TRACE_INTERNAL_HPP

#include <godot_cpp/variant/string.hpp>
#include <godot_cpp/variant/vector3.hpp>

#include <cmath>
#include <cstdint>

// The three pieces of line formatting the trace's translation units share. The script wrote its
// lines with `%7.2f` and `%-8s`; these are those two, spelled out, because a trace's columns are
// read by eye and shuffling them costs a reader the alignment the file exists to give.
namespace nav_trace {

inline godot::String spaces(int32_t count) {
    godot::String out;
    for (int32_t i = 0; i < count; ++i) out += godot::String(" ");
    return out;
}

inline godot::String pad_left(const godot::String& text, int32_t width) {
    const int32_t length = static_cast<int32_t>(text.length());
    return length >= width ? text : spaces(width - length) + text;
}

inline godot::String pad_right(const godot::String& text, int32_t width) {
    const int32_t length = static_cast<int32_t>(text.length());
    return length >= width ? text : text + spaces(width - length);
}

// `%.2f`, without the locale or the sign the trace does not print.
inline godot::String fixed(double value, int32_t decimals) {
    return godot::String::num(value, decimals);
}

// A position as the CELL it is in, rounded down like the planner's own conversion, so a trace
// number can be compared to a goal cell directly rather than to a body's centre.
inline godot::String cell_text(const godot::Vector3& at) {
    return godot::String("(") +
           godot::String::num_int64(static_cast<int64_t>(std::floor(at.x))) + ", " +
           godot::String::num_int64(static_cast<int64_t>(std::floor(at.y))) + ", " +
           godot::String::num_int64(static_cast<int64_t>(std::floor(at.z))) + ")";
}

} // namespace nav_trace

#endif // FARLANDS_GODOT_BINDINGS_NAV_TRACE_INTERNAL_HPP
