#include "godot_bindings/ui_shatter.hpp"

#include "godot_bindings/ui_shatter_internal.hpp"

#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;
namespace shatter = VoxelEngine::ui_shatter;

namespace {

constexpr double kTwoPi = 6.283185307179586;

Ref<UIShatterSurface> as_surface(const Variant& surface) {
    Object* const object = surface;
    if (object == nullptr) {
        return Ref<UIShatterSurface>();
    }
    return Ref<UIShatterSurface>(Object::cast_to<UIShatterSurface>(object));
}

} // namespace

double UIShatter::roll_strength() {
    return 1.0 + UtilityFunctions::randf_range(-shatter::kBurstVary, shatter::kBurstVary);
}

PackedByteArray UIShatter::mask_from_texture(const Ref<Texture2D>& tex, const Vector2i& art,
                                             const Callable& keep) {
    PackedByteArray mask;
    if (tex.is_null() || art.x <= 0 || art.y <= 0) {
        return mask;
    }
    const Ref<Image> image = tex->get_image();
    if (image.is_null()) {
        return mask;
    }
    mask.resize(static_cast<int64_t>(art.x) * art.y);
    for (int32_t y = 0; y < art.y; ++y) {
        for (int32_t x = 0; x < art.x; ++x) {
            mask[static_cast<int64_t>(y) * art.x + x] =
                static_cast<bool>(keep.call(image->get_pixel(x, y))) ? 1 : 0;
        }
    }
    return mask;
}

PackedByteArray UIShatter::freed(const PackedByteArray& before, const PackedByteArray& after) {
    PackedByteArray out;
    out.resize(before.size());
    for (int32_t i = 0; i < before.size(); ++i) {
        const bool was = before[i] == 1;
        const bool is = i < after.size() && after[i] == 1;
        out[i] = (was && !is) ? 1 : 0;
    }
    return out;
}

PackedColorArray UIShatter::colours_from_texture(const Ref<Texture2D>& tex,
                                                 const Vector2i& art) {
    PackedColorArray colours;
    if (tex.is_null() || art.x <= 0 || art.y <= 0) {
        return colours;
    }
    const Ref<Image> image = tex->get_image();
    if (image.is_null()) {
        return colours;
    }
    colours.resize(static_cast<int64_t>(art.x) * art.y);
    for (int32_t y = 0; y < art.y; ++y) {
        for (int32_t x = 0; x < art.x; ++x) {
            // The texel's own cell, in whole pixels: a float divide and an int cast, so the
            // discard is explicit rather than a warning.
            colours[static_cast<int64_t>(y) * art.x + x] =
                image->get_pixel(static_cast<int32_t>(x * image->get_width() /
                                                      static_cast<double>(art.x)),
                                 static_cast<int32_t>(y * image->get_height() /
                                                      static_cast<double>(art.y)));
        }
    }
    return colours;
}

Ref<UIShatterSurface> UIShatter::box(const Rect2& rect) {
    return UIShatterSurface::box(rect);
}

void UIShatter::burst(const PackedByteArray& texels, const Vector2i& art,
                      const Vector2& origin, double texel, const Color& colour, double strength,
                      const PackedColorArray& colours, double intensity,
                      const Variant& surface) {
    const double hit = (strength > 0.0 ? strength : roll_strength()) * intensity;
    const Ref<UIShatterSurface> shape = as_surface(surface);
    for (int32_t i = 0; i < texels.size(); ++i) {
        if (texels[i] != 1) {
            continue;
        }
        const Color ink = i < colours.size() ? colours[i] : colour;
        drop(i, art, origin, texel, ink, hit, intensity, shape);
    }
}

void UIShatter::drop(int32_t index, const Vector2i& art, const Vector2& origin, double texel,
                     const Color& colour, double hit, double intensity,
                     const Ref<UIShatterSurface>& surface) {
    if (static_cast<int32_t>(falling_.size()) >= shatter::kMaxFragments || art.x <= 0) {
        return;
    }
    const int32_t tx = index % art.x;
    const int32_t ty = static_cast<int32_t>(index / static_cast<double>(art.x));
    const Vector2 from_centre =
        Vector2(tx, ty) - Vector2(art.x - 1, art.y - 1) * 0.5;
    double angle = from_centre.length_squared() > 0.01
                       ? from_centre.angle()
                       : UtilityFunctions::randf() * kTwoPi;
    angle += (UtilityFunctions::randf() * 2.0 - 1.0) * shatter::kSprayAngle;
    const double reach =
        std::fmin(from_centre.length() / (std::fmin(art.x, art.y) * 0.5), 1.0);
    double speed = shatter::kPulse * (shatter::kPulseFloor + (1.0 - shatter::kPulseFloor) * reach);
    speed *= 1.0 - shatter::kSpraySpeed + UtilityFunctions::randf() * shatter::kSpraySpeed * 2.0;
    speed *= hit;
    // The fan is the pulse, laid out sideways; the lift is the pop, and every shard gets one,
    // so the art's pixels go up as a sheet.
    const double lift = shatter::kPop *
                        UtilityFunctions::randf_range(1.0 - shatter::kPopVary,
                                                      1.0 + shatter::kPopVary) *
                        hit;
    Shard shard;
    shard.vel = Vector2(std::cos(angle) * speed, std::sin(angle) * speed * shatter::kPulseRise);
    shard.vel.y -= lift;
    // Placed at the corner of the texel it was drawn at, so a shard falls out of the art from
    // the pixel it was, not from beside it; each keeps its own life, so they wink out one by
    // one instead of all on the same frame.
    shard.pos = origin + Vector2(tx, ty) * texel;
    shard.size = Vector2(texel, texel);
    shard.colour = colour;
    shard.life = shatter::kLife * intensity * UtilityFunctions::randf_range(shatter::kLifeVary, 1.0);
    shard.age = 0.0;
    shard.surface = surface;
    shard.column = -1;
    falling_.push_back(shard);
}

void UIShatter::_bind_methods() {
    ClassDB::bind_static_method("UIShatter", D_METHOD("roll_strength"), &UIShatter::roll_strength);
    ClassDB::bind_static_method("UIShatter", D_METHOD("mask_from_texture", "tex", "art", "keep"),
                                &UIShatter::mask_from_texture);
    ClassDB::bind_static_method("UIShatter", D_METHOD("freed", "before", "after"),
                                &UIShatter::freed);
    ClassDB::bind_static_method("UIShatter",
                                D_METHOD("colours_from_texture", "tex", "art"),
                                &UIShatter::colours_from_texture);
    ClassDB::bind_static_method("UIShatter", D_METHOD("box", "rect"), &UIShatter::box);
    ClassDB::bind_method(D_METHOD("burst", "texels", "art", "origin", "texel", "colour",
                                  "strength", "colours", "intensity", "surface"),
                         &UIShatter::burst, DEFVAL(0.0), DEFVAL(PackedColorArray()),
                         DEFVAL(1.0), DEFVAL(Variant()));
    ClassDB::bind_method(D_METHOD("advance", "delta"), &UIShatter::advance);
    ClassDB::bind_method(D_METHOD("clear"), &UIShatter::clear);
    ClassDB::bind_method(D_METHOD("draw", "canvas"), &UIShatter::draw);
    ClassDB::bind_method(D_METHOD("count"), &UIShatter::count);
    ClassDB::bind_method(D_METHOD("get_falling"), &UIShatter::get_falling);
    ADD_PROPERTY(PropertyInfo(Variant::ARRAY, "_falling"), "", "get_falling");
}
