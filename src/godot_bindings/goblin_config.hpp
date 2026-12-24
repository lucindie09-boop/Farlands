#ifndef FARLANDS_GODOT_BINDINGS_GOBLIN_CONFIG_HPP
#define FARLANDS_GODOT_BINDINGS_GOBLIN_CONFIG_HPP

#include <limits>
#include <string>
#include <string_view>

#include "core/mob_pace.hpp"

// The goblin body's numbers, in one place.
//
// Every one of these was a `const` in `scripts/goblin.gd` and is stated in the units the code
// checks it in: ticks for a clock (the sim runs at 20 Hz), blocks for a distance, a share of
// MOVEMENT_SPEED for a pace. The narrative -- why a stroll is a chance and not a timer, why a
// hop is timed off its lip -- stays in docs/mob-plan.md; this header is only the values the port
// has to keep identical.
//
// `data/mobs.json` still overrides the per-body numbers at runtime (health, damage, speed, follow
// range, the alert box, the anger window, step height, body height, the two fall numbers, armor and
// knockback resistance). The constants of the same names are the fallback for a build with no file.

namespace goblin_cfg {


// --- Identity -------------------------------------------------------------------------------
// The mob a body is when the spawner names none: the name of its entry in data/mobs.json,
// whose `behavior` is the profile it runs. A second mob is another entry in that file and
// another model handed to the spawn tool, not a second body class.
inline constexpr const char* kDefaultMobType = "goblin";
inline constexpr double kMaxHealth = 12.0;   // six hearts, in half-hearts
inline constexpr double kPunchDamage = 1.0;  // vanilla's empty fist
inline constexpr const char* kOffhandItem = "torch";
inline constexpr double kOffhandChance = 0.25;

// --- Body -----------------------------------------------------------------------------------
inline constexpr double kStepHeight = 0.6;
inline constexpr double kBodyHeight = 1.4375;
inline constexpr double kSafeFallDistance = 3.0;
inline constexpr double kFallDamageMultiplier = 1.0;
inline constexpr double kArmor = 0.0;
inline constexpr double kKnockbackResistance = 0.0;
// The sim's own box, for the step probe: the same one the player moves in.
inline constexpr double kProbeBodyWidth = 0.6;
inline constexpr double kProbeBodyHeight = 1.8;

// --- Wandering ------------------------------------------------------------------------------
inline constexpr double kStrollChance = 1.0 / 120.0;
inline constexpr int kIdleHoldMin = 20;
inline constexpr int kIdleHoldMax = 100;
inline constexpr double kStrollMinRadius = 2.0;
inline constexpr double kStrollRadius = 6.0;
inline constexpr double kStrollUp = 4.0;
inline constexpr int kStrollExpansions = 4000;
inline constexpr double kStrollMaxMs = 8.0;

// --- Pace -----------------------------------------------------------------------------------
// The rule is `core/mob_pace.*` -- blocks a second from vanilla's movement value, and the four
// states' share of it -- because a second body (V1's own) needs the same answer. These names stay
// because this file's readers ask for them by name.
inline constexpr double kMovementSpeed = 0.30;
inline constexpr double kBlocksPerSecond = VoxelEngine::mob_pace::kBlocksPerSecond;
inline constexpr double kPlayerWalkSpeed = VoxelEngine::mob_pace::kPlayerWalkSpeed;
inline constexpr double kSpeedIdle = VoxelEngine::mob_pace::kSpeedIdle;
inline constexpr double kSpeedChasing = VoxelEngine::mob_pace::kSpeedChasing;
inline constexpr double kSpeedLoot = VoxelEngine::mob_pace::kSpeedLoot;
inline constexpr double kSpeedFleeing = VoxelEngine::mob_pace::kSpeedFleeing;

// `SPEED_STATES` was a const Dictionary; a Dictionary at static scope is not allowed (AGENTS.md),
// and this is only four entries, so the rule is a function in core and this is its old name.
inline double speed_state_multiplier(const char* state) {
    return VoxelEngine::mob_pace::speed_state_multiplier(
        state != nullptr ? std::string_view(state) : std::string_view());
}

// --- Loot -----------------------------------------------------------------------------------
inline constexpr double kLootRange = 8.0;
inline constexpr double kLootLevel = 2.0;
inline constexpr int kLootScanTicks = 5;
// How often a hunting body asks whether it can see the player it may take: every half second, not
// every tick -- a sight ray per body per tick is the kind of cost a crowd cannot afford.
inline constexpr int kHuntScanTicks = 10;
inline constexpr double kLootReach = 1.3;
inline constexpr double kLootTakeHeight = 1.2;
inline constexpr double kLootRepathMove = 0.1;
inline constexpr int kLootRepathTicks = 10;
inline constexpr int kLootExpansions = 12000;
inline constexpr double kLootMaxMs = 16.0;
inline constexpr int kLootInspectTicks = 60;
inline constexpr int kLootErrandTicks = 200;
inline constexpr int kLootNearMissTicks = 20;
inline constexpr int kLootIgnoreTicks = 200;
inline constexpr double kLootIgnoreReach = 2.0;
inline constexpr double kLootForgottenReach = 0.5;
inline constexpr double kInspectArmPitch = 80.0;

// --- The fight ------------------------------------------------------------------------------
inline constexpr double kChaseReach = 1.45;
inline constexpr int kAttackTicks = 20;
inline constexpr double kMobAttackDamage = 2.0;
inline constexpr int kChaseRepathMin = 4;
inline constexpr int kChaseRepathMax = 11;
inline constexpr double kFleeHealth = 4.0;
inline constexpr double kFleeDistance = 16.0;
inline constexpr double kFleeRadius = 8.0;
inline constexpr int kFleeScanDown = 8;
inline constexpr double kAggroRange = 16.0;
inline constexpr double kAlertRadius = 32.0;
inline constexpr int kAngerMinTicks = 400;
inline constexpr int kAngerMaxTicks = 799;
inline constexpr double kChaseLeash = 35.0;
inline constexpr double kChaseStop = 0.9;
inline constexpr double kChaseCloseGap = 4.0;
inline constexpr int kChaseWaitTicks = 60;
inline constexpr int kPlanTimeoutTicks = 40;
inline constexpr int kFlowSegmentCells = 8;
inline constexpr int kChaseExpansions = 20000;
inline constexpr double kChaseMaxMs = 24.0;
inline constexpr double kChaseBudgetLimitMs = 192.0;
inline constexpr double kChaseSlack = 0.5;

// --- Walking a route ------------------------------------------------------------------------
inline constexpr double kStepProbe = 0.45;
inline constexpr double kFallProbe = 3.0;
inline constexpr double kClimbRise = 0.5;
inline constexpr double kRouteLevelSlack = 3.5;
// A route's move climbs at most one block (`max_rise`), while a drop may be `max_drop` (three).
// The level test is not symmetric: a waypoint blocks above the feet is never a legal next cell.
inline constexpr double kRouteRiseSlack = 1.5;
inline constexpr double kCornerPress = 0.6;
inline constexpr double kCornerJumpLead = 0.4;
inline constexpr int kReplanAfterBlockedTicks = 4;
inline constexpr double kHopLeadTicks = 2.5;
inline constexpr double kHopMinSpeed = 0.078;
inline constexpr int kRunupTicks = 8;
inline constexpr int kHopRunupLimit = 3;
inline constexpr double kArriveDistance = 0.45;
inline constexpr double kArriveHeight = 0.35;
inline constexpr int kStuckTicks = 50;
inline constexpr int kLipGiveUpTicks = 30;
inline constexpr int kRiseGiveUpTicks = 40;
inline constexpr int kRiseRefusalTicks = 200;
inline constexpr int kFailedRetryTicks = 20;

// --- Water ----------------------------------------------------------------------------------
inline constexpr int kShoreReach = 12;
inline constexpr int kShoreRescanTicks = 20;

// --- Facing and looking ---------------------------------------------------------------------
inline constexpr double kTickRate = 20.0;
inline constexpr double kTurnEase = 0.3;
inline constexpr double kTurnSettled = 0.001;
inline constexpr double kLookChance = 1.0 / 120.0;
inline constexpr double kLookRange = 6.0;
inline constexpr double kBodyMaxYaw = 0.6109;
inline constexpr double kLookDownLo = -1.4;
inline constexpr double kLookUpHi = 0.6;
inline constexpr int kLookHoldMin = 20;
inline constexpr int kLookHoldMax = 40;
inline constexpr double kLookAtChance = 0.0025;
inline constexpr double kLookAtRange = 4.0;
inline constexpr int kLookAtMinTicks = 20;
inline constexpr int kLookAtMaxTicks = 40;
inline constexpr double kPlayerEyeHeight = 1.62;
inline constexpr double kWalkLookPitch = 0.3927;
inline constexpr double kWalkSwayYaw = 0.14;
inline constexpr double kWalkSwayTicks = 44.0;
inline constexpr double kWalkLookDistance = 2.0;
inline constexpr double kWalkLookHeight = 1.0;

// --- Sleep ----------------------------------------------------------------------------------
inline constexpr double kSleepRadius = 40.0;
inline constexpr double kSleepHysteresis = 2.0;
inline constexpr double kSleepStillSpeed = 0.1;
inline constexpr double kSleepFreezeRadius = 72.0;
inline constexpr double kSleepIdleBeforePark = 5.0;
inline constexpr double kSleepWakeEvery = 20.0;
inline constexpr double kSleepWakeFor = 2.0;
inline constexpr double kSleepSupportEvery = 0.5;
inline constexpr double kSleepCheckEvery = 0.1;
inline constexpr double kSleepNearMargin = 4.0;

// --- Paths and the session trace ------------------------------------------------------------
// The session trace is the native `NavTrace` (nav_trace.hpp); its node name and path are all
// that is left to look up.
inline constexpr const char* kTraceNodeName = "NavTrace";
inline constexpr const char* kTraceNodePath = "/root/NavTrace";

// A value no cell can have: GDScript's `Vector3.INF`, used as "no target".
// The script wrote `INF`, and GDScript's INF is IEEE infinity, not a large number: a probe that
// reads `_closest` back compares it to `INF`, and a value of 1e30 answered a different question.
// `std::numeric_limits<double>::infinity()` is the same value the script held.
inline constexpr double kInf = std::numeric_limits<double>::infinity();

} // namespace goblin_cfg

#endif // FARLANDS_GODOT_BINDINGS_GOBLIN_CONFIG_HPP
