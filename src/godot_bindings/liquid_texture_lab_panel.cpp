#include "godot_bindings/liquid_texture_lab.hpp"

#include "godot_bindings/liquid_texture_lab_internal.hpp"
#include "godot_bindings/ui_art.hpp"

#include <godot_cpp/classes/box_container.hpp>
#include <godot_cpp/classes/button.hpp>
#include <godot_cpp/classes/color_picker_button.hpp>
#include <godot_cpp/classes/control.hpp>
#include <godot_cpp/classes/grid_container.hpp>
#include <godot_cpp/classes/h_box_container.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/classes/line_edit.hpp>
#include <godot_cpp/classes/option_button.hpp>
#include <godot_cpp/classes/panel_container.hpp>
#include <godot_cpp/classes/style_box.hpp>
#include <godot_cpp/classes/texture_rect.hpp>
#include <godot_cpp/classes/v_box_container.hpp>
#include <godot_cpp/variant/utility_functions.hpp>
#include <godot_cpp/classes/texture2d.hpp>
#include <godot_cpp/classes/text_server.hpp>
#include <godot_cpp/core/class_db.hpp>

#include <cmath>
#include <cstdint>

using namespace godot;
namespace lab = VoxelEngine::liquid_lab;

namespace {
PanelContainer* make_framed_panel(const Color& tint, double content) {
    PanelContainer* panel = memnew(PanelContainer);
    panel->add_theme_stylebox_override("panel", UIArt::panel(1.0, tint, content));
    return panel;
}

// The previews take the width they are given: at a fixed 224 px they were two small
// squares in the corner of a mostly empty panel. `expand_mode` is what keeps the box's
// MINIMUM from being the texture's own size — a 16x512 sheet asked for 512 px of height
// and pushed the footer off the bottom of the window.
TextureRect* make_preview_rect(double scale) {
    TextureRect* rect = memnew(TextureRect);
    rect->set_custom_minimum_size(Vector2(140.0 * scale, 110.0 * scale));
    rect->set_h_size_flags(Control::SIZE_EXPAND_FILL);
    rect->set_v_size_flags(Control::SIZE_EXPAND_FILL);
    rect->set_expand_mode(TextureRect::EXPAND_IGNORE_SIZE);
    rect->set_stretch_mode(TextureRect::STRETCH_KEEP_ASPECT_CENTERED);
    rect->set_texture_filter(CanvasItem::TEXTURE_FILTER_NEAREST);
    return rect;
}
}  // namespace

void LiquidTextureLab::build_preview_column(Control* body) {
    VBoxContainer* column = memnew(VBoxContainer);
    column->add_theme_constant_override("separation", 9);
    column->set_h_size_flags(Control::SIZE_EXPAND_FILL);
    column->set_v_size_flags(Control::SIZE_EXPAND_FILL);
    // The previews take the wider share of the panel: the settings are two compact
    // columns and the textures are what the tool is being used to look at.
    column->set_stretch_ratio(1.5F);

    // The two preview rows share whatever height the panel has left, so the previews grow
    // with the window instead of sitting in a corner of it.
    PanelContainer* live_panel = make_framed_panel(Color(0.05, 0.06, 0.08, 0.9), 8.0);
    live_panel->set_v_size_flags(Control::SIZE_EXPAND_FILL);
    VBoxContainer* live_box = memnew(VBoxContainer);
    live_panel->add_child(live_box);
    HBoxContainer* live_row = memnew(HBoxContainer);
    live_row->add_theme_constant_override("separation", static_cast<int32_t>(5 * scale_));
    live_row->set_v_size_flags(Control::SIZE_EXPAND_FILL);
    // The live pair is what the tool is looked at through; the sheet below it is a
    // reference. Sharing the height evenly left both of them small squares in a wide panel.
    live_row->set_stretch_ratio(1.7F);
    live_box->add_child(live_row);

    live_preview_ = make_preview_rect(scale_);
    live_row->add_child(make_preview_box("LIVE", live_preview_));
    tiled_preview_ = make_preview_rect(scale_);
    live_row->add_child(make_preview_box("TILED 3x3 (seam check)", tiled_preview_));

    HBoxContainer* sheet_row = memnew(HBoxContainer);
    sheet_row->add_theme_constant_override("separation", static_cast<int32_t>(5 * scale_));
    sheet_row->set_v_size_flags(Control::SIZE_EXPAND_FILL);
    live_box->add_child(sheet_row);
    sheet_preview_ = make_preview_rect(scale_);
    sheet_row->add_child(make_preview_box("SHEET (what gets saved)", sheet_preview_));

    VBoxContainer* thumbs_box = memnew(VBoxContainer);
    thumbs_box->add_theme_constant_override("separation", static_cast<int32_t>(2 * scale_));
    thumbs_box->set_alignment(BoxContainer::ALIGNMENT_CENTER);
    sheet_row->add_child(thumbs_box);
    thumbs_box->add_child(make_label("FRAMES 0-7", 12.0, Color(0.85, 0.87, 0.9)));
    GridContainer* grid = memnew(GridContainer);
    grid->set_columns(4);
    grid->add_theme_constant_override("h_separation", static_cast<int32_t>(2 * scale_));
    grid->add_theme_constant_override("v_separation", static_cast<int32_t>(2 * scale_));
    thumbs_box->add_child(grid);
    for (int32_t index = 0; index < lab::kThumbnails; ++index) {
        TextureRect* thumb = memnew(TextureRect);
        thumb->set_custom_minimum_size(Vector2(32.0 * scale_, 32.0 * scale_));
        thumb->set_expand_mode(TextureRect::EXPAND_IGNORE_SIZE);
        thumb->set_stretch_mode(TextureRect::STRETCH_KEEP_ASPECT_CENTERED);
        thumb->set_texture_filter(CanvasItem::TEXTURE_FILTER_NEAREST);
        grid->add_child(thumb);
        thumbs_.push_back(thumb);
        thumb_textures_.push_back(Ref<ImageTexture>());
    }
    column->add_child(live_panel);

    status_ = make_label("", 12.0, Color(0.8, 0.9, 0.8));
    status_->set_autowrap_mode(TextServer::AUTOWRAP_WORD_SMART);
    column->add_child(status_);
    live_label_ = make_label("", 12.0, Color(0.95, 0.85, 0.6));
    column->add_child(live_label_);
    world_label_ = make_label("", 12.0, Color(0.6, 0.9, 0.7));
    column->add_child(world_label_);
    body->add_child(column);
}

TextureRect* LiquidTextureLab::make_preview_rect(double scale) {
    return ::make_preview_rect(scale);
}

Control* LiquidTextureLab::make_preview_box(const String& caption, TextureRect* rect) {
    VBoxContainer* box = memnew(VBoxContainer);
    box->add_theme_constant_override("separation", static_cast<int32_t>(1 * scale_));
    // Both preview boxes share the row, not just the row's minimum: without this they
    // stayed 400 px wide and the rest of the panel was a strip of nothing.
    box->set_h_size_flags(Control::SIZE_EXPAND_FILL);
    box->set_v_size_flags(Control::SIZE_EXPAND_FILL);
    box->add_child(make_label(caption, 11.0, Color(0.6, 0.75, 0.9)));
    box->add_child(rect);
    return box;
}

void LiquidTextureLab::build_footer(VBoxContainer* parent) {
    HBoxContainer* footer = memnew(HBoxContainer);
    footer->add_theme_constant_override("separation", 6);
    parent->add_child(footer);
    play_button_ = footer_button(footer, "Pause",
                                 callable_mp(this, &LiquidTextureLab::toggle_play));
    footer_button(footer, "Step", callable_mp(this, &LiquidTextureLab::on_step_pressed));
    footer_button(footer, "Regenerate",
                  callable_mp(this, &LiquidTextureLab::on_regenerate_pressed));
    footer_button(footer, "Reset style",
                  callable_mp(this, &LiquidTextureLab::on_reset_style_pressed));

    footer->add_child(make_label("Name", 11.0, Color(0.85, 0.87, 0.9)));
    name_edit_ = memnew(LineEdit);
    name_edit_->set_custom_minimum_size(Vector2(110.0, 0.0));
    if (font_.is_valid()) {
        name_edit_->add_theme_font_override("font", font_);
    }
    name_edit_->add_theme_font_size_override("font_size", 13);
    name_edit_->set_text("water_anim");
    footer->add_child(name_edit_);
    footer_button(footer, "Save", callable_mp(this, &LiquidTextureLab::on_save_pressed));
    footer_button(footer, "Delete", callable_mp(this, &LiquidTextureLab::on_delete_pressed));

    load_pick_ = memnew(OptionButton);
    if (font_.is_valid()) {
        load_pick_->add_theme_font_override("font", font_);
    }
    load_pick_->add_theme_font_size_override("font_size", 13);
    load_pick_->set_custom_minimum_size(Vector2(130.0, 0.0));
    footer->add_child(load_pick_);
    footer_button(footer, "Load", callable_mp(this, &LiquidTextureLab::on_load_pressed));

    footer->add_child(make_label("Live onto", 11.0, Color(0.85, 0.87, 0.9)));
    target_pick_ = memnew(OptionButton);
    if (font_.is_valid()) {
        target_pick_->add_theme_font_override("font", font_);
    }
    target_pick_->add_theme_font_size_override("font_size", 13);
    for (const char* const target : lab::kTargets) {
        target_pick_->add_item(target);
    }
    target_pick_->connect("item_selected",
                          callable_mp(this, &LiquidTextureLab::on_target_selected));
    footer->add_child(target_pick_);

    // Toggles rather than CheckButtons: a 16-px tick is a speck beside the house scale's
    // text, and the bevel's dimmed state is the interface's own way of showing a switch
    // that is on.
    live_toggle_ = memnew(Button);
    live_toggle_->set_toggle_mode(true);
    live_toggle_->set_text("Live");
    if (font_.is_valid()) {
        live_toggle_->add_theme_font_override("font", font_);
    }
    live_toggle_->connect("toggled", callable_mp(this, &LiquidTextureLab::on_live_toggled));
    footer->add_child(live_toggle_);
    footer_button(footer, "Bind to world",
                  callable_mp(this, &LiquidTextureLab::on_bind_pressed));

    world_toggle_ = memnew(Button);
    world_toggle_->set_toggle_mode(true);
    world_toggle_->set_text("World anim");
    if (font_.is_valid()) {
        world_toggle_->add_theme_font_override("font", font_);
    }
    world_toggle_->connect("toggled", callable_mp(this, &LiquidTextureLab::on_world_toggled));
    footer->add_child(world_toggle_);
    footer_button(footer, "Close", callable_mp(this, &LiquidTextureLab::on_close_pressed));
}

// --------------------------------------------------------------------------
// Signal handlers shared by the panel
// --------------------------------------------------------------------------

void LiquidTextureLab::on_slider_changed(double value, const String& key) {
    // `refresh_widgets` writes the settings into the widgets; a widget that answers back
    // would overwrite what it was just told (a slider clamps to its min the moment the
    // row's range is set, and that min was the whole strip: 4x4, one frame, no loop).
    if (refreshing_) {
        return;
    }
    // The tables say which rows are whole numbers; asking the slider's step would call
    // `Scroll rows` (-16..16, step 1) a float because its range runs negative.
    bool is_int = false;
    for (const lab::SliderRow& row : lab::kIntRows) {
        is_int = is_int || key == row.key;
    }
    for (const lab::SliderRow& row : lab::kRampRows) {
        is_int = is_int || key == row.key;
    }
    if (is_int) {
        settings_[key] = static_cast<int64_t>(std::round(value));
        show_value(key, String::num_int64(static_cast<int64_t>(std::round(value))));
    } else {
        settings_[key] = value;
        show_value(key, String::num(value, 3));
    }
    mark_dirty();
}

void LiquidTextureLab::on_check_toggled(bool pressed, const String& key) {
    if (refreshing_) {
        return;
    }
    settings_[key] = pressed;
    mark_dirty();
}

void LiquidTextureLab::on_seed_submitted(const String& text) {
    if (seed_edit_ != nullptr) {
        seed_edit_->set_text(text);
    }
    commit_seed();
}

void LiquidTextureLab::on_kernel_selected(int64_t index) {
    if (index < 0 || index >= 4) {
        return;
    }
    settings_["kernel"] = lab::kKernels[index];
    mark_dirty();
}

void LiquidTextureLab::on_ramp_color(const Color& color, int64_t index) {
    set_ramp_stop(static_cast<int32_t>(index), color);
}

void LiquidTextureLab::on_target_selected(int64_t index) {
    set_owner_liquid(live_ ? live_target() : String());
    report_live_target();
}

void LiquidTextureLab::on_live_toggled(bool pressed) {
    set_live(pressed);
}

void LiquidTextureLab::on_world_toggled(bool pressed) {
    set_world_animation(pressed);
}

void LiquidTextureLab::on_roll_pressed() {
    settings_["seed"] = static_cast<int64_t>(UtilityFunctions::randi() & 0x7fffffff);
    refresh_widgets();
    mark_dirty();
}

void LiquidTextureLab::on_step_pressed() {
    if (frames_.empty()) {
        return;
    }
    playing_ = false;
    advance();
    update_previews();
    refresh_play_button();
}

void LiquidTextureLab::on_regenerate_pressed() {
    dirty_delay_ = 0.0;
    regenerate();
}

void LiquidTextureLab::on_reset_style_pressed() {
    apply_style(settings_.has("style") ? static_cast<String>(settings_.get("style", "water"))
                                       : String("water"));
}

void LiquidTextureLab::on_save_pressed() {
    save_strip();
}

void LiquidTextureLab::on_delete_pressed() {
    delete_selected();
}

void LiquidTextureLab::on_load_pressed() {
    load_selected();
}

void LiquidTextureLab::on_bind_pressed() {
    bind_to_world();
}

void LiquidTextureLab::on_close_pressed() {
    hide_lab();
}
