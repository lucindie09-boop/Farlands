#ifndef FARLANDS_VK_WIDGETS_HPP
#define FARLANDS_VK_WIDGETS_HPP

// -----------------------------------------------------------------------------
// The widget layer's painter: `ui/widgets.hpp` holds the state and the hit test, this file
// draws the same widgets from the game's own art.
//
// The art is the game's gui folder (`button.png`, `slider_button.png`, `slider.png`,
// `undo_button.png`, `export_button.png`, `import_button.png`), packed into the HUD's one
// atlas (`vk_ui_atlas.hpp`). A button is its 200 x 20 image nine-sliced, a slider is the
// track image with the handle image on it, an icon button is its 20 x 20 image stretched to
// a square.
//
// The game's states are `modulate` on the texture: hover x1.2 and pressed x0.75
// (`settings_menu_rows_widgets.cpp:147-151`, `187-191`). V1's UI shader multiplies the texel
// by its colour, so a tint can only darken: the hover's x1.2 is a thin white overlay and the
// pressed x0.75 a black one, which is the same picture to the eye and one draw a state.
//
// The numbers are in UI pixels (the renderer's own), so a caller converts from the
// menu's atlas units once and both the hit test and the drawing read the same rect.
// -----------------------------------------------------------------------------

#include "src/client/ui/vk_ui.hpp"

#include "core/base_types.hpp"

#include "ui/widgets.hpp"

#include <string>
#include <string_view>

namespace vk1 {
namespace detail {

// The colour a row's text is drawn in, and the shadow behind it: the settings screens'
// own two.
struct WidgetColours {
    // The plate's own tint: the game modulates a whole control, so a row whose parent switch is
    // off takes its button art down with its text (`kDependentAlpha`).
    UiColour plate = UiColour{};
    UiColour text = UiColour{255, 255, 255, 235};
    UiColour shadow = UiColour{0, 0, 0, 120};
    UiColour hover = UiColour{255, 255, 255, 60};
    UiColour frame = UiColour{255, 255, 255, 220};
    UiColour hint = UiColour{190, 190, 190, 255};
    UiColour track = UiColour{255, 255, 255, 40};
    UiColour fill = UiColour{255, 255, 255, 150};
};

// The game's heading and category colours (`settings_menu_internal.hpp:37-47`): teal for an
// ordinary heading, near-white for a category, and the amber hint.
inline constexpr UiColour kHeadingColour{97, 217, 199, 255};   // (0.38, 0.85, 0.78)
inline constexpr UiColour kCategoryColour{235, 240, 247, 255}; // (0.92, 0.94, 0.97)

// Nine-slice an atlas image into `rect`: the corners keep their cap, the edges stretch, the
// middle fills. A sprite the atlas could not load, or a rectangle too small for its frame,
// draws nothing and the caller's rectangle stands.
// `mask` draws the tint clipped to the art's coverage instead of the art itself, which is how a
// hover's white wash keeps the plate's rounded corners.
// How a sliced plate's texels are shaded: the plain gui multiply, the mask wash a
// state used to be, or the `kGuiTint` factor path a hover's 1.2 modulate needs.
enum class SliceMode : uint8_t { kGui, kMask, kTint };
void draw_nine_slice(UiRenderer& ui, const farlands::ui::Rect& rect, const GuiSlice& slice,
                     float cap_px, UiColour tint, SliceMode mode = SliceMode::kGui);
// One whole atlas sprite, stretched to `rect`.
void draw_sprite(UiRenderer& ui, const farlands::ui::Rect& rect, const GuiSprite& sprite,
                 UiColour tint);

// The game's button plate: its button art in the state the pointer has it in. Hover lightens,
// pressed darkens, neither is the plain art. `tint` is the art's own modulate, so a dim row's
// plate is drawn at the dim's alpha with its two states. A row that is only selected keeps the
// plain art: the game's buttons do not stay lit after a click.
void draw_button_plate(UiRenderer& ui, const farlands::ui::Rect& rect, bool hovered, bool pressed,
                       UiColour tint = UiColour{});

// A button with its label centred: the pause column's entries, the rail's categories, Back
// and Done. `text` is the game's own colour for the entry (white, or teal when lit). A
// positive `label_inset` left-aligns the label that many units into the button instead, which
// is how the game's own title rows are drawn.
void draw_widget_button(UiRenderer& ui, const farlands::ui::Rect& rect, float scale,
                        const char* label, bool hovered, bool pressed, UiColour text,
                        float label_inset = 0.0f);

// An icon button: the game's 20 x 20 sprite stretched to its own square (not nine-sliced, the
// way `make_icon_button` draws it). `alpha` dims an icon whose action V1 does not have.
void draw_icon_button(UiRenderer& ui, const farlands::ui::Rect& rect, const GuiSprite& sprite,
                      bool hovered, bool pressed, uint8_t alpha = 255);

// One line of menu text. The game's buttons and labels draw no shadow.
void draw_line(UiRenderer& ui, float x, float y, const std::string& text, UiColour colour,
               float scale);

// A round-ended bar: the game's scrollbar draws its track and its grabber as pills, half the
// bar's width at each end (`settings_menu_frame.cpp:256-264`). `radius` is in pixels and is
// clamped to what the rect can hold.
void draw_pill(UiRenderer& ui, const farlands::ui::Rect& rect, UiColour colour, float radius);

// A row's background: the plate, brighter while the pointer is on it or the keyboard's
// selection is.
void draw_row_background(UiRenderer& ui, const farlands::ui::Rect& rect, float scale,
                         bool selected, bool hovered, const WidgetColours& colours);

// A full row: the button plate, and ONE centred line, `Label: value`, which is how every one
// of the game's rows prints itself. An empty value leaves the label alone (a pause entry).
void draw_value_row(UiRenderer& ui, const farlands::ui::Rect& rect, float scale,
                    const char* label, const std::string& value, bool selected, bool hovered,
                    const WidgetColours& colours, bool pressed = false);

// A toggle: the same row, its state as the game's own text -- `Label: On`, because the game
// has no switch art (`settings_menu_graphics.cpp:63-72`).
void draw_toggle_row(UiRenderer& ui, const farlands::ui::Rect& rect, float scale,
                     const char* label, bool on, bool selected, bool hovered,
                     const WidgetColours& colours, bool pressed = false);

// A slider: the whole row is the track. The game's track image runs across the row's inner
// width, its handle at the value's fraction, and the centred line reads
// `Label: number unit` -- `unit` is the row's own suffix (" chunks", " FPS"), empty when it
// has none.
void draw_slider_row(UiRenderer& ui, const farlands::ui::Rect& rect, float scale,
                     const char* label, const farlands::ui::Slider& slider,
                     std::string_view unit, bool selected, bool hovered,
                     const WidgetColours& colours, bool pressed = false);

// A colour row: the row is filled with the colour itself (a checker shows through one that
// is not opaque), and the name sits on top in white with a black outline -- the game's own
// colour row. No numbers.
void draw_colour_row(UiRenderer& ui, const farlands::ui::Rect& rect, float scale,
                     const char* label, farlands::Color colour, bool selected, bool hovered,
                     const WidgetColours& colours, bool pressed = false);

// A button: its label centred in the game's plate.
void draw_button(UiRenderer& ui, const farlands::ui::Rect& rect, float scale, const char* label,
                 bool hovered, const WidgetColours& colours);

// A text field: the game's plate, its text and a caret, brighter while it has focus.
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
