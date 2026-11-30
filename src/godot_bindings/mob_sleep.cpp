#include "godot_bindings/mob_sleep.hpp"

#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/variant.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

#include "godot_bindings/mob_body.hpp"

using namespace godot;
using namespace VoxelEngine;

namespace {

// How often the crowd's awake line is re-ranked, in physics frames: five times a second, the
// script's own cadence, against ten for the check the line feeds.
constexpr int kCutoffEvery = 12;

Variant knob(const Dictionary& knobs, const char* key) {
    if (!knobs.has(key)) return Variant();
    return knobs[key];
}

float float_knob(const Dictionary& knobs, const char* key, float fallback) {
    const Variant value = knob(knobs, key);
    if (value.get_type() == Variant::NIL) return fallback;
    return static_cast<float>(value);
}

int int_knob(const Dictionary& knobs, const char* key, int fallback) {
    const Variant value = knob(knobs, key);
    if (value.get_type() == Variant::NIL) return fallback;
    return static_cast<int>(value);
}

} // namespace

void MobSleep::_bind_methods() {
    ClassDB::bind_method(D_METHOD("configure", "knobs"), &MobSleep::configure);
    ClassDB::bind_method(D_METHOD("register_body", "sim", "owner_id"), &MobSleep::register_body);
    ClassDB::bind_method(D_METHOD("unregister", "slot"), &MobSleep::unregister);
    ClassDB::bind_method(D_METHOD("set_busy", "slot", "busy"), &MobSleep::set_busy);
    ClassDB::bind_method(D_METHOD("wake", "slot", "window"), &MobSleep::wake);
    ClassDB::bind_method(D_METHOD("run", "delta", "player", "has_player"), &MobSleep::run);
    ClassDB::bind_method(D_METHOD("get_hurt"), &MobSleep::get_hurt);
    ClassDB::bind_method(D_METHOD("get_owner", "slot"), &MobSleep::get_owner);
    ClassDB::bind_method(D_METHOD("get_count"), &MobSleep::get_count);
    ClassDB::bind_method(D_METHOD("get_parked"), &MobSleep::get_parked);
    ClassDB::bind_method(D_METHOD("get_cutoff"), &MobSleep::get_cutoff);
}

void MobSleep::configure(const Dictionary& knobs) {
    knobs_.radius = float_knob(knobs, "radius", knobs_.radius);
    knobs_.hysteresis = float_knob(knobs, "hysteresis", knobs_.hysteresis);
    knobs_.still_speed = float_knob(knobs, "still_speed", knobs_.still_speed);
    knobs_.freeze_radius = float_knob(knobs, "freeze_radius", knobs_.freeze_radius);
    knobs_.idle_before_park = float_knob(knobs, "idle_before_park", knobs_.idle_before_park);
    knobs_.wake_every = float_knob(knobs, "wake_every", knobs_.wake_every);
    knobs_.wake_for = float_knob(knobs, "wake_for", knobs_.wake_for);
    knobs_.support_every = float_knob(knobs, "support_every", knobs_.support_every);
    knobs_.check_every = float_knob(knobs, "check_every", knobs_.check_every);
    knobs_.near_margin = float_knob(knobs, "near_margin", knobs_.near_margin);
    knobs_.wake_slots_per_frame = int_knob(knobs, "wake_slots", knobs_.wake_slots_per_frame);
    cutoff_budget_ = int_knob(knobs, "cutoff_budget", cutoff_budget_);
}

bool MobSleep::slot_live(int64_t slot) const {
    return slot >= 0 && slot < static_cast<int64_t>(entries_.size()) &&
           entries_[static_cast<size_t>(slot)].sim.is_valid();
}

int64_t MobSleep::register_body(const Ref<MobBody>& sim, int64_t owner_id) {
    if (!sim.is_valid()) return -1;
    int64_t slot = -1;
    if (!free_slots_.empty()) {
        slot = free_slots_.back();
        free_slots_.pop_back();
        entries_[static_cast<size_t>(slot)] = Entry{sim, owner_id};
    } else {
        slot = static_cast<int64_t>(entries_.size());
        entries_.push_back(Entry{sim, owner_id});
        policy_.push_back(SleepSlot{});
    }
    // A slot reused by a spawn starts clean: nothing of the body that had it before carries over.
    policy_[static_cast<size_t>(slot)] = SleepSlot{};
    // Staggered, spread by slot: a crowd that parks on one frame would otherwise probe the ground
    // on one frame every `support_every` and stay in step for the whole session.
    const float step = knobs_.support_every / 8.0f;
    policy_[static_cast<size_t>(slot)].support = step * static_cast<float>(slot % 8);
    return slot;
}

void MobSleep::unregister(int64_t slot) {
    if (slot < 0 || slot >= static_cast<int64_t>(entries_.size())) return;
    const size_t index = static_cast<size_t>(slot);
    if (!entries_[index].sim.is_valid()) return;
    entries_[index] = Entry{};
    policy_[index] = SleepSlot{};
    free_slots_.push_back(slot);
}

void MobSleep::set_busy(int64_t slot, bool busy) {
    if (!slot_live(slot)) return;
    policy_[static_cast<size_t>(slot)].busy = busy;
}

void MobSleep::wake(int64_t slot, float window) {
    if (!slot_live(slot)) return;
    SleepSlot& policy = policy_[static_cast<size_t>(slot)];
    policy.asleep = false;
    policy.window = std::max(window, 0.0f);
}

int64_t MobSleep::get_owner(int64_t slot) const {
    if (!slot_live(slot)) return 0;
    return entries_[static_cast<size_t>(slot)].owner;
}

int64_t MobSleep::get_count() const {
    int64_t live = 0;
    for (const Entry& entry : entries_) {
        if (entry.sim.is_valid()) live += 1;
    }
    return live;
}

int64_t MobSleep::get_parked() const { return parked_; }

float MobSleep::get_cutoff() const { return cutoff_; }

bool MobSleep::ground_solid(void* ctx, int slot) {
    auto* self = static_cast<MobSleep*>(ctx);
    const size_t index = static_cast<size_t>(slot);
    if (index >= self->entries_.size() || !self->entries_[index].sim.is_valid()) return true;
    const Vector3 feet = self->entries_[index].sim->get_tick_position();
    // The block under the feet, through the predicate the step's own collision uses: a liquid is
    // not support, which is what keeps a parked body from standing on water.
    return self->entries_[index].sim->is_solid_at(static_cast<int32_t>(std::floor(feet.x)),
                                                  static_cast<int32_t>(std::floor(feet.y)) - 1,
                                                  static_cast<int32_t>(std::floor(feet.z)));
}

PackedInt32Array MobSleep::run(float delta, const Vector3& player, bool has_player) {
    PackedInt32Array events;
    hurt_ = PackedFloat32Array();
    const int count = static_cast<int>(entries_.size());
    if (count == 0) {
        parked_ = 0;
        return events;
    }

    // The distances, computed here rather than in a script loop: it is the same pass the cutoff
    // ranking needs, and a freed slot is simply INF (it can neither park nor wake).
    std::vector<float> distances(static_cast<size_t>(count), std::numeric_limits<float>::infinity());
    std::vector<float> live;
    live.reserve(static_cast<size_t>(count));
    std::vector<float> speeds(static_cast<size_t>(count), 0.0f);
    int live_count = 0;
    for (int i = 0; i < count; ++i) {
        const Entry& entry = entries_[static_cast<size_t>(i)];
        if (!entry.sim.is_valid()) continue;
        live_count += 1;
        // The tick position, not the node's: the node is interpolated for drawing.
        const Vector3 at = entry.sim->get_tick_position();
        const float distance = has_player ? at.distance_to(player) : 0.0f;
        distances[static_cast<size_t>(i)] = distance;
        live.push_back(distance);
        speeds[static_cast<size_t>(i)] = static_cast<float>(entry.sim->get_velocity().length());
        policy_[static_cast<size_t>(i)].distance = distance;
        policy_[static_cast<size_t>(i)].speed = speeds[static_cast<size_t>(i)];
        policy_[static_cast<size_t>(i)].on_ground = entry.sim->is_on_ground();
    }
    if (live_count == 0) {
        parked_ = 0;
        return events;
    }

    // The awake line, re-ranked every `kCutoffEvery` runs -- and on the first, or a crowd would
    // spend its first fifth of a second with a line of INF.
    if (cutoff_countdown_ <= 0) {
        cutoff_countdown_ = kCutoffEvery;
        cutoff_ = sleep_cutoff(live.data(), static_cast<int>(live.size()), cutoff_budget_);
    }
    cutoff_countdown_ -= 1;

    std::vector<SleepResult> results(static_cast<size_t>(count));
    int budget = knobs_.wake_slots_per_frame;
    const SleepWorld world{this, &MobSleep::ground_solid};
    run_sleep(policy_.data(), count, delta, knobs_, has_player, cutoff_, &world, &budget,
              results.data());

    int64_t parked = 0;
    for (int i = 0; i < count; ++i) {
        const size_t index = static_cast<size_t>(i);
        Entry& entry = entries_[index];
        if (!entry.sim.is_valid()) continue;

        // The drain, for every body and not only a parked one: a hit that lands is a hit, and the
        // event is dispatched by the crowd node with the node's validity checked there.
        const float hurt = entry.sim->consume_damage();
        if (hurt > 0.0f) {
            events.push_back(i * 4 + 3);
            hurt_.push_back(hurt);
        }
        // The arrays are PARALLEL: every event gets a hurt entry, zero for the ones that are not
        // hurts. Pushing only for hurt events made `hurts[i]` read another slot's amount, or run
        // off the end into a 0.0 that silently dropped the hit.
        if (results[index].change == SleepChange::kPark) {
            if (results[index].cancel_velocity) {
                // `push` adds, so the negative is the exact inverse: a parked body starts at rest
                // and the pose stops reading motion that never happens.
                const Vector3 resting = entry.sim->get_velocity();
                if (resting != Vector3(0.0f, 0.0f, 0.0f)) entry.sim->push(-resting);
            }
            events.push_back(i * 4 + 1);
            hurt_.push_back(0.0f);
        } else if (results[index].change == SleepChange::kWake) {
            events.push_back(i * 4 + 2);
            hurt_.push_back(0.0f);
        }
        if (policy_[index].asleep) parked += 1;
    }
    parked_ = parked;
    return events;
}

PackedFloat32Array MobSleep::get_hurt() const { return hurt_; }
