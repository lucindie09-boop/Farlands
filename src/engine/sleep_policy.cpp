#include "engine/sleep_policy.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace VoxelEngine {

namespace {

// The sleep hold: spend this frame parked. Returns whether the body is parked after it.
//
// The ground probe runs on its own timer because a parked body is neither stepped nor collided, so
// nothing else would ever tell it the ground went away.
bool hold_slot(SleepSlot& slot, const SleepKnobs& knobs, const SleepWorld* world, int index,
               float delta, SleepResult& result) {
    // Checked on the way IN only: once parked the crowd stops pushing it, so its speed cannot grow.
    if (!slot.asleep && slot.speed > knobs.still_speed) return false;
    slot.slept = true;
    const bool parking = !slot.asleep;
    slot.asleep = true;

    slot.support -= delta;
    if (slot.support <= 0.0f) {
        slot.support = knobs.support_every;
        result.probed = true;
        // Not solid: the ground went out from under it, so WAKE it rather than only opening a
        // window -- a window alone leaves the flag set while the body steps and falls, the crowd
        // keeps it out of the solve for the whole fall, and the fall shows up in every reading of a
        // parked body's speed.
        if (world != nullptr && world->ground_solid != nullptr &&
            !world->ground_solid(world->ctx, index)) {
            slot.window = knobs.wake_for;
            slot.asleep = false;
            result.ground_lost = true;
            result.change = SleepChange::kWake;
            return false;
        }
    }

    // Last, and only once it is parked for certain: nothing integrates a parked body, so a speed it
    // parks with is one it can never spend, and the crowd's solver would keep adding to it every
    // tick. `push` adds, so the caller's negative is the exact inverse.
    if (parking) result.change = SleepChange::kPark;
    if (parking && !slot.busy && slot.speed != 0.0f) result.cancel_velocity = true;
    return true;
}

// The sleep frame: the full check. Returns whether the body is parked after it.
bool full_check(SleepSlot& slot, const SleepKnobs& knobs, float line, float delta,
                const SleepWorld* world, int index, int* wake_slots_left, SleepResult& result) {
    slot.check = knobs.check_every;
    const float distance = slot.distance;
    // How far outside its line it is decides whether it may skip frames at all: near the line it is
    // checked every frame, so a wake is one frame late instead of one period.
    slot.far = distance - line > knobs.near_margin;

    // The hysteresis is on the way OUT only: it parks past `line + hysteresis` and, being parked,
    // wakes as soon as it is back inside `line`.
    float park_line = line;
    if (!slot.asleep) park_line += knobs.hysteresis;

    if (slot.busy || distance <= park_line || !slot.on_ground) {
        if (slot.asleep) {
            slot.asleep = false;
            result.change = SleepChange::kWake;
        }
        slot.seconds = 0.0f;
        slot.window = 0.0f;
        slot.slept = false;
        return false;
    }

    slot.seconds += delta;
    if (slot.window > 0.0f) {
        slot.window -= delta;
        return false;
    }
    // Tier two: there is no glimpse to wait for at this range, so it parks on every idle frame.
    if (distance > knobs.freeze_radius) {
        return hold_slot(slot, knobs, world, index, delta, result);
    }
    if (!slot.slept && slot.seconds < knobs.idle_before_park) {
        return hold_slot(slot, knobs, world, index, delta, result);
    }
    const int budget = wake_slots_left != nullptr ? *wake_slots_left : 0;
    if (slot.seconds < knobs.wake_every || budget <= 0) {
        return hold_slot(slot, knobs, world, index, delta, result);
    }
    // Its glimpse: awake for `wake_for`, and the wait for the next one starts over.
    if (wake_slots_left != nullptr) *wake_slots_left -= 1;
    slot.seconds = 0.0f;
    slot.window = knobs.wake_for;
    if (slot.asleep) {
        slot.asleep = false;
        result.change = SleepChange::kWake;
    }
    return false;
}

} // namespace

void run_sleep(SleepSlot* slots, int count, float delta, const SleepKnobs& knobs, bool has_player,
               float cutoff, const SleepWorld* world, int* wake_slots_left, SleepResult* out) {
    if (slots == nullptr || count <= 0 || out == nullptr) return;

    float line = knobs.radius;
    if (has_player && std::isfinite(cutoff)) line = std::min(line, cutoff);

    for (int i = 0; i < count; ++i) {
        SleepSlot& slot = slots[i];
        SleepResult& result = out[i];
        result = SleepResult{};

        // With no player there is nothing to measure and nothing that could wake a sleeper, so the
        // throttle must not come first: a far parked body taking the throttled path would hold the
        // flag set for ever without ever reaching a full check.
        if (!has_player) {
            slot.check = knobs.check_every;
            if (slot.asleep) {
                slot.asleep = false;
                result.change = SleepChange::kWake;
            }
            slot.seconds = 0.0f;
            slot.window = 0.0f;
            continue;
        }

        // the frame pass's parked throttle, in the same place and with the same conditions: the
        // damage drain ran every frame and everything else waited for `check_every`. `busy` stands in
        // for the script's no-target check here -- a body that has been hit is a body that is awake,
        // and a PARKED body cannot be carrying a route.
        if (slot.asleep && slot.check > 0.0f && !slot.busy && slot.far) {
            slot.check -= delta;
            hold_slot(slot, knobs, world, i, delta, result);
            continue;
        }
        full_check(slot, knobs, line, delta, world, i, wake_slots_left, result);
    }
}

float sleep_cutoff(const float* distances, int count, int budget) {
    const float far = std::numeric_limits<float>::infinity();
    if (distances == nullptr || count <= 0 || budget <= 0 || count <= budget) return far;
    // One copy, one nth_element, no sort: this runs five times a second over the whole crowd and
    // only one order statistic is wanted. The buffer is per call rather than a static because the
    // crowd is the only caller and it already owns its own reusable array.
    std::vector<float> scratch(distances, distances + count);
    const int nth = std::min(budget, count) - 1;
    std::nth_element(scratch.begin(), scratch.begin() + nth, scratch.end());
    return scratch[static_cast<std::size_t>(nth)];
}

} // namespace VoxelEngine
