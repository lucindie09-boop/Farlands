#ifndef FARLANDS_GODOT_BINDINGS_GOBLIN_SIM_VIEW_HPP
#define FARLANDS_GODOT_BINDINGS_GOBLIN_SIM_VIEW_HPP

#include <godot_cpp/classes/ref.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/core/object.hpp>
#include <godot_cpp/variant/vector3.hpp>

#include <cstdint>
#include <type_traits>
#include <utility>

#include "godot_bindings/mob_body.hpp"

// The movement sim as the script held it: `var _sim: RefCounted`.
//
// In the game the sim is a `MobBody` and every call here is the direct one. A probe, though, hands
// the body a SCRIPTED stand-in -- `probe_goblin_corner`, `probe_rise_giveup`, `probe_swim_route`
// and `probe_goblin_flee` all build a `RefCounted` whose methods answer for a world they control --
// and the script called those duck-typed, exactly like any other. Typing the field as
// `Ref<MobBody>` would silently refuse those probes' bodies (the assignment converts to null)
// and the next tick would dereference nothing.
//
// So the field is this pair: the typed pointer when the object really is the engine's sim, and the
// `Ref<RefCounted>` for everything else. The rule -- typed path first, the script's own method name
// otherwise -- lives in `call_sim`, once; each forwarder below is only the typed call and the name
// the stand-in answers to.
class SimView {
public:
    SimView() = default;

    void set(const godot::Ref<godot::RefCounted>& ref) {
        ref_ = ref;
        body_ = godot::Object::cast_to<MobBody>(ref.ptr());
    }

    [[nodiscard]] bool valid() const { return body_ != nullptr || ref_.is_valid(); }
    [[nodiscard]] godot::Ref<godot::RefCounted> ref() const { return ref_; }

    [[nodiscard]] int64_t get_tick_count() const {
        return call_sim([](MobBody* b) { return b->get_tick_count(); }, "get_tick_count");
    }
    [[nodiscard]] godot::Vector3 get_tick_position() const {
        return call_sim([](MobBody* b) { return b->get_tick_position(); },
                        "get_tick_position");
    }
    [[nodiscard]] godot::Vector3 get_position() const {
        return call_sim([](MobBody* b) { return b->get_position(); }, "get_position");
    }
    [[nodiscard]] bool is_on_ground() const {
        return call_sim([](MobBody* b) { return b->is_on_ground(); }, "is_on_ground");
    }
    [[nodiscard]] bool is_in_water() const {
        return call_sim([](MobBody* b) { return b->is_in_water(); }, "is_in_water");
    }
    [[nodiscard]] godot::Vector3 get_velocity() const {
        return call_sim([](MobBody* b) { return b->get_velocity(); }, "get_velocity");
    }
    [[nodiscard]] bool is_solid_at(int32_t x, int32_t y, int32_t z) const {
        return call_sim(
            [x, y, z](MobBody* b) { return b->is_solid_at(x, y, z); }, "is_solid_at", x, y, z);
    }
    [[nodiscard]] bool is_liquid_at(int32_t x, int32_t y, int32_t z) const {
        return call_sim(
            [x, y, z](MobBody* b) { return b->is_liquid_at(x, y, z); }, "is_liquid_at", x, y, z);
    }
    [[nodiscard]] double get_eye_height() const {
        // The sim holds these as float, the script as double: widen on the typed path so the two
        // worlds hand back the same number the script's forwarder used to.
        return call_sim([](MobBody* b) { return static_cast<double>(b->get_eye_height()); },
                        "get_eye_height");
    }
    [[nodiscard]] godot::Vector3 body_size() const {
        return call_sim([](MobBody* b) { return b->body_size(); }, "body_size");
    }
    void reset(const godot::Vector3& to) const {
        call_sim([&to](MobBody* b) { b->reset(to); }, "reset", to);
    }
    [[nodiscard]] bool shove(const godot::Vector3& at, const godot::Vector3& extra) const {
        return call_sim([&](MobBody* b) { return b->shove(at, extra); }, "shove", at, extra);
    }
    [[nodiscard]] double mitigate(double amount) const {
        return call_sim(
            [amount](MobBody* b) {
                return static_cast<double>(b->mitigate(static_cast<float>(amount)));
            },
            "mitigate", amount);
    }
    [[nodiscard]] double consume_damage() const {
        return call_sim([](MobBody* b) { return static_cast<double>(b->consume_damage()); },
                        "consume_damage");
    }
    void push(const godot::Vector3& velocity) const {
        call_sim([&velocity](MobBody* b) { b->push(velocity); }, "push", velocity);
    }
    void step(double delta, const godot::Vector3& wish, bool jump, bool sprint, bool sneak,
              double yaw, double speed) const {
        call_sim(
            [&](MobBody* b) {
                b->step(delta, wish, jump, sprint, sneak, static_cast<float>(yaw),
                        static_cast<float>(speed));
            },
            "step", delta, wish, jump, sprint, sneak, yaw, speed);
    }
    void set_step_height(double blocks) const {
        call_sim(
            [blocks](MobBody* b) { b->set_step_height(static_cast<float>(blocks)); },
            "set_step_height", blocks);
    }
    void set_body_height(double blocks) const {
        call_sim(
            [blocks](MobBody* b) { b->set_body_height(static_cast<float>(blocks)); },
            "set_body_height", blocks);
    }
    void set_safe_fall_distance(double blocks) const {
        call_sim(
            [blocks](MobBody* b) { b->set_safe_fall_distance(static_cast<float>(blocks)); },
            "set_safe_fall_distance", blocks);
    }
    void set_fall_damage_multiplier(double multiplier) const {
        call_sim(
            [multiplier](MobBody* b) {
                b->set_fall_damage_multiplier(static_cast<float>(multiplier));
            },
            "set_fall_damage_multiplier", multiplier);
    }
    void set_knockback_resistance(double share) const {
        call_sim(
            [share](MobBody* b) { b->set_knockback_resistance(static_cast<float>(share)); },
            "set_knockback_resistance", share);
    }
    void set_armor_points(double points) const {
        call_sim(
            [points](MobBody* b) { b->set_armor_points(static_cast<float>(points)); },
            "set_armor_points", points);
    }

private:
    // The one place the two worlds differ: the engine's sim is called directly, and anything else is
    // a script whose method of that name answers. `typed` is a callable taking the pointer, so the
    // argument shapes (and the float narrowing the binding does) stay with the forwarder that knows
    // them, while the branch and the return conversion stay here.
    template <typename Fn, typename... Args>
    auto call_sim(Fn&& typed, const char* method, Args&&... args) const
        -> decltype(typed(static_cast<MobBody*>(nullptr))) {
        using R = decltype(typed(static_cast<MobBody*>(nullptr)));
        if (body_ != nullptr) {
            return typed(body_);
        }
        return from_variant<R>(ref_->call(method, std::forward<Args>(args)...));
    }

    template <typename R>
    [[nodiscard]] static R from_variant(const godot::Variant& value) {
        if constexpr (std::is_void_v<R>) {
            (void)value;
            return;
        } else if constexpr (std::is_same_v<R, godot::Vector3>) {
            return godot::Vector3(value);
        } else {
            return static_cast<R>(value);
        }
    }

    MobBody* body_ = nullptr;
    godot::Ref<godot::RefCounted> ref_;
};

#endif // FARLANDS_GODOT_BINDINGS_GOBLIN_SIM_VIEW_HPP
