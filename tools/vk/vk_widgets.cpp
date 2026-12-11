// The widget layer's painter and the headless pointer demo. See vk_widgets.hpp.
//
// Everything here is V1's existing look: the settings screens' white label with its black
// shadow, their hover tint and their one-pixel frame, in the same 17-unit row. The one image
// is the toggle's box, which comes from the gui atlas (`vk_ui_atlas.hpp`); the track, the frame
// and the knob are rectangles.

#include "tools/vk/vk_widgets.hpp"

#include "tools/vk/vk_hud_internal.hpp"
#include "tools/vk/vk_menu.hpp"

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

namespace vk1 {
namespace detail {

namespace {

// The settings screens' own text scale: 0.55 of the row's scale.
constexpr float kTextOfRow = 0.55f;
// The label and the value are inset this far into the row, in row units.
constexpr float kRowTextInset = 12.0f;
// The text's top inside a 17-unit row: the old drawing put it 1.5 units down.
constexpr float kTextDrop = 1.5f;

float line_top(const farlands::ui::Rect& rect, float scale) {
    return rect.y + kTextDrop * scale;
}

// A string right-aligned against the row's right inset, in pixels.
float right_aligned_x(UiRenderer& ui, const farlands::ui::Rect& rect, const std::string& text,
                      float scale) {
    const float text_scale = scale * kTextOfRow;
    const float width = static_cast<float>(text_width(ui.font(), text.c_str())) * text_scale;
    return rect.right() - kRowTextInset * scale - width;
}

void frame_box(UiRenderer& ui, const farlands::ui::Rect& rect, float scale, UiColour colour) {
    const float edge = std::max(1.0f, scale);
    ui.add_rect(rect.x, rect.y, rect.w, edge, colour);
    ui.add_rect(rect.x, rect.y + rect.h - edge, rect.w, edge, colour);
    ui.add_rect(rect.x, rect.y, edge, rect.h, colour);
    ui.add_rect(rect.x + rect.w - edge, rect.y, edge, rect.h, colour);
}

} // namespace

void draw_line(UiRenderer& ui, float x, float y, const std::string& text, UiColour colour,
               float scale) {
    // The shadow first, exactly as every settings row and the chat draw a line.
    ui.add_text(x + scale, y + scale, text, hud_detail::kShadowColour, scale);
    ui.add_text(x, y, text, colour, scale);
}

void draw_row_background(UiRenderer& ui, const farlands::ui::Rect& rect, float scale,
                         bool selected, bool hovered, const WidgetColours& colours) {
    if (!selected && !hovered) return;
    ui.add_rect(rect.x, rect.y, rect.w, rect.h, colours.hover);
    const float edge = std::max(1.0f, scale);
    ui.add_rect(rect.x, rect.y, rect.w, edge, colours.frame);
    ui.add_rect(rect.x, rect.y + rect.h - edge, rect.w, edge, colours.frame);
}

void draw_value_row(UiRenderer& ui, const farlands::ui::Rect& rect, float scale,
                    const char* label, const std::string& value, bool selected, bool hovered,
                    const WidgetColours& colours) {
    draw_row_background(ui, rect, scale, selected, hovered, colours);
    const float text_scale = scale * kTextOfRow;
    draw_line(ui, rect.x + kRowTextInset * scale, line_top(rect, scale), label, colours.text,
              text_scale);
    draw_line(ui, right_aligned_x(ui, rect, value, scale), line_top(rect, scale), value,
              colours.text, text_scale);
}

void draw_toggle_row(UiRenderer& ui, const farlands::ui::Rect& rect, float scale,
                     const char* label, bool on, bool selected, bool hovered,
                     const WidgetColours& colours) {
    draw_row_background(ui, rect, scale, selected, hovered, colours);
    const float text_scale = scale * kTextOfRow;
    draw_line(ui, rect.x + kRowTextInset * scale, line_top(rect, scale), label, colours.text,
              text_scale);

    // The switch is a box at the row's right end and nothing else: no word, because the state
    // is the box's own knob. The box is the game's `button_square.png` from the gui atlas; a run
    // without that image still gets a framed box.
    const float side = 13.0f * scale;
    const farlands::ui::Rect box{rect.right() - kRowTextInset * scale - side,
                                 rect.y + (rect.h - side) * 0.5f, side, side};
    const GuiSlice slice = ui.art_button();
    const float span_u = slice.sprite.u1 - slice.sprite.u0;
    const float span_v = slice.sprite.v1 - slice.sprite.v0;
    if (span_u > 0.0f && span_v > 0.0f) {
        // A dim tint when off: one image, two states, the game's own way of showing both.
        const UiColour tint = on ? UiColour{} : UiColour{120, 120, 120, 220};
        ui.add_gui(box.x, box.y, box.w, box.h, slice.sprite.u0, slice.sprite.v0, slice.sprite.u1,
                   slice.sprite.v1, tint);
    } else {
        ui.add_rect(box.x, box.y, box.w, box.h, colours.track);
        frame_box(ui, box, scale, colours.frame);
    }
    // The knob travels: left is off, right is on, and it is the only thing that changes.
    const float inset = 2.0f * scale;
    const float knob = std::max(3.0f, side - inset * 2.0f);
    const float knob_x = on ? box.right() - inset - knob : box.x + inset;
    ui.add_rect(knob_x, box.y + inset, knob, knob, on ? colours.fill : colours.track);
}

void draw_slider_row(UiRenderer& ui, const farlands::ui::Rect& rect, float scale,
                     const char* label, const farlands::ui::Slider& slider, bool selected,
                     bool hovered, const WidgetColours& colours) {
    // The value is printed with the row's own rule: whole numbers for a step of one or
    // more, two decimals otherwise, the same text `number_text` makes.
    char buffer[32] = {};
    if (slider.step >= 1.0 || slider.step == 0.0) {
        std::snprintf(buffer, sizeof(buffer), "%.0f", slider.value);
    } else {
        std::snprintf(buffer, sizeof(buffer), "%.2f", slider.value);
    }
    draw_value_row(ui, rect, scale, label, buffer, selected, hovered, colours);

    // The track is where the pointer maps it (vk_menu_pointer.cpp): the row's right half,
    // four pixels short of its right edge, so a click and the handle agree.
    const float left = rect.x + rect.w * 0.5f;
    const float right = rect.right() - 4.0f;
    if (right <= left) return;
    const float track_h = std::max(2.0f, scale);
    const float track_y = rect.bottom() - track_h - 2.0f * scale;
    ui.add_rect(left, track_y, right - left, track_h, colours.track);
    ui.add_rect(left, track_y, (right - left) * static_cast<float>(slider.fraction()), track_h,
                colours.fill);
    const float handle_w = std::max(2.0f, 4.0f * scale);
    const float handle_x = left + (right - left) * static_cast<float>(slider.fraction()) -
                           handle_w * 0.5f;
    ui.add_rect(handle_x, track_y - scale, handle_w, track_h + 2.0f * scale, colours.frame);
}

void draw_button(UiRenderer& ui, const farlands::ui::Rect& rect, float scale, const char* label,
                 bool hovered, const WidgetColours& colours) {
    ui.add_rect(rect.x, rect.y, rect.w, rect.h, hovered ? colours.hover : colours.track);
    frame_box(ui, rect, scale, colours.frame);
    const std::string text = label;
    const float text_scale = scale * kTextOfRow;
    const float width = static_cast<float>(text_width(ui.font(), text.c_str())) * text_scale;
    draw_line(ui, rect.x + (rect.w - width) * 0.5f, line_top(rect, scale), text, colours.text,
              text_scale);
}

void draw_text_field(UiRenderer& ui, const farlands::ui::Rect& rect, float scale,
                     const farlands::ui::TextField& field, const WidgetColours& colours) {
    ui.add_rect(rect.x, rect.y, rect.w, rect.h, colours.track);
    frame_box(ui, rect, scale, field.focused ? colours.frame : colours.hint);
    const float text_scale = scale * kTextOfRow;
    const float text_x = rect.x + 4.0f * scale;
    const float text_y = line_top(rect, scale);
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

void run_ui_demo(Menu& menu, VkExtent2D extent) {
    // The same `Menu::pointer` the frame loop calls, with a fixed script: a move, a press,
    // a drag, a release, two wheel notches and two clicks. The page is `General` first
    // (rows: GUI Scale, Render Distance, FPS Cap, FPS Counter Update Interval), then six
    // pages on to `Vulkan` (Frustum Culling, Far Field, Noisy Blocks, Look Sensitivity,
    // Quit). Printing the state after every step is what a run without a window checks.
    menu.open();
    menu.begin(extent);
    std::printf("[v1] ui-demo: %ux%u, panel scale left of the first row, %d rows on page %d\n",
                extent.width, extent.height, menu.row_count(), menu.page_index());

    auto changes = [&menu]() {
        std::vector<Menu::Change> out;
        menu.take_changes(out);
        for (const Menu::Change& change : out) {
            std::printf("[v1] ui-demo:   changed %s=%.3f\n", change.key.c_str(), change.value);
        }
    };
    auto state = [&menu](const char* step) {
        std::printf("[v1] ui-demo: %-12s page=%d/%d selected=%d key=%s value=%s hover=%d\n",
                    step, menu.page_index() + 1, menu.page_count(), menu.selected(),
                    menu.row_key(menu.selected()), menu.display_row(menu.selected()).c_str(),
                    menu.hover_row());
    };

    state("start");

    // Row 1 is Render Distance (2..64, step 1). The track is the row's right half; its
    // middle is half way, which is 2 + 62/2 = 33.
    const farlands::ui::Rect row = menu.row_rect(1);
    const float track_left = row.x + row.w * 0.5f;
    const float track_right = row.right() - 4.0f;
    const float middle = (track_left + track_right) * 0.5f;
    const float row_y = row.y + row.h * 0.5f;
    std::printf("[v1] ui-demo: row 1 rect x=%.2f y=%.2f w=%.2f h=%.2f track=[%.2f, %.2f]\n",
                row.x, row.y, row.w, row.h, track_left, track_right);

    menu.pointer(middle, row_y, false, false, false);
    state("hover row 1");
    menu.pointer(middle, row_y, true, true, false);
    changes();
    state("press 50%");
    menu.pointer(track_right, row_y, true, false, false);
    changes();
    state("drag right");
    menu.pointer(track_right, row_y, false, false, true);
    state("release");

    menu.wheel(-2.0f);
    state("wheel down 2");
    menu.wheel(1.0f);
    state("wheel up 1");

    for (int32_t i = 0; i < 6; ++i) menu.next_page(1);
    state("page Vulkan");
    const farlands::ui::Rect toggle = menu.row_rect(0);
    menu.pointer(toggle.x + toggle.w * 0.5f, toggle.y + toggle.h * 0.5f, true, true, false);
    menu.pointer(toggle.x + toggle.w * 0.5f, toggle.y + toggle.h * 0.5f, false, false, true);
    changes();
    state("click toggle");
    const farlands::ui::Rect quit = menu.row_rect(4);
    menu.pointer(quit.x + quit.w * 0.5f, quit.y + quit.h * 0.5f, true, true, false);
    menu.pointer(quit.x + quit.w * 0.5f, quit.y + quit.h * 0.5f, false, false, true);
    changes();
    state("click quit");
}

} // namespace detail
} // namespace vk1
