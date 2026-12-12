#ifndef FARLANDS_VK_WIDGETS_HPP
#define FARLANDS_VK_WIDGETS_HPP

// -----------------------------------------------------------------------------
// The widget layer's painter: `ui/widgets.hpp` holds the state and the hit test, this
// file draws the same widgets in V1's own look.
//
// Everything comes from the settings screens as they already are: the panel colours,
// the white label with its black shadow, the hover tint, the 17-unit row. A toggle is a
// box with a knob, drawn from the gui atlas's square button; a slider is a track of two
// rectangles and a handle, a button is its label in a frame, a text field is its text and
// a caret.
//
// The numbers are in UI pixels (the renderer's own), so a caller converts from the
// menu's atlas units once and both the hit test and the drawing read the same rect.
// -----------------------------------------------------------------------------

#include "tools/vk/vk_ui.hpp"

#include "ui/widgets.hpp"

#include <string>

namespace vk1 {
namespace detail {

// The colour a row's text is drawn in, and the shadow behind it: the settings screens'
// own two.
struct WidgetColours {
    UiColour text = UiColour{255, 255, 255, 235};
    UiColour shadow = UiColour{0, 0, 0, 120};
    UiColour hover = UiColour{255, 255, 255, 60};
    UiColour frame = UiColour{255, 255, 255, 220};
    UiColour hint = UiColour{190, 190, 190, 255};
    UiColour track = UiColour{255, 255, 255, 40};
    UiColour fill = UiColour{255, 255, 255, 150};
};

// One line of text, drawn twice (shadow first) the way every settings row is.
void draw_line(UiRenderer& ui, float x, float y, const std::string& text, UiColour colour,
               float scale);

// A row's background: a hover tint and a frame when the pointer or the selection is on
// it. `selected` is the keyboard's row, `hovered` the pointer's; either draws the tint.
void draw_row_background(UiRenderer& ui, const farlands::ui::Rect& rect, float scale,
                         bool selected, bool hovered, const WidgetColours& colours);

// A full row: background, the label on the left, and a value string on the right.
void draw_value_row(UiRenderer& ui, const farlands::ui::Rect& rect, float scale,
                    const char* label, const std::string& value, bool selected, bool hovered,
                    const WidgetColours& colours);

// A toggle: its label, and a switch box at the right end whose knob shows the state.
void draw_toggle_row(UiRenderer& ui, const farlands::ui::Rect& rect, float scale,
                     const char* label, bool on, bool selected, bool hovered,
                     const WidgetColours& colours);

// A slider: the label, the value at the right, and a track with its filled part and a
// handle between them.
void draw_slider_row(UiRenderer& ui, const farlands::ui::Rect& rect, float scale,
                     const char* label, const farlands::ui::Slider& slider, bool selected,
                     bool hovered, const WidgetColours& colours);

// A button: its label centred in its own frame.
void draw_button(UiRenderer& ui, const farlands::ui::Rect& rect, float scale, const char* label,
                 bool hovered, const WidgetColours& colours);

// A text field: its frame, its text and a caret, brighter while it has focus.
void draw_text_field(UiRenderer& ui, const farlands::ui::Rect& rect, float scale,
                     const farlands::ui::TextField& field, const WidgetColours& colours);

// A list's frame: the dim slab, the frame lines and, when it has more rows than fit, a
// thin bar on the right showing where the window is.
void draw_list_frame(UiRenderer& ui, const farlands::ui::Rect& rect, float scale,
                     const farlands::ui::ScrollList& list, const WidgetColours& colours);

// `--ui-demo`: a fixed, documented script through the settings screen -- the same
// `Menu::pointer`, typing and footer presses the frame loop calls -- printing the state after
// each step beside a hand-worked prediction. 0 when every step matched. Defined in
// `vk_menu_demo.cpp`, which owns the sequence.
class Menu;
int run_ui_demo(Menu& menu, VkExtent2D extent);

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_WIDGETS_HPP
