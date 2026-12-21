#ifndef FARLANDS_VK_MOBS_HPP
#define FARLANDS_VK_MOBS_HPP

// -----------------------------------------------------------------------------
// V1's mob bodies: the game's own `PlayerSim`, the game's own mob data, the game's own model.
//
// A goblin is not a second mover: `data/mobs.json`'s numbers go into a `PlayerSim` (its height,
// step height, fall distances, armor and knockback resistance) and its pace is `core/mob_pace.*`,
// the rule the goblin node reads. Only the wish direction comes from here, because a route and a
// policy are not ported yet. The walk is `core/mob_rig.*`: the game's own amount, ease, cycle and
// the 80/57 degrees vanilla swings, bent about each limb's own joint, because V1 has no
// AnimationTree to blend a clip with.
//
// The body is `assets/models/Goblin.obj`, read by `core/obj_model.*` and drawn as its own
// triangles -- eleven parts, 90 of them -- through the overlay's flat-shaded pipeline, because
// that is the one V1 already has for world-space geometry that is not a chunk. The parts are
// turned about their own joints by `core/mob_rig`, and a triangle whose corners name a uv takes
// the colour of the model's own PNG (the texel under its uv centroid, `tools/vk/vk_mobs_skin.*`);
// a part with no uv keeps a tint from its place in the file. `.mtl` is not read. The overlay's
// path takes one colour a triangle, so the picture is flat-shaded per triangle, not sampled per
// pixel. Each part is lit by the cell it stands in and each face by the game's own shade.
// -----------------------------------------------------------------------------

#include "core/base_types.hpp"
#include "core/chunk_map.hpp"
#include "core/frustum_planes.hpp"
#include "core/inventory.hpp"
#include "tools/vk/vk_mob_mesh.hpp"
#include "tools/vk/vk_mob_spawn.hpp"
#include "core/mob_attributes.hpp"
#include "core/mob_hurt.hpp"
#include "core/mob_loop.hpp"
#include "core/mob_rig.hpp"
#include "core/obj_model.hpp"
#include "tools/vk/vk_mob_route.hpp"
#include "tools/vk/vk_mobs_held.hpp"
#include "tools/vk/vk_mobs_head.hpp"
#include "tools/vk/vk_mobs_pose.hpp"
#include "tools/vk/vk_mobs_skin.hpp"
#include "render/entity_lights.hpp"
#include "engine/player_controller.hpp"
#include "engine/sleep_policy.hpp"

#include <cstdint>
#include <memory>
#include <random>
#include <string>
#include <vector>

namespace VoxelEngine {
class CollisionResolver;
class ThreadPool;
namespace nav {
struct NavNode;
}
}

namespace vk1 {

class Overlay;
class SkinPass;

namespace detail {

class ItemDrops;
class PlayerBody;
struct Camera;

class Mobs {
public:
    // Out of line so `nav_`'s incomplete type is complete where Mobs is born and dies
    // (`vk_mob_paths.cpp`).
    Mobs();
    ~Mobs();
    // Reads `data/mobs.json` and `data/behaviors.json` through the game's own two-file loader and
    // `assets/models/Goblin.obj` through the core's reader, so a mob V1 walks is the mob the game
    // describes and the body it draws is the file the game imports. False with a printed reason
    // when a file is missing or does not parse; a silent fallback is the failure this exists to
    // catch.
    bool load();

    // One frame. The first call puts `name`'s body on the ground beside `eye`, once the world has
    // settled; after that every body is decided once per 20 Hz tick (`core/mob_loop`): it notices
    // the player, chases, swings at `player` through the game's own damage chain, and dies into
    // `drops` when its health is gone. `wish` is the idle stroll the body walks while it has no
    // target.
    void drive(const VoxelEngine::ChunkMap& map, VoxelEngine::CollisionResolver& resolver,
               const farlands::Vec3& eye, const farlands::Vec3& wish, double delta,
               bool world_settled, const std::string& name, PlayerBody* player, ItemDrops& drops);

    // The body the eye ray hits first, inside `reach` blocks: the interaction path asks before
    // it breaks a block, so a swing lands on the mob in front of the crosshair.
    [[nodiscard]] bool aimed(const Camera& camera, double reach) const;
    // The same body's own distance along the ray, so the caller can compare it with the block's:
    // a body behind a wall is further away than the wall and must not take the swing. Negative
    // when the ray meets none.
    [[nodiscard]] float aimed_at(const Camera& camera, double reach) const;
    // One player swing on the body `aimed` found, in half-hearts (the item's own number).
    // Returns what it took, and says so in one line.
    // `extra` is the attacker's own momentum (`try_punch_dummy`'s sprint bonus): it is added to
    // the shove, and a still attacker passes nothing.
    float player_swing(const Camera& camera, double reach, float half_hearts,
                       const farlands::Vec3& extra = farlands::Vec3{});
    // Every body's parts as geometry in world space. A body whose model loaded is one instanced
    // draw: its rest mesh was uploaded once and this frame's part matrices go to the skin pass.
    // A run with no skin pass, or a body whose mesh did not register, keeps the posed flat
    // triangles on the overlay. `planes` culls the bodies wholly outside the view and
    // `draw_distance` (0 = no limit) drops the ones past the fog. Call before the overlay's draw.
    void draw_parts(Overlay& overlay, SkinPass* skins, const farlands::Vec3& eye,
                    const farlands::frustum::Planes* planes, float draw_distance) const;

    // The crowd's pass, once a frame (`vk_mobs_crowd.cpp`): every body's distance to the player in
    // one walk, the sleep policy over the whole crowd with its wake budget, the push solve against
    // every other body and the torches it carries. Called after the 20 Hz decisions and before
    // the sim, so a body parked this frame does not move.
    void crowd_step(const VoxelEngine::ChunkMap& map, const farlands::Vec3& eye, double delta);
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
    // a printed reason when the file has no such mob or the model never loaded.
    bool spawn_at(const std::string& name, const farlands::Vec3& feet);
    // `count` bodies in the game's `GoblinSpawn::spawn_many` ring pattern around `origin` (the
    // player's feet): one block apart outward from ring 1, each on its own column's ground,
    // skipping the player's column and any column a body already stands on. `map` null finds no
    // ground, so nothing is placed. Answers how many landed.
    int32_t spawn_many(int32_t count, const std::string& name, const farlands::Vec3& origin,
                       const VoxelEngine::ChunkMap* map);
    // Bodies this run still has: a dead one is not counted, and the frame loop has removed it.
    [[nodiscard]] int32_t alive_count() const;

    // D3: the timed spawn is a rule the game does not have, so it is off unless a run asks for
    // it. Off, `--mob <name>` still places one body; on, the every-200-ticks rule runs to four.
    void set_timed_spawn(bool on) { timed_spawn_ = on; }
    // A scripted run's dice, in place of the generator: `0` always wins the kit, `1` never
    // does. Negative is off, which is every run that does not ask. The line says which.
    void set_forced_offhand_roll(float roll) { forced_offhand_roll_ = roll; }

    // The frame's own sky terms -- the daylight factor and the tint the terrain multiplies its
    // sky channel by -- so a body's cells are lit by the same sky as the ground it stands on. A
    // run that never calls this keeps full daylight and white, which is the light the body had
    // before the cell lookup existed. One call a frame is enough; it is two numbers.
    void set_sky_light(float intensity, const float colour[3]);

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

    // `--mob-loot-demo`: one body, one pile at its feet, the game's take/look/keep rule run to
    // its answer, printed. Headless; 0 when the pile was taken, 1 otherwise.
    static int run_loot_demo();

    [[nodiscard]] bool empty() const { return bodies_.empty(); }
    // `/clearmobs`: every body goes, and the answer says how many. Loot is not dropped:
    // the game's clear is a tidy-up, not a kill.
    int32_t clear();
    void print_summary() const;


    // What the model came out as, for the run's own line: a body whose file lost its parts would
    // otherwise look like a thin thing nobody could see.
    [[nodiscard]] size_t part_count() const { return model_.parts.size(); }
    [[nodiscard]] size_t triangle_count() const { return model_.triangle_count(); }

private:
    struct Body {
        std::string name;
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
        // The chase's escalating search budget (`goblin_plan.cpp`): a plan that answers empty or
        // cut-off doubles what the next one may spend, from kChaseMaxMs up to
        // kChaseBudgetLimitMs, and a whole answer spends it back down. The multiplier lands on
        // the worker ask's expansions AND milliseconds together (`vk_mob_route.hpp`'s
        // kChaseExpansions/kChasePlanMs), the game's own pair.
        int32_t chase_search_scale = 1;
        // The notice scan's own clock: a hunting body asks every kHuntScanTicks, not every tick.
        int32_t hunt_scan_ticks = 0;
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
        // The jump (core/mob_jump): how many it has taken, and how long it has run at the step it
        // is trying to climb. Both are the rule's own state, not the sim's.
        int32_t jumps = 0;
        int32_t runup_ticks = 0;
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
        // chase's own repath clock so the sprint does not jitter every tick.
        float flee_angle = 0.0f;
        // Where the body is DRAWN: the sim's own two tick positions blended by its accumulator
        // fraction, which is the same `get_render_position` the player body draws with. The sim
        // keeps the pair, so it is two TICK positions and not the last two frames: at 144 Hz
        // every frame blends between the same two ticks instead of having nothing to blend
        // between (the frame-rate bug two locals of the same name used to cause).
        [[nodiscard]] farlands::Vec3 drawn_position() const {
            return sim.get_render_position(sim.get_accumulator_fraction());
        }
        // Which of `models_` this body draws: a zombie is `zombie.obj`, not the goblin's file.
        int32_t model_index = -1;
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
        // The packed light word of the cell this body was last drawn in, and the cell itself. A
        // cell's word only changes when the body crosses into another one, so the draw asks the
        // map once a cell instead of once a body a frame; a mismatch is the only thing that
        // re-asks. The frame's daylight is NOT in the word (`mob_shade::cell_light` applies it),
        // so caching across an evening is still correct.
        mutable int32_t light_cell[3] = {INT32_MIN, INT32_MIN, INT32_MIN};
        mutable uint16_t light_word = 0;
    };

    // One 20 Hz decision for one body: what `drive` runs per tick, named so the loop reads
    // as a loop and not as a wall inside the frame.
    void step_body(Body& body, const VoxelEngine::ChunkMap& map, const farlands::Vec3& eye,
                   const farlands::Vec3& wish, PlayerBody* player, ItemDrops& drops);
    // The body's turn and the head's look, one 20 Hz step's worth, run from `drive`'s tick loop
    // (`tools/vk/vk_mobs_head.*`). The body turns toward what it is walking at; the head turns the
    // rest of the way toward the eye it is looking at, inside the game's own limits.
    void update_look(Body& body, const farlands::Vec3& eye, bool look_at_player);
    // One body's pose as a rigid transform a part (`vk_mobs_pose.cpp`): the walk's swing, the
    // idle clip, the head's look and the body's facing, in the order the per-vertex path used.
    // The part table is the model's, so a limb's kind, joint and shoulder are not re-derived from
    // its name every frame.
    void build_part_matrices(const Body& body, const mob_pose::ModelPose& pose,
                             const farlands::Vec3& feet, mob_pose::Rigid* out,
                             int32_t& count) const;
    // The skin pass's mesh id for a model, registered on first use: -2 not asked, -1 refused.
    [[nodiscard]] int32_t instance_mesh_for(SkinPass* skins, size_t model_index) const;
    // The skin atlas layer for a model, registered on first use: -2 not asked, -1 refused.
    [[nodiscard]] int32_t skin_layer_for(SkinPass* skins, size_t model_index) const;

    // The spawn rule, once per 20 Hz tick (`tools/vk/vk_mobs_spawn.cpp`): asks the rule in
    // `core/mob_spawn_rule.hpp`, finds the ground, and puts a body there through `spawn_at`.
    void spawn_if_due(const VoxelEngine::ChunkMap& map, const farlands::Vec3& eye, double delta,
                      bool world_settled, PlayerBody* player);
    // The model for a mob's name, read once and kept (`tools/vk/vk_mobs_model.cpp`). -1 with a
    // printed reason when the tree has no file for it.
    int32_t model_for(const std::string& name);
    // One model and the PNG beside it, in the order they were read: the name, the picture and the
    // run's line about both (`tools/vk/vk_mobs_model.cpp`).
    void push_model(const std::string& model_path, const std::string& name,
                    const VoxelEngine::obj::Model& model);
    // The entry's own offhand dice (`core/mob_equipment`), rolled once at spawn.
    void roll_kit(Body& body);
    // The loot run's one step (`tools/vk/vk_mob_fight.cpp`): walk, take one, look, decide.
    void take_loot(Body& body, ItemDrops& drops, const VoxelEngine::ChunkMap* map);
    // The errand itself (`tools/vk/vk_mob_loot_run.cpp`): the scan, the walk to the named
    // pile, the deadline, the near-miss and the forget -- `goblin_loot.cpp`'s loot_travel.
    void loot_errand(Body& body, const VoxelEngine::ChunkMap& map, const farlands::Vec3& feet,
                     const VoxelEngine::mob_loop::Step& step, ItemDrops& drops);
    // `Goblin::loot_forget`/`loot_ignored`: give up on a spot and remember it for
    // kLootIgnoreTicks, `reach` saying how close another pile still counts as that spot.
    void loot_forget(Body& body, ItemDrops& drops, farlands::Vec3 at, double reach);
    [[nodiscard]] bool loot_ignored(const Body& body, const farlands::Vec3& at) const;
    // `_cancel_loot`: the errand ends, and an item still being looked at is dropped where the
    // body stands -- an interruption never leaves an undecided item in a hand.
    void cancel_loot(Body& body, ItemDrops& drops);
    // What a dead body leaves: the table's roll and the kit it carried, once per body.
    void finish_death(Body& body, ItemDrops& drops);
    // A hit taken personally (`Goblin::apply_knockback` and its `alert_nearby`): the anger window
    // rolls on the body that was struck, the puncher becomes its target when its profile allows
    // one, and a pack's body shouts at every other body inside its shout radius.
    void provoke(Body& struck, const farlands::Vec3& attacker, bool died);
    // The loot scan (`goblin_loot.cpp`'s `_loot_look` + `start_loot`): every kLootScanTicks the
    // body asks `nearest_item` for the nearest pile inside kLootRange/kLootLevel, skips one it
    // forgot, and names it by id. `out` is the pile's position and `id` its `DroppedItems` id.
    bool loot_wish(Body& body, const ItemDrops& drops, const VoxelEngine::ChunkMap& map,
                   farlands::Vec3& out, int32_t& id);

    // The worker planner (`vk_mob_paths.cpp`), the game's own shape: `PathService` runs the
    // A* + string-pull on a worker, `NavFieldService` answers a crowd from one shared field,
    // and finished jobs drain through `nav_`'s mailbox once a frame, before the bodies step.
    void ensure_nav(const VoxelEngine::ChunkMap& map);
    void poll_routes(const VoxelEngine::ChunkMap& map);
    // One ask for `body`: the shared field answers synchronously when it can, a worker job
    // otherwise, the field-less `plan_route` when there is no pool. False when nothing was
    // asked (a job already out, or the service refused the submit).
    bool ask_route(Body& body, const VoxelEngine::ChunkMap& map, const farlands::Vec3& feet,
                   const farlands::Vec3& goal, const char* role, int32_t expansions,
                   double max_ms, int32_t node_scale);
    // A landed route answer, `body.route` already filled: the role's own bookkeeping, split
    // so the loot errand's half lives beside its pile helpers (`vk_mob_loot_run.cpp`).
    void route_answered(Body& body, const char* role, bool found, bool truncated);
    // Support cells -> `body.route` through `cells_to_waypoints`, then `route_answered`.
    void accept_route(Body& body, const char* role,
                      const std::vector<VoxelEngine::nav::NavNode>& cells, bool found,
                      bool truncated);
    void loot_answered(Body& body);
    std::vector<std::unique_ptr<Body>> bodies_;
    // The run's own clock for the spawn rule: ticks, not frames, so a slow frame does not spawn
    // two goblins and a fast one does not skip the interval.
    Spawner spawner_;
    int64_t spawn_tick_ = 0;
    double spawn_accum_ = 0.0;
    // The crowd's push clock: the game shoves the bodies apart once a 20 Hz tick
    // (`MobCrowd::push_tick`), not once a frame, so the solve runs on the tick's accumulator.
    double push_accum_ = 0.0;
    // The dice the anger window and the loot roll on: one seed, so a demo's two runs are the
    // same run. The game's own rolls are its node's; this is the same generator, seeded.
    std::mt19937 rng_{0x5EED1234u};
    float forced_offhand_roll_ = -1.0f;
    // The world whose light the parts are shaded by. `draw_parts` is const and takes no map (the
    // frame passes hand it only the overlay), so the last frame's own map is kept here by `drive`
    // and `crowd_step`: a body is lit by the world it was just ticked in.
    const VoxelEngine::ChunkMap* map_ = nullptr;
    // The player's own body, kept from `drive` for the crowd's push list: the player is a body in
    // that solve too (`src/engine/entity_push.hpp`), and a mob standing in the player's box is
    // pushed out rather than sharing the cell. Not const: the player's share of the push goes
    // back through their sim (`PlayerBody::push`). Null in a run with no player body.
    PlayerBody* player_ = nullptr;
    // The push line's state: the crowd says so when a push STARTS (so a pressed crowd prints once
    // rather than every frame) and a new press says again. The numbers are the frame's own.
    bool pushing_ = false;
    double push_largest_ = 0.0;
    int32_t push_from_ = -1;
    int32_t push_to_ = -1;
    bool head_reported_ = false;
    // The frame's sky, as `set_sky_light` was last given it. Full daylight, white, until then.
    float sky_light_intensity_ = 1.0f;
    float sky_light_colour_[3] = {1.0f, 1.0f, 1.0f};
    // One line a run about how the bodies are shaded, said by the first draw that had parts.
    mutable bool shade_reported_ = false;
    VoxelEngine::obj::Model model_;
    // The skin array layer of each loaded model, -2 until asked and -1 when the picture did not
    // load. `draw_parts` is const; registering a layer is a startup cost, not a per-frame one.
    mutable std::vector<int32_t> skin_layers_;
    // One model a name, in the order they were read; a body draws `models_[model_index]` and
    // samples `skins_[model_index]` when that picture loaded.
    std::vector<VoxelEngine::obj::Model> models_;
    // The rest-pose vertex list of each model, in the same order: the instanced draw uploads it
    // once, and the flat CPU fallback poses the same list (so the two cannot drift).
    std::vector<std::vector<MobVertex>> model_meshes_;
    // What each part of each model IS (kind, joint, shoulder, tint), decided when the file was
    // read: the pose reads this instead of comparing names a part a body a frame.
    std::vector<mob_pose::ModelPose> model_pose_;
    // The seated held-item triangles, one entry a (model, arm, item) seen: an item's mesh, seat
    // and grip are the same every frame, so they are built once and only re-posed (`vk_mobs_held.*`).
    mutable std::vector<HeldSeat> held_cache_;
    std::vector<MobSkin> skins_;
    // The skin pass's mesh id per model, -2 until asked and -1 when the pass refused one.
    mutable std::vector<int32_t> instance_meshes_;
    std::vector<std::string> model_names_;
    bool loaded_ = false;
    bool model_loaded_ = false;
    // D3: off unless `set_timed_spawn(true)`; the first frame says which it is.
    bool timed_spawn_ = false;
    bool timed_spawn_reported_ = false;
    // The crowd's own numbers for the run's line, and the route drain's per-frame count.
    int32_t route_drained_ = 0;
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
    // The worker planner's state, all of it in `vk_mob_paths.cpp`'s `NavState`; `pool_` stays
    // here so a null pool means the sync fallback.
    VoxelEngine::ThreadPool* pool_ = nullptr;
    struct NavState;
    std::unique_ptr<NavState> nav_;
    bool missing_reported_ = false;  // a name the file does not hold is said once
};

// `--mob-demo`: one goblin's whole loop (notice, chase, blow, death, loot) on a scripted
// player, printed tick by tick with a hash of the trace, and the same seed every run so two
// runs of it are the same run. Headless: the loop is `core/mob_loop`, which asks no world.
void run_mob_demo();

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_MOBS_HPP
