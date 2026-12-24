#ifndef FARLANDS_VK_LIQUID_SCREEN_HPP
#define FARLANDS_VK_LIQUID_SCREEN_HPP

// -----------------------------------------------------------------------------
// The Liquid Texture Lab, as a screen -- the game's own page, not V1's approximation.
//
// The game's half is `LiquidTextureLab` (`src/godot_bindings/liquid_texture_lab*.cpp`):
// a CanvasLayer at z=100, a black 0.55 backdrop, a framed panel filling the window less
// 16 px, the 18 px title, and a body split 1.0:1.5 -- a scrolling two-column settings
// list on the left (STYLE/SHAPE/LOOP and AUTOMATON/RAMP) and the preview column on the
// right (LIVE and TILED 3x3 over SHEET with the eight frame thumbnails, then the
// status/live/world lines). The footer carries Play/Pause, Step, Regenerate, Reset
// style, the name field with Save/Delete, the load picker with Load, the "Live onto"
// target picker with Live and Bind to world, the World anim toggle and Close.
//
// The layout is `ui/liquid_lab_panel.hpp`'s arithmetic -- the game's container rules in
// pixels, scale 1.0 as the game keeps it. The rows are `render/liquid_lab_state.hpp`'s
// table; the strip comes from the same `liquid::generate` the animator plays, on the
// game's 0.12 s debounce.
//
// What V1 does differently, deliberately: the strip saves as `.rgba` + `.json` (the
// game's `.png` + `.json`), there is no live push into a world layer (the Live row
// answers with `lab::live_answer` instead), and the world line reports that V1 samples
// the static atlas row. The pickers are V1's own dropdowns and the colour stops open
// the shared VHS-circle picker.
// -----------------------------------------------------------------------------

#include "render/liquid_lab_state.hpp"
#include "render/liquid_texture.hpp"
#include "src/client/makers/vk_colour_picker.hpp"
#include "src/client/ui/vk_ui.hpp"
#include "ui/liquid_lab_panel.hpp"
#include "ui/widgets.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace VoxelEngine {
namespace schematic {
class JsonValue;
}  // namespace schematic
}  // namespace VoxelEngine

namespace vk1 {

class Window;

namespace detail {

// The panel's own namespace, aliased once for the class and its .cpp files.
namespace panel = farlands::ui::liquid_lab_panel;

class LiquidLabScreen {
public:
    void open();
    void close();
    [[nodiscard]] bool is_open() const { return open_; }

    // One frame's pointer, in framebuffer pixels, while the screen is open.
    void pointer(Window& window, float px, float py);
    // The wheel, when the caller has already drained it.
    void scroll(double notches);
    // Text for whichever field has focus (seed or name), its backspace, and the
    // Enter the seed's LineEdit submits on.
    void type_char(uint32_t codepoint);
    void field_backspace();
    void field_submit();
    [[nodiscard]] bool text_focused() const;

    // The panel, its rows, its three previews, its thumbnails, the footer and any open
    // popup. Also advances playback on the game's clock (frame_time ticks at 20/s).
    void draw(UiRenderer& ui, VkExtent2D extent, float scale);

    // The facts a run has to see, without a window: the layout, one generate's digest,
    // the save's two files and the live answer. 0 when every part answered.
    int demo();

private:
    // The draw's parts, one per responsibility: the two settings columns, the preview
    // column, the footer, and whichever popup is open.
    void draw_settings(UiRenderer& ui);
    void draw_preview(UiRenderer& ui);
    void draw_footer(UiRenderer& ui);
    void draw_dropdown(UiRenderer& ui);
    void draw_picker_popup(UiRenderer& ui);

    using ColumnRow = panel::ColumnRow;

    // The footer's widgets, in the game's order. `kinds` indexes `foot_`.
    enum FootKind : uint8_t {
        kPlay, kStep, kRegenerate, kResetStyle,
        kNameLabel, kNameEdit, kSave, kDelete,
        kLoadPick, kLoad,
        kLiveLabel, kTargetPick, kLiveToggle, kBind, kWorldToggle, kClose,
        kFootCount
    };
    // Which OptionButton popup is open: -1 none, 0 kernel, 1 load list, 2 target.
    static constexpr int32_t kPickNone = -1;

    void layout(VkExtent2D extent);
    void mark_changed();
    void regenerate();
    void advance_frame();
    [[nodiscard]] std::uint32_t roll_seed();
    [[nodiscard]] double slider_value(int32_t index) const;
    bool set_slider_value(int32_t index, double value);

    // The row tables and their geometry: a row's rect inside its column's content,
    // scrolled into the viewport, or false when it is clipped away.
    [[nodiscard]] static const ColumnRow* column_rows(int32_t column);
    [[nodiscard]] static int32_t column_count(int32_t column);
    [[nodiscard]] bool row_rect(int32_t column, int32_t index, float& x, float& y,
                                float& w, float& h) const;

    // The footer's widget rects, computed once per layout from the same text metrics
    // the draw uses, so a press lands where the button was painted.
    struct FootWidget {
        farlands::ui::Rect rect{};
        FootKind kind = kPlay;
        int32_t index = 0;   // pick item / slider index where it applies
    };
    void layout_footer(UiRenderer* ui);

    // Pointer handling, split by what was hit.
    void press_settings(float px, float py);
    void press_settings_row(int32_t column, int32_t row, float px, float py);
    void press_footer(const FootWidget& widget);
    void press_pick_item(int32_t pick, float px, float py);
    void close_popup();
    // The settings row under a point (both columns share the one scroll offset).
    [[nodiscard]] bool hit_row(float px, float py, int32_t& column, int32_t& row,
                               float& x, float& y, float& w, float& h) const;
    // The open OptionButton's items: count, label and the rects the draw and the
    // pointer both compute from the pick's anchor.
    [[nodiscard]] int32_t pick_item_count(int32_t pick) const;
    [[nodiscard]] const char* pick_item_label(int32_t pick, int32_t index) const;
    [[nodiscard]] farlands::ui::Rect pick_anchor(int32_t pick) const;
    void pick_item_rects(std::vector<farlands::ui::Rect>& out) const;

    // Files: the `.rgba` strip and `.json` sidecar under user://liquids, the load
    // list scanned from the sidecars, and the game's own load/delete rules.
    void save();
    void refresh_load_list();
    void load_selected();
    void delete_selected();
    void commit_seed();
    void apply_loaded_settings(const VoxelEngine::schematic::JsonValue& root);

    bool open_ = false;
    VoxelEngine::liquid::Settings settings_{
        VoxelEngine::liquid::style_settings(VoxelEngine::liquid::Style::Water, 16)};
    VoxelEngine::liquid::Strip strip_{};
    bool generated_ = false;
    bool changed_ = true;
    double changed_at_ = 0.0;
    double generate_ms_ = 0.0;
    // Flatness, the game's own readout: the share of sampled pixels sitting exactly on
    // the bottom/top ramp stop.
    double flat_low_ = 0.0;
    double flat_high_ = 0.0;

    int32_t style_index_ = 0;
    int32_t target_index_ = 0;
    float scroll_ = 0.0f;
    panel::Layout lay_{};
    bool laid_out_ = false;
    int32_t hover_row_ = -1;    // packed: column * 64 + row, -1 none
    int32_t drag_row_ = -1;
    int32_t drag_column_ = -1;
    bool left_prev_ = false;
    // The pointer's last framebuffer position, for the swatches' and Roll's hover.
    float hover_px_ = 0.0f;
    float hover_py_ = 0.0f;
    // The wall clock the last draw() read, for playback's frame delta.
    double draw_clock_ = -1.0;

    // Playback: the game's `playing_`/`frame_`/`accum_`, frame_time ticks at 20/s.
    bool playing_ = true;
    int32_t frame_ = 0;
    double accum_ = 0.0;

    // Live/world toggles. V1 cannot push frames into a world layer; the toggles keep
    // the game's state and the labels carry the honest answer.
    bool live_on_ = false;
    bool world_anim_ = false;
    std::string live_line_;
    std::string world_line_;

    // The two text fields: the seed (committed on Enter or focus loss) and the name
    // (read by Save). `seed_field_` mirrors settings_.seed while unfocused.
    farlands::ui::TextField seed_field_;
    farlands::ui::TextField name_field_;
    bool seed_dirty_ = false;

    // Popups: an OptionButton's item list, or the ramp colour picker.
    int32_t open_pick_ = kPickNone;
    int32_t picker_stop_ = -1;
    ColourPicker picker_;
    farlands::ui::colour_wheel::Rgb picker_saved_{};
    bool picker_open() const { return picker_stop_ >= 0; }

    // The load list: basenames of the `.json` sidecars in user://liquids.
    std::vector<std::string> load_names_;
    int32_t load_index_ = 0;

    // Footer widget rects from the last layout, for the pointer's hit test. The pick
    // buttons' rects are also kept by name: the dropdowns anchor to them.
    std::vector<FootWidget> foot_;
    farlands::ui::Rect name_edit_rect_{};
    farlands::ui::Rect load_pick_rect_{};
    farlands::ui::Rect target_pick_rect_{};
    farlands::ui::Rect seed_edit_rect_{};
    farlands::ui::Rect roll_rect_{};
    farlands::ui::Rect kernel_rect_{};
    farlands::ui::Rect stops_rects_[4]{};
    farlands::ui::Rect dropdown_rect_{};
    std::vector<farlands::ui::Rect> drop_item_rects_;
    farlands::ui::Rect picker_rect_{};
    farlands::ui::Rect picker_ok_rect_{};
    farlands::ui::Rect picker_cancel_rect_{};

    std::uint32_t roll_state_ = 0;
    int32_t generated_once_ = 0;
};

// The process's one screen: the Tools page's Liquid Lab row opens it, the HUD draws it.
LiquidLabScreen& liquid_lab_screen();

// The HUD's own call: nothing while the screen is closed.
void draw_liquid_lab(UiRenderer& ui, VkExtent2D extent, float scale);

// `--liquid-lab-screen-demo`: the panel's numbers, a generate, a save and the live
// answer, printed with no window and no GPU.
int run_liquid_lab_screen_demo();

}  // namespace detail
}  // namespace vk1

#endif  // FARLANDS_VK_LIQUID_SCREEN_HPP
