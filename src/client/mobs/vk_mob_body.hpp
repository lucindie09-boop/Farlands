#ifndef FARLANDS_VK_MOB_BODY_HPP
#define FARLANDS_VK_MOB_BODY_HPP

// One mob body's whole state, shared by the two halves of what was `Mobs`:
// `MobSim` (`vk_mob_sim.hpp`) owns the vector of these and every decision they feed;
// `MobDraw` (`vk_mob_draw.hpp`) reads them to pose and shade the parts. The struct
// itself knows neither -- it is the state both sides agree on.

#include "core/base_types.hpp"
#include "core/chunk_map.hpp"
#include "core/inventory.hpp"
#include "core/mob_attributes.hpp"
#include "core/mob_hurt.hpp"
#include "core/mob_loop.hpp"
#include "core/mob_rig.hpp"
#include "engine/player_controller.hpp"
#include "engine/sleep_policy.hpp"
#include "src/client/mobs/vk_mobs_head.hpp"
#include "src/client/mobs/vk_mob_route.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace vk1 {
namespace detail {

struct MobBody {
    std::string name;
    // The body's own number for the trace: its `bodies_` index at birth, which never moves
    // (a body is never removed mid-run), so TAKE/HUNT lines can tell two of a kind apart.
    int32_t uid = 0;
    VoxelEngine::PlayerSim sim;
    const VoxelEngine::MobAttributes* attributes = nullptr;
    // The loop's own memory: the health, the blow's clock (core/mob_loop), the anger
    // window that ends a chase, and the wish its last decision asked for.
    VoxelEngine::mob_loop::Fight fight{};
    // The receiving side's hurt window (`core/mob_hurt.hpp`): a hit opens it, and inside its
    // first half only a bigger hit lands. The game keeps this beside the sim's own clock.
    VoxelEngine::mob_hurt::Window hurt_window{};
    int32_t anger_ticks = 0;
    double tick_accum = 0.0;
    bool has_target = false;
    // The route to the player, one waypoint a cell, replanned while it chases; the pending
    // worker answer (`vk_mob_paths.cpp`) is job id (0 = none), trace word/ASK number, goal.
    std::vector<farlands::Vec3> route;
    size_t route_at = 0;
    uint64_t route_job = 0;
    const char* route_role = "";
    int32_t route_trace_job = 0;
    farlands::Vec3 route_goal{};
    int32_t fight_tick = 0;
    // The chase's clocks, the game's own (`goblin_think.cpp`): the gap has to close by
    // more than kStuckProgress a tick or `giveup.stalled_ticks` runs; past kStuckTicks the
    // body asks for a new plan, which waits a random kChaseRepathMin..Max ticks and only
    // when the route is empty or the target moved a block (`planned_goal`). A body whose
    // plans keep answering empty has kChaseWaitTicks of patience before the fight ends.
    // `giveup` still carries the trace's tally (replans, gave_up, last_reason).
    RouteGiveup giveup{};
    int32_t repath_ticks = 0;
    farlands::Vec3 planned_goal{};
    bool has_planned_goal = false;
    int32_t chase_wait_ticks = 0;
    // The walk's own clocks and memory (`goblin_move.cpp`/`goblin_ground.cpp`), the game's
    // fields under V1's names: `blocked_ticks_`, the rise clock's head/gap/since, the hop's
    // run-up cell and count and back-off direction (`runup_ticks` above is its countdown),
    // the swim's lip clock and shore cell, the refused rise and its expiry, the plan's
    // standing-cell anchor (`planned_from_`), the ask's tick (`job_tick_`), the persistent
    // re-plan ask (`needs_replan_`), and the jump the walk asked for this tick.
    int32_t blocked_ticks = 0;
    farlands::Vec3 rise_head{};
    bool has_rise_head = false;
    double rise_gap = 0.0;
    uint64_t rise_ticks = 0;
    farlands::Vec3 runup_cell{};
    bool has_runup_cell = false;
    int32_t runups_used = 0;
    farlands::Vec3 runup_dir{};
    int32_t lip_ticks = 0;
    farlands::Vec3 shore_cell{};
    int32_t shore_ticks = 0;
    farlands::Vec3 refused_head{};
    bool has_refused_head = false;
    uint64_t refused_until = 0;
    farlands::Vec3 route_from{};
    bool has_route_from = false;
    uint64_t route_job_tick = 0;
    bool replan_pending = false;
    // The goal a route was asked for and the role it was asked under (`goal_`/`plan_role_`):
    // remembered even when the ask was refused, because the persistent re-ask
    // (`needs_replan_`) walks back to it. `has_route_goal` is `goal_ != 0`.
    const char* plan_role = "";
    bool has_route_goal = false;
    // The cut-off stroll's one re-aim (`stroll_reaimed_`): the first truncated idle answer
    // asks again at the body's own level, the second gives the goal up.
    bool stroll_reaimed = false;
    // The chase's escalating search budget (`goblin_plan.cpp`): a plan that answers empty or
    // cut-off doubles what the next one may spend, from kChaseMaxMs up to
    // kChaseBudgetLimitMs, and a whole answer spends it back down. The multiplier lands on
    // the worker ask's expansions AND milliseconds together (`vk_mob_route.hpp`'s
    // kChaseExpansions/kChasePlanMs), the game's own pair.
    int32_t chase_search_scale = 1;
    // The notice scan's own clock: a hunting body asks every kHuntScanTicks, not every tick.
    int32_t hunt_scan_ticks = 0;
    // The blocked-sight report's own clock: a body in aggro range that cannot see the player
    // says so once per stretch, not every scan.
    int32_t hunt_sight_ticks = 0;
    // The loot run (`goblin_loot.cpp`): whether the body is walking to a pile, WHICH pile
    // (the id `DroppedItems` gives it, so a merge cannot lose the errand), and the clocks
    // the errand keeps -- the scan's five-tick rest, the ten-second deadline, the
    // one-second near-miss, the repath cadence, and the spot it forgot with its reach.
    bool looting = false;
    int32_t loot_target_id = 0;
    // The pile's last-known position, refreshed from its id every tick: what the route was
    // planned to and what the errand's line measures the walk against.
    farlands::Vec3 loot_target{};
    int32_t loot_scan_ticks = kLootScanTicks;
    int32_t loot_deadline = 0;
    int32_t loot_near_until = 0;
    int32_t loot_repath_ticks = 0;
    farlands::Vec3 loot_path_to{};
    // The errand's opening line waits for its route's answer (`vk_mob_paths.cpp` jobs).
    bool loot_announce = false;
    farlands::Vec3 loot_ignore_at{};
    int32_t loot_ignore_until = 0;
    double loot_ignore_reach = 0.0;
    // Where the errand started walking: the run's line reports what the body covered, which a
    // re-plan from the last waypoint would otherwise shorten.
    farlands::Vec3 loot_start{};
    float loot_route_length = 0.0f;
    farlands::Vec3 wish{};
    const char* state = "idle";
    bool dead = false;
    farlands::Vec3 spawn{};
    // How far it is from where it was put, on the ground plane.
    double walked = 0.0;
    // The walk: how much of it is on, and how far into the cycle the limbs are.
    VoxelEngine::mob_rig::Swing swing;
    // The idle clip's own clock, seconds: the game's `_idle_time`, advanced by the frame's
    // delta so a body's sway is its own rather than the crowd's (`pose_crowd` reads it).
    double idle_time = 0.0;
    double speed = 0.0;  // blocks a second, this frame's own
    bool reported = false;
    // The jump the walk asked for this tick (`jump_`): spent by the frame's sim pass,
    // which queues it on the body. `runup_ticks` below is the hop's back-off countdown.
    int32_t jumps = 0;
    int32_t runup_ticks = 0;
    bool jump_pressed = false;
    // The idle stroll (core/mob_stroll): the wait before the next roll, and whether the route
    // it is walking was picked by that roll rather than by a chase.
    int32_t idle_ticks = 0;
    bool strolling = false;
    // One line per spell in water, not one per tick.
    bool swim_reported = false;
    // The sleep policy's own state for this body (`engine/sleep_policy.hpp`), and whether the
    // policy has it parked. A parked body skips its sim and its wish, which is the whole point.
    VoxelEngine::SleepSlot sleep{};
    bool asleep = false;
    // The torch it carries, as its own faces' light: 0 for none. The world's pool around a
    // carried torch is not ported -- V1's chunk shader has no entity-light uniform.
    float carried_light = 0.0f;
    // The body's own facing (radians; 0 is the model's front, -Z) and the head's turn on top
    // of it -- the game's two turns, eased at its 10-degree-a-tick step (`vk_mobs_head.hpp`).
    // A decision sets `facing_target` once a tick; the drawn `facing` eases toward it every
    // frame, which is `goblin_frame.cpp`'s `turn` and not a second rule.
    double facing = 0.0;
    double facing_target = 0.0;
    mob_head::Look head{};
    // The idle look (`goblin_think.cpp`): the point the head is on and whether it is, the
    // glance's hold in ticks, the watch on the player and its hold, and the walk sway's
    // phase -- `sway_` advances a turn every kWalkSwayTicks and swings the walk look.
    farlands::Vec3 look_point{};
    bool looking = false;
    int32_t look_ticks = 0;
    bool gazing = false;
    int32_t gaze_ticks = 0;
    double sway = 0.0;
    // The run-away's scatter (`run_away`'s `randf_range(-0.45, 0.45)`), re-rolled on the
    // chase's own repath clock so the sprint does not jitter every tick -- it aims the
    // ROUTE, never the direct wish, which is the plain away line.
    float flee_angle = 0.0f;
    // Whether the last decision was a run-away (`fleeing_`): the transition into it drops
    // the chase's plan and zeroes the repath clock, and the chase's own clocks stand down
    // while it is set.
    bool fleeing = false;
    // The corner jump's target (`leap_target_`): the route cell a slide-around rise jumped
    // at, so the landing tick can say whether the arc carried it there.
    farlands::Vec3 leap_target{};
    bool has_leap_target = false;
    // Where the body is DRAWN: the sim's own two tick positions blended by its accumulator
    // fraction, which is the same `get_render_position` the player body draws with. The sim
    // keeps the pair, so it is two TICK positions and not the last two frames: at 144 Hz
    // every frame blends between the same two ticks instead of having nothing to blend
    // between (the frame-rate bug two locals of the same name used to cause).
    [[nodiscard]] farlands::Vec3 drawn_position() const {
        return sim.get_render_position(sim.get_accumulator_fraction());
    }
    // Which of `models_` this body draws: a zombie is `zombie.obj`, not the goblin's file.
    // `kModelUnresolved` until the draw side names it; -1 once it tried and found no file.
    static constexpr int32_t kModelUnresolved = -2;
    int32_t model_index = kModelUnresolved;
    // What it carries (core/mob_equipment): the offhand the entry's dice gave it, and what a
    // loot run kept in the main hand. A kept main-hand item ends every further errand, which
    // is the game's own stop (goblin_loot.cpp:160-180).
    int32_t main_hand = 0;
    int32_t offhand = 0;
    bool kit_reported = false;
    // The loot run: the hand it takes with (a pack is not a mob's), what came out of it, and
    // the ticks left of the look before the keep/throw decision (core/mob_loot).
    VoxelEngine::Inventory loot_hand;
    int32_t loot_taken = 0;
    int32_t loot_taken_count = 0;
    int32_t inspect_ticks = 0;
    // The inspection pose's own share (`PlayerModel::_inspect_share`): 1 with the hand up
    // at 80 degrees, 0 at the side. Advanced once a frame in `Mobs::drive`, 0.2 s up and
    // 0.28 s down (`kInspectRaiseSeconds`/`kInspectLowerSeconds`).
    double inspect_share = 0.0;
    // The attack swing's own clock, in seconds: a landed blow refills it and the frame pass
    // spends it, so the stance can play its strike (`mob_pose::kAttackSwingSeconds`).
    double attack_anim_left = 0.0;
    // Which strike the clock is playing: -1 the arm's, 0 or 1 the leg it kicks with. Rolled
    // on the blow itself, so a re-hit mid-swing picks a fresh answer.
    int32_t attack_kick = -1;
    // Which arm the arm's strike plays on, 0 or 1 -- the off hand punches as often as the
    // main hand does. Rolled on the same blow.
    int32_t attack_arm = 1;
    // The packed light word of the cell this body was last drawn in, and the cell itself. A
    // cell's word only changes when the body crosses into another one, so the draw asks the
    // map once a cell instead of once a body a frame; a mismatch is the only thing that
    // re-asks. The frame's daylight is NOT in the word (`mob_shade::cell_light` applies it),
    // so caching across an evening is still correct.
    mutable int32_t light_cell[3] = {INT32_MIN, INT32_MIN, INT32_MIN};
    mutable uint16_t light_word = 0;
};

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_MOB_BODY_HPP
