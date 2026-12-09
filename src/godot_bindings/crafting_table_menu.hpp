#ifndef FARLANDS_GODOT_BINDINGS_CRAFTING_TABLE_MENU_HPP
#define FARLANDS_GODOT_BINDINGS_CRAFTING_TABLE_MENU_HPP

#include "godot_bindings/ui_shatter.hpp"

#include "ui/crafting_table_layout.hpp"

#include <godot_cpp/classes/control.hpp>
#include <godot_cpp/classes/font.hpp>
#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/classes/texture2d.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/color.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_int32_array.hpp>
#include <godot_cpp/variant/rect2.hpp>
#include <godot_cpp/variant/vector2.hpp>
#include <godot_cpp/variant/vector2i.hpp>

#include <array>
#include <cstdint>
#include <vector>

// The held stack: the inventory's own size, which the grid and the inventory agree on.
// One copy, because the two do not get to disagree.
inline constexpr int32_t kMaxStack = 64;

class PlayerController;

// The crafting table's 3x3 container, native. Replaces scripts/crafting_table_menu.gd.
//
// One atlas carries both the 36-slot inventory grid and the 3x3 crafting grid, so the
// menu is a single canvas: the panel, every slot, the crafting cells and the held stack
// are drawn against the atlas's own measured geometry, and every hit test is the same
// rectangle arithmetic read backwards. The container's model is vanilla's click-to-hold
// one: a stack is picked up onto the cursor, placed whole, split in half, merged,
// swapped, drag-painted, scroll-transferred or shift-moved between the two zones, and
// the 3x3 grid holds its items across an open/close so nothing is ever lost with a full
// inventory.
//
// The shatter is the native `UIShatter` the script's helper became: it is handed the
// same pixels, rects and surfaces, so an icon coming apart here looks exactly as it
// did. BlockIconArt, BlockTextures and every inventory and crafting call are the native
// classes the rest of the UI already uses.
//
// The public surface is the script's: the state properties probes read, `open_menu`,
// `close_menu`, `_on_died`, and `step`/`handle_input`/`handle_gui_input` because a native
// `_process`, `_input` and `_gui_input` cannot be called by name from GDScript.
class CraftingTableMenu : public godot::Control {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) — GDCLASS macro generates operator=
    GDCLASS(CraftingTableMenu, godot::Control)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    CraftingTableMenu();
    ~CraftingTableMenu() override = default;

    static void _bind_methods();

    void _ready() override;
    void _process(double delta) override;
    void _input(const godot::Ref<godot::InputEvent>& event) override;
    void _gui_input(const godot::Ref<godot::InputEvent>& event) override;
    void _draw() override;

    // The engine hooks, bound for probes: a native virtual is not callable by name.
    void step(double delta) { _process(delta); }
    void handle_input(const godot::Ref<godot::InputEvent>& event) { _input(event); }
    void handle_gui_input(const godot::Ref<godot::InputEvent>& event) { _gui_input(event); }

    void open_menu();
    void close_menu();
    void on_died();

    int32_t get_selected_slot() const { return selected_slot_; }
    void set_selected_slot(int32_t value) { selected_slot_ = value; }
    bool get_is_open() const { return is_open_; }
    int32_t get_hovered_slot() const { return hovered_slot_; }
    int32_t get_held_block_id() const { return held_block_id_; }
    int32_t get_held_count() const { return held_count_; }
    int32_t get_craft_result_id() const { return craft_result_id_; }
    void set_craft_result_id(int32_t value) { craft_result_id_ = value; }
    int32_t get_craft_result_count() const { return craft_result_count_; }
    void set_craft_result_count(int32_t value) { craft_result_count_ = value; }
    void set_hovered_craft(int32_t value) { hovered_craft_ = value; }
    int32_t get_hovered_craft() const { return hovered_craft_; }
    void set_drag_button(int32_t value) { drag_button_ = value; }
    int32_t get_drag_button() const { return drag_button_; }
    void set_drag_shift(bool value) { drag_shift_ = value; }
    bool get_drag_shift() const { return drag_shift_; }
    godot::Ref<godot::Texture2D> get_menu_texture() const { return menu_texture_; }
    void set_menu_texture(const godot::Ref<godot::Texture2D>& value) { menu_texture_ = value; }
    godot::Ref<UIShatter> get_shards() const { return shards_; }
    godot::Array get_craft_ids() const;
    void set_craft_ids(const godot::Array& value);
    godot::Array get_craft_counts() const;
    void set_craft_counts(const godot::Array& value);
    godot::Array get_seen_ids() const;
    godot::Array get_seen_counts() const;

    void refresh_craft_result();
    bool is_holding() const { return held_block_id_ > 0 && held_count_ > 0; }
    int32_t slot_at_position(const godot::Vector2& position) const;
    int32_t craft_slot_at_position(const godot::Vector2& position) const;
    godot::Rect2 slot_screen_rect(int32_t slot, double texture_x, double texture_y) const;
    godot::Rect2 craft_slot_rect(int32_t cell, const godot::Vector2& origin) const;

private:
    // --- geometry -----------------------------------------------------------
    double ui_scale() const;
    double centered_origin(double viewport_px, double panel_units) const;
    godot::Vector2 panel_origin() const;
    godot::Rect2 craft_grid_bounds(const godot::Vector2& origin) const;

    // --- hover art ----------------------------------------------------------
    godot::Ref<godot::Texture2D> build_hover_texture(int32_t tx_x, int32_t tx_y, int32_t w,
                                                     int32_t h, const godot::Color& base) const;
    static bool is_fill_pixel(const godot::Color& pixel, const godot::Color& base,
                              double tolerance);

    // --- inventory slots ----------------------------------------------------
    int32_t slot_block_id(int32_t slot) const;
    int32_t slot_count(int32_t slot) const;
    void write_slot(int32_t slot, int32_t block_id, int32_t count);
    bool is_hotbar_slot(int32_t slot) const { return slot < kHotbarSize; }
    void clear_held();
    void left_click_slot(int32_t slot);
    void right_click_slot(int32_t slot);
    void handle_drag_action(int32_t slot);
    bool try_place_one(int32_t slot);
    void try_collect_from_slot(int32_t slot);
    void quick_transfer_slot(int32_t slot);
    int32_t quick_transfer_to_zone(int32_t block_id, int32_t count, bool target_is_hotbar);
    void handle_scroll_transfer(int32_t slot, const godot::Ref<godot::InputEvent>& event);
    void collect_all_matching();

    // --- the 3x3 grid -------------------------------------------------------
    void left_click_craft_input(int32_t cell);
    void right_click_craft_input(int32_t cell);
    void handle_craft_drag_action(int32_t cell);
    bool craft_place_one(int32_t cell);
    void craft_collect_from_cell(int32_t cell);
    void handle_craft_scroll_transfer(int32_t cell, const godot::Ref<godot::InputEvent>& event);
    void shift_craft_input_to_inventory(int32_t cell);
    void take_craft_output(bool craft_all);
    godot::PackedInt32Array craft_id_grid() const;
    godot::PackedInt32Array craft_count_grid() const;

    // --- the pixels moving between frames -----------------------------------
    bool track_slots(bool spend);
    void spend_slot(int32_t slot, int32_t block_id);
    void spend_craft_cell(int32_t cell, int32_t block_id);
    void burst_from(const godot::Dictionary& pixels, const godot::Rect2& icon, double scale,
                    double intensity, const godot::Ref<UIShatterSurface>& surface);
    godot::Ref<UIShatterSurface> box_surface(const godot::Rect2& rect);

    // --- drawing ------------------------------------------------------------
    void draw_slot(double x, double y, double width, double height, int32_t slot);
    void draw_craft_cell(double x, double y, double width, double height, int32_t cell,
                         int32_t block_id, int32_t count, const godot::Ref<godot::Texture2D>& hover);
    void draw_item_icon(int32_t block_id, int32_t count, double x, double y, double width,
                        double height);
    void draw_fallback_inventory();
    void draw_item_count(const godot::String& text, double right_x, double bottom_y,
                         double slot_size);
    static godot::Color get_block_color(int32_t block_id);

    // --- state --------------------------------------------------------------
    godot::Node* player_ = nullptr;
    PlayerController* player_native_ = nullptr;
    godot::Node* ui_scale_node_ = nullptr;

    godot::Ref<godot::Texture2D> menu_texture_;
    godot::Ref<godot::Texture2D> hover_texture_;
    godot::Ref<godot::Texture2D> craft_hover_texture_;
    godot::Ref<godot::Texture2D> out_hover_texture_;
    godot::Ref<godot::Font> font_;
    godot::Ref<UIShatter> shards_;

    int32_t selected_slot_ = -1;
    bool is_open_ = false;
    int32_t hovered_slot_ = -1;
    int32_t held_block_id_ = 0;
    int32_t held_count_ = 0;

    // The grid is GUI-side and survives a close: items parked in it are never lost.
    std::array<int32_t, 9> craft_ids_{};
    std::array<int32_t, 9> craft_counts_{};
    int32_t craft_result_id_ = 0;
    int32_t craft_result_count_ = 0;
    int32_t hovered_craft_ = -1;

    std::vector<int32_t> seen_ids_;
    std::vector<int32_t> seen_counts_;

    int32_t drag_button_ = -1;
    bool drag_shift_ = false;
    int32_t drag_last_slot_ = -1;
    int32_t drag_last_craft_ = -1;

    // --- geometry constants, measured off the atlas -------------------------
    static constexpr int32_t kSlotSize = 48;       // the no-atlas fallback slot
    static constexpr int32_t kHotbarSize = 9;
    static constexpr int32_t kInventorySize = 27;
    static constexpr int32_t kTotalSlots = kHotbarSize + kInventorySize;
    // A cell's atlas texel, in the layout rule the header names.
    static int32_t craft_cell_tx(int32_t cell) {
        return farlands::ui::crafting_table_layout::cell_x(cell);
    }
    static int32_t craft_cell_ty(int32_t cell) {
        return farlands::ui::crafting_table_layout::cell_y(cell);
    }
    // The grid's own geometry is `ui/crafting_table_layout.hpp`'s: V1 draws the same 3x3 screen.
    static constexpr int32_t kCraftCells = farlands::ui::crafting_table_layout::kCellCount;
    static constexpr int32_t kOutCell = 9;
    static constexpr int32_t kGridLeft = 16;
    static constexpr int32_t kSlotPitch = 21;
    static constexpr int32_t kSlotSizePx = 18;
    static constexpr int32_t kMainGridTop = 103;
    static constexpr int32_t kHotbarTop = 171;
    static constexpr double kIconSizeUnits = 16.0;
    static constexpr int32_t kOutTxX = farlands::ui::crafting_table_layout::kOutX;
    static constexpr int32_t kOutTxY = farlands::ui::crafting_table_layout::kOutY;
    static constexpr int32_t kOutSize = farlands::ui::crafting_table_layout::kOutSize;
    static constexpr double kFillTolerance = 0.012;
    static constexpr double kHoverLighten = 0.2;
    // A slot emptying as a stack is dragged off it is not an event: it throws at the
    // shatter's own quiet strength (UIShatter.SPEND).
    static constexpr double kSpendIntensity = 0.3;
};

#endif // FARLANDS_GODOT_BINDINGS_CRAFTING_TABLE_MENU_HPP
