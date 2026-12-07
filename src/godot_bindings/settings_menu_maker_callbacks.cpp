// The maker pages' callbacks, and the two gallery-entry helpers that belong to
// them: every lambda the script attached to a maker control or a gallery card is
// one member here, so the pages stay layout and the behaviour stays findable.

#include "godot_bindings/settings_menu.hpp"

#include "godot_bindings/block_preview.hpp"
#include "godot_bindings/settings_menu_internal.hpp"
#include "godot_bindings/skin_preview.hpp"

#include <godot_cpp/classes/button.hpp>
#include <godot_cpp/classes/control.hpp>
#include <godot_cpp/classes/dir_access.hpp>
#include <godot_cpp/classes/h_slider.hpp>
#include <godot_cpp/classes/label.hpp>
#include <godot_cpp/classes/line_edit.hpp>
#include <godot_cpp/classes/project_settings.hpp>
#include <godot_cpp/core/object.hpp>

using namespace godot;

// --- The skin page's callbacks -------------------------------------------------

void SettingsMenu::on_skin_color(const Color& color) {
    if (skin_hex_ != nullptr) {
        skin_hex_->set_text(String("#") + color.to_html(false));
    }
    SkinPreview* preview = Object::cast_to<SkinPreview>(skin_preview_);
    if (preview != nullptr) {
        preview->set_paint_color(color);
    }
}

void SettingsMenu::on_skin_dark_mode() {
    skin_dark_mode_ = !skin_dark_mode_;
    apply_skin_palette();
    schedule_save();
}

void SettingsMenu::on_skin_uv_overlay() {
    SkinPreview* preview = Object::cast_to<SkinPreview>(skin_preview_);
    if (preview != nullptr && skin_uv_toggle_ != nullptr) {
        preview->set_uv_overlay(skin_uv_toggle_->is_pressed());
    }
}

void SettingsMenu::on_skin_undo() {
    SkinPreview* preview = Object::cast_to<SkinPreview>(skin_preview_);
    if (preview != nullptr) {
        preview->undo_last();
    }
}

void SettingsMenu::on_skin_undo_state(bool has_undo) {
    if (skin_undo_btn_ != nullptr) {
        skin_undo_btn_->set_disabled(!has_undo);
    }
}

void SettingsMenu::on_skin_tool() {
    // One button cycling the three tools, so a page built for a canvas keeps its
    // tools in one place instead of three buttons that are two-thirds dead.
    static const char* const tools[] = {"DRAW", "FILL", "BOX"};
    const int32_t count = 3;
    String current = skin_tool_btn_ != nullptr ? skin_tool_btn_->get_text() : String("DRAW");
    int32_t index = 0;
    for (int32_t i = 0; i < count; ++i) {
        if (current == tools[i]) {
            index = i;
        }
    }
    index = (index + 1) % count;
    if (skin_tool_btn_ != nullptr) {
        skin_tool_btn_->set_text(tools[index]);
    }
    SkinPreview* preview = Object::cast_to<SkinPreview>(skin_preview_);
    if (preview != nullptr) {
        preview->set_tool(index);
    }
}

void SettingsMenu::on_skin_save() {
    if (skin_name_edit_ == nullptr) {
        return;
    }
    const String skin_name = sanitize_skin_name(skin_name_edit_->get_text());
    DirAccess::make_dir_recursive_absolute("user://skins");
    SkinPreview* preview = Object::cast_to<SkinPreview>(skin_preview_);
    if (preview != nullptr && preview->save_skin("user://skins/" + skin_name + ".png")) {
        skin_name_edit_->set_text(skin_name);
        // Save the noise value alongside the skin so LOAD can restore it.
        save_skin_sidecar(skin_name, skin_noise_);
    }
}

void SettingsMenu::on_skin_noise(double value) {
    skin_noise_ = value;
    SkinPreview* preview = Object::cast_to<SkinPreview>(skin_preview_);
    if (preview != nullptr) {
        preview->set_noise(value);
    }
    schedule_save();
}

// --- The block page's callbacks ------------------------------------------------

void SettingsMenu::on_block_color(const Color& color) {
    if (block_hex_ != nullptr) {
        block_hex_->set_text(String("#") + color.to_html(false));
    }
    block_color_ = color;
    BlockPreview* preview = Object::cast_to<BlockPreview>(block_preview_);
    if (preview != nullptr) {
        preview->set_color(color);
    }
}

void SettingsMenu::on_block_dark_mode() {
    skin_dark_mode_ = !skin_dark_mode_;
    if (block_dark_toggle_ != nullptr) {
        block_dark_toggle_->set_text(skin_dark_mode_ ? String("LIGHT MODE") : String("DARK MODE"));
    }
    apply_block_palette();
    schedule_save();
}

void SettingsMenu::on_block_uv_overlay() {
    BlockPreview* preview = Object::cast_to<BlockPreview>(block_preview_);
    if (preview != nullptr && block_uv_toggle_ != nullptr) {
        preview->set_uv_overlay(block_uv_toggle_->is_pressed());
    }
}

void SettingsMenu::on_block_undo() {
    BlockPreview* preview = Object::cast_to<BlockPreview>(block_preview_);
    if (preview != nullptr) {
        preview->undo();
    }
}

void SettingsMenu::on_block_undo_state(bool has_undo) {
    if (block_undo_btn_ != nullptr) {
        block_undo_btn_->set_disabled(!has_undo);
    }
}

void SettingsMenu::on_block_tool() {
    static const char* const tools[] = {"DRAW", "FILL", "BOX"};
    const int32_t count = 3;
    int32_t index = 0;
    for (int32_t i = 0; i < count; ++i) {
        if (block_tool_ == tools[i]) {
            index = i;
        }
    }
    index = (index + 1) % count;
    block_tool_ = tools[index];
    if (block_tool_btn_ != nullptr) {
        block_tool_btn_->set_text(block_tool_);
    }
    BlockPreview* preview = Object::cast_to<BlockPreview>(block_preview_);
    if (preview != nullptr) {
        preview->set_tool(block_tool_);
    }
}

void SettingsMenu::on_block_save() {
    if (block_name_edit_ == nullptr) {
        return;
    }
    const String block_name = sanitize_block_name(block_name_edit_->get_text());
    DirAccess::make_dir_recursive_absolute("user://blocks");
    BlockPreview* preview = Object::cast_to<BlockPreview>(block_preview_);
    if (preview != nullptr && preview->save_block("user://blocks/" + block_name + ".png")) {
        block_name_edit_->set_text(block_name);
        // Save the noise value alongside the block so LOAD can restore it.
        save_block_sidecar(block_name, block_noise_);
    }
}

void SettingsMenu::on_block_noise(double value) {
    block_noise_ = value;
    BlockPreview* preview = Object::cast_to<BlockPreview>(block_preview_);
    if (preview != nullptr) {
        preview->set_noise(value);
    }
    schedule_save();
}
void SettingsMenu::load_named_skin(const String& skin_name) {
    SkinPreview* preview = Object::cast_to<SkinPreview>(skin_preview_);
    if (preview == nullptr) {
        return;
    }
    if (preview->load_skin("user://skins/" + skin_name + ".png")) {
        if (skin_name_edit_ != nullptr) {
            skin_name_edit_->set_text(skin_name);
        }
        // Restore the skin's own noise value; the slider's handler re-applies it
        // against the freshly loaded image.
        const double value = load_skin_sidecar(skin_name);
        if (skin_noise_slider_ != nullptr) {
            skin_noise_slider_->set_value(value);
        }
        if (skin_noise_value_ != nullptr) {
            skin_noise_value_->set_text(String::num_int64(int64_t(value)));
        }
        close_skin_gallery();
        schedule_save();
    }
}

void SettingsMenu::delete_named_skin(const String& skin_name) {
    DirAccess::remove_absolute(
        ProjectSettings::get_singleton()->globalize_path("user://skins/" + skin_name + ".png"));
    DirAccess::remove_absolute(ProjectSettings::get_singleton()->globalize_path(
        String("user://skins/") + skin_name + ".json"));
    refresh_skin_gallery();
}

void SettingsMenu::on_gallery_load_skin(const String& skin_name) {
    load_named_skin(skin_name);
}

void SettingsMenu::on_gallery_delete_skin(const String& skin_name) {
    delete_named_skin(skin_name);
}
