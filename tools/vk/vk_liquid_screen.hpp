#ifndef FARLANDS_VK_LIQUID_SCREEN_HPP
#define FARLANDS_VK_LIQUID_SCREEN_HPP

// -----------------------------------------------------------------------------
// The Liquid Texture Lab, as a screen.
//
// The game's half is `LiquidTextureLab` (`src/godot_bindings/liquid_texture_lab*.cpp`): a
// scrolling column of thirty rows on the left, three previews and eight frame thumbnails on
// the right, and three ways out -- Save (a strip plus its json sidecar), Live (the frames
// pushed into the world's liquid layer) and the panel's own Bind. V1 had the panel's table and
// its layout (`render/liquid_lab_state.hpp`, `ui/liquid_lab_panel.hpp`) and a headless demo
// (`vk_liquid_lab.cpp`), and nothing drew them.
//
// This is the screen. The rows, their ranges and their snapping are the table's; the
// placements are `layout_of`'s, so a row sits where the game puts it. A change re-generates
// the strip through the same `liquid::generate` the runtime animator plays, on the game's
// 0.12 s debounce, and the three previews are that strip: LIVE is frame 0, TILED is frame 0
// three times across with the seam left visible, SHEET is every frame side by side.
//
// What V1 does not have: a text field on this screen, so the strip saves under the game's own
// default name; and the live push is checked by width, because the layer V1 samples is the
// static 16 px atlas row.
// -----------------------------------------------------------------------------

#include "render/liquid_lab_state.hpp"
#include "render/liquid_texture.hpp"
#include "tools/vk/vk_ui.hpp"
#include "ui/liquid_lab_panel.hpp"
#include "ui/widgets.hpp"

#include <cstdint>

namespace vk1 {

class Window;

namespace detail {

class LiquidLabScreen {
public:
    void open();
    void close();
    [[nodiscard]] bool is_open() const { return open_; }

    // One frame's pointer, in framebuffer pixels, while the screen is open: the left button's
    // edges pick a row, a held button follows a slider, and the wheel scrolls the column.
    void pointer(Window& window, float px, float py);
    // The wheel, when the caller has already drained it: rows move a whole row a notch.
    void scroll(double notches);

    // The panel, its rows, its three previews, its thumbnails and the hint line. A row outside
    // the column is not drawn at all: the batch has no scissor, so half a row would stand on
    // the plate's edge.
    void draw(UiRenderer& ui, VkExtent2D extent, float scale);

    // The facts a run has to see, without a window: the panel's layout, one generate's digest,
    // the save's two files and the live answer. 0 when every part answered.
    int demo();

private:
    // The rows' own order in one column: the table's sliders, then the three checks, the three
    // option buttons, and the five actions -- the name, Roll, Save, Live, Close. `kRowItems` is
    // how many a scroll walks.
    static constexpr int32_t kSliderRows = VoxelEngine::liquid_lab::kSliderCount;
    static constexpr int32_t kCheckRows =
        VoxelEngine::liquid_lab::kCheckCount + VoxelEngine::liquid_lab::kLoopCheckCount;
    static constexpr int32_t kOptionRows = 3;
    static constexpr int32_t kActionRows = 5;
    static constexpr int32_t kRowItems =
        kSliderRows + kCheckRows + kOptionRows + kActionRows;

    // The strip is regenerated when a change has settled for the game's debounce, and not more
    // often than that: a drag across a slider is one generate, not one a frame.
    void mark_changed();
    void regenerate();
    // A new seed for the Roll row: the game's `randi() & 0x7fffffff`
    // (`liquid_texture_lab_panel.cpp:277-281`), from a counter that moves every press.
    [[nodiscard]] std::uint32_t roll_seed();
    // The setting the row at `item` edits. False past the sliders.
    bool set_slider_value(int32_t index, double value);
    [[nodiscard]] double slider_value(int32_t index) const;
    // One row's rect in the last drawn frame: the pointer's hit test and the picture share it.
    [[nodiscard]] bool row_rect(int32_t item, float& x, float& y, float& w, float& h) const;
    // The row under a framebuffer point, or -1.
    [[nodiscard]] int32_t row_at(float px, float py) const;
    void press_row(int32_t item, float px);
    void save();

    // The panel's own boxes, in pixels, kept from the last draw so a press can be hit-tested
    // against the picture the player pressed.
    struct Boxes {
        farlands::ui::Rect panel{};
        farlands::ui::Rect rows{};
        farlands::ui::Rect previews[farlands::ui::liquid_lab_panel::kPreviewCount]{};
        farlands::ui::Rect thumbs[VoxelEngine::liquid_lab::kThumbnails]{};
        float pitch = 0.0f;
        float label_w = 0.0f;
    };
    void layout(VkExtent2D extent, float scale);

    bool open_ = false;
    VoxelEngine::liquid::Settings settings_{
        VoxelEngine::liquid::style_settings(VoxelEngine::liquid::Style::Water, 16)};
    VoxelEngine::liquid::Strip strip_{};
    bool generated_ = false;
    bool changed_ = true;
    double changed_at_ = 0.0;
    // The option rows' own pick: the style seeds the whole table, and the target is the
    // liquid a Bind would write for. V1 has no Bind, so the target is printed and kept.
    int32_t style_index_ = 0;
    int32_t target_index_ = 0;
    float scroll_ = 0.0f;
    Boxes boxes_{};
    bool laid_out_ = false;
    int32_t hover_row_ = -1;
    int32_t drag_row_ = -1;
    bool left_prev_ = false;
    // The Live row's answer, kept from the last press, so the row can show it.
    char live_line_[192] = "Live: press to push into the world";
    int32_t generated_once_ = 0;
    // The Roll row's own state: the seed the next press hands out.
    std::uint32_t roll_state_ = 0;
};

// The process's one screen: the Tools page's Liquid Lab row opens it, the HUD draws it.
LiquidLabScreen& liquid_lab_screen();

// The HUD's own call: nothing while the screen is closed.
void draw_liquid_lab(UiRenderer& ui, VkExtent2D extent, float scale);

// `--liquid-lab-screen-demo`: the panel's numbers, a generate, a save and the live answer,
// printed with no window and no GPU.
int run_liquid_lab_screen_demo();

}  // namespace detail
}  // namespace vk1

#endif  // FARLANDS_VK_LIQUID_SCREEN_HPP
