#ifndef FARLANDS_CORE_MINING_PROGRESS_HPP
#define FARLANDS_CORE_MINING_PROGRESS_HPP

// -----------------------------------------------------------------------------
// Holding the button until a block breaks: the numbers, in one place.
//
// Before this file the rule was two places. `core/mining.hpp` had the tool-vs-block
// multiplier (engine-free, tested), and the per-tick accumulation lived only in
// `src/godot_bindings/player_controller_interact.cpp` -- the adapter the game is
// being converted away from -- so V1 could only break a block instantly. This is the
// integration half extracted, with the game's own numbers:
//
//     progress += delta * tool_speed / hardness          (per second, so 1.0 is done)
//     stage     = floor(min(progress * 10, 9.999))       (ten crack stages, 0..9)
//
// and the resets, which are as much part of the feel as the rate:
//   * releasing the button, or looking away from the block, drops the progress to
//     zero -- aiming the same block again restarts it;
//   * a block with hardness <= 0 (bedrock, water) never progresses and never cracks;
//   * a target the inventory has no room for does not progress, but keeps the crack
//     it already had (the game's gate: no progress, no reset).
//
// No registry is touched: the caller passes the hardness it read from the block and
// the multiplier it got from `mining_speed_multiplier`, which is what makes the table
// test over every block and tool tier possible without loading items.json.
// -----------------------------------------------------------------------------

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace VoxelEngine {

// The crack overlay's stage count. The game's own texture set is ten pictures
// (`assets/textures/blocks/destroy_stage_1..10`), so stage 9 is the last one drawn and
// a progress of 1.0 is the break.
inline constexpr int32_t kBreakStages = 10;

// Progress -> stage, the game's mapping: ten equal slices, the last one nearly broken.
[[nodiscard]] inline int32_t break_stage(float progress) noexcept {
    if (!(progress > 0.0f)) return 0;  // also catches NaN
    const float scaled = std::min(progress * static_cast<float>(kBreakStages),
                                  static_cast<float>(kBreakStages) - 0.001f);
    return std::clamp(static_cast<int32_t>(std::floor(scaled)), 0, kBreakStages - 1);
}

// One target's progress, carried across frames by the caller.
struct MiningState {
    float progress = 0.0f;  // 0..1; 1 means the break happens this tick
    bool active = false;    // a target is being mined (the crack is showing)
    int32_t stage = 0;      // the crack picture, 0..kBreakStages-1
};

// What one tick did, in the order the caller applies it.
struct MiningStep {
    bool progressed = false;  // the progress moved this tick
    bool broke = false;       // progress reached 1.0: break the block, then reset
    int32_t stage = 0;        // the stage to draw now
};

// Drops the progress: the button came up, or the eye left the block.
inline void mining_reset(MiningState& state) noexcept {
    state.progress = 0.0f;
    state.active = false;
    state.stage = 0;
}

// One tick of holding the button on one block.
//
//   aiming       the eye is still on this block and the button is held
//   hardness     the block's `hardness` (seconds by hand; <= 0 is unbreakable)
//   tool_speed   the multiplier from `mining_speed_multiplier` (1.0 = bare hand)
//   can_collect  the inventory has room for the drop (the caller's gate)
//
// A tick that breaks the block resets the state and reports `broke`: the caller writes
// the block out and collects the drop, exactly once.
[[nodiscard]] inline MiningStep mine_tick(MiningState& state, float delta, float hardness,
                                          float tool_speed, bool aiming,
                                          bool can_collect) noexcept {
    MiningStep step;
    if (!aiming) {
        mining_reset(state);
        return step;
    }
    state.active = true;
    // Unbreakable: never cracks, whatever is held.
    if (!(hardness > 0.0f)) {
        state.progress = 0.0f;
        state.stage = 0;
        step.stage = 0;
        return step;
    }
    // No room for the drop: mining waits. The crack that is already there stays, which
    // is the game's own behaviour -- it pauses rather than flickering to nothing.
    if (!can_collect) {
        state.stage = break_stage(state.progress);
        step.stage = state.stage;
        return step;
    }
    if (delta > 0.0f) {
        const float speed = tool_speed > 0.0f ? tool_speed : 1.0f;
        state.progress += delta * speed / hardness;
        step.progressed = true;
    }
    if (state.progress >= 1.0f) {
        state.progress = 0.0f;
        state.active = false;
        state.stage = 0;
        step.broke = true;
        step.stage = 0;
        return step;
    }
    state.stage = break_stage(state.progress);
    step.stage = state.stage;
    return step;
}

// How long one block takes, in seconds, with this multiplier. The closed form the tick
// loop above reproduces; the table test checks the two agree for every block and tier.
[[nodiscard]] inline float break_seconds(float hardness, float tool_speed) noexcept {
    if (!(hardness > 0.0f)) return 0.0f;
    const float speed = tool_speed > 0.0f ? tool_speed : 1.0f;
    return hardness / speed;
}

} // namespace VoxelEngine

#endif // FARLANDS_CORE_MINING_PROGRESS_HPP
