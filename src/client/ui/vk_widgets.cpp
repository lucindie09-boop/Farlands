// The widget layer's painter. See vk_widgets.hpp; `--ui-demo` lives in vk_menu_demo.cpp.
//
// Every plate here is the game's own image from `assets/textures/gui`, through the HUD's one
// atlas: `button.png` nine-sliced for a row, a button, the rail and Back/Done;
// `slider_button.png` for a slider's track with `slider.png` as its handle; the 20 x 20 icon
// images for a row's reset and a heading's buttons. The text is the settings screens' white
// with its black shadow, drawn inside the plate.

#include "src/client/ui/vk_widgets.hpp"

#include "src/client/ui/vk_hud_internal.hpp"
#include "src/client/ui/vk_menu.hpp"

#include "ui/ui_art.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

namespace vk1 {
namespace detail {

namespace {

namespace art = farlands::ui::art;

// The settings screens' own text size, 8 units, as a draw scale per screen scale.
constexpr float kTextOfRow = hud_detail::font_scale(hud_detail::kMenuFontUnits);
// The label and the value are inset this far into the row, in row units.
constexpr float kRowTextInset = 8.0f;

// The text's top inside a row: the game's button centres its line.
float line_top(UiRenderer& ui, const farlands::ui::Rect& rect, float scale) {
    const float line = static_cast<float>(ui.font().line_height) * scale * kTextOfRow;
    return rect.y + (rect.h - line) * 0.5f;
}

// The x a line starts at to sit centred in `rect`, in pixels: the game's rows print one
// centred string, so this is the only placement rule a row has.
float centered_x(UiRenderer& ui, const farlands::ui::Rect& rect, const std::string& text,
                 float scale) {
    const float text_scale = scale * kTextOfRow;
    const float width = static_cast<float>(text_width(ui.font(), text.c_str())) * text_scale;
    return rect.x + (rect.w - width) * 0.5f;
}

// The black ring around a colour row's name: the fill can be any colour, so the text cannot
// rely on a shadow to one side (the game's colour row outlines it on all four).
constexpr float kOutlineOffset = 1.0f;

// One colour channel as the byte the renderer takes.
uint8_t channel_byte(float channel) {
    const float clamped = channel < 0.0f ? 0.0f : (channel > 1.0f ? 1.0f : channel);
    return static_cast<uint8_t>(std::lround(static_cast<double>(clamped) * 255.0));
}

// A label cut to the space its control gives it. The game sets the whole string on a Button and
// lets the control's edge clip it (`settings_menu_rows.cpp`), so an over-long name simply stops
// at the edge and keeps no dots of its own; this painter has no per-glyph clip, so the line loses
// its last whole glyphs instead. Same picture, one glyph of slack.
std::string fit_label(UiRenderer& ui, const char* label, float available, float text_scale) {
    std::string text(label != nullptr ? label : "");
    if (text.empty() || available <= 0.0f) return text;
    const auto width = [&ui, text_scale](const std::string& value) {
        return static_cast<float>(text_width(ui.font(), value.c_str())) * text_scale;
    };
    while (!text.empty() && width(text) > available) text.pop_back();
    return text;
}

// A row's one line: `Label: value`, cut to the row's inner width and centred. An empty value
// leaves the label alone, which is what a button or a pause entry prints.
void draw_row_text(UiRenderer& ui, const farlands::ui::Rect& rect, float scale,
                   const char* label, const std::string& value, UiColour text) {
    const float text_scale = scale * kTextOfRow;
    std::string line(label != nullptr ? label : "");
    if (!value.empty()) {
        line += ": ";
        line += value;
    }
    const std::string fitted =
        fit_label(ui, line.c_str(), rect.w - 2.0f * kRowTextInset * scale, text_scale);
    draw_line(ui, centered_x(ui, rect, fitted, scale), line_top(ui, rect, scale), fitted, text,
              text_scale);
}

void frame_box(UiRenderer& ui, const farlands::ui::Rect& rect, float scale, UiColour colour) {
    const float edge = std::max(1.0f, scale);
    ui.add_rect(rect.x, rect.y, rect.w, edge, colour);
    ui.add_rect(rect.x, rect.y + rect.h - edge, rect.w, edge, colour);
    ui.add_rect(rect.x, rect.y, edge, rect.h, colour);
    ui.add_rect(rect.x + rect.w - edge, rect.y, edge, rect.h, colour);
}

} // namespace

void draw_nine_slice(UiRenderer& ui, const farlands::ui::Rect& rect, const GuiSlice& slice,
                     float cap_px, UiColour tint, SliceMode mode) {
    const float span_u = slice.sprite.u1 - slice.sprite.u0;
    const float span_v = slice.sprite.v1 - slice.sprite.v0;
    if (span_u <= 0.0f || span_v <= 0.0f || rect.w <= 0.0f || rect.h <= 0.0f) {
        return;
    }
    const art::Cells cells = art::nine_slice(art::Rect{rect.x, rect.y, rect.w, rect.h}, cap_px);
    // The sprite's cap as a fraction of its own span, so the corner holds one cap's worth of
    // texels whatever size the plate is drawn at.
    const float cu = span_u * slice.cap_u;
    const float cv = span_v * slice.cap_v;
    const float u0 = slice.sprite.u0;
    const float v0 = slice.sprite.v0;
    const float u1 = slice.sprite.u1;
    const float v1 = slice.sprite.v1;
    const auto quad = [&ui, tint, mode](const art::Rect& cell, float ul, float vt, float ur,
                                        float vb) {
        if (cell.w <= 0.0f || cell.h <= 0.0f) return;
        if (mode == SliceMode::kMask) {
            ui.add_gui_mask(cell.x, cell.y, cell.w, cell.h, ul, vt, ur, vb, tint);
        } else if (mode == SliceMode::kTint) {
            ui.add_gui_tint(cell.x, cell.y, cell.w, cell.h, ul, vt, ur, vb, tint);
        } else {
            ui.add_gui(cell.x, cell.y, cell.w, cell.h, ul, vt, ur, vb, tint);
        }
    };
    quad(cells.corners[0], u0, v0, u0 + cu, v0 + cv);
    quad(cells.corners[1], u1 - cu, v0, u1, v0 + cv);
    quad(cells.corners[2], u0, v1 - cv, u0 + cu, v1);
    quad(cells.corners[3], u1 - cu, v1 - cv, u1, v1);
    quad(cells.edges[0], u0 + cu, v0, u1 - cu, v0 + cv);
    quad(cells.edges[1], u1 - cu, v0 + cv, u1, v1 - cv);
    quad(cells.edges[2], u0 + cu, v1 - cv, u1 - cu, v1);
    quad(cells.edges[3], u0, v0 + cv, u0 + cu, v1 - cv);
    quad(cells.centre, u0 + cu, v0 + cv, u1 - cu, v1 - cv);
}

void draw_sprite(UiRenderer& ui, const farlands::ui::Rect& rect, const GuiSprite& sprite,
                 UiColour tint) {
    if (sprite.u1 <= sprite.u0 || sprite.v1 <= sprite.v0 || rect.w <= 0.0f || rect.h <= 0.0f) {
        return;
    }
    ui.add_gui(rect.x, rect.y, rect.w, rect.h, sprite.u0, sprite.v0, sprite.u1, sprite.v1, tint);
}

void draw_button_plate(UiRenderer& ui, const farlands::ui::Rect& rect, bool hovered,
                       bool pressed, UiColour tint) {
    const float cap = art::kButtonCap;
    // In atlas units the cap is 4 texels; the button is drawn at the row's own scale, so the
    // caller's scale comes through the rectangle: cap = 4 units of the art at this size.
    const float cap_px = std::max(1.0f, rect.h * (cap / 20.0f));
    const bool art = ui.art_row_button().sprite.u1 > ui.art_row_button().sprite.u0;
    draw_nine_slice(ui, rect, ui.art_row_button(), cap_px, tint);
    // The game's modulate covers the whole control, so the two state washes take the tint's
    // alpha too: a dim row's hover is as faint as its plate.
    const float dim = static_cast<float>(tint.a) / 255.0f;
    const auto wash = [dim](uint8_t alpha) {
        const float a = static_cast<float>(alpha) * dim;
        return static_cast<uint8_t>(a <= 0.0f ? 0.0f : (a >= 255.0f ? 255.0f : a + 0.5f));
    };
    // A state is a modulate on the texture in the game, so it is the plate's own shape: the
    // state redraws the slice rather than washing over it.
    const auto state = [&](uint8_t alpha, UiColour colour) {
        const UiColour tinted{colour.r, colour.g, colour.b, wash(alpha)};
        if (art) {
            draw_nine_slice(ui, rect, ui.art_row_button(), cap_px, tinted, SliceMode::kMask);
        } else {
            ui.add_rect(rect.x, rect.y, rect.w, rect.h, tinted);
        }
    };
    if (hovered) {
        // The game's hover state is the same slice with modulate (1.2, 1.2, 1.2)
        // (`ui_art.cpp:207`): texel * 1.2 clamped at white, per channel -- which is exactly
        // what `kGuiTint`'s factor bytes encode (factor/56 per byte, 1.2 -> 67). The row's
        // own tint rides along as the factor's base. The old white wash this replaces
        // ignored the art's brightness and flattened every button to white.
        const auto lit = [](uint8_t channel) {
            const float factor = static_cast<float>(channel) / 255.0f * 1.2f;
            const int32_t byte = static_cast<int32_t>(std::lround(static_cast<double>(factor) * 56.0));
            return static_cast<uint8_t>(byte < 0 ? 0 : (byte > 255 ? 255 : byte));
        };
        const UiColour hover_tint{lit(tint.r), lit(tint.g), lit(tint.b), tint.a};
        if (art) {
            draw_nine_slice(ui, rect, ui.art_row_button(), cap_px, hover_tint, SliceMode::kTint);
        } else {
            ui.add_rect(rect.x, rect.y, rect.w, rect.h,
                        UiColour{static_cast<uint8_t>(std::min(255.0f, tint.r * 1.2f + 0.5f)),
                                 static_cast<uint8_t>(std::min(255.0f, tint.g * 1.2f + 0.5f)),
                                 static_cast<uint8_t>(std::min(255.0f, tint.b * 1.2f + 0.5f)),
                                 tint.a});
        }
    }
    if (pressed) {
        // The game's x0.75, which a fourth of black is exactly: art * (1 - 0.25).
        state(64, UiColour{0, 0, 0, 255});
    }
    // A run without the art keeps a frame, so a widget is never invisible.
    if (!art) {
        frame_box(ui, rect, std::max(1.0f, rect.h / 17.0f), UiColour{255, 255, 255, wash(120)});
    }
}

void draw_pill(UiRenderer& ui, const farlands::ui::Rect& rect, UiColour colour, float radius) {
    if (rect.w <= 0.0f || rect.h <= 0.0f) return;
    const float r = std::min(radius, std::min(rect.w, rect.h) * 0.5f);
    if (r < 0.5f) {
        ui.add_rect(rect.x, rect.y, rect.w, rect.h, colour);
        return;
    }
    // The straight body between the two end centres, then each end a pixel row at a time:
    // its width is the circle's own, so the end is round rather than stepped.
    ui.add_rect(rect.x, rect.y + r, rect.w, rect.h - 2.0f * r, colour);
    const int32_t steps = static_cast<int32_t>(std::ceil(r));
    for (int32_t i = 0; i < steps; ++i) {
        const float dy = r - static_cast<float>(i) - 0.5f;
        // A pixel row is a tangent strip: the circle's width at the row's own middle.
        const float half = std::sqrt(std::max(0.0f, r * r - dy * dy));
        const float inset = rect.w * 0.5f - half;
        const float y = static_cast<float>(i);
        ui.add_rect(rect.x + inset, rect.y + y, rect.w - 2.0f * inset, 1.0f, colour);
        ui.add_rect(rect.x + inset, rect.y + rect.h - 1.0f - y, rect.w - 2.0f * inset, 1.0f,
                    colour);
    }
}

void draw_widget_button(UiRenderer& ui, const farlands::ui::Rect& rect, float scale,
                        const char* label, bool hovered, bool pressed, UiColour text,
                        float label_inset) {
    draw_button_plate(ui, rect, hovered, pressed);
    const std::string line = label != nullptr ? label : "";
    const float text_scale = scale * kTextOfRow;
    if (label_inset > 0.0f) {
        // The game's own button: the label on its content margin, left aligned.
        draw_line(ui, rect.x + label_inset * scale, line_top(ui, rect, scale), line, text,
                  text_scale);
        return;
    }
    const float width = static_cast<float>(text_width(ui.font(), line.c_str())) * text_scale;
    draw_line(ui, rect.x + (rect.w - width) * 0.5f, line_top(ui, rect, scale), line, text,
              text_scale);
}

void draw_icon_button(UiRenderer& ui, const farlands::ui::Rect& rect, const GuiSprite& sprite,
                      bool hovered, bool pressed, uint8_t alpha) {
    // The game's icon button is the texture itself stretched to its square, with the same two
    // states as a button (`make_icon_button`, settings_menu_rows_widgets.cpp:171-197).
    const UiColour tint{255, 255, 255, alpha};
    const bool art = sprite.u1 > sprite.u0;
    draw_sprite(ui, rect, sprite, tint);
    // The two states are a modulate on the texture in the game, so the wash follows the icon's
    // own coverage instead of squaring off its corners.
    const auto state = [&](UiColour colour) {
        if (art) {
            ui.add_gui_mask(rect.x, rect.y, rect.w, rect.h, sprite.u0, sprite.v0, sprite.u1,
                            sprite.v1, colour);
        } else {
            ui.add_rect(rect.x, rect.y, rect.w, rect.h, colour);
        }
    };
    if (hovered) state(UiColour{255, 255, 255, 50});
    if (pressed) state(UiColour{0, 0, 0, 70});
    if (sprite.u1 <= sprite.u0) {
        frame_box(ui, rect, std::max(1.0f, rect.w / 20.0f), UiColour{200, 200, 200, 160});
    }
}

void draw_line(UiRenderer& ui, float x, float y, const std::string& text, UiColour colour,
               float scale) {
    ui.add_text(x, y, text, colour, scale);
}

void draw_row_background(UiRenderer& ui, const farlands::ui::Rect& rect, float scale,
                         bool selected, bool hovered, const WidgetColours& colours) {
    (void)scale;
    (void)selected;
    draw_button_plate(ui, rect, hovered, false, colours.plate);
}

void draw_value_row(UiRenderer& ui, const farlands::ui::Rect& rect, float scale,
                    const char* label, const std::string& value, bool selected, bool hovered,
                    const WidgetColours& colours, bool pressed) {
    (void)selected;
    draw_button_plate(ui, rect, hovered, pressed, colours.plate);
    draw_row_text(ui, rect, scale, label, value, colours.text);
}

void draw_toggle_row(UiRenderer& ui, const farlands::ui::Rect& rect, float scale,
                     const char* label, bool on, bool selected, bool hovered,
                     const WidgetColours& colours, bool pressed) {
    // The game's toggle is one button whose text carries the value: no switch, no art of its
    // own (`settings_menu_graphics.cpp:63-72`).
    draw_value_row(ui, rect, scale, label, on ? "On" : "Off", selected, hovered, colours,
                   pressed);
}

void draw_slider_row(UiRenderer& ui, const farlands::ui::Rect& rect, float scale,
                     const char* label, const farlands::ui::Slider& slider,
                     std::string_view unit, bool selected, bool hovered,
                     const WidgetColours& colours, bool pressed) {
    // No button under the track: the game's slider art IS the row, so a plate here would be a
    // second frame around the same rectangle. The track is the row's whole height (20 units, the
    // art's own 200 x 20), its cap the art's 4 texels.
    (void)hovered;
    (void)pressed;
    const float left = rect.x;
    const float right = rect.right();
    if (right > left) {
        const float track_h = rect.h;
        const float cap = track_h * (art::kSliderCap / 20.0f);
        const farlands::ui::Rect track{left, rect.y, right - left, track_h};
        draw_nine_slice(ui, track, ui.art_slider_track(), cap, colours.plate);
        if (ui.art_slider_track().sprite.u1 <= ui.art_slider_track().sprite.u0) {
            ui.add_rect(track.x, track.y, track.w, track.h, colours.track);
        }
        // The game's thumb is `slider.png`, 8 x 20, at the row's own scale, and its travel is
        // the track's width LESS its own (`center_grabber` off): its leftmost pixel sits on the
        // track's leftmost at the minimum and its rightmost on the track's rightmost at the
        // maximum, rather than half of it hanging off each end.
        const float fraction = static_cast<float>(slider.fraction());
        const float handle_w = std::max(1.0f, track_h * (8.0f / 20.0f));
        const farlands::ui::Rect handle{left + (right - left - handle_w) * fraction, rect.y,
                                        handle_w, track_h};
        draw_sprite(ui, handle, ui.art_slider_handle(), colours.plate);
        if (ui.art_slider_handle().u1 <= ui.art_slider_handle().u0) {
            ui.add_rect(handle.x, handle.y, handle.w, handle.h, colours.frame);
        }
    }
    (void)selected;
    // The number with the row's unit on it, then the centred line: the game prints
    // `Render Distance: 32 chunks`, not a number on the right.
    char buffer[32] = {};
    if (slider.step >= 1.0 || slider.step == 0.0) {
        std::snprintf(buffer, sizeof(buffer), "%.0f", slider.value);
    } else {
        std::snprintf(buffer, sizeof(buffer), "%.2f", slider.value);
        // The game trims the trailing zeros but keeps one decimal: 0.1, 1.0, 2.0.
        std::string trimmed(buffer);
        if (trimmed.size() > 2 && trimmed.back() == '0') trimmed.pop_back();
        if (!trimmed.empty() && trimmed.back() == '.') trimmed += '0';
        std::snprintf(buffer, sizeof(buffer), "%s", trimmed.c_str());
    }
    std::string value(buffer);
    if (!unit.empty()) value.append(unit.data(), unit.size());
    draw_row_text(ui, rect, scale, label, value, colours.text);
}

void draw_colour_row(UiRenderer& ui, const farlands::ui::Rect& rect, float scale,
                     const char* label, farlands::Color colour, bool selected, bool hovered,
                     const WidgetColours& colours, bool pressed) {
    (void)selected;
    draw_button_plate(ui, rect, hovered, pressed, colours.plate);
    // A colour that is not opaque shows the checker through it, so its alpha is visible
    // rather than guessed at from a number. Only the colour's own alpha counts: a dim row's
    // colour is drawn at the dim's alpha over the plate, and a checker behind it read as a
    // missing texture rather than as a dim row.
    const float fade = static_cast<float>(colours.text.a) / 255.0f;
    if (colour.a < 0.999f) {
        // One quad: the shader draws the checker's cells, as the game's own shader does.
        ui.add_checker(rect.x, rect.y, rect.w, rect.h, std::max(1.0f, 4.0f * scale));
    }
    ui.add_rect(rect.x, rect.y, rect.w, rect.h,
                UiColour{channel_byte(colour.r), channel_byte(colour.g), channel_byte(colour.b),
                         static_cast<uint8_t>(channel_byte(colour.a) * fade)});
    // The name on top, in white with a black ring: the row can be any colour, so no single
    // shadow is enough.
    const float text_scale = scale * kTextOfRow;
    const std::string line(label != nullptr ? label : "");
    const std::string fitted =
        fit_label(ui, line.c_str(), rect.w - 2.0f * kRowTextInset * scale, text_scale);
    // The caption is the row's label, not its value: the game pads it 4 units from the left.
    const float x = rect.x + 4.0f * scale;
    const float y = line_top(ui, rect, scale);
    const UiColour outline{0, 0, 0, 255};
    draw_line(ui, x - scale, y, fitted, outline, text_scale);
    draw_line(ui, x + scale, y, fitted, outline, text_scale);
    draw_line(ui, x, y - scale, fitted, outline, text_scale);
    draw_line(ui, x, y + scale, fitted, outline, text_scale);
    draw_line(ui, x, y, fitted, colours.text, text_scale);
}

void draw_button(UiRenderer& ui, const farlands::ui::Rect& rect, float scale, const char* label,
                 bool hovered, const WidgetColours& colours) {
    draw_widget_button(ui, rect, scale, label, hovered, false, colours.text);
}

void draw_text_field(UiRenderer& ui, const farlands::ui::Rect& rect, float scale,
                     const farlands::ui::TextField& field, const WidgetColours& colours) {
    // The game's field is a LineEdit styled with the slider's track art and the same 4-texel
    // cap, not a row button (`UIArt::style_line_edit(..., track = true)`), so the search reads
    // as one of the page's own controls.
    const float cap = rect.h * (art::kSliderCap / 20.0f);
    draw_nine_slice(ui, rect, ui.art_slider_track(), cap, UiColour{});
    if (ui.art_slider_track().sprite.u1 <= ui.art_slider_track().sprite.u0) {
        ui.add_rect(rect.x, rect.y, rect.w, rect.h, colours.track);
    }
    if (field.focused) {
        // The game's focus stylebox is the same art lifted to 1.15, which a fifth of white is:
        // the lift is clipped to the track's shape, as the stylebox is.
        const bool art = ui.art_slider_track().sprite.u1 > ui.art_slider_track().sprite.u0;
        if (art) {
            draw_nine_slice(ui, rect, ui.art_slider_track(), cap, UiColour{255, 255, 255, 51},
                            SliceMode::kMask);
        } else {
            ui.add_rect(rect.x, rect.y, rect.w, rect.h, UiColour{255, 255, 255, 51});
        }
    }
    const float text_scale = scale * kTextOfRow;
    const float text_x = rect.x + 4.0f * scale;
    const float text_y = line_top(ui, rect, scale);
    draw_line(ui, text_x, text_y, field.text, colours.text, text_scale);
    if (field.focused) {
        // The caret sits at the end of the text: this field has no selection or caret
        // movement yet, so that is always where the next character goes.
        const float width =
            static_cast<float>(text_width(ui.font(), field.text.c_str())) * text_scale;
        ui.add_rect(text_x + width + scale, text_y, std::max(1.0f, scale),
                    rect.h - 4.0f * scale, colours.frame);
    }
}

void draw_list_frame(UiRenderer& ui, const farlands::ui::Rect& rect, float scale,
                     const farlands::ui::ScrollList& list, const WidgetColours& colours) {
    ui.add_rect(rect.x, rect.y, rect.w, rect.h, colours.track);
    frame_box(ui, rect, scale, colours.frame);
    const float total = static_cast<float>(list.count) * list.row_height;
    if (total <= rect.h || total <= 0.0f) return;
    // A thin bar on the right: the window's place in the list.
    const float bar_w = std::max(1.0f, 2.0f * scale);
    const float bar_h = rect.h * (rect.h / total);
    const float travel = rect.h - bar_h;
    const float at = list.max_offset() > 0.0f ? list.offset / list.max_offset() : 0.0f;
    ui.add_rect(rect.right() - bar_w - scale, rect.y + travel * at, bar_w, bar_h,
                colours.fill);
}

} // namespace detail
} // namespace vk1
