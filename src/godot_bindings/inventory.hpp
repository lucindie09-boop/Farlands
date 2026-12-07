#ifndef FARLANDS_GODOT_BINDINGS_INVENTORY_HPP
#define FARLANDS_GODOT_BINDINGS_INVENTORY_HPP

#include "godot_bindings/inventory_internal.hpp"
#include "godot_bindings/ui_shatter.hpp"

#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/color_rect.hpp>
#include <godot_cpp/classes/control.hpp>
#include <godot_cpp/classes/font.hpp>
#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/sub_viewport.hpp>
#include <godot_cpp/classes/texture2d.hpp>
#include <godot_cpp/classes/viewport_texture.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/color.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/rect2.hpp>
#include <godot_cpp/variant/string.hpp>
#include <godot_cpp/variant/vector2.hpp>

#include <array>
#include <cstdint>


// The inventory screen, native. Replaces the inventory script.
//
// One Control draws the whole screen: the panel, the 36 real slots, the 2x2 crafting grid and
// its output preview, the live view of the player in the panel's black field, the stack that
// rides the cursor, and the pixels of any icon that was spent while it was up. The slots are
// the PlayerController's own arrays - this node owns no inventory state - so the screen and
// the hotbar cannot disagree about what is in a slot.
//
// The public surface is the script's, including the underscore-prefixed methods a probe calls
// by name (`_toggle_inventory`, `_close_inventory`, `_preview_screen_rect`, `_turn_preview`),
// and `step`/`handle_input`/`handle_gui_input` because a native `_process` is not callable
// from GDScript.
class Inventory : public godot::Control {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) — GDCLASS macro generates operator=
    GDCLASS(Inventory, godot::Control)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    Inventory();
    ~Inventory() override = default;

    static void _bind_methods();

    void _ready() override;
    void _process(double delta) override;
    void _input(const godot::Ref<godot::InputEvent>& event) override;
    void _gui_input(const godot::Ref<godot::InputEvent>& event) override;
    void _draw() override;

    // Probe surface: a native frame body, input handler and GUI input handler are not
    // callable by name from GDScript.
    void step(double delta) { _process(delta); }
    void handle_input(const godot::Ref<godot::InputEvent>& event) { _input(event); }
    void handle_gui_input(const godot::Ref<godot::InputEvent>& event) { _gui_input(event); }

    // Open and close, by the script's own names: the title menu, the chat tools and the
    // probes all call these.
    void toggle_inventory();
    void close_inventory();

    // The panel's rect in viewport pixels, and where the preview's black field lands inside
    // it. Both are the script's, in viewport pixels.
    godot::Rect2 slot_screen_rect(int32_t slot, double texture_x, double texture_y) const;
    godot::Rect2 preview_screen_rect(double texture_x, double texture_y) const;
    // The body and head turn toward the cursor: the probe drives the screen the way the
    // mouse does.
    void turn_preview(const godot::Vector2& mouse);
    bool is_holding() const { return held_block_id_ > 0 && held_count_ > 0; }
    void clear_held();
    godot::Ref<UIShatter> get_shards() const { return shards_; }

    godot::Node* get_player_controller() const { return player_controller_; }
    void set_player_controller(godot::Node* player) { player_controller_ = player; }
    godot::Ref<godot::Texture2D> get_inventory_texture() const { return inventory_texture_; }
    void set_inventory_texture(const godot::Ref<godot::Texture2D>& value) {
        inventory_texture_ = value;
    }
    bool get_is_open() const { return is_open_; }
    void set_is_open(bool value) { is_open_ = value; }
    int32_t get_selected_slot() const { return selected_slot_; }
    void set_selected_slot(int32_t value) { selected_slot_ = value; }
    int32_t get_hovered_slot() const { return hovered_slot_; }
    void set_hovered_slot(int32_t value) { hovered_slot_ = value; }
    int32_t get_hovered_craft() const { return hovered_craft_; }
    void set_hovered_craft(int32_t value) { hovered_craft_ = value; }
    int32_t get_held_block_id() const { return held_block_id_; }
    int32_t get_held_count() const { return held_count_; }
    godot::Array get_craft_ids() const;
    void set_craft_ids(const godot::Array& value);
    godot::Array get_craft_counts() const;
    void set_craft_counts(const godot::Array& value);
    int32_t get_craft_result_id() const { return craft_result_id_; }
    int32_t get_craft_result_count() const { return craft_result_count_; }
    bool get_blur_active() const { return blur_active_; }
    int32_t get_drag_button() const { return drag_button_; }

private:
    // --- frames, overlays and the blur -------------------------------------
    void on_visibility_changed();
    void build_overlays();
    void set_overlays(bool on);
    godot::Rect2 panel_rect() const;
    void update_shadow(const godot::Rect2& panel);
    void blur_begin();
    void blur_end();

    // --- the player's own arrays ------------------------------------------
    int32_t slot_block_id(int32_t slot) const;
    int32_t slot_count(int32_t slot) const;
    void set_slot(int32_t slot, int32_t block_id, int32_t count);
    static bool is_hotbar_slot(int32_t slot);

    // --- hover art ---------------------------------------------------------
    godot::Ref<godot::Texture2D> build_hover_texture(int32_t tx_x, int32_t tx_y, int32_t w,
                                                     int32_t h, const godot::Color& base) const;
    static bool is_fill_pixel(const godot::Color& px, const godot::Color& base, double tolerance);

    // --- spent icons -------------------------------------------------------
    bool track_slots(bool spend);
    void spend_slot(int32_t slot, int32_t block_id);
    void spend_craft_cell(int32_t cell, int32_t block_id);
    godot::Rect2 craft_grid_bounds(const godot::Vector2& origin) const;
    void burst_from(const godot::Dictionary& pixels, const godot::Rect2& icon, double ui_scale,
                    double intensity, const godot::Ref<UIShatterSurface>& surface);

    // --- drawing -----------------------------------------------------------
    void draw_slot(double x, double y, double width, double height, int32_t slot_index,
                   bool is_hotbar);
    void draw_craft_cell(double x, double y, double width, double height, int32_t cell,
                         int32_t block_id, int32_t count,
                         const godot::Ref<godot::Texture2D>& hover);
    void draw_fallback_inventory();
    void draw_item_count(const godot::String& text, double right_x, double bottom_y,
                         double slot_size);
    static godot::Color block_color(int32_t block_id);

    // --- input, slots and the crafting grid -------------------------------
    int32_t slot_at_position(const godot::Vector2& pos) const;
    godot::Rect2 craft_slot_rect(int32_t cell, const godot::Vector2& origin) const;
    int32_t craft_slot_at_position(const godot::Vector2& pos) const;
    void left_click_slot(int32_t slot);
    void right_click_slot(int32_t slot);
    bool try_place_one(int32_t slot);
    void try_collect_from_slot(int32_t slot);
    void quick_transfer_slot(int32_t slot);
    int32_t quick_transfer_to_zone(int32_t block_id, int32_t count, bool target_is_hotbar);
    void handle_scroll_transfer(int32_t slot, const godot::Ref<godot::InputEvent>& event);
    void collect_all_matching();
    void handle_drag_action(int32_t slot);

    void refresh_craft_result();
    void left_click_craft_input(int32_t cell);
    void right_click_craft_input(int32_t cell);
    void handle_craft_drag_action(int32_t cell);
    bool craft_place_one(int32_t cell);
    void craft_collect_from_cell(int32_t cell);
    void handle_craft_scroll_transfer(int32_t cell, const godot::Ref<godot::InputEvent>& event);
    void shift_craft_input_to_inventory(int32_t cell);
    void take_craft_output(bool craft_all);

    void update_tooltip(int32_t slot, int32_t craft_slot);
    godot::String tooltip_for(int32_t block_id, int32_t count) const;
    static godot::String stat_number(double value);

    // --- the player preview -------------------------------------------------
    void build_preview();
    void update_preview(const godot::Rect2& rect);
    void apply_head_look();

    // --- HUD scale ------------------------------------------------------------
    double ui_scale() const;
    double centered_origin(double viewport_px, double panel_units) const;

    godot::Node* player_controller_ = nullptr;
    godot::Node* ui_scale_node_ = nullptr;
    godot::Ref<godot::Texture2D> inventory_texture_;
    godot::Ref<godot::Font> font_;
    int32_t selected_slot_ = -1;
    bool is_open_ = false;

    // The blur state the screen found on the overlay, put back when it closes: N can leave
    // the blur on in the world and the Shaders page can leave its own numbers on the row.
    bool blur_active_ = false;
    bool blur_before_enabled_ = false;
    double blur_before_amount_ = 0.2;
    double blur_before_radius_ = 1.8;

    godot::ColorRect* dim_ = nullptr;
    godot::ColorRect* vignette_ = nullptr;
    godot::ColorRect* shadow_ = nullptr;

    godot::SubViewport* preview_ = nullptr;
    godot::Ref<godot::ViewportTexture> preview_texture_;
    godot::Node3D* preview_model_ = nullptr;
    godot::Node3D* preview_head_ = nullptr;
    godot::Vector3 preview_head_base_;
    godot::Vector2 preview_mouse_;
    godot::Rect2 preview_rect_;

    int32_t hovered_slot_ = -1;
    int32_t held_block_id_ = 0;
    int32_t held_count_ = 0;
    godot::Ref<godot::Texture2D> hover_texture_;
    godot::Ref<godot::Texture2D> craft_hover_texture_;
    godot::Ref<godot::Texture2D> out_hover_texture_;

    // The crafting grid's own state: GUI-side, and it persists across open/close so items
    // placed in the grid are never lost, even with a full inventory.
    std::array<int32_t, VoxelEngine::inventory::kCraftCells> craft_ids_{};
    std::array<int32_t, VoxelEngine::inventory::kCraftCells> craft_counts_{};
    int32_t craft_result_id_ = 0;
    int32_t craft_result_count_ = 0;
    int32_t hovered_craft_ = -1;

    // The icons spent since the screen was last drawn, and the slot contents they were spent
    // from.
    godot::Ref<UIShatter> shards_;
    std::array<int32_t, VoxelEngine::inventory::kTotalSlots> seen_ids_{};
    std::array<int32_t, VoxelEngine::inventory::kTotalSlots> seen_counts_{};

    int32_t drag_button_ = -1;
    bool drag_shift_ = false;
    int32_t drag_last_slot_ = -1;
    int32_t drag_last_craft_ = -1;
};

#endif // FARLANDS_GODOT_BINDINGS_INVENTORY_HPP
