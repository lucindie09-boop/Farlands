#include "godot_bindings/skin_manager.hpp"

#include "core/skin_pixel_math.hpp"
#include "godot_bindings/skin_pixels.hpp"

#include <godot_cpp/classes/dir_access.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/project_settings.hpp>
#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/classes/texture2d.hpp>
#include <godot_cpp/core/binder_common.hpp>
#include <godot_cpp/core/class_db.hpp>

#include <algorithm>

using namespace godot;
using namespace VoxelEngine;

namespace {

// Image::duplicate() answers a Ref<Resource>: the cast is the same one every
// other image copy in the extension makes.
Ref<Image> duplicate_image(const Ref<Image>& src) {
    if (src.is_null()) {
        return Ref<Image>();
    }
    return Ref<Image>(Object::cast_to<Image>(src->duplicate().ptr()));
}

// The texture a .png path names, through the importer (so the project's own
// import settings apply). Null when the resource is missing or is not a texture.
Ref<Image> texture_image(const char* path) {
    const Ref<Resource> res = ResourceLoader::get_singleton()->load(String(path));
    const Ref<Texture2D> tex = Object::cast_to<Texture2D>(res.ptr());
    if (tex.is_valid() && tex->get_image().is_valid()) {
        return tex->get_image();
    }
    // No imported texture (a probe running without the import cache): read the
    // PNG off disk, which is what the script fell back to.
    return Image::load_from_file(String(path));
}

// Delete a user:// file, given its relative name. `remove_absolute` is the only
// file-removal the DirAccess interface offers, so the path is globalized first.
void remove_user_file(const char* path) {
    DirAccess::remove_absolute(ProjectSettings::get_singleton()->globalize_path(String(path)));
}

} // namespace

SkinManager::SkinManager() {
    // The script declared `var image := Image.new()`, i.e. an EMPTY image rather
    // than a null one: a reader before `_ready` gets an empty atlas, not a crash.
    // A default-constructed Image is what `Image.new()` is; `Image::create_empty(0,
    // 0)` initialises its data and makes the engine print an error for the zero
    // width (see BlockManager's constructor, which had the same one).
    image_.instantiate();
}

void SkinManager::_bind_methods() {
    ClassDB::bind_method(D_METHOD("get_texture"), &SkinManager::get_texture);
    ClassDB::bind_method(D_METHOD("get_image"), &SkinManager::get_image);
    ClassDB::bind_method(D_METHOD("get_clean_image"), &SkinManager::get_clean_image);
    ClassDB::bind_method(D_METHOD("reset_noise_base"), &SkinManager::reset_noise_base);
    ClassDB::bind_method(D_METHOD("set_from_image", "img"), &SkinManager::set_from_image);
    ClassDB::bind_method(D_METHOD("set_pixel", "px", "py", "color"), &SkinManager::set_pixel);
    ClassDB::bind_method(D_METHOD("fill_uv_rect", "lo", "hi", "color"), &SkinManager::fill_uv_rect);
    ClassDB::bind_method(D_METHOD("apply_gray_noise", "base", "noise_map", "amount"),
                         &SkinManager::apply_gray_noise);
    ClassDB::bind_method(D_METHOD("set_noise", "severity"), &SkinManager::set_noise);
    ClassDB::bind_method(D_METHOD("get_noise_severity"), &SkinManager::get_noise_severity);
    ClassDB::bind_method(D_METHOD("get_noise_base"), &SkinManager::get_noise_base);

    // The probe-visible state, under the script's own names. `image` and
    // `texture` are read-only on purpose: every write has to go through
    // set_image_internal, which is what keeps the one-texture invariant true.
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "image", PROPERTY_HINT_RESOURCE_TYPE, "Image"), "",
                 "get_image");
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "texture", PROPERTY_HINT_RESOURCE_TYPE, "ImageTexture"), "",
                 "get_texture");
    ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "noise_severity"), "set_noise", "get_noise_severity");
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "noise_base", PROPERTY_HINT_RESOURCE_TYPE, "Image"), "",
                 "get_noise_base");
}

void SkinManager::_ready() {
    noise_map_ = make_noise_map();
    if (FileAccess::file_exists(String(kCurrentSkinPath))) {
        const Ref<Image> prev = Image::load_from_file(String(kCurrentSkinPath));
        if (prev.is_valid()) {
            set_image_internal(prev);
            return;
        }
    }
    set_image_internal(default_image());
}

void SkinManager::_exit_tree() {
    if (image_.is_valid() && !image_->is_empty()) {
        image_->save_png(String(kCurrentSkinPath));
    }
}

Ref<Image> SkinManager::default_image() const {
    Ref<Image> img = texture_image(kDefaultSkinPath);
    if (img.is_null()) {
        img = Image::create(kAtlasDim, kAtlasDim, false, Image::FORMAT_RGBA8);
    }
    return img;
}

Ref<Image> SkinManager::get_clean_image() const {
    // The clean (noise-free) image for saving, so the noise slider stays
    // reversible.
    if (noise_severity_ > 0.0 && noise_base_.is_valid()) {
        return duplicate_image(noise_base_);
    }
    return duplicate_image(image_);
}

void SkinManager::reset_noise_base() {
    noise_base_ = Ref<Image>();
    noise_severity_ = 0.0;
    remove_user_file(kNoiseBasePath);
}

void SkinManager::set_from_image(const Ref<Image>& img) {
    if (img.is_null()) {
        return;
    }
    set_image_internal(duplicate_image(img));
    schedule_save();
}

void SkinManager::set_image_internal(const Ref<Image>& img) {
    image_ = img;
    if (texture_.is_null()) {
        texture_ = ImageTexture::create_from_image(image_);
    } else {
        texture_->update(image_);
    }
}

bool SkinManager::set_pixel(int32_t px, int32_t py, const Color& color) {
    px = std::clamp(px, 0, kAtlasDim - 1);
    py = std::clamp(py, 0, kAtlasDim - 1);
    if (image_->get_pixel(px, py).is_equal_approx(color)) {
        return false;
    }
    image_->set_pixel(px, py, color);
    texture_->update(image_);
    // While the grain is active the clean base must mirror the edit, or the next
    // set_noise() redraw would silently discard it.
    if (noise_severity_ > 0.0 && noise_base_.is_valid()) {
        noise_base_->set_pixel(px, py, color);
    }
    schedule_save();
    return true;
}

void SkinManager::fill_uv_rect(const Vector2& lo, const Vector2& hi, const Color& color) {
    // The same routine SkinPixels::uv_texel_bounds wraps: texels are picked by
    // CENTRE position, so clamping the rect to a face boundary never bleeds a
    // column into the neighbouring island.
    const TexelRange bounds = uv_texel_range(lo.x, lo.y, hi.x, hi.y, kAtlasDim);
    if (!bounds.valid()) {
        return;
    }
    bool changed = false;
    for (int y = bounds.y0; y <= bounds.y1; ++y) {
        for (int x = bounds.x0; x <= bounds.x1; ++x) {
            if (!image_->get_pixel(x, y).is_equal_approx(color)) {
                image_->set_pixel(x, y, color);
                if (noise_severity_ > 0.0 && noise_base_.is_valid()) {
                    noise_base_->set_pixel(x, y, color);
                }
                changed = true;
            }
        }
    }
    if (changed) {
        texture_->update(image_);
        schedule_save();
    }
}

void SkinManager::apply_gray_noise(const Ref<Image>& base, const Ref<Image>& noise_map, double amount) {
    if (base.is_null() || noise_map.is_null()) {
        return;
    }
    const Ref<Image> out = SkinPixels::apply_gray_noise(base, noise_map, amount);
    if (out.is_null()) {
        return;
    }
    image_ = out;
    texture_->update(image_);
    schedule_save();
}

void SkinManager::set_noise(double severity) {
    severity = std::clamp(severity, 0.0, 100.0);
    if (severity <= 0.0) {
        // Restore the clean base. Within a session it is kept in memory; after a
        // restart it must be pulled back from the snapshot file that was saved
        // while the noise was active.
        Ref<Image> base = noise_base_;
        noise_base_ = Ref<Image>();
        if (base.is_null()) {
            base = load_noise_base();
        }
        if (base.is_valid()) {
            set_image_internal(duplicate_image(base));
            remove_user_file(kNoiseBasePath);
        }
        noise_severity_ = 0.0;
        schedule_save();
        return;
    }
    if (noise_base_.is_null()) {
        noise_base_ = load_noise_base();
        if (noise_base_.is_null()) {
            noise_base_ = duplicate_image(image_);
        }
        // Persist the snapshot so a later game start can still revert the noise
        // it finds baked into current_skin.png.
        noise_base_->save_png(String(kNoiseBasePath));
    }
    redraw_noise(severity);
    noise_severity_ = severity;
}

void SkinManager::redraw_noise(double severity) {
    if (noise_map_.is_null()) {
        noise_map_ = make_noise_map();
    }
    // Always from the clean base, never from the grain already on screen: that is
    // what makes the slider reversible instead of compounding.
    apply_gray_noise(noise_base_, noise_map_, severity / 100.0 * kMaxGrain);
}

Ref<Image> SkinManager::make_noise_map() const {
    return SkinPixels::make_noise_map(kAtlasDim, kNoiseSeed);
}

Ref<Image> SkinManager::load_noise_base() const {
    if (FileAccess::file_exists(String(kNoiseBasePath))) {
        const Ref<Image> img = Image::load_from_file(String(kNoiseBasePath));
        if (img.is_valid()) {
            return img;
        }
    }
    return Ref<Image>();
}

void SkinManager::schedule_save() {
    if (save_timer_ == nullptr) {
        save_timer_ = memnew(Timer);
        save_timer_->set_one_shot(true);
        add_child(save_timer_);
        save_timer_->connect("timeout", callable_mp(this, &SkinManager::save_current));
    }
    save_timer_->start(kSaveSeconds);
}

void SkinManager::save_current() {
    if (image_.is_valid()) {
        image_->save_png(String(kCurrentSkinPath));
    }
    // Keep the restart-recovery snapshot current too: pixel edits made under the
    // grain are mirrored into the base, so persist that alongside the skin.
    if (noise_severity_ > 0.0 && noise_base_.is_valid()) {
        noise_base_->save_png(String(kNoiseBasePath));
    }
}
