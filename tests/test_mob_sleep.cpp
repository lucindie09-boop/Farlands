#include "doctest.h"

#include "engine/sleep_policy.hpp"

#include <cmath>
#include <vector>

using VoxelEngine::run_sleep;
using VoxelEngine::sleep_cutoff;
using VoxelEngine::SleepChange;
using VoxelEngine::SleepKnobs;
using VoxelEngine::SleepResult;
using VoxelEngine::SleepSlot;
using VoxelEngine::SleepWorld;

namespace {

constexpr float kFrame = 1.0f / 60.0f;
constexpr float kInf = INFINITY;

SleepSlot slot_at(float distance) {
    SleepSlot slot;
    slot.distance = distance;
    slot.speed = 0.0f;
    slot.on_ground = true;
    return slot;
}

// One frame of the policy over a single slot.
SleepResult step(SleepSlot& slot, int* budget = nullptr, float delta = kFrame,
                 const SleepWorld* world = nullptr, float cutoff = kInf, bool has_player = true,
                 const SleepKnobs& knobs = SleepKnobs{}) {
    SleepResult result;
    run_sleep(&slot, 1, delta, knobs, has_player, cutoff, world, budget, &result);
    return result;
}

bool solid(void* ctx, int) { return *static_cast<bool*>(ctx) != false; }

bool not_solid(void* ctx, int) {
    (void)ctx;
    return false;
}

} // namespace

TEST_CASE("a body parks only past its line plus the hysteresis, and wakes inside the line") {
    // 45 is past 40 + 2: parks on the first frame.
    SleepSlot parked = slot_at(45.0f);
    CHECK(step(parked).change == SleepChange::kPark);
    CHECK(parked.asleep);

    // 41 is outside the line but inside the hysteresis: it does not park...
    SleepSlot waiting = slot_at(41.0f);
    step(waiting);
    CHECK_FALSE(waiting.asleep);

    // ... and a body already parked at 41 stays parked, because the hysteresis is on the way out
    // only -- otherwise it would flap every time the crowd's ranking moved.
    parked.distance = 41.0f;
    step(parked);
    CHECK(parked.asleep);
}

TEST_CASE("a body with something to do never parks, and a parked body with something to do wakes") {
    SleepSlot busy = slot_at(200.0f);
    busy.busy = true;
    step(busy);
    CHECK_FALSE(busy.asleep);

    SleepSlot parked = slot_at(200.0f);
    step(parked);
    CHECK(parked.asleep);
    parked.busy = true;
    const SleepResult result = step(parked);
    CHECK_FALSE(parked.asleep);
    CHECK(result.change == SleepChange::kWake);
    // The script resets all three on the way out, so the next idle period starts from zero.
    CHECK(parked.seconds == doctest::Approx(0.0f));
    CHECK(parked.window == doctest::Approx(0.0f));
    CHECK_FALSE(parked.slept);
}

TEST_CASE("a body still carrying speed does not park, and its speed is cancelled on the park") {
    SleepSlot moving = slot_at(200.0f);
    moving.speed = 0.5f;
    SleepResult result = step(moving);
    CHECK_FALSE(moving.asleep);
    CHECK_FALSE(result.cancel_velocity);

    // Slower than the threshold but not at rest: parks, and the caller is told to cancel it.
    SleepSlot drifting = slot_at(200.0f);
    drifting.speed = 0.05f;
    result = step(drifting);
    CHECK(drifting.asleep);
    CHECK(result.cancel_velocity);

    // Exactly at rest: nothing to cancel.
    SleepSlot still = slot_at(200.0f);
    result = step(still);
    CHECK(still.asleep);
    CHECK_FALSE(result.cancel_velocity);
}

TEST_CASE("a body in the air does not park") {
    SleepSlot airborne = slot_at(200.0f);
    airborne.on_ground = false;
    step(airborne);
    CHECK_FALSE(airborne.asleep);
}

TEST_CASE("with no player, nothing parks and a parked body wakes") {
    // The distance is the only thing that could ever wake it, so parking everything here is a body
    // asleep for ever. The script's comment says nothing parks; the code said otherwise.
    SleepSlot idle = slot_at(200.0f);
    step(idle, nullptr, kFrame, nullptr, kInf, false);
    CHECK_FALSE(idle.asleep);

    SleepSlot parked = slot_at(200.0f);
    step(parked);
    CHECK(parked.asleep);
    const SleepResult result = step(parked, nullptr, kFrame, nullptr, kInf, false);
    CHECK_FALSE(parked.asleep);
    CHECK(result.change == SleepChange::kWake);
}

TEST_CASE("past the freeze radius a body parks outright, with no glimpse state to reach") {
    SleepSlot far = slot_at(100.0f);
    int budget = 0;  // no wake slots at all: the glimpse branch could not fire even if it reached it
    const SleepResult result = step(far, &budget);
    CHECK(far.asleep);
    CHECK(result.change == SleepChange::kPark);
    CHECK(budget == 0);
}

TEST_CASE("the glimpse window wakes a parked body for its length and then it holds again") {
    SleepSlot parked = slot_at(50.0f);
    step(parked);
    CHECK(parked.asleep);
    // Due for a glimpse: a full check with a slot to spend.
    parked.check = 0.0f;
    parked.seconds = 20.0f;
    int budget = 8;
    SleepResult result = step(parked, &budget);
    CHECK_FALSE(parked.asleep);
    CHECK(result.change == SleepChange::kWake);
    CHECK(parked.window == doctest::Approx(2.0f));
    CHECK(budget == 7);
    // The window drains while it is awake and not parked, without re-parking.
    result = step(parked, &budget);
    CHECK_FALSE(parked.asleep);
    CHECK(parked.window < 2.0f);
}

TEST_CASE("the wake budget caps how many bodies may wake on a frame") {
    std::vector<SleepSlot> slots(3, slot_at(50.0f));
    for (SleepSlot& slot : slots) {
        step(slot);
        CHECK(slot.asleep);
        slot.check = 0.0f;
        slot.seconds = 20.0f;
    }
    std::vector<SleepResult> out(slots.size());
    int budget = 1;
    run_sleep(slots.data(), 3, kFrame, SleepKnobs{}, true, kInf, nullptr, &budget, out.data());
    CHECK(budget == 0);
    int woke = 0;
    for (const SleepResult& result : out) {
        if (result.change == SleepChange::kWake) woke += 1;
    }
    CHECK(woke == 1);
}

TEST_CASE("the ground going out from under a parked body wakes it, with a window") {
    SleepSlot parked = slot_at(50.0f);
    // Staggered on the frame it parks, like the script: the first probe is due at once.
    step(parked);
    CHECK(parked.asleep);
    parked.support = 0.0f;
    const SleepWorld world{nullptr, not_solid};
    const SleepResult result = step(parked, nullptr, kFrame, &world);
    CHECK_FALSE(parked.asleep);
    CHECK(result.ground_lost);
    CHECK(result.probed);
    CHECK(result.change == SleepChange::kWake);
    CHECK(parked.window == doctest::Approx(2.0f));

    // And a park that finds the ground still there keeps it.
    SleepSlot supported = slot_at(50.0f);
    step(supported);
    supported.support = 0.0f;
    bool ground = true;
    const SleepWorld held{&ground, solid};
    const SleepResult kept = step(supported, nullptr, kFrame, &held);
    CHECK(supported.asleep);
    CHECK(kept.probed);
    CHECK_FALSE(kept.ground_lost);
    CHECK(kept.change == SleepChange::kNone);
}

TEST_CASE("a parked body far outside its line is throttled, and a near one is not") {
    // Far: the countdown runs down and the full check does not run, so `seconds` does not move.
    SleepSlot parked = slot_at(100.0f);
    step(parked);
    CHECK(parked.asleep);
    // Beyond the freeze radius every frame parks it, so bring it inside that and give it a check
    // timer to spend.
    parked.distance = 60.0f;
    parked.far = true;
    parked.check = 0.05f;
    const float seconds_before = parked.seconds;
    step(parked);
    CHECK(parked.asleep);
    CHECK(parked.check < 0.05f);
    CHECK(parked.check > 0.0f);  // the throttle kept it from being reset by a full check
    CHECK(parked.seconds == doctest::Approx(seconds_before));

    // Near the line the throttle is dropped: a full check runs, and it resets the countdown.
    SleepSlot near_line = slot_at(41.0f);
    step(near_line);  // asleep? 41 is inside 42, so this one never parked; force the state instead
    near_line.asleep = true;
    near_line.far = false;
    near_line.check = 0.05f;
    step(near_line);
    CHECK(near_line.check == doctest::Approx(0.1f));
}

TEST_CASE("a parked body inside its line wakes on the next check, not on the next glimpse") {
    SleepSlot parked = slot_at(50.0f);
    step(parked);
    CHECK(parked.asleep);
    parked.check = 0.0f;
    parked.far = false;
    parked.distance = 30.0f;  // the player walked up
    const SleepResult result = step(parked);
    CHECK_FALSE(parked.asleep);
    CHECK(result.change == SleepChange::kWake);
}

TEST_CASE("the cutoff is the budget's own nearest distance, and INF when the budget does not bind") {
    const float distances[] = {5.0f, 1.0f, 9.0f, 3.0f, 7.0f, 2.0f};
    CHECK(sleep_cutoff(distances, 6, 3) == doctest::Approx(3.0f));
    CHECK(sleep_cutoff(distances, 6, 1) == doctest::Approx(1.0f));
    CHECK(sleep_cutoff(distances, 6, 6) == kInf);
    CHECK(sleep_cutoff(distances, 6, 0) == kInf);
    // The input is not reordered: the caller's array is the crowd's own and it is reused.
    CHECK(distances[0] == doctest::Approx(5.0f));
}

TEST_CASE("a cutoff inside the radius pulls the line in, and a wider one does not") {
    // The budget's line is 20 blocks: a body 30 out is past it and parks, even though 30 is well
    // inside `radius`.
    SleepSlot pulled_in = slot_at(30.0f);
    step(pulled_in, nullptr, kFrame, nullptr, 20.0f);
    CHECK(pulled_in.asleep);

    // The budget's line is 35: a body 30 out is inside it and stays awake.
    SleepSlot inside = slot_at(30.0f);
    step(inside, nullptr, kFrame, nullptr, 35.0f);
    CHECK_FALSE(inside.asleep);

    // A line wider than the radius cannot widen it: 45 is past `radius` either way.
    SleepSlot beyond = slot_at(45.0f);
    step(beyond, nullptr, kFrame, nullptr, 100.0f);
    CHECK(beyond.asleep);
}
