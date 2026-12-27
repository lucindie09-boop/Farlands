#ifndef FARLANDS_MOB_SIM_HPP
#define FARLANDS_MOB_SIM_HPP

// -----------------------------------------------------------------------------
// V1's mob SIMULATION: spawning, movement, fighting, routes and loot -- and nothing
// that draws. This is the Vulkan-free half of what was `Mobs`: no model files, no
// poses, no skin pass, no overlay. It reads the game's own `data/mobs.json`,
// `data/behaviors.json` and `data/loot_tables.json`, steps `core/mob_loop`'s 20 Hz
// decisions, and answers where every body is and what it is doing. `MobDraw`
// (`vk_mob_draw.hpp`) is the other half: it reads these bodies to pose and shade
// the parts, and owns every model, mesh and skin.
// -----------------------------------------------------------------------------

#include "core/base_types.hpp"
#include "core/chunk_map.hpp"
#include "render/entity_lights.hpp"
#include "engine/mobs/mob_body.hpp"
#include "engine/mobs/mob_route.hpp"
#include "engine/mobs/mob_spawn.hpp"
#include "engine/mobs/mob_target.hpp"

#include <cstdint>
#include <memory>
#include <random>
#include <string>
#include <vector>

namespace VoxelEngine {

class CollisionResolver;
class ThreadPool;
class ChunkMap;
class ItemDrops;
namespace nav {
struct NavNode;
struct PathResult;
}
namespace obj {
struct Model;
}

class MobSim {
public:
    // Out of line so `nav_`'s incomplete type is complete where MobSim is born and dies
    // (`mob_paths.cpp`).
    MobSim();
    ~MobSim();
    // Reads `data/mobs.json`, `data/behaviors.json`, `data/items.json` and
    // `data/loot_tables.json` through the game's own loaders, so a mob V1 walks is the mob
    // the game describes. The models are `MobDraw`'s: this half never opens a .obj. False
    // with a printed reason when a file is missing or does not parse; a silent fallback is
    // the failure this exists to catch.
    bool load();

    // One frame. The first call puts `name`'s body on the ground beside `eye`, once the world has
    // settled; after that every body is decided once per 20 Hz tick (`core/mob_loop`): it notices
    // the player, chases, swings at `player` through the game's own damage chain, and dies into
    // `drops` when its health is gone. `wish` is the idle stroll the body walks while it has no
    // target.
    void drive(const VoxelEngine::ChunkMap& map, VoxelEngine::CollisionResolver& resolver,
               const farlands::Vec3& eye, const farlands::Vec3& wish, double delta,
               bool world_settled, const std::string& name, MobTarget* player, ItemDrops& drops);

    // The body the aim ray hits first, inside `reach` blocks: the interaction path asks before
    // it breaks a block, so a swing lands on the mob in front of the crosshair. `origin` is the
    // eye and `direction` the look, both world space -- the caller owns the camera.
    [[nodiscard]] bool aimed(const farlands::Vec3& origin, const farlands::Vec3& direction,
                             double reach) const;
    // The same body's own distance along the ray, so the caller can compare it with the block's:
    // a body behind a wall is further away than the wall and must not take the swing. Negative
    // when the ray meets none.
    [[nodiscard]] float aimed_at(const farlands::Vec3& origin, const farlands::Vec3& direction,
                                 double reach) const;
    // One player swing on the body `aimed` found, in half-hearts (the item's own number).
    // Returns what it took, and says so in one line.
    // `extra` is the attacker's own momentum (`try_punch_dummy`'s sprint bonus): it is added to
    // the shove, and a still attacker passes nothing.
    float player_swing(const farlands::Vec3& origin, const farlands::Vec3& direction,
                       double reach, float half_hearts,
                       const farlands::Vec3& extra = farlands::Vec3{});

    // The crowd's pass, once a frame (`vk_mobs_crowd.cpp`): every body's distance to the player in
    // one walk, the sleep policy over the whole crowd with its wake budget, the push solve against
    // every other body and the torches it carries. Called after the 20 Hz decisions and before
    // the sim, so a body parked this frame does not move.
    // `drops` is the frame's own item pile, for a body the damage drain kills.
    void crowd_step(const VoxelEngine::ChunkMap& map, const farlands::Vec3& eye, double delta,
                    ItemDrops& drops);
    [[nodiscard]] int32_t asleep_count() const;
    // The crowd's own numbers for the F3 mob page: the torches it carries, the plans this frame
    // drained, and how far the nearest body is from `eye`.
    [[nodiscard]] int32_t torches_carried() const { return torches_now_; }
    // The carried torches as the chunk shader takes them, nearest to `eye` first, up to
    // `capacity`. Returns how many were written; the crowd's own gather is what packs them.
    int32_t carried_lights(const farlands::Vec3& eye, VoxelEngine::EntityLight* out,
                           int32_t capacity) const;
    [[nodiscard]] int32_t routes_drained() const { return route_drained_; }
    [[nodiscard]] float nearest_distance(const farlands::Vec3& eye) const;

    // A body put down by the spawn rule (vk_mob_spawn.cpp) rather than by the player's side: the
    // same numbers and the same data as the first one, placed at `feet` with no scan. False with
    // a printed reason when the file has no such mob. The model is the draw side's: a body whose
    // .obj is missing still spawns, and `MobDraw` says so when it goes to pose it.
    bool spawn_at(const std::string& name, const farlands::Vec3& feet);
    // `count` bodies in the game's `GoblinSpawn::spawn_many` ring pattern around `origin` (the
    // player's feet): one block apart outward from ring 1, each on its own column's ground,
    // skipping the player's column and any column a body already stands on. `map` null finds no
    // ground, so nothing is placed. Answers how many landed.
    int32_t spawn_many(int32_t count, const std::string& name, const farlands::Vec3& origin,
                       const VoxelEngine::ChunkMap* map);
    // Bodies this run still has: a dead one is not counted, and the frame loop has removed it.
    [[nodiscard]] int32_t alive_count() const;
    // Every body, for the draw side and the probes: the sim owns the vector, the readers
    // only walk it.
    [[nodiscard]] const std::vector<std::unique_ptr<MobBody>>& bodies() const { return bodies_; }
    // The world the last `drive`/`crowd_step` ticked in, kept for the draw side's cell
    // lighting. Null before the first drive.
    [[nodiscard]] const VoxelEngine::ChunkMap* world_map() const { return map_; }

    // D3: the timed spawn is a rule the game does not have, so it is off unless a run asks for
    // it. Off, `--mob <name>` still places one body; on, the every-200-ticks rule runs to four.
    void set_timed_spawn(bool on) { timed_spawn_ = on; }
    // A scripted run's dice, in place of the generator: `0` always wins the kit, `1` never
    // does. Negative is off, which is every run that does not ask. The line says which.
    void set_forced_offhand_roll(float roll) { forced_offhand_roll_ = roll; }

    // The route planner's worker pool (`vk_stream`'s, handed in each drive); null keeps the
    // synchronous `plan_route` fallback.
    void set_thread_pool(VoxelEngine::ThreadPool* pool) { pool_ = pool; }

    // The first live body's feet, and a death through the same path a blow takes -- for a run
    // that has to see the kit drop without a fight. False when no body is standing.
    [[nodiscard]] farlands::Vec3 first_body_feet() const;
    // The `index`-th live body's feet, in spawn order: what the hitbox overlay walks so every
    // body gets a box, not only the first.
    [[nodiscard]] farlands::Vec3 body_feet(int32_t index) const;
    // The `index`-th live body's name and state word, for the trace's once-a-second sample
    // (`trace_state`'s counterpart). False when no live body sits at `index`.
    [[nodiscard]] bool body_label(int32_t index, const char** name, const char** state) const;
    bool kill_first(ItemDrops& drops);

    // `v1_probes`' `--mob-loot-demo` drives one body and one pile through the private take
    // rule; the free function is a friend so the probe needs no wider API than the game.
    friend int run_mob_loot_demo();

    [[nodiscard]] bool empty() const { return bodies_.empty(); }
    // `/clearmobs`: every body goes, and the answer says how many. Loot is not dropped:
    // the game's clear is a tidy-up, not a kill.
    int32_t clear();
    // `model` supplies the rig report's parts -- the goblin's parsed .obj, which the draw
    // side owns (`MobDraw::goblin_model`); a run with no draw side (the probes) passes
    // nullptr and the summary keeps to the sim's own numbers.
    void print_summary(const VoxelEngine::obj::Model* model) const;

private:
    // One 20 Hz decision for one body: what `drive` runs per tick, named so the loop reads
    // as a loop and not as a wall inside the frame.
    void step_body(MobBody& body, const VoxelEngine::ChunkMap& map, const farlands::Vec3& eye,
                   const farlands::Vec3& wish, MobTarget* player, ItemDrops& drops);
    // The body's turn and the head's look, one 20 Hz step's worth, run from `drive`'s tick loop
    // (`src/client/mobs/vk_mobs_head.*`). The body turns toward what it is walking at; the head turns the
    // rest of the way toward the eye it is looking at, inside the game's own limits.
    void update_look(MobBody& body, const farlands::Vec3& eye, bool look_at_player);
    // The drawn-frame ease (`goblin_frame.cpp`'s `turn` plus the head's own): the facing and
    // the head chase their targets by this frame's share of a tick. `drive` runs it for every
    // body that is not dead -- a parked one included, until its turn settles, which is the
    // game's `_process` running on until `render_frames(false)`.
    void ease_turned(MobBody& body, double delta);
    // The spawn rule, once per 20 Hz tick (`src/client/mobs/mob_sim_spawn.cpp`): asks the rule in
    // `core/mob_spawn_rule.hpp`, finds the ground, and puts a body there through `spawn_at`.
    void spawn_if_due(const VoxelEngine::ChunkMap& map, const farlands::Vec3& eye, double delta,
                      bool world_settled, MobTarget* player);
    // The entry's own offhand dice (`core/mob_equipment`), rolled once at spawn.
    void roll_kit(MobBody& body);
    // The loot run's one step (`src/client/mobs/mob_fight.cpp`): walk, take one, look, decide.
    void take_loot(MobBody& body, ItemDrops& drops, const VoxelEngine::ChunkMap* map);
    // The errand itself (`src/client/mobs/mob_loot_run.cpp`): the scan, the walk to the named
    // pile, the deadline, the near-miss and the forget -- `goblin_loot.cpp`'s loot_travel.
    void loot_errand(MobBody& body, const VoxelEngine::ChunkMap& map, const farlands::Vec3& feet,
                     const VoxelEngine::mob_loop::Step& step, ItemDrops& drops);
    // `Goblin::loot_forget`/`loot_ignored`: give up on a spot and remember it for
    // kLootIgnoreTicks, `reach` saying how close another pile still counts as that spot.
    void loot_forget(MobBody& body, ItemDrops& drops, farlands::Vec3 at, double reach);
    [[nodiscard]] bool loot_ignored(const MobBody& body, const farlands::Vec3& at) const;
    // `_cancel_loot`: the errand ends, and an item still being looked at is dropped where the
    // body stands -- an interruption never leaves an undecided item in a hand.
    void cancel_loot(MobBody& body, ItemDrops& drops);
    // What a dead body leaves: the table's roll and the kit it carried, once per body.
    void finish_death(MobBody& body, ItemDrops& drops);
    // A hit taken personally (`Goblin::apply_knockback` and its `alert_nearby`): the anger window
    // rolls on the body that was struck, the puncher becomes its target when its profile allows
    // one, and a pack's body shouts at every other body inside its shout radius.
    void provoke(MobBody& struck, const farlands::Vec3& attacker, bool died);
    // The loot scan (`goblin_loot.cpp`'s `_loot_look` + `start_loot`): every kLootScanTicks the
    // body asks `nearest_item` for the nearest pile inside kLootRange/kLootLevel, skips one it
    // forgot, and names it by id. `out` is the pile's position and `id` its `DroppedItems` id.
    bool loot_wish(MobBody& body, const ItemDrops& drops, const VoxelEngine::ChunkMap& map,
                   farlands::Vec3& out, int32_t& id);

    // The worker planner (`mob_paths.cpp`), the game's own shape: `PathService` runs the
    // A* + string-pull on a worker, `NavFieldService` answers a crowd from one shared field,
    // and finished jobs drain through `nav_`'s mailbox once a frame, before the bodies step.
    void ensure_nav(const VoxelEngine::ChunkMap& map);
    void poll_routes(const VoxelEngine::ChunkMap& map);
    // One ask for `body`: the shared field answers synchronously when it can, a worker job
    // otherwise, the field-less `plan_route` when there is no pool. False when nothing was
    // asked (a job already out, or the service refused the submit).
    bool ask_route(MobBody& body, const VoxelEngine::ChunkMap& map, const farlands::Vec3& feet,
                   const farlands::Vec3& goal, const char* role, int32_t expansions,
                   double max_ms, int32_t node_scale);
    // A landed route answer, `body.route` already filled: the role's own bookkeeping, split
    // so the loot errand's half lives beside its pile helpers (`mob_loot_run.cpp`).
    // `traced` is the game's source check: a shared-field answer is the flow segment and
    // prints no ASK/PLAN pair; `trace_route` is the RAW answer for the PLAN line (the
    // walked route has the head cells skipped already); the last three are the worker
    // result's own numbers for the line's `ms=`/`exp=`/`error=` slots.
    void route_answered(MobBody& body, const char* role, bool found, bool truncated,
                        bool traced, const std::vector<farlands::Vec3>* trace_route,
                        double search_ms, int64_t expansions, const char* error);
    // Support cells -> `body.route` through the head-skip and `cells_to_waypoints`, then
    // `route_answered`. `result` carries the worker answer's stats (null for the
    // field-less synchronous plan); `map` is what a cut-off stroll's re-aim asks against.
    void accept_route(MobBody& body, const char* role,
                      const std::vector<VoxelEngine::nav::NavNode>& cells, bool found,
                      bool truncated, bool traced,
                      const VoxelEngine::nav::PathResult* result,
                      const VoxelEngine::ChunkMap& map);
    void loot_answered(MobBody& body);
    // The route's own clocks, for EVERY role (`_advance_ticks`' route branch in
    // `mob_fight.cpp`): the level slip, the gap that has to close, and the persistent
    // re-ask a refused route is owed. Split out of `step_body` for the function cap.
    void route_clocks(MobBody& body, const VoxelEngine::ChunkMap& map,
                      const farlands::Vec3& feet);
    // The run-away's wish and its plan (`run_away` + `_update_enemy`'s flee branch, in
    // `vk_mob_flee.cpp`): the transition drops the chase's route, the sprint is a route
    // the planner answers or the plain away line when it does not.
    void flee_wish(MobBody& body, const VoxelEngine::ChunkMap& map,
                   const farlands::Vec3& feet, const farlands::Vec3& enemy_at, float flat,
                   bool mob_wet, bool was_fleeing);

    std::vector<std::unique_ptr<MobBody>> bodies_;
    // The run's own clock for the spawn rule: ticks, not frames, so a slow frame does not spawn
    // two goblins and a fast one does not skip the interval.
    MobSpawner spawner_;
    int64_t spawn_tick_ = 0;
    double spawn_accum_ = 0.0;
    // The crowd's push clock: the game shoves the bodies apart once a 20 Hz tick
    // (`MobCrowd::push_tick`), not once a frame, so the solve runs on the tick's accumulator.
    double push_accum_ = 0.0;
    // The dice the anger window and the loot roll on: one seed, so a demo's two runs are the
    // same run. The game's own rolls are its node's; this is the same generator, seeded.
    std::mt19937 rng_{0x5EED1234u};
    float forced_offhand_roll_ = -1.0f;
    // The world the parts are lit by and pushed against: `drive` is handed it each frame and
    // the draw side reads it back through `world_map()` for the cell light.
    const VoxelEngine::ChunkMap* map_ = nullptr;
    // The player's own body, kept from `drive` for the crowd's push list: the player is a body in
    // that solve too (`src/engine/entity_push.hpp`), and a mob standing in the player's box is
    // pushed out rather than sharing the cell. Not const: the player's share of the push goes
    // back through their sim (`PlayerBody::push`). Null in a run with no player body.
    MobTarget* player_ = nullptr;
    // The push line's state: the crowd says so when a push STARTS (so a pressed crowd prints once
    // rather than every frame) and a new press says again. The numbers are the frame's own.
    bool pushing_ = false;
    double push_largest_ = 0.0;
    int32_t push_from_ = -1;
    int32_t push_to_ = -1;
    bool head_reported_ = false;
    // The sleep cutoff's own cadence: the game recomputes it every kCutoffEvery physics frames
    // (twelve, five times a second) and ranks against the stale answer between refreshes; V1
    // refreshes on the same clock rather than every frame.
    double cutoff_accum_ = 0.2;
    float cutoff_ = 0.0f;
    // The sleep pass's own clock: the game runs it once a physics frame (60 Hz) and its wake
    // budget is per run, so V1 accumulates the same step and runs whole ticks.
    double sleep_accum_ = 0.0;
    int32_t asleep_now_ = 0;
    int32_t torches_now_ = 0;
    bool crowd_reported_ = false;
    // The worker planner's state, all of it in `mob_paths.cpp`'s `NavState`; `pool_` stays
    // here so a null pool means the sync fallback.
    VoxelEngine::ThreadPool* pool_ = nullptr;
    struct NavState;
    std::unique_ptr<NavState> nav_;
    bool missing_reported_ = false;  // a name the file does not hold is said once
    bool loaded_ = false;
    // D3: off unless `set_timed_spawn(true)`; the first frame says which it is.
    bool timed_spawn_ = false;
    bool timed_spawn_reported_ = false;
    // The crowd's own numbers for the run's line, and the route drain's per-frame count.
    int32_t route_drained_ = 0;
};

// `--mob-demo`: one goblin's whole loop (notice, chase, blow, death, loot) on a scripted
// player, printed tick by tick with a hash of the trace, and the same seed every run so two
// runs of it are the same run. Headless: the loop is `core/mob_loop`, which asks no world.
void run_mob_demo();
// `v1_probes`' `--mob-loot-demo`, the friend `MobSim` declares above.
int run_mob_loot_demo();

} // namespace VoxelEngine

#endif // FARLANDS_MOB_SIM_HPP
