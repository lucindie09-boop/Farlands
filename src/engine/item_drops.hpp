#ifndef FARLANDS_ITEM_DROPS_HPP
#define FARLANDS_ITEM_DROPS_HPP

// -----------------------------------------------------------------------------
// Item drops in V1: the first entity it has.
//
// Nothing here is a rule. What a body IS comes from `core/item_body_shape.hpp` (the
// same module the game's drop node uses), and how it moves comes from the game's own
// `engine/item_body_solver.hpp` over the streamed world's `CollisionResolver`. V1 owns
// the list, the frame's substeps and the drawing -- and the drawing is a projected
// billboard of the block's top layer or the item's own sprite layer (`src/client/base/vk_item_art.*`),
// not the game's rotating mesh.
//
// What is NOT here yet, and is the game's own rule to port before this is parity: the
// merge pass, the pickup, the throw's spawn offsets, the collect flight and the fade.
// A run can drop a pile and watch it land, which is what this step needed.
//
// The piles are drawn in the WORLD, not in the HUD's batch (`draw_world`): a box of the
// block's own atlas layer, turned by the body's quaternion, with a shadow on the ground
// under it and a short pop when two piles merge. A HUD quad is drawn over everything,
// so a pile behind a wall showed through it; the world pass writes depth, so the wall
// hides it. Only a pile already flying to the chest is still drawn in the HUD
// (`draw`), because it is in front of the eye by then.
// -----------------------------------------------------------------------------

#include "core/item_body_shape.hpp"
#include "core/item_drop_life.hpp"

#include <cstdint>
#include <memory>
#include <random>
#include <vector>

struct VkExtent2D;

// The picture of a pile is the client's (`src/client/render/vk_drops_draw.cpp`): the
// signatures below name its pass types as opaque references so this header stays
// engine-free while the member definitions stay where the renderer lives.
namespace vk1 {
class Overlay;
class SkinPass;
namespace detail {
class UiRenderer;
} // namespace detail
} // namespace vk1

namespace VoxelEngine {
class ChunkMap;
class CollisionResolver;
class Inventory;
class ItemBodySolver;

// The art side's answer for an item's body box. `item_art::drop_box` computes it off the
// sprite mesh, and the sprite's pixels need the PNG decode only the client has, so the
// client registers the function once at startup (`vk_texture_sources.cpp`). Without one
// an item keeps the game's no-art box -- the same answer a picture that did not decode
// gives, so a headless run is not a different shape.
using ItemDropBoxSource = item_body::Box (*)(int32_t id);
void set_item_drop_box_source(ItemDropBoxSource source);

// How long a merge's pop lasts, in seconds of the world: the game's `item_body::kPopTime`.
inline constexpr double kMergePopSeconds = 0.2;

// One pile on the ground.
struct ItemDrop {
    // The pile's own number, the game's `DroppedItems` id: a mob's errand names a pile by it,
    // and a merge keeps the survivor's, so the id follows the pile that absorbed another.
    int32_t id = 0;
    int32_t block_id = 0;
    int32_t count = 1;
    // The body's origin in cell space, and its orientation as a quaternion (x, y, z, w).
    farlands::Vec3 position;
    // The position one substep back: `position` only ever moves inside `substep`, so the
    // pair is the last two tick states the draw blends between -- the same two-position
    // interpolation `PlayerSim::get_render_position` and a mob's `drawn_position` give.
    farlands::Vec3 prev_position;
    farlands::Vec4 rotation{0.0f, 0.0f, 0.0f, 1.0f};
    farlands::Vec3 velocity;
    farlands::Vec3 spin;
    farlands::Vec3 inertia;
    float reach = 0.0f;
    // Seconds it has been slow and touching: the solver's settle keeps it, between steps.
    float rest = 0.0f;
    uint8_t asleep = 0;
    int32_t shape = 0;
    // Seconds in the world, which the pickup's delay is measured against.
    double age = 0.0;
    // Where it is drawn: the body's own size, so the drawn box matches what is solved.
    float draw_size = 0.5f;
    // The body's half extents, which is what "touching" is measured on when two piles merge.
    farlands::Vec3 half{0.25f, 0.25f, 0.25f};
    // Seconds left of the merge pop: a pile that has just taken another in is drawn a
    // little bigger and a little higher for a moment, so the join reads as a join.
    double pop = 0.0;
    // One line a pile, the first frame it is fading, and once it is taken.
    bool fade_reported = false;
    // The cell light the draw reads (rgb block, w sky), eased toward the pile's own cell
    // the way the game's `item_light` instance uniform is (`DroppedItems::ease_light`,
    // 0.15 s): the raw cell is a step function, so a pile crossing a boundary would snap.
    farlands::Vec4 light{1.0f, 1.0f, 1.0f, 1.0f};
    bool light_valid = false;

    // Where it is drawn: the last two substeps' positions blended by the accumulator
    // fraction, so a pile glides between ticks instead of stepping at the substep rate.
    [[nodiscard]] farlands::Vec3 drawn_position(float alpha) const {
        return prev_position.lerp(position, alpha);
    }
};

// The drops of one run, and the shape table the solver reads them through.
class ItemDrops {
public:
    ItemDrops();
    ~ItemDrops();
    ItemDrops(const ItemDrops&) = delete;
    ItemDrops& operator=(const ItemDrops&) = delete;

    // A pile of `count` of `block_id` at `at`, moving as `velocity` says. The body is the
    // core's shape rule at that count, so a pile of eight is bigger than one of one.
    void spawn(int32_t block_id, int32_t count, const farlands::Vec3& at,
               const farlands::Vec3& velocity,
               const farlands::Vec3& spin = farlands::Vec3{0.0f, 1.6f, 0.7f});

    // The game's throw, out of the hand: `DroppedItems::spawn` -- 0.45 blocks along the aim and
    // 0.12 below the eye, 6 blocks a second with a +-20% roll, a 0.35-of-speed upward kick, and
    // the hand's own offset from the eye as the spin's lever arm. The direction is the look, so a
    // throw goes where the crosshair points, up or down.
    void spawn_thrown(int32_t block_id, int32_t count, const farlands::Vec3& eye,
                      const farlands::Vec3& direction);

    // The game's `spawn_at` (`DroppedItems::spawn_at`): a random way out at 0.2..1.0 of `scatter`,
    // a 0.8..1.8 pop, and +-5 spin on every axis. A death's loot and a thrown-back item use it,
    // so two piles of the same kind do not land the same way.
    void spawn_scattered(int32_t block_id, int32_t count, const farlands::Vec3& at,
                         float scatter = 1.1f);

    // One frame: `delta` joins the fixed-step accumulator and whole `kMaxSubstep`
    // slices run, capped per frame the way the player's own tick cap is, so the
    // solver's step size never depends on the frame rate (a fast drop must not pass
    // through a block between two frames either way). `resolver` is the streamed
    // world's, so a drop collides with exactly the world this run draws.
    void step(VoxelEngine::CollisionResolver& resolver, double delta);

    // Takes every pile a body standing at `feet` may reach, through the core's own reach
    // (`item_body::within_pickup`) and the inventory's own `can_add_block`/`add_block`: a pile
    // the pack cannot hold stays on the ground, which is the game's rule too. Returns how
    // many piles were taken.
    int32_t take_near(const farlands::Vec3& feet, VoxelEngine::Inventory& inventory);

    // The frame's merges, after the bodies have moved so a pair meets where it has come to
    // rest: the game's own rule (`item_body::can_merge`), and the fuller pile stays.
    int32_t merge_pass();

    // Starts every pile at `age` seconds, for a run that wants to see the fade or the end of a
    // pile's life without waiting five minutes.
    void set_age(double age);

    // The world the piles' cell light is read from, set once a run (the pointer is the
    // streamed world's own and does not move). Without one every pile draws in daylight.
    void set_light_map(const VoxelEngine::ChunkMap* map);

    // The piles' box geometry in the WORLD, through the engine's textured pass: every box
    // of the body's own shape, turned by its quaternion, sampled from the block array's
    // layer for the pile, lit by the cell it lies in, and faded by its age. `world` may be
    // null.
    //
    // Call from the scene pass, after the terrain and before `SkinPass::draw`; a pile
    // behind a wall is then hidden by the wall instead of drawn over it.
    void draw_world(vk1::Overlay& overlay, vk1::SkinPass& skins,
                    const VoxelEngine::ChunkMap* world, const farlands::Vec3& eye) const;

    // The piles in the world -- resting drops and the collect flights between them -- are
    // all `draw_world`'s now: the game keeps the flight's own mesh node and arcs it to the
    // chest, so a HUD quad would be a different picture. Kept for the call site's shape;
    // it draws nothing. `world` may be null.
    // Returns how many were drawn.
    int32_t draw(vk1::detail::UiRenderer& ui, VkExtent2D extent,
                 const float view_projection[16],
                 const VoxelEngine::ChunkMap* world = nullptr) const;

    [[nodiscard]] int32_t count() const { return static_cast<int32_t>(drops_.size()); }
    // The piles themselves, for the trace's once-a-second census: id, block, count and where
    // each one is. Read-only; nothing here steps or takes.
    [[nodiscard]] const std::vector<ItemDrop>& piles() const { return drops_; }
    // The nearest pile within `reach` blocks of `from` flat, and no further than `reach` above or
    // below it: what a body walking to its loot aims at. False when there is none, which is the
    // usual case.
    [[nodiscard]] bool nearest(const farlands::Vec3& from, float reach, farlands::Vec3& out) const;
    // The game's `DroppedItems::nearest_item` (`src/godot_bindings/dropped_items_merge.cpp`),
    // for a mob's errand: `radius` is a FLAT distance and `max_dy` the separate height bound,
    // a pile younger than `item_body::kPickupDelay` is invisible, and one standing in a liquid
    // cell is skipped when `map` is given. Answers the pile's id and puts its position in
    // `out`; 0 when nothing qualifies.
    [[nodiscard]] int32_t nearest_item(const farlands::Vec3& at, double radius, double max_dy,
                                       farlands::Vec3& out,
                                       const VoxelEngine::ChunkMap* map = nullptr) const;
    // `DroppedItems::item_position`: where pile `id` is right now, false when it is gone --
    // merged into another pile's survivor, taken, or expired. An errand follows the pile, not
    // the point where it was first seen.
    [[nodiscard]] bool item_position(int32_t id, farlands::Vec3& out) const;
    // `DroppedItems::take_one`: exactly ONE item off the pile `nearest_item` answers -- or off
    // `id` when the errand named one, so a nearer pile that appeared during the walk is not
    // taken by mistake. A pile of more than one keeps its place at the smaller count; the last
    // item removes it. The item goes into `hand`; answers the block id taken, 0 for none.
    int32_t take_one(const farlands::Vec3& at, double radius, double max_dy,
                     VoxelEngine::Inventory& hand, int32_t id = 0,
                     const VoxelEngine::ChunkMap* map = nullptr);
    // Where a drop is, for a headless check: the line a script reads instead of a picture.
    [[nodiscard]] bool position_of(int32_t index, farlands::Vec3& out) const;
    // The run's line: how many drops, how many at rest, and the first one's height, so a
    // test can see that a drop falls and lands.
    void print_summary() const;

private:
    // The shape row for a block at a count, added the first time that pair is dropped:
    // every body of one kind and count shares one row, exactly as the game's table does.
    int32_t shape_row(int32_t block_id, int32_t count);
    // One slice of every body: gather, solve, read back.
    void substep(float delta);
    // The bodies of a merged pile move: its size, inertia, reach and shape row are rebuilt
    // from the new count, exactly as if that many had been dropped at once.
    void rebuild(int32_t index);
    // `DroppedItems::nearest_index`: which pile the mob queries answer, or -1. `only_id`
    // narrows it to one named pile; 0 asks for the nearest. Shared by nearest_item and
    // take_one so the take can never disagree with the search that chose the pile.
    int32_t nearest_index(const farlands::Vec3& at, double radius, double max_dy, int32_t only_id,
                          const VoxelEngine::ChunkMap* map) const;
    // One pile's body in the world: an item's sprite mesh or a block's shape boxes at
    // `origin`, turned by `q`, grown by `grow` over the shape row's own scale, face-shaded
    // and eased-lit by `light`. `draw_world` calls it for resting drops and collect
    // flights alike -- the game draws both through the same node.
    void draw_pile(vk1::SkinPass& skins, int32_t block_id, int32_t shape,
                   const farlands::Vec3& origin, const farlands::Vec4& q, float grow,
                   float fade, const float light[4]) const;

    std::vector<ItemDrop> drops_;
    // The shape table, flattened: a row owns a run of boxes and a run of points.
    std::vector<farlands::Vec3> box_offsets_;
    std::vector<farlands::Vec3> box_halves_;
    std::vector<farlands::Vec3> points_;
    // The draw's own box bounds, flattened beside them: each box's lo/hi in the cell's
    // UNSCALED 0..1 space -- what the game's `build_box_mesh` reads. The solver's halves
    // are floored for contact, which would inflate a thin face if the picture used them.
    std::vector<farlands::Vec3> box_lo_;
    std::vector<farlands::Vec3> box_hi_;
    std::vector<int32_t> box_start_;
    std::vector<int32_t> box_count_;
    std::vector<int32_t> point_start_;
    std::vector<int32_t> point_count_;
    // The pairs already in the table: block id and count, in insertion order.
    std::vector<int32_t> row_block_;
    std::vector<int32_t> row_count_;
    // Per shape row: the scale `item_body::build` shrank the boxes by, and the bounds
    // centre they were shrunk about -- what a drawn face's texture slice is measured
    // against, the way the game's `build_box_mesh` reads its box's own 0..1 cell.
    std::vector<float> row_scale_;
    std::vector<farlands::Vec3> row_center_;
    // The next pile id: `DroppedItems` hands every spawn a fresh one, and a merge keeps the
    // survivor's, which is how an errand follows the pile it chose.
    int32_t next_id_ = 1;
    // One substep's parallel arrays. Resized by `substep`, not by the caller.
    std::vector<farlands::Vec3> positions_;
    std::vector<farlands::Vec4> rotations_;
    std::vector<farlands::Vec3> velocities_;
    std::vector<farlands::Vec3> spins_;
    std::vector<farlands::Vec3> inertias_;
    std::vector<float> reaches_;
    std::vector<int32_t> shapes_;
    std::vector<uint8_t> asleep_;
    std::vector<float> rests_;
    std::vector<uint8_t> touched_;
    std::vector<uint8_t> woken_;
    std::vector<uint8_t> grounded_;
    // The piles the inventory has taken, flying to the chest. They are out of `drops_`, so
    // the solver, the merges and the pickup cannot touch them again.
    std::vector<VoxelEngine::item_body::Flight> flights_;
    // What each flight is carrying, in the same order: it is out of `drops_`, so its atlas
    // layer, shape row and eased light have to travel with it or the draw has nothing to
    // go on.
    std::vector<int32_t> flight_blocks_;
    std::vector<int32_t> flight_shapes_;
    std::vector<farlands::Vec4> flight_lights_;
    std::unique_ptr<VoxelEngine::ItemBodySolver> solver_;
    VoxelEngine::CollisionResolver* resolver_ = nullptr;
    const VoxelEngine::ChunkMap* light_map_ = nullptr;
    // The fixed-step accumulator `step` feeds: wall delta in, whole `kMaxSubstep`
    // slices out, the remainder is what `drawn_position` blends toward.
    double sim_accum_ = 0.0;
    // The blend the draw uses: where between the last two substeps the wall clock sits.
    [[nodiscard]] float render_fraction() const {
        return static_cast<float>(sim_accum_ /
                                  static_cast<double>(VoxelEngine::item_body::kMaxSubstep));
    }
    // The dice the scatter and the throw's speed roll on: one seed, so two runs of a demo are the
    // same run. The game's own rolls are its node's; this is the same kind of generator.
    std::mt19937 rng_{0x1D20A5u};
};

} // namespace VoxelEngine

#endif // FARLANDS_ITEM_DROPS_HPP
