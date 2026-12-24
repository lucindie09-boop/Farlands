// The VHS-circle colour picker's V1 half: drawing and pointer handling. The control's
// numbers are the Godot 4.7 ColorPicker's own, measured off the makers' screenshots and
// read out of scene/gui/color_picker_shape.cpp -- the wheel is 256 px square beside a
// 30 px value strip, the sample row under them, four slider rows (R, G, B and the
// intensity row edit_intensity shows by default), and the two preset toggles.

#include "src/client/makers/vk_colour_picker.hpp"

#include "src/client/ui/vk_ui.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace vk1 {
namespace detail {
namespace {

using farlands::ui::colour_wheel::Rgb;

// The box's own constants, in picker-local pixels (the makers' 340x478 box).
constexpr float kMargin = 4.0f;
constexpr float kStripW = 30.0f;
constexpr float kSep = 5.0f;
constexpr float kSampleH = 17.0f;
constexpr float kSampleGap = 4.0f;
constexpr float kRowPitch = 32.0f;
constexpr float kRowH = 20.0f;
constexpr float kTrackH = 9.0f;
constexpr float kSpinW = 42.0f;
constexpr float kToggleGap = 26.0f;
constexpr int32_t kSliderRows = 4;  // R, G, B and intensity (edit_intensity's default)

UiColour rgb_colour(Rgb c) {
    return UiColour{static_cast<uint8_t>(std::lround(c.r * 255.0f)),
                    static_cast<uint8_t>(std::lround(c.g * 255.0f)),
                    static_cast<uint8_t>(std::lround(c.b * 255.0f)), 255};
}

UiColour grey(int v, int a = 255) {
    return UiColour{static_cast<uint8_t>(v), static_cast<uint8_t>(v),
                    static_cast<uint8_t>(v), static_cast<uint8_t>(a)};
}

// The dark maker palette's own colours (settings_menu_palette.cpp): near-black ground,
// white text, the button frame's (38,38,46) fill and its light edge.
UiColour frame_fill(bool dark) { return dark ? UiColour{38, 38, 46, 255} : UiColour{233, 233, 237, 255}; }
UiColour frame_edge(bool dark) { return dark ? UiColour{205, 205, 212, 255} : UiColour{140, 140, 150, 255}; }
UiColour label_colour(bool dark) { return dark ? UiColour{225, 225, 230, 255} : UiColour{30, 30, 36, 255}; }

// One of the picker's two icon buttons: the frame, then a glyph standing in for the
// theme's screen-picker and shape icons (V1 has no copies of those textures).
void draw_icon_button(UiRenderer& ui, float x, float y, bool dark, int glyph) {
    ui.add_rect(x, y, 28.0f, kSampleH, frame_fill(dark));
    ui.add_rect(x, y, 28.0f, 1.0f, frame_edge(dark));
    ui.add_rect(x, y + kSampleH - 1.0f, 28.0f, 1.0f, frame_edge(dark));
    ui.add_rect(x, y, 1.0f, kSampleH, frame_edge(dark));
    ui.add_rect(x + 27.0f, y, 1.0f, kSampleH, frame_edge(dark));
    const UiColour ink = label_colour(dark);
    if (glyph == 0) {
        // The dropper: a short barrel with its tip down.
        ui.add_rect(x + 12.0f, y + 3.0f, 3.0f, 9.0f, ink);
        const float tip[6] = {x + 11.5f, y + 12.0f, x + 15.5f, y + 12.0f, x + 13.5f,
                              y + 15.0f};
        ui.add_solid_polygon(tip, 3, ink);
    } else {
        // The shape mark: a circle with a caret under it.
        for (int i = 0; i < 12; ++i) {
            const float a0 = i * 6.2831853f / 12.0f;
            const float a1 = (i + 1) * 6.2831853f / 12.0f;
            const float cx = x + 14.0f;
            const float cy = y + 8.0f;
            const float c[8] = {cx + std::cos(a0) * 5.0f, cy + std::sin(a0) * 5.0f,
                                cx + std::cos(a1) * 5.0f, cy + std::sin(a1) * 5.0f,
                                cx, cy};
            ui.add_solid_polygon(c, 3, ink);
        }
        ui.add_rect(x + 12.0f, y + 13.0f, 4.0f, 1.0f, ink);
        ui.add_rect(x + 13.0f, y + 14.0f, 2.0f, 1.0f, ink);
    }
}

// The SpinBox at a slider row's right: the frame, the value's text and the up/down
// arrows, which V1 draws as two small bars the way the theme's arrow icons read.
void draw_spin(UiRenderer& ui, float x, float y, float w, float h, const std::string& text,
               bool dark) {
    ui.add_rect(x, y, w, h, frame_fill(dark));
    ui.add_rect(x, y, w, 1.0f, frame_edge(dark));
    ui.add_rect(x, y + h - 1.0f, w, 1.0f, frame_edge(dark));
    ui.add_rect(x, y, 1.0f, h, frame_edge(dark));
    ui.add_rect(x + w - 1.0f, y, 1.0f, h, frame_edge(dark));
    const float ty = y + (h - 8.0f) * 0.5f;
    ui.add_text(x + 5.0f, ty, text, label_colour(dark), 0.33f);
    const UiColour ink = label_colour(dark);
    const float ax = x + w - 10.0f;
    ui.add_rect(ax + 1.0f, y + 3.0f, 5.0f, 1.0f, ink);
    ui.add_rect(ax + 2.0f, y + 5.0f, 3.0f, 1.0f, ink);
    ui.add_rect(ax + 3.0f, y + 7.0f, 1.0f, 1.0f, ink);
    ui.add_rect(ax + 1.0f, y + 10.0f, 5.0f, 1.0f, ink);
    ui.add_rect(ax + 2.0f, y + 12.0f, 3.0f, 1.0f, ink);
    ui.add_rect(ax + 3.0f, y + 14.0f, 1.0f, 1.0f, ink);
}

} // namespace

void ColourPicker::set_colour(float r, float g, float b) {
    colour_ = {std::clamp(r, 0.0f, 1.0f), std::clamp(g, 0.0f, 1.0f),
               std::clamp(b, 0.0f, 1.0f)};
}

void ColourPicker::set_colour(uint8_t r, uint8_t g, uint8_t b) {
    set_colour(r / 255.0f, g / 255.0f, b / 255.0f);
}

uint8_t ColourPicker::red() const { return static_cast<uint8_t>(std::lround(colour_.r * 255.0f)); }
uint8_t ColourPicker::green() const { return static_cast<uint8_t>(std::lround(colour_.g * 255.0f)); }
uint8_t ColourPicker::blue() const { return static_cast<uint8_t>(std::lround(colour_.b * 255.0f)); }

std::string ColourPicker::hex() const {
    char out[8];
    std::snprintf(out, sizeof(out), "#%02X%02X%02X", red(), green(), blue());
    return out;
}

void ColourPicker::draw(UiRenderer& ui, float x, float y, bool dark) const {
    const farlands::ui::colour_wheel::Hsv hsv =
        farlands::ui::colour_wheel::rgb_to_hsv(colour_);

    // hb_edit: the wheel square and the value strip beside it. The wheel is the
    // smaller of its width allowance and what the rows below leave it.
    const float strip_x = kWidth - kMargin - kStripW;
    const float below = kSampleH + kSampleGap + kSliderRows * kRowPitch + 2.0f * kToggleGap +
                        kMargin;
    const float wheel_size = std::min(kWidth - 2.0f * kMargin - kStripW - 2.0f * kSep,
                                      kHeight - 2.0f * kMargin - below);
    const float wheel_x = kMargin + (kWidth - 2.0f * kMargin - kStripW - kSep - wheel_size) * 0.5f;
    const float wheel_y = kMargin;
    const float strip_top = wheel_y;
    const float strip_h = wheel_size;

    Layout& l = layout_;
    l.wheel_x = x + wheel_x;
    l.wheel_y = y + wheel_y;
    l.wheel_size = wheel_size;
    l.strip_x = x + strip_x;
    l.strip_y = y + strip_top;
    l.strip_w = kStripW;
    l.strip_h = strip_h;
    l.box_x = x;
    l.box_y = y;

    // The wheel: the generated disc at value v, then the cursor ring on top.
    ui.add_wheel(l.wheel_x, l.wheel_y, wheel_size, hsv.v, UiColour{255, 255, 255, 255});
    float cx = 0.0f;
    float cy = 0.0f;
    farlands::ui::colour_wheel::cursor_pos(l.wheel_x + wheel_size * 0.5f,
                                           l.wheel_y + wheel_size * 0.5f, wheel_size * 0.5f,
                                           hsv.h, hsv.s, cx, cy);
    // The cursor is a ring: sixteen trapezoid segments, dark with a light outer edge, the
    // way the theme's picker_cursor reads on both pale and saturated wheel colours.
    for (int i = 0; i < 16; ++i) {
        const float a0 = i * 6.2831853f / 16.0f;
        const float a1 = (i + 1) * 6.2831853f / 16.0f;
        const float r0 = 5.5f;
        const float r1 = 8.0f;
        const float outer[8] = {cx + std::cos(a0) * r1, cy + std::sin(a0) * r1,
                                cx + std::cos(a1) * r1, cy + std::sin(a1) * r1,
                                cx + std::cos(a1) * r0, cy + std::sin(a1) * r0,
                                cx + std::cos(a0) * r0, cy + std::sin(a0) * r0};
        ui.add_solid_polygon(outer, 4, grey(235));
        const float inner[8] = {cx + std::cos(a0) * r0, cy + std::sin(a0) * r0,
                                cx + std::cos(a1) * r0, cy + std::sin(a1) * r0,
                                cx + std::cos(a1) * 3.0f, cy + std::sin(a1) * 3.0f,
                                cx + std::cos(a0) * 3.0f, cy + std::sin(a0) * 3.0f};
        ui.add_solid_polygon(inner, 4, grey(30, 220));
    }

    // The value strip: hsv(h, s, 1) to black, one interpolated quad, and the inverted
    // marker line where v sits (w_edit's draw, _value_slider_draw in 4.7).
    const float sx = l.strip_x;
    const float sy = l.strip_y;
    const Rgb stop = farlands::ui::colour_wheel::strip_rgb(hsv.h, hsv.s, 0.0f);
    const float corners[4][2] = {{sx, sy}, {sx + kStripW, sy},
                                 {sx + kStripW, sy + strip_h}, {sx, sy + strip_h}};
    const UiColour top = rgb_colour(stop);
    const UiColour bottom = UiColour{0, 0, 0, 255};
    const UiColour sc[4] = {top, top, bottom, bottom};
    ui.add_solid_quad_colours(corners, sc);
    const float mark_y = sy + strip_h * (1.0f - hsv.v);
    const Rgb mark = farlands::ui::colour_wheel::strip_marker_rgb(hsv.h, hsv.v);
    ui.add_rect(sx, mark_y, kStripW, 1.0f, rgb_colour(mark));

    // The sample row: the screen-picker button, the colour itself, the shape button.
    const float sample_y = y + wheel_y + wheel_size + kSampleGap;
    draw_icon_button(ui, x + kMargin, sample_y, dark, 0);
    ui.add_rect(x + kMargin + 32.0f, sample_y, kWidth - 2.0f * kMargin - 64.0f, kSampleH,
                rgb_colour(colour_));
    draw_icon_button(ui, x + kWidth - kMargin - 28.0f, sample_y, dark, 1);

    // The slider rows: R, G, B colourized ramps and the intensity row, each a label, a
    // track, a grabber and a SpinBox. Only the colour rows feed the colour back.
    const float rows_y = sample_y + kSampleH + kSampleGap;
    for (int i = 0; i < kSliderRows; ++i) {
        const float ry = rows_y + i * kRowPitch;
        const float ty = ry + (kRowH - kTrackH) * 0.5f;
        l.track_x[i] = x + 18.0f;
        l.track_y[i] = ty;
        l.track_w[i] = kWidth - 2.0f * kMargin - 18.0f - kSpinW - 8.0f;
        l.track_h[i] = kTrackH;
        static const char* kLabels[4] = {"R", "G", "B", "I"};
        ui.add_text(x + 5.0f, ry + (kRowH - 8.0f) * 0.5f, kLabels[i], label_colour(dark),
                    0.33f);
        if (i < 3) {
            // The colourized ramp: this channel from 0 to its current value's full span,
            // the others held at the colour's own -- slider_draw's channel gradient.
            Rgb lo = colour_;
            Rgb hi = colour_;
            float* channel[3] = {&lo.r, &lo.g, &lo.b};
            float* hichannel[3] = {&hi.r, &hi.g, &hi.b};
            *channel[i] = 0.0f;
            *hichannel[i] = 1.0f;
            const float rc[4][2] = {{l.track_x[i], ty},
                                    {l.track_x[i] + l.track_w[i], ty},
                                    {l.track_x[i] + l.track_w[i], ty + kTrackH},
                                    {l.track_x[i], ty + kTrackH}};
            const UiColour cc[4] = {rgb_colour(lo), rgb_colour(hi), rgb_colour(hi),
                                    rgb_colour(lo)};
            ui.add_solid_quad_colours(rc, cc);
        } else {
            // The intensity row: a plain dark track with the centre grabber at 0.
            ui.add_rect(l.track_x[i], ty, l.track_w[i], kTrackH, grey(38, 255));
        }
        // The grabber: a light bar at the value's position (centre for intensity's 0).
        float t = 0.5f;
        if (i < 3) {
            const float channel[3] = {colour_.r, colour_.g, colour_.b};
            t = channel[i];
        }
        const float gx = l.track_x[i] + t * l.track_w[i];
        ui.add_rect(gx - 2.0f, ty - 2.0f, 5.0f, kTrackH + 4.0f, grey(225));
        ui.add_rect(gx - 2.0f, ty - 2.0f, 5.0f, 1.0f, grey(30));
        ui.add_rect(gx - 2.0f, ty + kTrackH + 1.0f, 5.0f, 1.0f, grey(30));

        char value[8];
        if (i < 3) {
            const float channel[3] = {colour_.r, colour_.g, colour_.b};
            std::snprintf(value, sizeof(value), "%d",
                          static_cast<int>(std::lround(channel[i] * 255.0f)));
        } else {
            std::snprintf(value, sizeof(value), "+0");
        }
        draw_spin(ui, x + kWidth - kMargin - kSpinW, ry + (kRowH - 14.0f) * 0.5f, kSpinW, 14.0f,
                  value, dark);
    }

    // The two preset toggles along the bottom: flat buttons, text only.
    const float toggles_y = rows_y + kSliderRows * kRowPitch + kSampleGap;
    ui.add_text(x + kMargin + 6.0f, toggles_y + 4.0f, "Swatches", label_colour(dark), 0.33f);
    ui.add_text(x + kMargin + 6.0f, toggles_y + kToggleGap + 4.0f, "Recent Colors",
                label_colour(dark), 0.33f);
}

bool ColourPicker::pointer(float px, float py, bool down, bool edge) {
    if (!layout_valid_ && !down) {
        return false;
    }
    layout_valid_ = true;
    const float lx = px - layout_.box_x;
    const float ly = py - layout_.box_y;
    bool changed = false;
    const farlands::ui::colour_wheel::Hsv hsv =
        farlands::ui::colour_wheel::rgb_to_hsv(colour_);

    if (edge && down) {
        // The wheel takes a press only inside its disc, as _circle_input's click check does.
        float hx = 0.0f;
        float hs = 0.0f;
        if (farlands::ui::colour_wheel::pick(layout_.wheel_x + layout_.wheel_size * 0.5f,
                                             layout_.wheel_y + layout_.wheel_size * 0.5f,
                                             layout_.wheel_size * 0.5f, px, py, hx, hs)) {
            drag_ = 0;
        } else if (px >= layout_.strip_x && px <= layout_.strip_x + layout_.strip_w &&
                   py >= layout_.strip_y && py <= layout_.strip_y + layout_.strip_h) {
            drag_ = 1;
        } else {
            for (int i = 0; i < 3; ++i) {
                if (px >= layout_.track_x[i] && px <= layout_.track_x[i] + layout_.track_w[i] &&
                    py >= layout_.track_y[i] - 3.0f &&
                    py <= layout_.track_y[i] + layout_.track_h[i] + 3.0f) {
                    drag_ = 2 + i;
                    break;
                }
            }
        }
    }

    if (drag_ == 0 && down) {
        float hx = 0.0f;
        float hs = 0.0f;
        if (farlands::ui::colour_wheel::pick(layout_.wheel_x + layout_.wheel_size * 0.5f,
                                             layout_.wheel_y + layout_.wheel_size * 0.5f,
                                             layout_.wheel_size * 0.5f, px, py, hx, hs)) {
            colour_ = farlands::ui::colour_wheel::hsv_to_rgb({hx, hs, hsv.v});
            changed = true;
        }
    } else if (drag_ == 1 && down) {
        const float f = std::clamp((py - layout_.strip_y) / layout_.strip_h, 0.0f, 1.0f);
        const float v = farlands::ui::colour_wheel::strip_value(f);
        if (std::abs(v - hsv.v) > 0.0005f) {
            colour_ = farlands::ui::colour_wheel::hsv_to_rgb({hsv.h, hsv.s, v});
            changed = true;
        }
    } else if (drag_ >= 2 && drag_ <= 4 && down) {
        const int i = drag_ - 2;
        const float t = std::clamp((px - layout_.track_x[i]) / layout_.track_w[i], 0.0f, 1.0f);
        Rgb next = colour_;
        (&next.r)[i] = t;
        if (std::abs((&next.r)[i] - (&colour_.r)[i]) > 0.0005f) {
            colour_ = next;
            changed = true;
        }
    }
    if (!down) {
        drag_ = -1;
    }
    return changed;
}

} // namespace detail
} // namespace vk1
