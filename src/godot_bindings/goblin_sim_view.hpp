#ifndef FARLANDS_GODOT_BINDINGS_GOBLIN_SIM_VIEW_HPP
#define FARLANDS_GODOT_BINDINGS_GOBLIN_SIM_VIEW_HPP

#include <godot_cpp/classes/ref.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/core/object.hpp>
#include <godot_cpp/variant/vector3.hpp>

#include <cstdint>

#include "godot_bindings/mob_body.hpp"

// The movement sim as the script held it: `var _sim: RefCounted`.
//
// In the game the sim is a `MobBody` and every call here is the direct one. A probe, though, hands
// the body a SCRIPTED stand-in -- `probe_goblin_corner`, `probe_rise_giveup`, `probe_swim_route`
// and `probe_goblin_flee` all build a `RefCounted` whose methods answer for a world they control --
// and the script called those duck-typed, exactly like any other. Typing the field as
// `Ref<MobBody>` would silently refuse those five probes' bodies (the assignment converts to null)
// and the next tick would dereference nothing.
//
// So the field is this pair: the typed pointer when the object really is the engine's sim, and the
// `Ref<RefCounted>` for everything else. The branch is per call and the typed path is first, which
// keeps the game's frame identical to a direct call.
class SimView {
public:
    SimView() = default;

    void set(const godot::Ref<godot::RefCounted>& ref) {
        ref_ = ref;
        body_ = godot::Object::cast_to<MobBody>(ref.ptr());
    }

    [[nodiscard]] bool valid() const { return body_ != nullptr || ref_.is_valid(); }
    [[nodiscard]] godot::Ref<godot::RefCounted> ref() const { return ref_; }
    [[nodiscard]] MobBody* typed() const { return body_; }

    [[nodiscard]] int64_t get_tick_count() const {
        return body_ != nullptr ? body_->get_tick_count()
                                : static_cast<int64_t>(ref_->call("get_tick_count"));
    }
    [[nodiscard]] godot::Vector3 get_tick_position() const {
        return body_ != nullptr ? body_->get_tick_position()
                                : godot::Vector3(ref_->call("get_tick_position"));
    }
    [[nodiscard]] godot::Vector3 get_position() const {
        return body_ != nullptr ? body_->get_position()
                                : godot::Vector3(ref_->call("get_position"));
    }
    [[nodiscard]] bool is_on_ground() const {
        return body_ != nullptr ? body_->is_on_ground()
                                : static_cast<bool>(ref_->call("is_on_ground"));
    }
    [[nodiscard]] bool is_in_water() const {
        return body_ != nullptr ? body_->is_in_water()
                                : static_cast<bool>(ref_->call("is_in_water"));
    }
    [[nodiscard]] godot::Vector3 get_velocity() const {
        return body_ != nullptr ? body_->get_velocity()
                                : godot::Vector3(ref_->call("get_velocity"));
    }
    [[nodiscard]] bool is_solid_at(int32_t x, int32_t y, int32_t z) const {
        return body_ != nullptr ? body_->is_solid_at(x, y, z)
                                : static_cast<bool>(ref_->call("is_solid_at", x, y, z));
    }
    [[nodiscard]] bool is_liquid_at(int32_t x, int32_t y, int32_t z) const {
        return body_ != nullptr ? body_->is_liquid_at(x, y, z)
                                : static_cast<bool>(ref_->call("is_liquid_at", x, y, z));
    }
    [[nodiscard]] double get_eye_height() const {
        return body_ != nullptr ? body_->get_eye_height()
                                : static_cast<double>(ref_->call("get_eye_height"));
    }
    [[nodiscard]] godot::Vector3 body_size() const {
        return body_ != nullptr ? body_->body_size()
                                : godot::Vector3(ref_->call("body_size"));
    }
    void reset(const godot::Vector3& to) const {
        if (body_ != nullptr) {
            body_->reset(to);
        } else {
            ref_->call("reset", to);
        }
    }
    [[nodiscard]] bool shove(const godot::Vector3& at, const godot::Vector3& extra) const {
        return body_ != nullptr ? body_->shove(at, extra)
                                : static_cast<bool>(ref_->call("shove", at, extra));
    }
    [[nodiscard]] double mitigate(double amount) const {
        return body_ != nullptr ? body_->mitigate(static_cast<float>(amount))
                                : static_cast<double>(ref_->call("mitigate", amount));
    }
    [[nodiscard]] double consume_damage() const {
        return body_ != nullptr ? body_->consume_damage()
                                : static_cast<double>(ref_->call("consume_damage"));
    }
    void push(const godot::Vector3& velocity) const {
        if (body_ != nullptr) {
            body_->push(velocity);
        } else {
            ref_->call("push", velocity);
        }
    }
    void step(double delta, const godot::Vector3& wish, bool jump, bool sprint, bool sneak,
              double yaw, double speed) const {
        if (body_ != nullptr) {
            body_->step(delta, wish, jump, sprint, sneak, static_cast<float>(yaw),
                        static_cast<float>(speed));
        } else {
            ref_->call("step", delta, wish, jump, sprint, sneak, yaw, speed);
        }
    }
    void set_step_height(double blocks) const {
        if (body_ != nullptr) {
            body_->set_step_height(static_cast<float>(blocks));
        } else {
            ref_->call("set_step_height", blocks);
        }
    }
    void set_body_height(double blocks) const {
        if (body_ != nullptr) {
            body_->set_body_height(static_cast<float>(blocks));
        } else {
            ref_->call("set_body_height", blocks);
        }
    }
    void set_safe_fall_distance(double blocks) const {
        if (body_ != nullptr) {
            body_->set_safe_fall_distance(static_cast<float>(blocks));
        } else {
            ref_->call("set_safe_fall_distance", blocks);
        }
    }
    void set_fall_damage_multiplier(double multiplier) const {
        if (body_ != nullptr) {
            body_->set_fall_damage_multiplier(static_cast<float>(multiplier));
        } else {
            ref_->call("set_fall_damage_multiplier", multiplier);
        }
    }
    void set_knockback_resistance(double share) const {
        if (body_ != nullptr) {
            body_->set_knockback_resistance(static_cast<float>(share));
        } else {
            ref_->call("set_knockback_resistance", share);
        }
    }
    void set_armor_points(double points) const {
        if (body_ != nullptr) {
            body_->set_armor_points(static_cast<float>(points));
        } else {
            ref_->call("set_armor_points", points);
        }
    }

private:
    MobBody* body_ = nullptr;
    godot::Ref<godot::RefCounted> ref_;
};

#endif // FARLANDS_GODOT_BINDINGS_GOBLIN_SIM_VIEW_HPP
