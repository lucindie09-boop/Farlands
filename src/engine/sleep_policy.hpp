#ifndef FARLANDS_SLEEP_POLICY_HPP
#define FARLANDS_SLEEP_POLICY_HPP

// -----------------------------------------------------------------------------
// The crowd's sleep policy, out of the scripts and out of the per-body frame.
//
// Every body used to run this itself, every physics frame: a distance to the player, a crowd cutoff
// read, an on-ground test, a damage drain and (parked) a support probe -- for a decision that cannot
// change more often than the crowd re-ranks. At a hundred bodies that is the largest bucket in the
// `Goblins` row, and it is the same handful of comparisons a hundred times.
//
// This is that policy as arithmetic over a flat array of slots, so it can be checked on its own
// (`tests/test_mob_sleep.cpp`) and run for a whole crowd in one call. It is a PORT: the rules, their
// order and their thresholds are `scripts/goblin.gd`'s `_sleep_frame` / `_sleep_hold` / the parked
// throttle in `_frame_body`, and the places where that code and its own comments disagree are called
// out rather than quietly fixed.
//
// What the caller owns, because it is a world or a node question rather than a policy one:
//
//   * the DISTANCE to the player per slot, computed for the whole crowd in one pass (the cutoff
//     ranking needs the same numbers);
//   * whether the ground is still under the body -- one `is_solid_at` per slot, and the only world
//     query a parked body ever makes;
//   * the damage drain: a hit is a reason to wake, but whether a hit landed is the sim's answer;
//   * the TRANSITIONS. A park is `set_physics_process(false)` and a held pose; a wake is the
//     reverse. The policy only says which, and the wake budget decides how many may happen on a
//     frame.
// -----------------------------------------------------------------------------

#include <cstdint>

namespace VoxelEngine {

// The `SLEEP_*` set the policy needs, handed in once: `goblin.gd` stays the owner of the numbers, so
// a probe can bend one without a rebuild.
struct SleepKnobs {
    float radius = 40.0f;           // SLEEP_RADIUS: the far line.
    float hysteresis = 2.0f;        // SLEEP_HYSTERESIS: parks past line + this, wakes inside line.
    float still_speed = 0.1f;       // SLEEP_STILL_SPEED: faster than this does not park yet.
    float freeze_radius = 72.0f;    // SLEEP_FREEZE_RADIUS: past this, no glimpse -- parks outright.
    float idle_before_park = 5.0f;  // SLEEP_IDLE_BEFORE_PARK. Inert; see `run_sleep`.
    float wake_every = 20.0f;       // SLEEP_WAKE_EVERY: a glimpse every this many seconds.
    float wake_for = 2.0f;          // SLEEP_WAKE_FOR: and it lasts this long.
    float support_every = 0.5f;     // SLEEP_SUPPORT_EVERY: the ground probe's period.
    float check_every = 0.1f;       // SLEEP_CHECK_EVERY: a parked body's distance re-check.
    float near_margin = 4.0f;       // SLEEP_NEAR_MARGIN: inside line + this, never throttled.
    int wake_slots_per_frame = 8;   // MobCrowd.WAKE_SLOTS_PER_FRAME.
};

// One body's policy state plus this frame's inputs.
struct SleepSlot {
    // Inputs the caller pushes when they change, not every frame.
    bool busy = false;      // a route, a plan in flight, or an enemy: the script's three wake events.
    bool on_ground = true;

    // State the policy owns.
    bool asleep = false;
    bool slept = false;    // parked at least once since it last had something to do.
    bool far = true;       // the last full check found it beyond `near_margin`.
    float seconds = 0.0f;  // parked for this long; see the accumulator note in `run_sleep`.
    float window = 0.0f;   // what is left of the glimpse it is awake for.
    float check = 0.0f;    // countdown to the next distance check while parked.
    float support = 0.0f;  // countdown to the next ground probe while parked.

    // Per frame, from the caller.
    float distance = 0.0f;  // to the player, in blocks; ignored when there is no player.
    float speed = 0.0f;     // the body's speed this frame, for the still test on the way in.
};

// The one world question the policy asks: is the block under this slot's feet still solid? Called
// only when that slot's probe timer has expired, so a hundred parked bodies make about a hundred
// calls a second between them rather than a hundred a frame.
struct SleepWorld {
    void* ctx = nullptr;
    bool (*ground_solid)(void* ctx, int slot) = nullptr;
};

enum class SleepChange : std::uint8_t {
    kNone = 0,  // nothing happened: still parked, or still awake.
    kPark = 1,  // park it: stop its physics, hold its pose, count it asleep.
    kWake = 2,  // wake it: start its physics, drop the held pose.
};

struct SleepResult {
    SleepChange change = SleepChange::kNone;
    // On a park: its speed was non-zero and has to be cancelled (`sim->push(-v)`), or a body parks
    // holding a velocity nothing integrates and the pose draws it running on the spot. Only ever set
    // when `busy` was false, which is the condition the script's cancel was gated on.
    bool cancel_velocity = false;
    bool probed = false;       // the ground probe ran this frame.
    bool ground_lost = false;  // ... and it was not solid, which is why the body woke.
};

// Runs the policy for every slot. `cutoff` is the crowd's own awake line -- `sleep_cutoff`'s answer,
// or INF when its budget does not bind -- and the line actually used is `min(radius, cutoff)`.
//
// `wake_slots_left` is the per-frame wake budget: the caller resets it each physics frame (the
// reference's `wake-up-inactive.max-per-tick`), a slot that cannot get one holds until the next
// frame, and the pointer may be null for a caller with no budget to spend.
//
// `has_player` false means nothing parks. The script's `_sleep_distance` returns INF in that case,
// which is GREATER than the line, so the code as written parks everything -- and nothing can ever
// wake it, because the distance is the only thing that would. The function's own comment says
// nothing parks; this follows the comment.
//
// Two behaviours are ported as they behave rather than as they are documented, so that an A/B
// against today is like for like:
//
//   * `idle_before_park` is INERT. The branch that tests it returns the same hold that the next
//     branch returns for any `seconds < wake_every`, so a still body parks on its first still
//     frame. Making the stand-about real is a separate change, and one that costs awake bodies.
//   * `seconds` accumulates once per FULL check, and a parked far body only reaches one every
//     `check_every`, so its "20 s" glimpse period is about two minutes of real time. Accumulating
//     in real time instead is a behaviour change worth roughly seven awake bodies.
void run_sleep(SleepSlot* slots, int count, float delta, const SleepKnobs& knobs, bool has_player,
               float cutoff, const SleepWorld* world, int* wake_slots_left, SleepResult* out);

// The crowd's awake line when its budget binds: the distance of its `budget`-th nearest body, or INF
// when it has no more bodies than that (and then `radius` is the only line). `distances` is not
// modified. The caller decides when to re-rank -- the script's cadence is five times a second,
// against ten for the check the line feeds.
[[nodiscard]] float sleep_cutoff(const float* distances, int count, int budget);

} // namespace VoxelEngine

#endif // FARLANDS_SLEEP_POLICY_HPP
