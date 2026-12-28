#ifndef FARLANDS_MOB_HURT_HPP
#define FARLANDS_MOB_HURT_HPP

// -----------------------------------------------------------------------------
// The receiving side's hurt window, as state a body can own without a node.
//
// The arithmetic is already here: `engine/player_damage.hpp` says what one hit costs
// (difficulty, blocking, armor, resistance, protection, absorption) and carries the window's
// numbers (kHurtResistTime 20, kHurtResistWindow 10, kHurtAnimTime 10). What was missing is the
// clock beside them: a hit opens the window, inside its first half a second hit only lands if it
// is larger than the one that opened it, and both clocks fall by one a tick.
//
// The game keeps that clock in `PlayerSim` (src/engine/player_controller.hpp:259), and V1's player
// body ticks its own copy of that clock beside the sim. This header is for the receivers that are
// not a `PlayerSim`: it is what the mock receiver in `--mob-demo` runs, and what a future mob body
// would use. `PlayerSim`'s own window is untouched.
//
// Engine-free: this file includes `engine/player_damage.hpp` and nothing else that needs an engine.
// -----------------------------------------------------------------------------

#include <cstdint>

#include "engine/player_damage.hpp"

namespace VoxelEngine {
namespace mob_hurt {

// The two clocks a hit opens, in ticks. Both only ever fall.
struct Window {
    int resist_ticks = 0;  // kHurtResistTime on a hit that lands
    int anim_ticks = 0;    // kHurtAnimTime on a hit that lands
    // The largest amount that landed while this window was open. The first half compares a new
    // hit against it, so a flurry lands only its excess.
    float largest = 0.0f;
};

// One tick of both clocks. Never below zero.
inline void tick(Window& window) {
    if (window.resist_ticks > 0) --window.resist_ticks;
    if (window.anim_ticks > 0) --window.anim_ticks;
    // The window is shut when its resistance clock reaches zero: the next hit lands whole, so the
    // largest is forgotten with it.
    if (window.resist_ticks == 0) window.largest = 0.0f;
}

// Whether a hit of `amount` (after difficulty, before the reductions) lands while
// `window` is open. True inside the first half -- `resist_ticks > kHurtResistWindow` -- only when
// the amount is larger than `largest`, and then only its excess lands; outside the first half
// everything lands. A closed window takes the whole hit.
struct Resolution {
    bool lands = false;
    float amount = 0.0f;  // what the reductions then see
};
inline Resolution resolve(const Window& window, float amount) {
    Resolution out;
    if (window.resist_ticks <= 0) {
        out.lands = amount > 0.0f;
        out.amount = amount;
        return out;
    }
    if (window.resist_ticks <= kHurtResistWindow) {
        // The window's second half: anything lands.
        out.lands = amount > 0.0f;
        out.amount = amount;
        return out;
    }
    // The first half: only a larger hit, and only by its excess.
    const float excess = amount - window.largest;
    out.lands = excess > 0.0f;
    out.amount = out.lands ? excess : 0.0f;
    return out;
}

// The hit applied: the window opens (or its largest grows) and returns what the reductions see.
// Split from `resolve` so both halves -- the decision and the state change -- are their own test.
inline Resolution land(Window& window, float amount) {
    const Resolution out = resolve(window, amount);
    if (!out.lands) return out;
    const float opened = amount > window.largest ? amount : window.largest;
    window.resist_ticks = kHurtResistTime;
    window.anim_ticks = kHurtAnimTime;
    window.largest = opened;
    return out;
}

// The hit flash's envelope, 0..1, for the draw side: the animation clock as a
// fraction of its window, eased by the caller's sub-tick fraction so the fade runs
// at the render rate and not at the tick's (the same reason
// `PlayerSim::get_render_hurt_anim_ticks` samples forward). 1 the instant a hit
// lands, 0 once the window closes; a shut window reads 0 whatever the fraction.
inline float flash_amount(const Window& window, float tick_fraction) {
    const float left = static_cast<float>(window.anim_ticks) - tick_fraction;
    if (left <= 0.0f) return 0.0f;
    const float fraction = left / static_cast<float>(kHurtAnimTime);
    return fraction > 1.0f ? 1.0f : fraction;
}

// Damage the window does not gate -- the world's own, a fall or a burn -- still
// flashes: only the animation clock opens, the resistance clock stays shut, so the
// flurry rule is untouched.
inline void flash_only(Window& window) { window.anim_ticks = kHurtAnimTime; }

// A body wearing `armor_points` of armor: the receiver's numbers for `compute_damage`. Armor is
// capped in `player_damage.cpp` (20 points), so a caller does not clamp here.
inline DamageInputs armored_inputs(float armor_points) {
    DamageInputs inputs;
    inputs.armor_points = armor_points;
    return inputs;
}

// One incoming blow through the whole chain, in half-hearts: the window first, then the
// reductions, then health. Returns what health loses and leaves the window open. Health is the
// caller's; a body at or below zero health is the caller's to kill.
inline float hurt_body(Window& window, const DamageSource& source, float armor_points) {
    // The window compares the difficulty-scaled amount, the way PlayerSim does, so a hit that does
    // not land is not scaled twice and the reductions run once.
    const float scaled = scale_by_difficulty(source.amount, armored_inputs(armor_points).difficulty);
    const Resolution registered = land(window, scaled);
    if (!registered.lands) return 0.0f;
    // The registered amount is what the window let through; the reductions see that, not the raw
    // hit, so the excess a flurry lands is what armor then cuts.
    DamageSource landed = source;
    landed.amount = registered.amount;
    return reduce_damage(registered.amount, landed, armored_inputs(armor_points)).health_delta;
}

} // namespace mob_hurt
} // namespace VoxelEngine

#endif // FARLANDS_MOB_HURT_HPP
