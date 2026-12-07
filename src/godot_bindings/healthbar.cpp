// The native health row: redraw gate, poll, and the damage shatter. The shards
// themselves are still `scripts/ui_shatter.gd`'s, called through its Script exactly
// as the native Hotbar calls it.

#include "godot_bindings/healthbar.hpp"

#include <godot_cpp/classes/resource_loader.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>
#include <godot_cpp/variant/callable.hpp>
#include <godot_cpp/variant/color.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_color_array.hpp>
#include <godot_cpp/variant/utility_functions.hpp>
#include <godot_cpp/variant/vector2i.hpp>

#include <algorithm>
#include <cmath>

using namespace godot;

namespace {
// The ui scale is a whole number or a half of one; anything closer than a
// hundredth is the same scale, and comparing doubles for equality is not.
bool approx_equal(double a, double b) { return std::abs(a - b) < 0.01; }


Ref<Script> load_script(const char* path) {
    return Ref<Script>(Object::cast_to<Script>(ResourceLoader::get_singleton()->load(path).ptr()));
}

// `UIScale` is still the GDScript autoload every HUD surface reads its grid from,
// so the arithmetic is asked of it rather than copied: two implementations of
// "what the scale is" are two things to keep in step.
constexpr double kFallbackScale = 2.0;

}  // namespace

Healthbar::Healthbar() {
    ResourceLoader* loader = ResourceLoader::get_singleton();
    heart_full_ = loader->load("res://assets/textures/gui/heart_full.png");
    heart_half_ = loader->load("res://assets/textures/gui/heart_half.png");
    heart_empty_ = loader->load("res://assets/textures/gui/heart_empty.png");
    hotbar_texture_ = loader->load("res://assets/textures/gui/hotbar.png");
    shatter_script_ = load_script("res://scripts/ui_shatter.gd");
    if (shatter_script_.is_valid()) {
        shards_ = Ref<RefCounted>(Object::cast_to<RefCounted>(shatter_script_->call("new")));
        // The `Surface` the burst lands on is the script's inner class, so the one
        // instance this node needs is built by the class itself.
        Dictionary constants = shatter_script_->get_script_constant_map();
        Object* surface_class = constants.get("Surface", Variant());
        surface_class_ = Ref<Script>(Object::cast_to<Script>(surface_class));
    }
}

void Healthbar::_bind_methods() {
    ClassDB::bind_method(D_METHOD("step", "delta"), &Healthbar::step);

    ClassDB::bind_method(D_METHOD("_heart_origin", "index", "ui_scale"), &Healthbar::heart_origin);
    ClassDB::bind_method(D_METHOD("_build_red_masks"), &Healthbar::build_red_masks);
    ClassDB::bind_method(D_METHOD("_is_red", "px"), &Healthbar::is_red);
    ClassDB::bind_method(D_METHOD("_heart_state", "half_hearts_left"), &Healthbar::heart_state);
    ClassDB::bind_method(D_METHOD("_hotbar_floor", "ui_scale"), &Healthbar::hotbar_floor);
    ClassDB::bind_method(D_METHOD("_shatter", "old_health", "new_health"), &Healthbar::shatter);

    ClassDB::bind_method(D_METHOD("get_health"), &Healthbar::get_health);
    ClassDB::bind_method(D_METHOD("set_health", "health"), &Healthbar::set_health);
    ADD_PROPERTY(PropertyInfo(Variant::INT, "health"), "set_health", "get_health");

    ClassDB::bind_method(D_METHOD("get_shards"), &Healthbar::get_shards);
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "_shards", PROPERTY_HINT_NONE, "", PROPERTY_USAGE_NONE),
                 "", "get_shards");
    ClassDB::bind_method(D_METHOD("get_shatter_script"), &Healthbar::get_shatter_script);
    ADD_PROPERTY(PropertyInfo(Variant::OBJECT, "_shatter_script"), "", "get_shatter_script");
}

void Healthbar::_ready() {
    // Nearest, like every other GUI surface: the hearts are pixel art drawn at a
    // whole-unit size, so linear filtering can only blur them.
    set_texture_filter(CanvasItem::TEXTURE_FILTER_NEAREST);
    build_red_masks();
}

double Healthbar::ui_scale_now() const {
    Node* ui_scale = get_node_or_null("/root/UIScale");
    if (ui_scale == nullptr) {
        return kFallbackScale;
    }
    return static_cast<double>(ui_scale->get("value"));
}

double Healthbar::centered_origin(double viewport_px, double panel_units) const {
    Node* ui_scale = get_node_or_null("/root/UIScale");
    if (ui_scale == nullptr) {
        return std::floor((std::floor(viewport_px / kFallbackScale) - panel_units) * 0.5) *
               kFallbackScale;
    }
    return static_cast<double>(ui_scale->call("centered_origin", viewport_px, panel_units));
}

double Healthbar::edge_origin(double viewport_px, double panel_units, double inset_units) const {
    Node* ui_scale = get_node_or_null("/root/UIScale");
    if (ui_scale == nullptr) {
        return (std::floor(viewport_px / kFallbackScale) - panel_units - inset_units) *
               kFallbackScale;
    }
    return static_cast<double>(
        ui_scale->call("edge_origin", viewport_px, panel_units, inset_units));
}

Ref<Texture2D> Healthbar::heart_texture(int32_t state) const {
    if (state == kHeartFull) {
        return heart_full_;
    }
    if (state == kHeartHalf) {
        return heart_half_;
    }
    return heart_empty_;
}

void Healthbar::_process(double delta) {
    if (player_ == nullptr) {
        player_ = get_node_or_null("/root/Main/Player");
    }
    bool redraw = false;
    poll_ += delta;
    if (poll_ >= kPollInterval) {
        poll_ = 0.0;
        int32_t new_health = kMaxHealth;
        if (player_ != nullptr && player_->has_method("get_health")) {
            new_health = static_cast<int32_t>(
                std::clamp<int64_t>(static_cast<int64_t>(player_->call("get_health")), 0,
                                    kMaxHealth));
        }
        if (new_health < health_) {
            shatter(health_, new_health);
        }
        if (new_health != health_ || get_size() != last_size_ ||
            !approx_equal(ui_scale_now(), last_ui_scale_)) {
            health_ = new_health;
            last_size_ = get_size();
            last_ui_scale_ = ui_scale_now();
            redraw = true;
        }
    }
    // The pixels are moving for as long as they exist, so their fall alone keeps the
    // redraw gate open.
    if (shards_.is_valid() && static_cast<bool>(shards_->call("advance", delta))) {
        redraw = true;
    }
    if (redraw) {
        queue_redraw();
    }
}

void Healthbar::_draw() {
    if (hotbar_texture_.is_null()) {
        return;
    }
    const double ui_scale = ui_scale_now();
    const double heart_size = kHeartTexels * ui_scale;
    for (int32_t i = 0; i < kHeartCount; ++i) {
        const int32_t half_hearts_left = health_ - i * 2;
        draw_texture_rect(heart_texture(heart_state(half_hearts_left)),
                          Rect2(heart_origin(i, ui_scale), Vector2(heart_size, heart_size)), false);
    }
    if (shards_.is_valid()) {
        shards_->call("draw", this);
    }
}

void Healthbar::build_red_masks() {
    if (shatter_script_.is_null()) {
        return;
    }
    const Ref<Texture2D> order[3] = {heart_empty_, heart_half_, heart_full_};
    const Callable keep(this, "_is_red");
    for (int32_t i = 0; i < 3; ++i) {
        Variant mask = shatter_script_->call("mask_from_texture", order[i],
                                             Vector2i(kHeartTexels, kHeartTexels), keep);
        if (mask.get_type() == Variant::PACKED_BYTE_ARRAY) {
            red_masks_[i] = PackedByteArray(mask);
        }
    }
}

bool Healthbar::is_red(const Color& px) const {
    return px.a > 0.5 && px.r > 0.5 && px.g < 0.5 && px.b < 0.5;
}

int32_t Healthbar::heart_state(int32_t half_hearts_left) const {
    if (half_hearts_left >= 2) {
        return kHeartFull;
    }
    if (half_hearts_left == 1) {
        return kHeartHalf;
    }
    return kHeartEmpty;
}

// A hit's red: every texel that was red in the heart's old state and is not in its
// new one leaves as a shard of its own, from the texel it was drawn at. One strength
// for the whole hit, and the damage rides on `intensity` rather than on the strength
// so a bigger hit throws further AND lives longer.
void Healthbar::shatter(int32_t old_health, int32_t new_health) {
    if (hotbar_texture_.is_null() || shatter_script_.is_null() || shards_.is_null()) {
        return;
    }
    const double ui_scale = ui_scale_now();
    const double strength = shatter_script_->call("roll_strength");
    const int32_t intensity = std::max(old_health - new_health, 1);
    for (int32_t i = 0; i < kHeartCount; ++i) {
        const int32_t before = heart_state(old_health - i * 2);
        const int32_t after = heart_state(new_health - i * 2);
        if (after >= before) {
            continue;
        }
        PackedByteArray lost = shatter_script_->call("freed", red_masks_[before], red_masks_[after]);
        shards_->call("burst", lost, Vector2i(kHeartTexels, kHeartTexels), heart_origin(i, ui_scale),
                      ui_scale, Color(1.0, 0.0, 0.0), strength, PackedColorArray(), intensity,
                      hotbar_floor(ui_scale));
    }
}

// The hotbar's top edge, read off its art, as the floor. Built once per UI scale:
// the Surface carries the origin and texel size it was read at.
Variant Healthbar::hotbar_floor(double ui_scale) {
    if (floor_surface_.get_type() == Variant::NIL || !approx_equal(floor_scale_, ui_scale)) {
        if (surface_class_.is_valid() && hotbar_texture_.is_valid()) {
            const Vector2 at(
                centered_origin(get_size().x, hotbar_texture_->get_width()),
                edge_origin(get_size().y, hotbar_texture_->get_height(), 0.0));
            floor_surface_ = surface_class_->call("from_top_edge", hotbar_texture_, at, ui_scale);
            floor_scale_ = ui_scale;
        }
    }
    return floor_surface_;
}

Vector2 Healthbar::heart_origin(int32_t index, double ui_scale) const {
    if (hotbar_texture_.is_null()) {
        return Vector2();
    }
    const double hotbar_x = centered_origin(get_size().x, hotbar_texture_->get_width());
    const double hotbar_top = edge_origin(get_size().y, hotbar_texture_->get_height(), 0.0);
    const double heart_size = kHeartTexels * ui_scale;
    const double y = hotbar_top - kGapAboveHotbar * ui_scale - heart_size;
    return Vector2(hotbar_x + index * kHeartPitchTexels * ui_scale, y);
}
