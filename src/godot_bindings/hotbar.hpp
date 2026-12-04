#ifndef FARLANDS_GODOT_BINDINGS_HOTBAR_HPP
#define FARLANDS_GODOT_BINDINGS_HOTBAR_HPP

#include "godot_bindings/hotbar_internal.hpp"

#include <godot_cpp/classes/control.hpp>
#include <godot_cpp/classes/font.hpp>
#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/classes/script.hpp>
#include <godot_cpp/classes/texture2d.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/color.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>
#include <godot_cpp/variant/rect2.hpp>
#include <godot_cpp/variant/string.hpp>
#include <godot_cpp/variant/vector2.hpp>

#include <array>
#include <cstdint>

// The native HUD hotbar (ported from scripts/hotbar.gd, now deleted).
//
// The public surface is the script's: `hotbar_texture` and the state properties
// probes read, `_drop_selected`, `_slot_icon_rect`, `_panel_rect`,
// `_announce_selection` (the real calls the scene and probes make), and `step`
// because a native `_process` is not callable by name from GDScript.
//
// The shatter and whole-icon throw are still the two GDScript RefCounted helpers
// the script used (`ui_shatter.gd`, `ui_icon_throw.gd`): they are handed the same
// pixels, rects and CanvasItem, so their output is unchanged. BlockIconArt and
// ItemNames are called as the same static scripts for the same reason. What this
// node owns is the per-frame redraw gate, the inventory reads, the input, and
// the bar's own drawing.
class PlayerController;

class Hotbar : public godot::Control {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) — GDCLASS macro generates operator=
    GDCLASS(Hotbar, godot::Control)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    Hotbar();
    ~Hotbar() override = default;

    static void _bind_methods();

    void _ready() override;
    void _process(double delta) override;
    void _input(const godot::Ref<godot::InputEvent>& event) override;
    void _draw() override;

    // The frame body, bound for probes because a native `_process` cannot be
    // called by name from GDScript.
    void step(double delta) { _process(delta); }
    void handle_input(const godot::Ref<godot::InputEvent>& event) { _input(event); }

    godot::Node* get_player_controller() const { return player_controller_; }
    void set_player_controller(godot::Node* player);
    godot::Ref<godot::Texture2D> get_hotbar_texture() const { return hotbar_texture_; }
    void set_hotbar_texture(const godot::Ref<godot::Texture2D>& texture);
    godot::Ref<godot::RefCounted> get_shards() const { return shards_; }
    godot::Ref<godot::RefCounted> get_thrown() const { return thrown_; }

    // Probe surface: the script's own state fields.
    godot::String get_name_text() const { return name_text_; }
    double get_name_time() const { return name_time_; }
    void set_name_time(double value) { name_time_ = value; }
    int get_last_selected() const { return last_selected_; }
    godot::Array get_last_ids() const;
    godot::Array get_last_counts() const;
    godot::PackedFloat32Array get_slot_pop() const { return slot_pop_; }
    double get_name_font_units() const { return HotbarDetail::kNameFontUnits; }

    void drop_selected(bool all);
    godot::Rect2 slot_icon_rect(int32_t slot, double ui_scale);
    godot::Rect2 panel_rect(double ui_scale);
    godot::Rect2 slot_rect(int32_t slot, double ui_scale);
    void announce_selection(int32_t slot);
    double name_alpha() const;
    bool needs_redraw();
    void on_item_swapped(int32_t slot);

private:
    void build_fill_highlight_texture();
    static bool is_fill_pixel(const godot::Color& pixel, const godot::Color& base,
                              double tolerance);
    bool needs_redraw_body();
    void spend_icon(int32_t slot, int32_t block_id);
    void throw_icon(int32_t slot, int32_t block_id);
    godot::Node* find_dropped_items();
    double ui_scale() const;
    int32_t selected_slot() const;
    int32_t slot_block_id(int32_t slot) const;
    int32_t slot_count(int32_t slot) const;
    bool inventory_open() const;
    bool chat_open() const;
    bool settings_open() const;
    void select_slot(int32_t slot);
    void write_slot(int32_t slot, int32_t block_id, int32_t count);
    void draw_held_name(double ui_scale);
    void draw_custom_hotbar();
    void draw_item_count(const godot::String& count_text, double right_x, double bottom_y,
                         double slot_size);
    godot::Color get_block_color(int32_t block_id);
    godot::Ref<godot::Texture2D> block_icon_texture(int32_t block_id);
    godot::Rect2 block_icon_rect(const godot::Rect2& slot, double ui_scale);
    bool advance_shards(double delta);
    bool advance_thrown(double delta);
    void draw_shards();
    void draw_thrown();

    godot::Node* player_controller_ = nullptr;
    PlayerController* player_native_ = nullptr;
    godot::Node* items_ = nullptr;
    godot::Node* ui_scale_node_ = nullptr;

    godot::Ref<godot::Texture2D> hotbar_texture_;
    godot::Ref<godot::Texture2D> highlight_texture_;
    godot::Ref<godot::Font> font_;
    godot::Ref<godot::Script> item_names_script_;
    godot::Ref<godot::Script> ui_shatter_script_;
    godot::Ref<godot::Script> ui_icon_throw_script_;
    godot::Ref<godot::Script> block_icon_script_;
    godot::Ref<godot::RefCounted> shards_;
    godot::Ref<godot::RefCounted> thrown_;

    std::array<int32_t, HotbarDetail::kHotbarSize> last_ids_{};
    std::array<int32_t, HotbarDetail::kHotbarSize> last_counts_{};
    int32_t state_swap_slot_ = -1;
    int32_t last_selected_ = -1;
    double last_ui_scale_ = -1.0;
    godot::Vector2 last_size_ = godot::Vector2();
    godot::Dictionary thrown_out_;
    godot::PackedFloat32Array slot_pop_;
    godot::String name_text_;
    double name_time_ = 0.0;
};

#endif  // FARLANDS_GODOT_BINDINGS_HOTBAR_HPP
