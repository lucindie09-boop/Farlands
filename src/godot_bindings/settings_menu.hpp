#ifndef FARLANDS_GODOT_BINDINGS_SETTINGS_MENU_HPP
#define FARLANDS_GODOT_BINDINGS_SETTINGS_MENU_HPP

#include <godot_cpp/classes/control.hpp>
#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/callable.hpp>
#include <godot_cpp/variant/color.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_byte_array.hpp>
#include <godot_cpp/variant/packed_string_array.hpp>
#include <godot_cpp/variant/string.hpp>
#include <godot_cpp/variant/variant.hpp>
#include <godot_cpp/variant/vector2i.hpp>

namespace godot {
class ArrayMesh;
class Button;
class ColorPicker;
class ColorPickerButton;
class ColorRect;
class GridContainer;
class HBoxContainer;
class HSlider;
class Image;
class ImageTexture;
class Label;
class LineEdit;
class Node;
class Panel;
class PanelContainer;
class ScrollContainer;
class StyleBoxFlat;
class StyleBoxTexture;
class SubViewportContainer;
class Theme;
class Theme;
class Timer;
class VBoxContainer;
}  // namespace godot

// The pause menu, native. Replaces scripts/settings_menu.gd.
//
// One screen that builds its own pages: a pause column, the card settings page
// (six areas, one card each), the tools page, one page per screen shader, the
// controls page, the two makers with their galleries, and the shared code
// export/import every page carries. The class is split across
// `settings_menu_<topic>.cpp` by responsibility, because no C++ file may pass
// 500 lines; this header is the one list of everything they share.
//
// The pages are built on demand (`_build_page`) and cached in `pages_`; the
// menu is the only writer of settings.cfg and the only reader of the autoloads'
// state, so the same save/load path serves the pause page and the title screen.
class SettingsMenu : public godot::Control {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) — GDCLASS macro generates operator=
    GDCLASS(SettingsMenu, godot::Control)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    // --- Metrics, in interface units: one unit is ui_scale() screen pixels ---
    static constexpr double kUnitFont = 8.0, kUnitButtonW = 200.0, kUnitButtonH = 20.0;
    static constexpr double kUnitOptionW = 150.0, kUnitUndoW = 20.0, kUnitHeadingIconW = 10.0;
    static constexpr double kUnitResetW = 60.0, kUnitRowGap = 2.0, kUnitHeadingH = 24.0;
    static constexpr double kUnitGap = 4.0, kUnitColGap = 8.0, kUnitMargin = 8.0;
    static constexpr double kUnitPaneGrow = 4.0, kUnitBarH = 20.0, kUnitBoxPad = 4.0;
    static constexpr double kUnitScrollbarW = 6.0, kUnitCardLabelW = 120.0;
    static constexpr double kUnitCardValueW = 48.0, kUnitCardBorder = 1.0;
    static constexpr double kUnitPaneFade = 12.0, kUnitSectionShadowBlur = 10.0;
    static constexpr double kUnitSectionShadowOffset = 2.0, kUnitSectionShadowCorner = 6.0;
    static constexpr double kUnitSectionGap = 24.0, kSectionShadowAlpha = 0.3375;
    static constexpr double kPanelBlurStrength = 0.6, kPanelBlurOffset = 1.4;
    static constexpr double kPanelDimAlpha = 0.35, kPanelVignetteStart = 0.62;
    static constexpr double kPanelVignetteAlpha = 0.30, kDependentAlpha = 0.55;
    static constexpr double kTitlePulseLow = 0.35, kTitlePulseHz = 0.5;
    static constexpr double kFarRingBlocks = 256.0;

    // Where the menu finds its subjects. Every page reads the world through
    // these, so a probe's fixture only has to provide the nodes it exercises.
    static constexpr const char* kPlayerPath = "/root/Main/Player";
    static constexpr const char* kChunkManagerPath = "/root/Main/ChunkManager";
    static constexpr const char* kCrosshairPath = "/root/Main/HUD/Crosshair";
    static constexpr const char* kFpsCounterPath = "/root/Main/HUD/FPSCounter";
    static constexpr const char* kBlockOutlinePath = "/root/Main/BlockOutline";
    static constexpr const char* kGodraysPath = "/root/Main/HUD/GodRaysOverlay";
    static constexpr const char* kCloudLayerPath = "/root/Main/CloudLayer";
    static constexpr const char* kShaderOverlayPath = "/root/Main/HUD/ShaderOverlay";
    static constexpr const char* kUiScalePath = "/root/UIScale";
    static constexpr const char* kPreviewEnv = "FARLANDS_SETTINGS_RAIL";
    static constexpr const char* kSettingsPath = "user://settings.cfg";
    static constexpr const char* kPanelBlurId = "blur";

    SettingsMenu();
    ~SettingsMenu() override = default;

    static void _bind_methods();

    void _ready() override;
    void _exit_tree() override;
    void _process(double delta) override;
    void _input(const godot::Ref<godot::InputEvent>& event) override;

    // --- The screen itself ---------------------------------------------------
    bool get_is_open() const { return is_open_; }
    void set_is_open(bool value) { is_open_ = value; }
    godot::String get_current_page() const { return current_page_; }
    void set_current_page(const godot::String& value) { current_page_ = value; }
    godot::Dictionary get_pages() const { return pages_; }

    void open();
    void close();
    void blur_begin();
    void blur_end();
    void open_tools_page();
    void show_page(const godot::String& page_name);
    void add_page(const godot::String& page_name, godot::Control* page);
    void invalidate_pages();
    void build_page(const godot::String& page_name);
    void build_shader_pages();
    bool preview_page() const;
    godot::String back_page_for(const godot::String& page) const;
    double ui_scale() const;
    void pulse_shader_titles();

    // --- Persistence ---------------------------------------------------------
    void schedule_save();
    void save_settings();
    void load_settings();
    void apply_fps_counter_interval();
    double global_scale() const;
    void set_global_scale(double value);

    // --- Pause, tools and shader pages ---------------------------------------
    godot::Control* build_pause_page();
    godot::Array settings_areas();
    godot::Control* build_settings_page();
    godot::Control* build_card_settings_page();
    godot::Control* build_tools_page();
    void spawn_mob(const godot::String& mob);
    void open_liquid_lab();
    godot::Control* build_shaders_page(const godot::Array& syncs);
    godot::Array shader_kinds();
    godot::String shader_kind_name(const godot::Dictionary& kind);
    godot::Control* build_shader_page(const godot::Dictionary& definition, const godot::Array& syncs);
    godot::Array shader_definitions();
    godot::Array shader_switch(const godot::Dictionary& definition, const godot::Array& syncs, double width);
    void note_panel_blur_switch(const godot::String& id, bool on);
    godot::Array build_shader_rows(const godot::Array& syncs, const godot::String& kind);
    godot::Dictionary shader_codec(const godot::Array& syncs, godot::Label* hint);
    godot::Array build_shader_param_rows(const godot::Dictionary& definition, const godot::Array& syncs);

    // --- Sections: the shared row/heading containers -------------------------
    godot::Array category(const godot::String& title, const godot::Array& grouped,
                          const godot::String& blurb = godot::String());
    godot::Array interleave(const godot::Array& left, const godot::Array& right);

    // --- The settings pages' section lists -----------------------------------
    godot::Control* build_controls_page();
    godot::Array build_general_sections();
    godot::Array build_crosshair_sections();
    godot::Array crosshair_rows(const godot::Dictionary& controls, const godot::Array& pairs);
    void reset_crosshair_field(const godot::String& field, const godot::Dictionary& controls);
    godot::Array build_block_outline_sections();
    godot::Array block_outline_rows(const godot::Dictionary& controls, const godot::Array& pairs);
    void reset_block_outline_field(const godot::String& field, const godot::Dictionary& controls);
    godot::Variant block_outline_val(const godot::String& field);
    void block_outline_set(const godot::String& field, const godot::Variant& value);
    godot::Variant crosshair_val(const godot::String& field);
    void cross_set(const godot::String& field, const godot::Variant& value);

    // --- Widgets -------------------------------------------------------------
    godot::Control* make_spin(double value, double min_value, double max_value, double step,
                              const godot::String& field);
    godot::Control* make_spin_outline(double value, double min_value, double max_value, double step,
                                      const godot::String& field);
    static int32_t snap_lod_spacing(int32_t blocks);
    godot::Control* make_slider(double value, double min_value, double max_value, double step,
                                const godot::Callable& setter, const godot::String& suffix = godot::String());
    void style_slider_thumb(godot::HSlider* slider);
    godot::Ref<godot::StyleBoxTexture> slider_track_style();
    godot::Ref<godot::Texture2D> scaled_thumb_tex(double tint = 1.0);
    static godot::String format_slider_value(double value, double step);
    godot::ColorPickerButton* make_color(const godot::String& field, const godot::Color& value);
    godot::ColorPickerButton* make_color_outline(const godot::String& field, const godot::Color& value);
    void add_color_caption(godot::ColorPickerButton* picker);
    godot::Button* make_toggle(const godot::String& field, bool value);
    godot::Button* make_toggle_outline(const godot::String& field, bool value);
    godot::Control* tag_needs(godot::Control* control, const godot::Array& needs);
    void repaint_needs(const godot::Dictionary& controls, const godot::Callable& read);
    void wire_needs(const godot::Dictionary& controls, const godot::Callable& read);
    void cross_refresh_controls(const godot::Dictionary& controls);
    void block_outline_refresh_controls(const godot::Dictionary& controls);
    godot::Label* make_title(const godot::String& text);
    godot::Button* make_button(const godot::String& text, double width = kUnitButtonW);
    godot::Button* make_widget_button(const godot::String& text, double width = kUnitButtonW);
    void style_button(godot::Button* button, double width);
    godot::Button* make_undo_button();
    godot::Button* make_icon_button(const godot::Ref<godot::Texture2D>& texture,
                                   double width = kUnitUndoW);
    void style_icon_button(godot::Button* button, const godot::Ref<godot::Texture2D>& texture,
                           double width = kUnitUndoW);
    void row_label(godot::Control* control, const godot::String& text);
    void row_value(godot::Control* control, const godot::String& value);
    godot::Label* make_hint_label(double u);
    static void set_hint_text(godot::Label* hint, const godot::String& text);
    static double maker_row_top(int32_t row, double s);
    static double maker_slot(int32_t row, double s);
    void expire_hint(godot::Label* hint);
    godot::Ref<godot::StyleBoxFlat> flat_style(const godot::Color& color, double radius = 0.0);
    godot::Ref<godot::StyleBoxFlat> card_style(double u);

    // --- Rows, cards and headings -------------------------------------------
    godot::HBoxContainer* make_heading_row(const godot::Array& section, bool is_category,
                                           const godot::Dictionary& codec, double grid_w, double u,
                                           bool across = false);
    godot::VBoxContainer* make_area_card(godot::VBoxContainer* body, const godot::Array& section,
                                         bool is_category, const godot::Dictionary& codec,
                                         double grid_w, double u);
    godot::Label* make_card_blurb(const godot::String& text, double grid_w, double u);
    godot::HBoxContainer* make_card_row(const godot::Array& row, double option_w, double reset_w,
                                        double row_gap, double u);
    void split_row_control(godot::Control* control, const godot::String& label_text);
    void split_slider_box(godot::Control* box);
    godot::Label* page_title(godot::Control* page);
    godot::Control* make_row_cell(const godot::Array& row, double cell_w, double reset_w,
                                  double row_gap, double option_w, double u);
    godot::Control* make_span_row(const godot::Array& row, double grid_w, double u);
    void apply_row_label(godot::Control* control, const godot::String& label);
    godot::Control* make_section_gap(double u);

    // --- The scrolling page frame -------------------------------------------
    godot::Control* build_scrolling_page(const godot::String& title_text, const godot::Array& sections,
                                         const godot::Array& actions, double option_w = kUnitOptionW,
                                         int32_t columns = 2,
                                         const godot::Color& content_bg = godot::Color(0.05F, 0.06F, 0.08F, 0.75F),
                                         bool cards = false, bool jumps = false);
    godot::Ref<godot::ImageTexture> pane_fade_texture(godot::Vector2i pane_px, double fade,
                                                     int32_t bar_from);
    godot::Control* build_section_jumps(godot::Control* page, godot::Panel* box,
                                        godot::ScrollContainer* scroll, godot::VBoxContainer* body,
                                        const godot::Array& targets, double left, double top,
                                        double width, double height, double u);
    void mark_active_section(godot::Control* row, double u, const godot::Array& pending);
    void build_search_bar(godot::Control* page, godot::Panel* box, godot::VBoxContainer* body,
                         godot::Control* jump_col, double top, double u);
    void apply_search(godot::Panel* box, godot::VBoxContainer* body, const godot::String& needle);
    static int32_t visible_search_rows(godot::Node* node);
    static void filter_page_rows(godot::Node* node, const godot::String& needle);
    static void tag_search_text(godot::Control* node, const godot::Array& row);
    void jump_to_section(godot::ScrollContainer* scroll, godot::Control* anchor, double u);
    void build_section_shadows(godot::Control* parent, godot::Panel* box, godot::ScrollContainer* scroll,
                               godot::VBoxContainer* body, const godot::Array& spans, double u);
    void place_section_shadows(const godot::Array& entries, godot::Panel* box,
                               const godot::Array& pending, double u);

    // --- Sky, lighting and render sections ----------------------------------
    godot::Color cloud_day_color();
    godot::Color cloud_night_color();
    void set_cloud_day_color(const godot::Color& color);
    void set_cloud_night_color(const godot::Color& color);
    int32_t cloud_layers_value();
    double cloud_spacing_value();
    void set_cloud_layers(int32_t value);
    void set_cloud_layer_spacing(double value);
    void sync_sky_visuals();
    godot::Array build_sky_sections();
    godot::Array build_lighting_sections();
    godot::Array build_render_sections();

    // --- Controls (key rebinding) -------------------------------------------
    godot::Array build_controls_sections();
    void set_controls_hint(const godot::String& text);
    void reset_all_controls();
    void set_binding_label(godot::Button* button, const godot::String& action_name);
    static godot::String binding_text(const godot::String& action_name);
    static godot::String event_label(const godot::Ref<godot::InputEvent>& event);
    void reset_control(const godot::String& action_name);
    void finish_capture(const godot::Ref<godot::InputEvent>& new_event);
    static godot::String friendly_action(const godot::String& action_name);
    godot::String conflicting_action(const godot::String& current_action,
                                     const godot::Ref<godot::InputEvent>& new_event);
    godot::String binding_label(const godot::Ref<godot::InputEvent>& event);
    bool capture_binding(const godot::Ref<godot::InputEvent>& event);
    static godot::Array serialize_action_events(const godot::String& action_name);
    static void apply_action_events(const godot::String& action_name, const godot::Array& data);

    // --- The skin and block makers ------------------------------------------
    godot::Control* build_skin_maker_page();
    godot::Control* build_block_maker_page();
    static godot::String sanitize_block_name(const godot::String& raw);
    static void save_block_sidecar(const godot::String& block_name, double noise);
    static double load_block_sidecar(const godot::String& block_name);
    void apply_block_palette();
    static godot::String sanitize_skin_name(const godot::String& raw);
    static void save_skin_sidecar(const godot::String& skin_name, double noise);
    static double load_skin_sidecar(const godot::String& skin_name);
    static godot::Array list_saved_skins();
    void open_skin_gallery();
    void close_skin_gallery();
    void refresh_skin_gallery();
    void spin_gallery_models();
    godot::VBoxContainer* make_skin_card(double s, const godot::String& skin_name);
    godot::SubViewportContainer* make_gallery_model_view(double s, const godot::String& skin_name);
    static void apply_skin_textures(godot::Node* model, const godot::String& png_path);
    static godot::Ref<godot::Image> make_gallery_noise_map();
    static godot::Ref<godot::Image> make_block_noise_map();
    void load_named_skin(const godot::String& skin_name);
    void delete_named_skin(const godot::String& skin_name);
    godot::Control* build_skin_gallery(double s);
    void open_block_gallery();
    void close_block_gallery();
    void refresh_block_gallery();
    static godot::PackedStringArray list_saved_blocks();
    godot::VBoxContainer* make_block_card(double s, const godot::String& block_name);
    godot::SubViewportContainer* make_block_gallery_view(double s, const godot::String& block_name);
    static godot::Ref<godot::ArrayMesh> build_cube_mesh();
    void load_named_block(const godot::String& block_name);
    void delete_named_block(const godot::String& block_name);
    godot::Control* build_block_gallery(double s);
    void apply_skin_palette();
    void style_skin_button(godot::Button* button, const godot::Color& fg, bool dark);
    godot::Ref<godot::Theme> make_picker_theme(double s, bool dark);
    void tint_picker_internals(godot::Node* node, const godot::Color& fg, const godot::Color& hover);

    // --- Share codes ---------------------------------------------------------
    godot::String export_crosshair_code();
    bool import_crosshair_code(const godot::String& code);
    godot::String export_block_outline_code();
    bool import_block_outline_code(const godot::String& code);
    void export_section_code(const godot::Dictionary& codec);
    void import_section_code(const godot::Dictionary& codec);
    void section_message(const godot::Dictionary& codec, const godot::String& text);
    godot::PackedByteArray decode_section_code(const godot::String& code, const godot::String& prefix,
                                               int32_t payload_size, int32_t max_version = 1);
    godot::String export_general_code();
    bool import_general_code(const godot::String& code);
    godot::String export_lighting_code();
    bool import_lighting_code(const godot::String& code);
    godot::String export_render_code();
    bool import_render_code(const godot::String& code);
    static int32_t shader_code_size();
    static double shader_param_scale(const godot::Dictionary& param);
    godot::String export_shaders_code();
    bool import_shaders_code(const godot::String& code);
    static godot::PackedByteArray pack_float16(double value, double min_val, double max_val,
                                               double scale_factor);
    static double unpack_float16(const godot::PackedByteArray& data, int32_t index, double min_val,
                                 double max_val, double scale_factor);
    static godot::PackedByteArray pack_color32(const godot::Color& color);
    static godot::Color unpack_color32(const godot::PackedByteArray& data, int32_t index);
    static godot::String format_cs_code(const godot::String& prefix, const godot::String& encoded);
    static godot::String base32_encode(const godot::PackedByteArray& data);
    static godot::PackedByteArray base32_decode(const godot::String& encoded);

private:
    // The world the menu reads and writes. Looked up on first use rather than
    // cached in `_ready`, so a page built before the world is in place still works.
    godot::Node* player_controller() const;
    godot::Node* chunk_manager() const;
    godot::Node* crosshair_node() const;
    godot::Node* fps_counter_node() const;
    godot::Node* block_outline_node() const;
    godot::Node* godrays_node() const;
    godot::Node* cloud_layer_node() const;
    godot::Node* shader_overlay_node() const;
    static godot::Node* find(const char* path);

    bool is_open_ = false;
    godot::String current_page_ = "pause";

    godot::ColorRect* bg_ = nullptr;
    godot::ColorRect* vignette_ = nullptr;
    // The blur state the menu found on the overlay, put back when it closes.
    bool blur_active_ = false;
    bool blur_before_enabled_ = false;
    double blur_before_amount_ = 0.2;
    double blur_before_radius_ = 1.8;
    godot::Dictionary pages_;
    godot::Array shader_syncs_;
    godot::Dictionary shader_page_titles_;
    godot::Array sky_visual_syncs_;
    double title_pulse_ = 0.0;

    double default_gui_scale_ = 2.0;
    godot::Color default_day_sky_{1, 1, 1, 1};
    godot::Color default_night_sky_{0, 0, 0, 1};
    godot::Color default_day_zenith_{0.06, 0.20, 0.85, 1.0};
    godot::Color default_night_zenith_{0.001, 0.004, 0.015, 1.0};
    godot::Color default_day_horizon_{0.1490196, 0.3215686, 0.6509804, 1.0};
    godot::Color default_night_horizon_{0.0, 0.0, 0.0, 1.0};
    godot::Color default_day_cloud_{1.0, 1.0, 1.0, 1.0};
    godot::Color default_night_cloud_{0.0, 0.0, 0.0, 1.0};
    int32_t default_cloud_layers_ = 3;
    double default_cloud_spacing_ = 256.0;
    int32_t default_render_distance_ = 32;
    int32_t default_lod_distance_ = 0;
    double default_lod_detail_ = 0.5;
    int32_t default_far_lod_distance_ = 16;
    double default_far_lod_detail_ = 0.25;
    bool default_lod_grid_enabled_ = false;
    int32_t default_lod_grid_spacing_ = 32;
    int32_t default_lod_grid_outer_ = 0;
    double default_contrast_ = 1.0;
    double default_saturation_ = 1.0;
    godot::Color default_ao_color_{0, 0, 0, 1};
    double default_ao_strength_ = 1.0;
    godot::Color default_darkness_color_{0, 0, 0, 1};
    bool default_smooth_lighting_ = false;
    int32_t default_fog_mode_ = 3;
    bool default_godrays_ = true;
    int32_t default_godrays_quality_ = 100;
    bool default_mipmaps_enabled_ = true;
    double default_mipmap_bias_ = 0.1;
    bool default_textures_enabled_ = true;
    bool default_compression_enabled_ = false;
    int32_t default_fps_cap_ = 0;
    double default_fps_counter_interval_ = 0.25;
    int32_t default_msaa_3d_ = 0;

    // The skin maker.
    bool skin_dark_mode_ = false;
    godot::ColorRect* skin_bg_ = nullptr;
    godot::Label* skin_title_ = nullptr;
    godot::Label* skin_hex_ = nullptr;
    godot::Label* skin_hint_ = nullptr;
    godot::ColorPicker* skin_picker_ = nullptr;
    godot::Control* skin_preview_ = nullptr;
    godot::Button* skin_toggle_ = nullptr;
    godot::Button* skin_uv_toggle_ = nullptr;
    godot::Button* skin_undo_btn_ = nullptr;
    godot::Button* skin_tool_btn_ = nullptr;
    godot::LineEdit* skin_name_edit_ = nullptr;
    godot::Button* skin_save_btn_ = nullptr;
    godot::Button* skin_load_btn_ = nullptr;
    godot::Label* skin_noise_label_ = nullptr;
    godot::HSlider* skin_noise_slider_ = nullptr;
    godot::Label* skin_noise_value_ = nullptr;
    double skin_noise_ = 0.0;
    godot::Control* skin_gallery_ = nullptr;
    godot::GridContainer* skin_gallery_grid_ = nullptr;
    godot::Timer* skin_gallery_timer_ = nullptr;
    godot::Array skin_gallery_spins_;

    // The block maker.
    godot::ColorRect* block_bg_ = nullptr;
    godot::Label* block_title_ = nullptr;
    godot::Label* block_hex_ = nullptr;
    godot::Label* block_hint_ = nullptr;
    godot::ColorPicker* block_picker_ = nullptr;
    godot::Control* block_preview_ = nullptr;
    godot::Button* block_undo_btn_ = nullptr;
    godot::Button* block_tool_btn_ = nullptr;
    godot::LineEdit* block_name_edit_ = nullptr;
    godot::Button* block_save_btn_ = nullptr;
    godot::Button* block_load_btn_ = nullptr;
    godot::Button* block_dark_toggle_ = nullptr;
    godot::Button* block_uv_toggle_ = nullptr;
    godot::Control* block_gallery_ = nullptr;
    godot::GridContainer* block_gallery_grid_ = nullptr;
    godot::Timer* block_gallery_timer_ = nullptr;
    godot::Array block_gallery_spins_;
    godot::String block_tool_ = "DRAW";
    godot::Color block_color_{1, 1, 1, 1};
    godot::Label* block_noise_label_ = nullptr;
    godot::HSlider* block_noise_slider_ = nullptr;
    godot::Label* block_noise_value_ = nullptr;
    double block_noise_ = 0.0;

    // The controls page.
    godot::Dictionary controls_defaults_;
    godot::Dictionary control_buttons_;
    godot::String capturing_action_;
    godot::Label* controls_hint_ = nullptr;

    // Every reset target the settings file stores.
    godot::Dictionary block_outline_defaults_;
    godot::Dictionary crosshair_defaults_;

    godot::Timer* save_timer_ = nullptr;
    int32_t fps_cap_ = 0;
    double fps_counter_interval_ = 0.25;

    // Each page file declares its own callbacks here, rather than in this list:
    // a page's lambda in the script becomes a named member bound with
    // `callable_mp(...).bind(...)`, and the file that owns it owns the name too.
#include "godot_bindings/settings_menu_dev_core.inc"
#include "godot_bindings/settings_menu_dev_widgets.inc"
#include "godot_bindings/settings_menu_dev_frame.inc"
#include "godot_bindings/settings_menu_dev_pages.inc"
#include "godot_bindings/settings_menu_dev_graphics.inc"
#include "godot_bindings/settings_menu_dev_maker.inc"
#include "godot_bindings/settings_menu_dev_codec.inc"
};

#endif  // FARLANDS_GODOT_BINDINGS_SETTINGS_MENU_HPP
