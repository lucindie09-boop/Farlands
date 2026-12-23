#include "godot_bindings/liquid_texture_lab.hpp"
#include "godot_bindings/variant_util.hpp"

#include "godot_bindings/liquid_texture_lab_internal.hpp"

#include <godot_cpp/classes/dir_access.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/image_texture.hpp>
#include <godot_cpp/classes/json.hpp>
#include <godot_cpp/classes/project_settings.hpp>
#include <godot_cpp/variant/packed_string_array.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

using namespace godot;
namespace lab = VoxelEngine::liquid_lab;

namespace {
std::string key_of(const String& key) {
    return std::string(key.utf8().get_data());
}
}  // namespace

// --------------------------------------------------------------------------
// The probe surface's collections
// --------------------------------------------------------------------------

Array LiquidTextureLab::get_frames_p() const {
    Array out;
    for (const Ref<Image>& frame : frames_) {
        out.push_back(frame);
    }
    return out;
}

Dictionary LiquidTextureLab::get_sliders_p() const {
    Dictionary out;
    for (const auto& [key, slider] : sliders_) {
        out[String(key.c_str())] = as_variant(slider);
    }
    return out;
}

Dictionary LiquidTextureLab::get_checks_p() const {
    Dictionary out;
    for (const auto& [key, check] : checks_) {
        out[String(key.c_str())] = as_variant(check);
    }
    return out;
}

Array LiquidTextureLab::get_ramp_buttons_p() const {
    Array out;
    for (ColorPickerButton* const picker : ramp_buttons_) {
        out.push_back(as_variant(picker));
    }
    return out;
}

Array LiquidTextureLab::get_thumbs_p() const {
    Array out;
    for (TextureRect* const thumb : thumbs_) {
        out.push_back(as_variant(thumb));
    }
    return out;
}

// --------------------------------------------------------------------------
// Images and previews
// --------------------------------------------------------------------------

// Updates an existing ImageTexture in place when the shape still matches (no new GPU
// allocation) and replaces it when it does not.
Ref<ImageTexture> LiquidTextureLab::swap_texture(const Ref<ImageTexture>& texture,
                                                 const Ref<Image>& image) {
    if (image.is_null()) {
        return texture;
    }
    if (texture.is_null() || texture->get_width() != image->get_width() ||
        texture->get_height() != image->get_height()) {
        return ImageTexture::create_from_image(image);
    }
    texture->update(image);
    return texture;
}

Ref<Image> LiquidTextureLab::tile_image(const Ref<Image>& image, int32_t times) const {
    const int32_t width = image->get_width();
    const int32_t height = image->get_height();
    Ref<Image> out = Image::create(width * times, height * times, false, Image::FORMAT_RGBA8);
    for (int32_t y = 0; y < times; ++y) {
        for (int32_t x = 0; x < times; ++x) {
            out->blit_rect(image, Rect2i(0, 0, width, height), Vector2i(x * width, y * height));
        }
    }
    return out;
}

void LiquidTextureLab::update_previews() {
    if (frames_.empty()) {
        return;
    }
    const Ref<Image> frame = frame_at(frame_);
    // Reuse the GPU textures: the live preview is refilled every tick.
    live_tex_ = swap_texture(live_tex_, frame);
    if (live_preview_ != nullptr) {
        live_preview_->set_texture(live_tex_);
    }
    // The 3x3 seam check only changes when the frame does — nine blits a tick at 256x256
    // for a still image is pure waste.
    if (tiled_frame_ != frame_) {
        tiled_frame_ = frame_;
        tiled_tex_ = swap_texture(tiled_tex_, tile_image(frame, 3));
        if (tiled_preview_ != nullptr) {
            tiled_preview_->set_texture(tiled_tex_);
        }
    }
}

void LiquidTextureLab::update_sheet() {
    if (strip_.is_null()) {
        return;
    }
    sheet_tex_ = swap_texture(sheet_tex_, strip_);
    if (sheet_preview_ != nullptr) {
        sheet_preview_->set_texture(sheet_tex_);
    }
}

void LiquidTextureLab::update_thumbs() {
    for (size_t index = 0; index < thumbs_.size(); ++index) {
        TextureRect* const rect = thumbs_[index];
        if (rect == nullptr) {
            continue;
        }
        if (index < frames_.size()) {
            thumb_textures_[index] = swap_texture(thumb_textures_[index], frames_[index]);
            rect->set_texture(thumb_textures_[index]);
        } else {
            thumb_textures_[index] = Ref<ImageTexture>();
            rect->set_texture(Ref<Texture2D>());
        }
    }
}

// --------------------------------------------------------------------------
// Save, load, delete
// --------------------------------------------------------------------------

bool LiquidTextureLab::save_strip() {
    if (strip_.is_null()) {
        return false;
    }
    DirAccess::make_dir_recursive_absolute(lab::kSaveDir);
    String strip_name = name_edit_ != nullptr ? name_edit_->get_text().strip_edges()
                                              : String("water_anim");
    if (strip_name.is_empty()) {
        strip_name = "water_anim";
    }
    const String base = String(lab::kSaveDir) + String("/") + strip_name;
    const Error error = strip_->save_png(base + String(".png"));
    if (error != OK) {
        if (live_label_ != nullptr) {
            live_label_->set_text(String("save failed: ") + String::num_int64(static_cast<int64_t>(error)));
        }
        return false;
    }
    Ref<FileAccess> file = FileAccess::open(base + String(".json"), FileAccess::WRITE);
    if (file.is_null()) {
        if (live_label_ != nullptr) {
            live_label_->set_text("save failed: settings file");
        }
        return false;
    }
    file->store_string(JSON::stringify(settings_, "  "));
    file->close();
    if (live_label_ != nullptr) {
        live_label_->set_text(String("saved ") + strip_name + String(".png + .json  (strip ") +
                              String::num_int64(strip_->get_width()) + String("x") +
                              String::num_int64(strip_->get_height()) + String(")"));
    }
    refresh_load_list();
    return true;
}

void LiquidTextureLab::load_selected() {
    if (load_pick_ == nullptr || load_pick_->get_item_count() == 0) {
        return;
    }
    const String strip_name = load_pick_->get_item_text(load_pick_->get_selected());
    Ref<FileAccess> file =
        FileAccess::open(String(lab::kSaveDir) + String("/") + strip_name + String(".json"), FileAccess::READ);
    if (file.is_null()) {
        if (live_label_ != nullptr) {
            live_label_->set_text(String("load failed: ") + strip_name + String(".json"));
        }
        return;
    }
    const Variant parsed = JSON::parse_string(file->get_as_text());
    file->close();
    if (parsed.get_type() != Variant::DICTIONARY) {
        if (live_label_ != nullptr) {
            live_label_->set_text(String("load failed: ") + strip_name +
                                  ".json is not a settings dictionary");
        }
        return;
    }
    settings_ = parsed;
    // JSON hands the ramp back as a plain Array; the generator wants floats, so the
    // dictionary is normalized here rather than trusted.
    settings_["ramp"] = static_cast<PackedFloat32Array>(settings_.get("ramp", PackedFloat32Array()));
    if (name_edit_ != nullptr) {
        name_edit_->set_text(strip_name);
    }
    refresh_widgets();
    dirty_delay_ = 0.0;
    regenerate();
    if (live_label_ != nullptr) {
        live_label_->set_text(String("loaded ") + strip_name);
    }
}

void LiquidTextureLab::delete_selected() {
    if (load_pick_ == nullptr || load_pick_->get_item_count() == 0) {
        return;
    }
    const String strip_name = load_pick_->get_item_text(load_pick_->get_selected());
    const String base = String(lab::kSaveDir) + String("/") + strip_name;
    DirAccess::remove_absolute(ProjectSettings::get_singleton()->globalize_path(base + String(".png")));
    DirAccess::remove_absolute(ProjectSettings::get_singleton()->globalize_path(base + String(".json")));
    if (live_label_ != nullptr) {
        live_label_->set_text(String("deleted ") + strip_name);
    }
    refresh_load_list();
}

void LiquidTextureLab::refresh_load_list(const String& prefer_name) {
    if (load_pick_ == nullptr) {
        return;
    }
    load_pick_->clear();
    const Ref<DirAccess> directory = DirAccess::open(lab::kSaveDir);
    if (directory.is_null()) {
        return;
    }
    const PackedStringArray files = directory->get_files();
    for (int64_t index = 0; index < files.size(); ++index) {
        const String& file_name = files[index];
        if (file_name.ends_with(".json")) {
            load_pick_->add_item(file_name.get_basename());
        }
    }
    // Land on the strip the name box is showing, if it is one of them, so opening the
    // panel does not silently point Load at a different file.
    for (int64_t index = 0; index < load_pick_->get_item_count(); ++index) {
        if (load_pick_->get_item_text(index) == prefer_name) {
            load_pick_->select(index);
            return;
        }
    }
}

// --------------------------------------------------------------------------
// Widget sync
// --------------------------------------------------------------------------

void LiquidTextureLab::refresh_slider(const String& key, bool is_int) {
    const auto found = sliders_.find(key_of(key));
    if (found == sliders_.end() || found->second == nullptr) {
        return;
    }
    HSlider* const slider = found->second;
    const double value = settings_.has(key) ? static_cast<double>(settings_.get(key, 0.0))
                                            : slider->get_min();
    slider->set_value_no_signal(
        std::clamp(value, slider->get_min(), slider->get_max()));
    if (is_int) {
        show_value(key, String::num_int64(static_cast<int64_t>(std::round(value))));
    } else {
        show_value(key, String::num(value, 3));
    }
}

void LiquidTextureLab::refresh_widgets() {
    refreshing_ = true;
    for (const lab::SliderRow& row : lab::kIntRows) {
        refresh_slider(row.key, true);
    }
    for (const lab::SliderRow& row : lab::kFloatRows) {
        refresh_slider(row.key, false);
    }
    for (const lab::SliderRow& row : lab::kRampRows) {
        refresh_slider(row.key, true);
    }
    for (const lab::CheckRow& row : lab::kCheckRows) {
        const auto found = checks_.find(row.key);
        if (found != checks_.end() && found->second != nullptr) {
            found->second->set_pressed_no_signal(setting_flag(row.key, false));
        }
    }
    for (const lab::CheckRow& row : lab::kLoopChecks) {
        const auto found = checks_.find(row.key);
        if (found != checks_.end() && found->second != nullptr) {
            found->second->set_pressed_no_signal(setting_flag(row.key, false));
        }
    }
    if (kernel_pick_ != nullptr) {
        const String kernel = settings_.has("kernel")
                                  ? static_cast<String>(settings_.get("kernel", "row"))
                                  : String("row");
        int32_t selected = 0;
        for (int32_t index = 0; index < 4; ++index) {
            if (kernel == lab::kKernels[index]) {
                selected = index;
            }
        }
        kernel_pick_->select(selected);
    }
    if (seed_edit_ != nullptr) {
        seed_edit_->set_text(String::num_int64(
            static_cast<int64_t>(settings_.get("seed", static_cast<int64_t>(0)))));
    }
    if (preset_button_ != nullptr) {
        preset_button_->set_text(settings_.has("style")
                                     ? static_cast<String>(settings_.get("style", "water")).capitalize()
                                     : String("Water"));
    }
    const PackedFloat32Array ramp = settings_.has("ramp")
                                        ? static_cast<PackedFloat32Array>(settings_.get("ramp", PackedFloat32Array()))
                                        : PackedFloat32Array();
    const int32_t stops = static_cast<int32_t>(setting_number("ramp_stops", 2.0));
    for (size_t index = 0; index < ramp_buttons_.size(); ++index) {
        ColorPickerButton* const picker = ramp_buttons_[index];
        if (picker == nullptr) {
            continue;
        }
        if (ramp.size() >= static_cast<int64_t>((index + 1) * 4)) {
            picker->set_pick_color(Color(ramp[index * 4], ramp[index * 4 + 1], ramp[index * 4 + 2],
                                    ramp[index * 4 + 3]));
        }
        picker->set_visible(static_cast<int32_t>(index) < stops);
    }
    if (world_toggle_ != nullptr) {
        Node* const world = animator();
        const bool running = world != nullptr &&
                             static_cast<bool>(world->call("is_enabled"));
        world_toggle_->set_pressed_no_signal(running);
    }
    refreshing_ = false;
    report_live_target();
    report_world();
}
