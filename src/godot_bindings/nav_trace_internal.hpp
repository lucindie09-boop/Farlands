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

// `%.2f`: EXACTLY `decimals` digits after the point, always. `String::num` is not this -- it
// trims trailing zeros, so a whole number prints as "64" and half a block as "0.5" where the
// script's printf wrote "64.00" and "0.50". Every fixture in `probes/` was recorded at `%.2f`,
// and a trace is read as a table of columns, so the width is part of the format.
inline godot::String fixed(double value, int32_t decimals) {
    if (decimals <= 0) {
        return godot::String::num_int64(static_cast<int64_t>(std::llround(value)));
    }
    const double scale = std::pow(10.0, static_cast<double>(decimals));
    const int64_t scaled = static_cast<int64_t>(std::llround(value * scale));
    // `-0.01` rounds to 0, which is printed without its sign: the trace never writes "-0.00".
    const bool negative = scaled < 0;
    const int64_t magnitude = negative ? -scaled : scaled;
    const int64_t step = static_cast<int64_t>(scale);
    godot::String fraction = godot::String::num_int64(magnitude % step);
    for (int32_t digit = static_cast<int32_t>(fraction.length()); digit < decimals; ++digit) {
        fraction = godot::String("0") + fraction;
    }
    return (negative ? godot::String("-") : godot::String()) + godot::String::num_int64(magnitude / step) +
           godot::String(".") + fraction;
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
