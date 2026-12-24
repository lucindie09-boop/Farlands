#ifndef FARLANDS_VK_COLOUR_PICKER_HPP
#define FARLANDS_VK_COLOUR_PICKER_HPP

// -----------------------------------------------------------------------------
// The VHS-circle colour picker the Godot makers embed.
//
// `ColorPicker` in `SHAPE_VHS_CIRCLE` mode (settings_menu_maker.cpp's maker_picker): the
// hue/saturation wheel top-left, the value strip beside it, the current colour's sample
// row under them, the R/G/B sliders and the intensity row Godot 4.7 shows by default,
// and the "Swatches"/"Recent Colors" toggles along the bottom. The math is
// `ui/colour_wheel.hpp`, ported from the engine's own color_picker; this file is the
// V1 drawing and pointer handling for the same control, at the same 340x478 box the
// game gives it (kPickerWidth/kPickerHeight, fixed pixels whatever the GUI scale).
// -----------------------------------------------------------------------------

#include "ui/colour_wheel.hpp"

#include <cstdint>
#include <string>

namespace vk1 {
namespace detail {

class UiRenderer;

class ColourPicker {
public:
    // The picker's box, in pixels -- the makers place it at (20, 20) with these sizes.
    static constexpr float kWidth = 340.0f;
    static constexpr float kHeight = 478.0f;

    // Adopts a colour (0..1 channels), as set_pick_color does when a page opens.
    void set_colour(float r, float g, float b);
    void set_colour(uint8_t r, uint8_t g, uint8_t b);
    [[nodiscard]] farlands::ui::colour_wheel::Rgb colour() const { return colour_; }
    [[nodiscard]] uint8_t red() const;
    [[nodiscard]] uint8_t green() const;
    [[nodiscard]] uint8_t blue() const;
    // The hex readout the page prints under the picker ("#FFFFFF").
    [[nodiscard]] std::string hex() const;

    // Draws the whole control into `ui` with its top left at (x, y), kWidth x kHeight.
    // `dark` is the maker page's palette switch: it tints the slider labels and the
    // toggle text, not the wheel or the strip, which carry their own colours.
    void draw(UiRenderer& ui, float x, float y, bool dark) const;

    // The pointer, in framebuffer pixels, once a frame while the page is open. `down`
    // is the left button held, `edge` its press edge. Returns true when the colour
    // changed this call, so the page can mark the skin dirty.
    bool pointer(float px, float py, bool down, bool edge);

private:
    // What a held press is dragging: -1 none, 0 wheel, 1 strip, 2..4 the RGB sliders.
    int drag_ = -1;
    // The layout the last draw() computed, for pointer()'s hit-tests.
    struct Layout {
        float wheel_x = 0.0f;
        float wheel_y = 0.0f;
        float wheel_size = 0.0f;
        float strip_x = 0.0f;
        float strip_y = 0.0f;
        float strip_w = 0.0f;
        float strip_h = 0.0f;
        float track_x[4] = {};
        float track_y[4] = {};
        float track_w[4] = {};
        float track_h[4] = {};
        float box_x = 0.0f;
        float box_y = 0.0f;
    };
    mutable Layout layout_{};
    mutable bool layout_valid_ = false;

    farlands::ui::colour_wheel::Rgb colour_{1.0f, 1.0f, 1.0f};
};

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_COLOUR_PICKER_HPP
