#include "godot_bindings/ui_shatter.hpp"

#include "godot_bindings/ui_shatter_internal.hpp"

#include <godot_cpp/classes/canvas_item.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/classes/image.hpp>

#include <algorithm>
#include <cmath>
#include <limits>

using namespace godot;
namespace shatter = VoxelEngine::ui_shatter;

namespace {

double infinity() {
    return std::numeric_limits<double>::infinity();
}

} // namespace

Ref<UIShatterSurface> UIShatterSurface::box(const Rect2& rect) {
    Ref<UIShatterSurface> out;
    out.instantiate();
    out->rect_ = rect;
    return out;
}

Ref<UIShatterSurface> UIShatterSurface::from_top_edge(const Ref<Texture2D>& tex,
                                                      const Vector2& at, double texel_size) {
    Ref<UIShatterSurface> out;
    out.instantiate();
    out->origin_ = at;
    out->texel_ = texel_size;
    if (tex.is_null()) {
        return out;
    }
    const Ref<Image> image = tex->get_image();
    if (image.is_null()) {
        return out;
    }
    const int32_t w = image->get_width();
    const int32_t h = image->get_height();
    out->top_.resize(w);
    for (int32_t x = 0; x < w; ++x) {
        out->top_[x] = -1;
        for (int32_t y = 0; y < h; ++y) {
            if (image->get_pixel(x, y).a > 0.0F) {
                out->top_[x] = y;
                break;
            }
        }
    }
    out->rect_ = Rect2(at, Vector2(w, h) * texel_size);
    return out;
}

double UIShatterSurface::rest_y(double x, const Vector2& size) const {
    if (top_.is_empty()) {
        return rect_.get_end().y;
    }
    return rest_in(column_at(x, size));
}

int32_t UIShatterSurface::column_at(double x, const Vector2& size) const {
    if (top_.is_empty()) {
        return -1;
    }
    const double left = origin_.x;
    const double right = origin_.x + static_cast<double>(top_.size()) * texel_;
    if (x + size.x <= left || x >= right) {
        return -1;
    }
    const int32_t column = static_cast<int32_t>(
        std::floor((x + size.x * 0.5 - origin_.x) / texel_));
    return std::clamp(column, 0, static_cast<int32_t>(top_.size()) - 1);
}

double UIShatterSurface::rest_in(int32_t column) const {
    if (top_.is_empty()) {
        return rect_.get_end().y;
    }
    if (column < 0 || column >= top_.size()) {
        return infinity();
    }
    const int32_t row = top_[column];
    if (row < 0) {
        return infinity();
    }
    return origin_.y + static_cast<double>(row) * texel_;
}

bool UIShatterSurface::has_sides() const {
    return top_.is_empty();
}

void UIShatterSurface::_bind_methods() {
    ClassDB::bind_static_method("UIShatterSurface", D_METHOD("box", "rect"),
                                &UIShatterSurface::box);
    ClassDB::bind_static_method("UIShatterSurface",
                                D_METHOD("from_top_edge", "tex", "at", "texel_size"),
                                &UIShatterSurface::from_top_edge);
    ClassDB::bind_method(D_METHOD("rest_y", "x", "size"), &UIShatterSurface::rest_y);
    ClassDB::bind_method(D_METHOD("column_at", "x", "size"), &UIShatterSurface::column_at);
    ClassDB::bind_method(D_METHOD("rest_in", "column"), &UIShatterSurface::rest_in);
    ClassDB::bind_method(D_METHOD("has_sides"), &UIShatterSurface::has_sides);
    ClassDB::bind_method(D_METHOD("get_origin"), &UIShatterSurface::get_origin);
    ClassDB::bind_method(D_METHOD("set_origin", "value"), &UIShatterSurface::set_origin);
    ClassDB::bind_method(D_METHOD("get_texel"), &UIShatterSurface::get_texel);
    ClassDB::bind_method(D_METHOD("set_texel", "value"), &UIShatterSurface::set_texel);
    ClassDB::bind_method(D_METHOD("get_top"), &UIShatterSurface::get_top);
    ClassDB::bind_method(D_METHOD("set_top", "value"), &UIShatterSurface::set_top);
    ClassDB::bind_method(D_METHOD("get_rect"), &UIShatterSurface::get_rect);
    ClassDB::bind_method(D_METHOD("set_rect", "value"), &UIShatterSurface::set_rect);
    ADD_PROPERTY(PropertyInfo(Variant::VECTOR2, "origin"), "set_origin", "get_origin");
    ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "texel"), "set_texel", "get_texel");
    ADD_PROPERTY(PropertyInfo(Variant::PACKED_INT32_ARRAY, "top"), "set_top", "get_top");
    ADD_PROPERTY(PropertyInfo(Variant::RECT2, "rect"), "set_rect", "get_rect");
}

bool UIShatter::advance(double delta) {
    for (int32_t i = static_cast<int32_t>(falling_.size()) - 1; i >= 0; --i) {
        Shard& shard = falling_[static_cast<size_t>(i)];
        shard.age += delta;
        if (shard.age >= shard.life) {
            // The order does not matter -- every shard is drawn on its own -- so the dead one
            // is swapped out in constant time.
            falling_[static_cast<size_t>(i)] = falling_.back();
            falling_.pop_back();
            continue;
        }
        shard.vel.y += shatter::kGravity * delta;
        shard.pos += shard.vel * delta;
        if (shard.surface.is_valid()) {
            bounce(shard);
        }
    }
    return !falling_.empty();
}

// Keep a shard on the surface it was given, and turn it off whatever it hits. Without one a
// shard falls out of the frame and is simply never seen again, which reads as the debris
// thinning away rather than as it landing.
void UIShatter::bounce(Shard& shard) const {
    const UIShatterSurface& surface = *shard.surface.ptr();
    const Rect2 box = surface.get_rect();
    Vector2 at = shard.pos;
    const Vector2 size = shard.size;
    Vector2 vel = shard.vel;
    // Asked of the surface rather than read off the box, because on a panel the floor is not
    // a straight line: it is whatever the art has in this shard's own column, so a shard over
    // a gap in the top edge falls through it. And asked of the column it LANDED in, for as
    // long as it is resting there: re-asking every frame off the current position lets a
    // settled shard drift a texel sideways, cross into the next column and snap up onto the
    // lip of the dip it was sitting in.
    if (shard.column < 0) {
        shard.column = surface.column_at(at.x, size);
    }
    const double rest = surface.rest_in(shard.column);
    if (rest < infinity() && at.y + size.y > rest) {
        at.y = rest - size.y;
        vel.y = -vel.y * shatter::kRestitution;
    }
    if (surface.has_sides()) {
        if (at.x < box.position.x) {
            at.x = box.position.x;
            vel.x = std::abs(vel.x) * shatter::kRestitution;
        } else if (at.x + size.x > box.get_end().x) {
            at.x = box.get_end().x - size.x;
            vel.x = -std::abs(vel.x) * shatter::kRestitution;
        }
    }
    if (rest < infinity() && std::abs(at.y + size.y - rest) < texel_epsilon(size) &&
        std::abs(vel.y) < shatter::kRestSpeed) {
        vel.y = 0.0;
        // Settled is settled sideways too: a shard resting on an edge with nothing to stop
        // it walks along the edge, out of its dip and into the next one.
        vel.x = 0.0;
    } else if (std::abs(vel.y) > 1e-6) {
        // Off the floor, so forget the column: where it comes down is wherever it happens to
        // be by then, not where it left from.
        shard.column = -1;
    }
    shard.pos = at;
    shard.vel = vel;
}

double UIShatter::texel_epsilon(const Vector2& size) {
    return std::fmax(size.y * 0.5, 0.5);
}

void UIShatter::clear() {
    falling_.clear();
}

void UIShatter::draw(CanvasItem* canvas) const {
    if (canvas == nullptr) {
        return;
    }
    for (const Shard& shard : falling_) {
        Color colour = shard.colour;
        colour.a *= static_cast<float>(
            std::clamp((shard.life - shard.age) / shatter::kFade, 0.0, 1.0));
        // Snapped to the pixel grid, which is what holds a shard at whole device pixels as it
        // falls.
        canvas->draw_rect(Rect2(shard.pos.round(), shard.size), colour);
    }
}

Array UIShatter::get_falling() const {
    Array out;
    for (const Shard& shard : falling_) {
        Dictionary state;
        state["pos"] = shard.pos;
        state["vel"] = shard.vel;
        state["size"] = shard.size;
        state["colour"] = shard.colour;
        state["life"] = shard.life;
        state["age"] = shard.age;
        state["column"] = shard.column;
        state["surface"] = shard.surface;
        out.push_back(state);
    }
    return out;
}
