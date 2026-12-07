#ifndef FARLANDS_GODOT_BINDINGS_LIQUID_TEXTURE_LAB_HPP
#define FARLANDS_GODOT_BINDINGS_LIQUID_TEXTURE_LAB_HPP

#include <godot_cpp/classes/button.hpp>
#include <godot_cpp/classes/canvas_layer.hpp>
#include <godot_cpp/classes/color_picker_button.hpp>
#include <godot_cpp/classes/control.hpp>
#include <godot_cpp/classes/font.hpp>
#include <godot_cpp/classes/h_box_container.hpp>
#include <godot_cpp/classes/h_slider.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/classes/image_texture.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/classes/line_edit.hpp>
#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/option_button.hpp>
#include <godot_cpp/classes/script.hpp>
#include <godot_cpp/classes/texture_rect.hpp>
#include <godot_cpp/classes/v_box_container.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/color.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/string.hpp>
#include <godot_cpp/variant/vector2.hpp>

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

// The Liquid Texture Lab, native. Replaces scripts/liquid_texture_lab.gd.
//
// An authoring tool for procedural animated liquid textures, opened from the pause
// menu's Tools page and closed with Escape or its Close button. The strip itself is
// generated in C++ already (LiquidTextureGen over render/liquid_texture.hpp); this node
// is the panel around it: thirty setting rows, three previews (live, tiled 3x3 and the
// sheet as it will be saved), eight frame thumbnails, and the three ways a tuned strip
// leaves the tool — Save (a png plus a json sidecar), Live (frames pushed into the
// world's texture array layer), and Bind (saved under the liquid's own name, which is
// what LiquidAnimator reads on every launch).
//
// Four properties are load-bearing and must keep their names: `settings` is the whole
// setting dictionary (the generator's schema, one copy, on the C++ side), `_strip` and
// `_frames` are the generated image and its slices, and `_sliders`/`_checks`/`_thumbs`
// and the preview rects are read by probes/probe_liquid_lab.gd to hold the panel's
// structure. A native node reaches script probes only through bound properties, so the
// underscore-prefixed ones are bound as properties (read-only except where a probe
// writes them: `_frame`, `_name_edit`, `settings`).
//
// Two rules from the script are kept exactly, because both are visible in play:
//   * Playback wraps a looping strip from its last frame to index 1, not 0 — the last
//     frame IS the first frame's image, so showing index 0 again would hold that image
//     for two frame times (a hitch at the seam).
//   * Live cannot write a GPU-compressed layer, and nothing on the CPU can build a
//     matching compressed chain, so previewing flips texture compression off for as
//     long as something needs it and puts the user's setting back afterwards.
class LiquidTextureLab : public godot::Node {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) — GDCLASS macro generates operator=
    GDCLASS(LiquidTextureLab, godot::Node)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    LiquidTextureLab() = default;
    ~LiquidTextureLab() override = default;

    static void _bind_methods();

    void _ready() override;
    void _input(const godot::Ref<godot::InputEvent>& event) override;
    void _process(double delta) override;

    // --- the panel's public surface (ToolLoader's `open()`) ------------------
    void open();
    void show_lab();
    void hide_lab();

    // --- generation and playback -------------------------------------------
    void regenerate();
    void advance();
    void update_previews();
    void update_sheet();
    void update_thumbs();
    void slice_frames();
    void measure_flatness();
    void report_status();
    void apply_style(const godot::String& style_name);
    void cycle_style();
    void mark_dirty();
    void commit_seed();
    void set_ramp_stop(int32_t index, const godot::Color& color);
    void toggle_play();
    void refresh_play_button();

    // --- save, load, delete -------------------------------------------------
    bool save_strip();
    void load_selected();
    void delete_selected();
    void refresh_load_list(const godot::String& prefer_name = godot::String());
    void refresh_widgets();

    // --- live application to the world --------------------------------------
    [[nodiscard]] godot::String live_target() const;
    void set_live(bool value);
    [[nodiscard]] bool prepare_live_layer();
    void restore_compression();
    void push_frame();
    void set_owner_liquid(const godot::String& target);
    void bind_to_world();
    void set_world_animation(bool value);
    void report_world();
    void report_live_target();

    // --- properties (the script's own fields, and every probe's handles) ----
    godot::Dictionary get_settings() const { return settings_; }
    void set_settings(const godot::Dictionary& value) { settings_ = value; }
    [[nodiscard]] godot::Ref<godot::Image> get_strip_p() const { return strip_; }
    [[nodiscard]] godot::Array get_frames_p() const;
    godot::CanvasLayer* get_layer_p() const { return layer_; }
    godot::Dictionary get_sliders_p() const;
    godot::Dictionary get_checks_p() const;
    godot::Array get_ramp_buttons_p() const;
    godot::Array get_thumbs_p() const;
    godot::TextureRect* get_live_preview_p() const { return live_preview_; }
    godot::TextureRect* get_tiled_preview_p() const { return tiled_preview_; }
    godot::TextureRect* get_sheet_preview_p() const { return sheet_preview_; }
    godot::LineEdit* get_name_edit_p() const { return name_edit_; }
    void set_name_edit_p(godot::LineEdit* value) { name_edit_ = value; }
    godot::OptionButton* get_load_pick_p() const { return load_pick_; }
    godot::OptionButton* get_target_pick_p() const { return target_pick_; }
    godot::OptionButton* get_kernel_pick_p() const { return kernel_pick_; }
    godot::LineEdit* get_seed_edit_p() const { return seed_edit_; }
    godot::Button* get_play_button_p() const { return play_button_; }
    godot::Button* get_live_toggle_p() const { return live_toggle_; }
    godot::Button* get_world_toggle_p() const { return world_toggle_; }
    godot::Label* get_status_label_p() const { return status_; }
    godot::Label* get_live_label_p() const { return live_label_; }
    godot::Label* get_world_label_p() const { return world_label_; }
    [[nodiscard]] bool get_looped_p() const { return looped_; }
    [[nodiscard]] int32_t get_frame_p() const { return frame_; }
    void set_frame_p(int32_t value) { frame_ = value; }
    [[nodiscard]] bool is_open() const { return open_; }
    [[nodiscard]] bool is_live() const { return live_; }
    [[nodiscard]] bool is_playing() const { return playing_; }

private:
    // --- settings -----------------------------------------------------------
    void ensure_settings();
    void refresh_slider(const godot::String& key, bool is_int);
    void show_value(const godot::String& key, const godot::String& text);
    [[nodiscard]] double setting_number(const char* key, double fallback) const;
    [[nodiscard]] bool setting_flag(const char* key, bool fallback) const;

    // --- panel construction --------------------------------------------------
    void build_ui();
    void build_settings_column(godot::Control* body);
    void build_preview_column(godot::Control* body);
    void build_footer(godot::VBoxContainer* parent);
    void style_house_controls(godot::Node* node);
    void add_int_row(godot::Node* parent, const char* key, const char* label, double low,
                     double high, double step);
    void add_float_row(godot::Node* parent, const char* key, const char* label, double low,
                       double high, double step);
    void add_check_row(godot::Node* parent, const char* key, const char* label);
    void add_slider_row(godot::Node* parent, const char* key, const char* label, double low,
                        double high, double step);
    godot::HBoxContainer* row_shell(godot::Node* parent, const char* label);
    godot::Control* slider_stack(godot::HBoxContainer* row, const char* key);
    godot::Button* footer_button(godot::Node* parent, const godot::String& text,
                                 const godot::Callable& action);
    godot::TextureRect* make_preview_rect(double scale);
    godot::Control* make_preview_box(const godot::String& caption, godot::TextureRect* rect);
    godot::Label* make_label(const godot::String& text, double size, const godot::Color& color);
    void add_section(godot::Node* parent, const godot::String& text);

    // --- signal handlers (bound arguments follow the signal's own) ----------
    void on_slider_changed(double value, const godot::String& key);
    void on_check_toggled(bool pressed, const godot::String& key);
    void on_seed_submitted(const godot::String& text);
    void on_kernel_selected(int64_t index);
    void on_ramp_color(const godot::Color& color, int64_t index);
    void on_target_selected(int64_t index);
    void on_live_toggled(bool pressed);
    void on_world_toggled(bool pressed);
    void on_roll_pressed();
    void on_step_pressed();
    void on_regenerate_pressed();
    void on_reset_style_pressed();
    void on_save_pressed();
    void on_delete_pressed();
    void on_load_pressed();
    void on_bind_pressed();
    void on_close_pressed();

    // --- nodes the script reached by path -----------------------------------
    godot::Node* player() const;
    godot::Node* chunk_manager() const;
    godot::Node* animator() const;

    // --- images -------------------------------------------------------------
    godot::Ref<godot::ImageTexture> swap_texture(godot::Ref<godot::ImageTexture> texture,
                                                 const godot::Ref<godot::Image>& image);
    [[nodiscard]] godot::Ref<godot::Image> tile_image(const godot::Ref<godot::Image>& image,
                                                     int32_t times) const;
    [[nodiscard]] godot::Array ramp_byte(const godot::PackedFloat32Array& ramp,
                                         int32_t offset) const;
    [[nodiscard]] godot::Ref<godot::Image> frame_at(int32_t index) const;

    godot::Dictionary settings_;
    bool open_ = false;
    double scale_ = 1.0;
    bool refreshing_ = false;

    // The generated strip and its slices, plus whether its last frame repeats the first.
    godot::Ref<godot::Image> strip_;
    std::vector<godot::Ref<godot::Image>> frames_;
    bool looped_ = false;
    godot::Dictionary described_;
    double last_ms_ = 0.0;
    double flat_low_ = 0.0;
    double flat_high_ = 0.0;

    // Playback.
    int32_t frame_ = 0;
    double accum_ = 0.0;
    bool playing_ = true;
    bool dirty_ = true;
    double dirty_delay_ = 0.0;

    // Live: whether this panel owns a layer, and the compression flip it may have made.
    bool live_ = false;
    godot::String live_owner_;
    bool compression_flipped_ = false;
    bool compression_was_ = false;
    double world_report_ = 0.0;

    // Previews reuse their GPU textures: a 16x16 frame refilled every tick must not
    // allocate, and the 3x3 seam check is rebuilt only when the frame changes.
    godot::Ref<godot::ImageTexture> live_tex_;
    godot::Ref<godot::ImageTexture> tiled_tex_;
    godot::Ref<godot::ImageTexture> sheet_tex_;
    int32_t tiled_frame_ = -1;

    // The panel.
    godot::CanvasLayer* layer_ = nullptr;
    godot::Ref<godot::Font> font_;
    godot::Ref<godot::Script> ui_art_;
    godot::Label* status_ = nullptr;
    godot::LineEdit* name_edit_ = nullptr;
    godot::OptionButton* load_pick_ = nullptr;
    godot::Button* live_toggle_ = nullptr;
    godot::Button* play_button_ = nullptr;
    godot::OptionButton* target_pick_ = nullptr;
    godot::Label* live_label_ = nullptr;
    godot::Button* world_toggle_ = nullptr;
    godot::Label* world_label_ = nullptr;
    godot::TextureRect* live_preview_ = nullptr;
    godot::TextureRect* tiled_preview_ = nullptr;
    godot::TextureRect* sheet_preview_ = nullptr;
    std::vector<godot::TextureRect*> thumbs_;
    std::vector<godot::Ref<godot::ImageTexture>> thumb_textures_;
    std::vector<godot::ColorPickerButton*> ramp_buttons_;
    std::unordered_map<std::string, godot::HSlider*> sliders_;
    std::unordered_map<std::string, godot::Label*> value_labels_;
    std::unordered_map<std::string, godot::Button*> checks_;
    godot::Button* preset_button_ = nullptr;
    godot::OptionButton* kernel_pick_ = nullptr;
    godot::LineEdit* seed_edit_ = nullptr;
};

#endif // FARLANDS_GODOT_BINDINGS_LIQUID_TEXTURE_LAB_HPP
