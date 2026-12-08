#include "godot_bindings/block_manager.hpp"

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

// The same three helpers SkinManager's translation unit carries. They are copies
// rather than a shared header on purpose: the two classes are meant to stay
// independent twins (the scripts were), and an anonymous namespace keeps every
// copy internal to its own translation unit.
Ref<Image> duplicate_image(const Ref<Image>& src) {
    if (src.is_null()) {
        return Ref<Image>();
    }
    return Ref<Image>(Object::cast_to<Image>(src->duplicate().ptr()));
}

Ref<Image> texture_image(const char* path) {
    const Ref<Resource> res = ResourceLoader::get_singleton()->load(String(path));
    const Ref<Texture2D> tex = Object::cast_to<Texture2D>(res.ptr());
    if (tex.is_valid() && tex->get_image().is_valid()) {
        return tex->get_image();
    }
    return Image::load_from_file(String(path));
}

void remove_user_file(const char* path) {
    DirAccess::remove_absolute(ProjectSettings::get_singleton()->globalize_path(String(path)));
}

// A block art of any other size is resized onto the atlas with NEAREST: these are
// pixels, and a filtered resize would invent colours the painter never chose.
Ref<Image> resized_to_atlas(const Ref<Image>& img) {
    if (img->get_width() == BlockManager::kAtlasWidth && img->get_height() == BlockManager::kAtlasHeight) {
        return img;
    }
    Ref<Image> copy = duplicate_image(img);
    copy->resize(BlockManager::kAtlasWidth, BlockManager::kAtlasHeight, Image::INTERPOLATE_NEAREST);
    return copy;
}

} // namespace

BlockManager::BlockManager() {
    // `var image := Image.new()`: an EMPTY image rather than a null one, so a
    // reader before `_ready` gets an empty atlas instead of a crash. This is
    // `Image.new()` spelled in C++ -- a default-constructed Image -- and not
    // `Image::create_empty(0, 0)`, which is the obvious one and is wrong: the
    // engine initialises the data and prints "The Image width specified
    // (0 pixels) must be greater than 0" for it, on every start-up. A 1x1 image
    // is wrong too, because `is_empty()` is what says "no atlas yet".
    image_.instantiate();
}

void BlockManager::_bind_methods() {
    ClassDB::bind_method(D_METHOD("get_texture"), &BlockManager::get_texture);
    ClassDB::bind_method(D_METHOD("get_image"), &BlockManager::get_image);
    ClassDB::bind_method(D_METHOD("get_clean_image"), &BlockManager::get_clean_image);
    ClassDB::bind_method(D_METHOD("reset_noise_base"), &BlockManager::reset_noise_base);
    ClassDB::bind_method(D_METHOD("set_from_image", "img"), &BlockManager::set_from_image);
    ClassDB::bind_method(D_METHOD("set_pixel", "px", "py", "color"), &BlockManager::set_pixel);
    ClassDB::bind_method(D_METHOD("fill_rect", "x0", "y0", "x1", "y1", "color"), &BlockManager::fill_rect);
    ClassDB::bind_method(D_METHOD("fill_uv_rect", "lo", "hi", "color"), &BlockManager::fill_uv_rect);
    ClassDB::bind_method(D_METHOD("apply_gray_noise", "base", "noise_map", "amount"),
                         &BlockManager::apply_gray_noise);
    ClassDB::bind_method(D_METHOD("set_noise", "severity"), &BlockManager::set_noise);
    ClassDB::bind_method(D_METHOD("get_noise_severity"), &BlockManager::get_noise_severity);
    ClassDB::bind_method(D_METHOD("get_noise_base"), &BlockManager::get_noise_base);

    // The probe-visible state, under the script's own names. `image` and
    // `texture` are read-only: every write has to go through set_image_internal,
    // which is what keeps the one-texture invariant true.
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "image", PROPERTY_HINT_RESOURCE_TYPE, "Image"), "",
                 "get_image");
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "texture", PROPERTY_HINT_RESOURCE_TYPE, "ImageTexture"), "",
                 "get_texture");
    ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "noise_severity"), "set_noise", "get_noise_severity");
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "noise_base", PROPERTY_HINT_RESOURCE_TYPE, "Image"), "",
                 "get_noise_base");
}

void BlockManager::_ready() {
    noise_map_ = make_noise_map();
    const Ref<Image> prev = load_current_image();
    if (prev.is_valid()) {
        set_image_internal(prev);
        return;
    }
    set_image_internal(default_image());
}

void BlockManager::_exit_tree() {
    if (image_.is_valid() && !image_->is_empty()) {
        image_->save_png(String(kCurrentBlockPath));
    }
}

Ref<Image> BlockManager::load_current_image() const {
    if (!FileAccess::file_exists(String(kCurrentBlockPath))) {
        return Ref<Image>();
    }
    const Ref<Image> img = Image::load_from_file(String(kCurrentBlockPath));
    if (img.is_null()) {
        return Ref<Image>();
    }
    return resized_to_atlas(img);
}

Ref<Image> BlockManager::default_image() const {
    const Ref<Image> src = texture_image(kDefaultBlockPath);
    // The source texture is used directly when it is already 16x16.
    if (src.is_valid()) {
        return resized_to_atlas(src);
    }
    // Fallback: a white 16x16 atlas, so the painter always has something.
    const Ref<Image> img = Image::create(kAtlasWidth, kAtlasHeight, false, Image::FORMAT_RGBA8);
    img->fill(Color(1.0, 1.0, 1.0, 1.0));
    return img;
}

Ref<Image> BlockManager::get_clean_image() const {
    // The clean (noise-free) image for saving, so the noise slider stays
    // reversible.
    if (noise_severity_ > 0.0 && noise_base_.is_valid()) {
        return duplicate_image(noise_base_);
    }
    return duplicate_image(image_);
}

void BlockManager::reset_noise_base() {
    noise_base_ = Ref<Image>();
    noise_severity_ = 0.0;
    remove_user_file(kNoiseBasePath);
}

void BlockManager::set_from_image(const Ref<Image>& img) {
    if (img.is_null()) {
        return;
    }
    set_image_internal(duplicate_image(img));
    schedule_save();
}

void BlockManager::set_image_internal(const Ref<Image>& img) {
    image_ = img;
    if (texture_.is_null()) {
        texture_ = ImageTexture::create_from_image(image_);
    } else {
        texture_->update(image_);
    }
}

bool BlockManager::set_pixel(int32_t px, int32_t py, const Color& color) {
    px = std::clamp(px, 0, kAtlasWidth - 1);
    py = std::clamp(py, 0, kAtlasHeight - 1);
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

void BlockManager::fill_rect(int32_t x0, int32_t y0, int32_t x1, int32_t y1, const Color& color) {
    x0 = std::clamp(x0, 0, kAtlasWidth - 1);
    y0 = std::clamp(y0, 0, kAtlasHeight - 1);
    x1 = std::clamp(x1, 0, kAtlasWidth - 1);
    y1 = std::clamp(y1, 0, kAtlasHeight - 1);
    if (x1 < x0 || y1 < y0) {
        return;
    }
    bool changed = false;
    for (int32_t y = y0; y <= y1; ++y) {
        for (int32_t x = x0; x <= x1; ++x) {
            if (!image_->get_pixel(x, y).is_equal_approx(color)) {
                image_->set_pixel(x, y, color);
                changed = true;
            }
        }
    }
    if (changed) {
        texture_->update(image_);
        schedule_save();
    }
}

void BlockManager::fill_uv_rect(const Vector2& lo, const Vector2& hi, const Color& color) {
    // The same routine SkinPixels::uv_texel_bounds wraps: texels are picked by
    // CENTRE position, so clamping the rect to a face boundary never bleeds a
    // neighbouring texel.
    const TexelRange bounds = uv_texel_range(lo.x, lo.y, hi.x, hi.y, kAtlasWidth);
    if (!bounds.valid()) {
        return;
    }
    bool changed = false;
    for (int32_t y = bounds.y0; y <= bounds.y1; ++y) {
        for (int32_t x = bounds.x0; x <= bounds.x1; ++x) {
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

void BlockManager::apply_gray_noise(const Ref<Image>& base, const Ref<Image>& noise_map, double amount) {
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

void BlockManager::set_noise(double severity) {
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
        // it finds baked into current_block.png.
        noise_base_->save_png(String(kNoiseBasePath));
    }
    redraw_noise(severity);
    noise_severity_ = severity;
}

void BlockManager::redraw_noise(double severity) {
    if (noise_map_.is_null()) {
        noise_map_ = make_noise_map();
    }
    // Always from the clean base, never from the grain already on screen.
    apply_gray_noise(noise_base_, noise_map_, severity / 100.0 * kMaxGrain);
}

Ref<Image> BlockManager::make_noise_map() const {
    return SkinPixels::make_noise_map(kAtlasWidth, kNoiseSeed);
}

Ref<Image> BlockManager::load_noise_base() const {
    if (FileAccess::file_exists(String(kNoiseBasePath))) {
        const Ref<Image> img = Image::load_from_file(String(kNoiseBasePath));
        if (img.is_valid()) {
            return img;
        }
    }
    return Ref<Image>();
}

void BlockManager::schedule_save() {
    if (save_timer_ == nullptr) {
        save_timer_ = memnew(Timer);
        save_timer_->set_one_shot(true);
        add_child(save_timer_);
        save_timer_->connect("timeout", callable_mp(this, &BlockManager::save_current));
    }
    save_timer_->start(kSaveSeconds);
}

void BlockManager::save_current() {
    if (image_.is_valid()) {
        image_->save_png(String(kCurrentBlockPath));
    }
    // Keep the restart-recovery snapshot current too: pixel edits made under the
    // grain are mirrored into the base, so persist that alongside the block.
    if (noise_severity_ > 0.0 && noise_base_.is_valid()) {
        noise_base_->save_png(String(kNoiseBasePath));
    }
}
