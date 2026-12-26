// The VHS-circle colour picker the Godot makers embed (ColorPicker set to SHAPE_VHS_CIRCLE):
// hue around the rim, saturation as radius, value on a side strip. The math mirrors
// scene/gui/color_picker.cpp's circle_shader and _uv_input/_w_input so V1's wheel reads
// and writes the same colour Godot's does. Engine-free: floats only, no Godot, no window.
//
// Coordinates are the picker's own pixels with y down, matching Godot's Control space.

#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>

namespace farlands::ui::colour_wheel {

struct Rgb {
    float r = 1.0f;
    float g = 1.0f;
    float b = 1.0f;
};

struct Hsv {
    float h = 0.0f;  // turns, 0..1 (0 = red, increasing clockwise on screen)
    float s = 0.0f;  // 0..1
    float v = 1.0f;  // 0..1
};

namespace detail {

constexpr float kTau = 6.28318530717958647692f;

inline float fract(float x) { return x - std::floor(x); }

inline float clamp01(float x) { return x < 0.0f ? 0.0f : (x > 1.0f ? 1.0f : x); }

}  // namespace detail

// HSV to RGB, the same ramp Godot's Color::set_hsv uses: h in turns, s and v in 0..1.
inline Rgb hsv_to_rgb(Hsv c) {
    c.h = detail::fract(c.h);
    c.s = detail::clamp01(c.s);
    c.v = detail::clamp01(c.v);
    const float h6 = c.h * 6.0f;
    const int i = static_cast<int>(h6) % 6;
    const float f = h6 - std::floor(h6);
    const float p = c.v * (1.0f - c.s);
    const float q = c.v * (1.0f - f * c.s);
    const float t = c.v * (1.0f - (1.0f - f) * c.s);
    switch (i) {
        case 0: return {c.v, t, p};
        case 1: return {q, c.v, p};
        case 2: return {p, c.v, t};
        case 3: return {p, q, c.v};
        case 4: return {t, p, c.v};
        default: return {c.v, p, q};
    }
}

// RGB to HSV, h back in turns. Chroma ties break toward h=0, as Godot's does.
inline Hsv rgb_to_hsv(Rgb c) {
    const float mx = c.r > c.g ? (c.r > c.b ? c.r : c.b) : (c.g > c.b ? c.g : c.b);
    const float mn = c.r < c.g ? (c.r < c.b ? c.r : c.b) : (c.g < c.b ? c.g : c.b);
    const float d = mx - mn;
    Hsv out;
    out.v = mx;
    out.s = mx > 0.0f ? d / mx : 0.0f;
    if (d <= 0.0f) {
        out.h = 0.0f;
        return out;
    }
    float h;
    if (mx == c.r) {
        h = (c.g - c.b) / d + (c.g < c.b ? 6.0f : 0.0f);
    } else if (mx == c.g) {
        h = (c.b - c.r) / d + 2.0f;
    } else {
        h = (c.r - c.g) / d + 4.0f;
    }
    out.h = h / 6.0f;
    return out;
}

// The circle's pixel at fractional radius u (0 centre .. 1 rim) and hue h, at value v --
// circle_shader's mix(white, hue_rgb, u) * v, which is exactly hsv(h, u, v).
inline Rgb wheel_rgb(float h, float u, float v) { return hsv_to_rgb({h, detail::clamp01(u), v}); }

// A press inside the circle: (px, py) against centre (cx, cy) and rim radius `half`.
// Writes h (turns) and s; returns false outside the disc, where Godot's input ignores the event.
inline bool pick(float cx, float cy, float half, float px, float py, float& h, float& s) {
    const float dx = px - cx;
    const float dy = py - cy;
    const float dist = std::sqrt(dx * dx + dy * dy);
    if (dist > half || half <= 0.0f) {
        return false;
    }
    float turns = std::atan2(dy, dx) / detail::kTau;
    if (turns < 0.0f) {
        turns += 1.0f;
    }
    h = turns;
    s = detail::clamp01(dist / half);
    return true;
}

// Where the picker cursor centres for (h, s): Godot draws it at
// centre + half * (cos(h*TAU)*s, sin(h*TAU)*s), radius equal on both axes (square control).
inline void cursor_pos(float cx, float cy, float half, float h, float s, float& x, float& y) {
    const float a = detail::fract(h) * detail::kTau;
    x = cx + half * std::cos(a) * s;
    y = cy + half * std::sin(a) * s;
}

// The side strip's colour at fraction f down from the top (0 top .. 1 bottom):
// _hsv_draw lerps hsv(h, s, 1) to black linearly in RGB, which is hsv(h, s, 1 - f).
inline Rgb strip_rgb(float h, float s, float f) { return hsv_to_rgb({h, s, 1.0f - detail::clamp01(f)}); }

// A press on the strip: f is the y fraction, v is 1 - f (top is full value).
inline float strip_value(float f) { return 1.0f - detail::clamp01(f); }

// The marker line's colour: _hsv_draw draws hsv(h, 1, v) inverted across the strip.
inline Rgb strip_marker_rgb(float h, float v) {
    const Rgb c = hsv_to_rgb({h, 1.0f, detail::clamp01(v)});
    return {1.0f - c.r, 1.0f - c.g, 1.0f - c.b};
}

// The wheel as an RGBA8 image, `size` texels a side, value 1 -- the renderer multiplies
// by v per quad, as circle_shader's uniform does. Texels outside the disc are
// transparent, with a one-texel edge falloff where Godot's 4x supersample would put it.
// `out` is size*size*4 bytes, row 0 the top.
inline void fill_wheel_rgba(uint8_t* out, int32_t size) {
    const float half = static_cast<float>(size) * 0.5f;
    for (int32_t y = 0; y < size; ++y) {
        for (int32_t x = 0; x < size; ++x) {
            const float dx = (static_cast<float>(x) + 0.5f) - half;
            const float dy = (static_cast<float>(y) + 0.5f) - half;
            const float dist = std::sqrt(dx * dx + dy * dy);
            uint8_t* texel = out + (static_cast<std::size_t>(y) * size + x) * 4;
            if (dist >= half) {
                texel[0] = texel[1] = texel[2] = texel[3] = 0;
                continue;
            }
            float turns = std::atan2(dy, dx) / detail::kTau;
            if (turns < 0.0f) {
                turns += 1.0f;
            }
            const Rgb c = wheel_rgb(turns, dist / half, 1.0f);
            texel[0] = static_cast<uint8_t>(std::lround(static_cast<double>(c.r) * 255.0));
            texel[1] = static_cast<uint8_t>(std::lround(static_cast<double>(c.g) * 255.0));
            texel[2] = static_cast<uint8_t>(std::lround(static_cast<double>(c.b) * 255.0));
            // The disc edge: full inside, a linear fade over the outermost texel.
            const float edge = half - dist;
            texel[3] = static_cast<uint8_t>(edge >= 1.0f ? 255.0f
                                                         : 255.0f * (edge < 0.0f ? 0.0f : edge));
        }
    }
}

}  // namespace farlands::ui::colour_wheel
