// V1's item drops: see vk_items.hpp. The body is the core's shape rule, the motion is the
// game's own solver, the life after landing (merge, collect flight, fade) is the core's
// drop-life rule, and the drawing is a projected billboard of the block's atlas layer.

#include "src/client/render/vk_items.hpp"

#include "core/block_types.hpp"
#include "core/chunk_map.hpp"
#include "core/inventory.hpp"
#include "core/item_registry.hpp"
#include "core/light_packing.hpp"
#include "engine/collision_resolver.hpp"
#include "engine/item_body_solver.hpp"
#include "mesh/mesh_builder_types.hpp"
#include "src/client/ui/vk_item_art.hpp"
#include "src/client/mobs/vk_nav_trace.hpp"
#include "src/client/ui/vk_overlay.hpp"
#include "src/client/makers/vk_skin_pass.hpp"
#include "src/client/ui/vk_ui.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace vk1 {
namespace detail {
namespace {

// The most a frame is sliced into, so a long stall does not queue a second of physics.
constexpr int32_t kMaxSlices = 8;

// The three life rules read a pile as numbers, not as a struct with a shape row in it.
VoxelEngine::item_body::Pile pile_of(const ItemDrop& drop) {
    VoxelEngine::item_body::Pile pile;
    pile.block_id = drop.block_id;
    pile.count = drop.count;
    pile.position = drop.position;
    pile.half = drop.half;
    pile.age = drop.age;
    pile.velocity = drop.velocity;
    pile.spin = drop.spin;
    return pile;
}

// Defined with `set_light_map` below; `spawn` needs it before a pile's first frame.
farlands::Vec4 cell_light_at(const VoxelEngine::ChunkMap* map, const farlands::Vec3& at);


// The boxes a pile is SOLVED and DRAWN as, in the cell's own space, before `build`
// scales them. A block is the boxes the world collides it by -- a slab is half a cell, a
// fence is its posts -- and an item is a sprite, which is a flat plate. Reading a full
// cube for both was why a dropped slab and a dropped sword fell and settled like a
// block: the size and the inertia were the cube's, not the shape's.
std::vector<VoxelEngine::item_body::Box> shape_boxes(int32_t block_id) {
    std::vector<VoxelEngine::item_body::Box> boxes;
    if (VoxelEngine::ItemRegistry::get_instance().is_item(static_cast<VoxelEngine::BlockID>(block_id))) {
        // The game's body is the sprite mesh's own bounds with the thickness floor
        // (`DroppedItems::raw_boxes`); `item_art::drop_box` computes it off the same
        // `build_sprite_mesh` V1 caches. The flat full-cell plate this replaced gave every
        // item the same box whatever it looked like.
        boxes.push_back(item_art::drop_box(block_id));
        return boxes;
    }
    const VoxelEngine::BlockType& type = VoxelEngine::BlockRegistry::get_instance().get_block(
        static_cast<VoxelEngine::BlockID>(block_id));
    // The game's `raw_boxes` reads `get_selection_boxes`, not the collision override:
    // a block whose collision differs from its shape still drops with the shape's boxes.
    for (const VoxelEngine::BlockAABB& box : type.selection_boxes) {
        boxes.push_back(VoxelEngine::item_body::Box{
            farlands::Vec3{box.min[0], box.min[1], box.min[2]},
            farlands::Vec3{box.max[0], box.max[1], box.max[2]}});
    }
    if (boxes.empty()) {
        // A block with no boxes at all: a full cell is what the world treats it as.
        boxes.push_back(VoxelEngine::item_body::Box{farlands::Vec3{0.0f, 0.0f, 0.0f},
                                                    farlands::Vec3{1.0f, 1.0f, 1.0f}});
    }
    return boxes;
}

// The one body a pile of `count` is: the shape's own scale, size, half extents, inertia
// and reach. `spawn`, a merge's `rebuild` and the solver's row all read it, so the three
// cannot disagree about how big a pile is.
VoxelEngine::item_body::Shape body_for(int32_t block_id, int32_t count) {
    return VoxelEngine::item_body::build(shape_boxes(block_id),
                                         VoxelEngine::item_body::body_scale(count));
}

} // namespace

ItemDrops::ItemDrops() = default;

ItemDrops::~ItemDrops() = default;

int32_t ItemDrops::shape_row(int32_t block_id, int32_t count) {
    for (size_t row = 0; row < row_block_.size(); ++row) {
        if (row_block_[row] == block_id && row_count_[row] == count) {
            return static_cast<int32_t>(row);
        }
    }
    // The same body `spawn` and a merge hand the drop: a slab's own boxes, not a cube.
    const VoxelEngine::item_body::Shape body = body_for(block_id, count);

    const int32_t row = static_cast<int32_t>(box_start_.size());
    box_start_.push_back(static_cast<int32_t>(box_offsets_.size()));
    box_count_.push_back(static_cast<int32_t>(body.offsets.size()));
    box_offsets_.insert(box_offsets_.end(), body.offsets.begin(), body.offsets.end());
    box_halves_.insert(box_halves_.end(), body.halves.begin(), body.halves.end());
    // The draw's bounds are the input boxes themselves, recovered from the scaled ones:
    // `build` shrank them about `body.centre` by `row_scale`, so the inverse is exact --
    // and it is the same 0..1 cell list `DroppedItems::raw_boxes` hands `build_box_mesh`.
    const float row_scale = VoxelEngine::item_body::body_scale(count);
    for (const VoxelEngine::item_body::Box& box : body.boxes) {
        box_lo_.push_back(farlands::Vec3{
            body.centre.x + (box.lo.x - body.centre.x) / row_scale,
            body.centre.y + (box.lo.y - body.centre.y) / row_scale,
            body.centre.z + (box.lo.z - body.centre.z) / row_scale});
        box_hi_.push_back(farlands::Vec3{
            body.centre.x + (box.hi.x - body.centre.x) / row_scale,
            body.centre.y + (box.hi.y - body.centre.y) / row_scale,
            body.centre.z + (box.hi.z - body.centre.z) / row_scale});
    }
    point_start_.push_back(static_cast<int32_t>(points_.size()));
    point_count_.push_back(static_cast<int32_t>(body.points.size()));
    points_.insert(points_.end(), body.points.begin(), body.points.end());
    row_block_.push_back(block_id);
    row_count_.push_back(count);
    row_scale_.push_back(row_scale);
    row_center_.push_back(body.centre);
    return row;
}

void ItemDrops::spawn(int32_t block_id, int32_t count, const farlands::Vec3& at,
                      const farlands::Vec3& velocity, const farlands::Vec3& spin) {
    ItemDrop drop;
    drop.id = next_id_++;
    drop.block_id = block_id;
    drop.count = count;
    drop.position = at;
    drop.velocity = velocity;
    // The caller's spin: a throw's lever arm, a scatter's dice, or the small default that keeps a
    // pile from landing perfectly square.
    drop.spin = spin;
    drop.shape = shape_row(block_id, count);
    // The game's `item.get("light", cell_light)`: a new pile's first ease starts AT the cell,
    // so it is born at the light it lies in rather than easing up from daylight for a frame.
    drop.light = cell_light_at(light_map_, at);
    drop.light_valid = true;
    const VoxelEngine::item_body::Shape body = body_for(block_id, count);
    drop.inertia = body.inertia;
    drop.reach = body.reach;
    drop.draw_size = std::max({body.size.x, body.size.y, body.size.z});
    drop.half = body.half;
    drops_.push_back(drop);
    char buf[160];
    std::snprintf(buf, sizeof(buf), "DROP pile %d block %d x%d at %.2f,%.2f,%.2f", drop.id,
                  block_id, count, static_cast<double>(at.x), static_cast<double>(at.y),
                  static_cast<double>(at.z));
    nav_trace::say(buf);
}

namespace {

// The game's throw numbers (`dropped_items_internal.hpp`); V1 cannot include that header, so they
// are copied here with the same values. A mismatch is a throw with a different reach from the
// game's, which is what this file exists to avoid.
constexpr float kSpawnForward = 0.45f;
constexpr float kSpawnDown = 0.12f;
constexpr float kThrowSpeed = 6.0f;
constexpr float kThrowVary = 0.20f;
constexpr float kThrowUp = 0.35f;

} // namespace

void ItemDrops::spawn_thrown(int32_t block_id, int32_t count, const farlands::Vec3& eye,
                             const farlands::Vec3& direction) {
    float x = direction.x;
    float y = direction.y;
    float z = direction.z;
    const float length = std::sqrt(x * x + y * y + z * z);
    if (length < 0.5f) {
        // No aim at all: the game falls back to straight ahead rather than throwing nowhere.
        x = 0.0f;
        y = 0.0f;
        z = -1.0f;
    } else {
        x /= length;
        y /= length;
        z /= length;
    }
    // Out of the hand, below the eye and a little ahead of it.
    const farlands::Vec3 from{eye.x + x * kSpawnForward, eye.y - kSpawnDown + y * kSpawnForward,
                              eye.z + z * kSpawnForward};
    std::uniform_real_distribution<float> vary(1.0f - kThrowVary, 1.0f + kThrowVary);
    const float speed = kThrowSpeed * vary(rng_);
    const farlands::Vec3 velocity{x * speed, y * speed + speed * kThrowUp, z * speed};
    // The spin is the hand's lever arm against the throw: `DroppedItems::spawn`'s own rule.
    const farlands::Vec3 lever{from.x - eye.x, from.y - eye.y, from.z - eye.z};
    farlands::Vec3 spin{lever.y * velocity.z - lever.z * velocity.y,
                        lever.z * velocity.x - lever.x * velocity.z,
                        lever.x * velocity.y - lever.y * velocity.x};
    const float lever_squared = lever.x * lever.x + lever.y * lever.y + lever.z * lever.z;
    const float divisor = lever_squared > 0.04f ? lever_squared : 0.04f;
    spin.x /= divisor;
    spin.y /= divisor;
    spin.z /= divisor;
    spawn(block_id, count, from, velocity, spin);
}

void ItemDrops::spawn_scattered(int32_t block_id, int32_t count, const farlands::Vec3& at,
                                float scatter) {
    std::uniform_real_distribution<float> unit(0.0f, 1.0f);
    std::uniform_real_distribution<float> out(0.2f, 1.0f);
    std::uniform_real_distribution<float> pop(0.8f, 1.8f);
    std::uniform_real_distribution<float> turn(-5.0f, 5.0f);
    const float angle = unit(rng_) * 6.28318530718f;
    const float reach = out(rng_) * scatter;
    const farlands::Vec3 velocity{std::cos(angle) * reach, pop(rng_), std::sin(angle) * reach};
    spawn(block_id, count, at, velocity, farlands::Vec3{turn(rng_), turn(rng_), turn(rng_)});
}

void ItemDrops::rebuild(int32_t index) {
    ItemDrop& drop = drops_[static_cast<size_t>(index)];
    const VoxelEngine::item_body::Shape body = body_for(drop.block_id, drop.count);
    drop.inertia = body.inertia;
    drop.reach = body.reach;
    drop.draw_size = std::max({body.size.x, body.size.y, body.size.z});
    drop.half = body.half;
    drop.shape = shape_row(drop.block_id, drop.count);
    // The join is drawn: a pile that has just taken another in bumps up for a moment.
    drop.pop = kMergePopSeconds;
    // A bigger body has just been handed a motion: it is awake again, and the next slice finds
    // its new rest.
    drop.asleep = 0;
}

void ItemDrops::set_age(double age) {
    for (ItemDrop& drop : drops_) {
        drop.age = age;
    }
}

void ItemDrops::set_light_map(const VoxelEngine::ChunkMap* map) { light_map_ = map; }

namespace {

// The four channels `ChunkManager::get_light_at` answers -- rgb the block channels and w
// the sky, each through the mesher's brightness curve -- for the cell a pile's middle is
// in. No map is open sky, the word `SkinPass::light_at` falls back to as well.
farlands::Vec4 cell_light_at(const VoxelEngine::ChunkMap* map, const farlands::Vec3& at) {
    const uint16_t word =
        map != nullptr
            ? map->get_light_world(static_cast<int32_t>(std::floor(at.x)),
                                   static_cast<int32_t>(std::floor(at.y)),
                                   static_cast<int32_t>(std::floor(at.z)))
            : VoxelEngine::pack_light(15, 0, 0, 0);
    return farlands::Vec4{
        VoxelEngine::kBlockBrightness[VoxelEngine::unpack_r(word)],
        VoxelEngine::kBlockBrightness[VoxelEngine::unpack_g(word)],
        VoxelEngine::kBlockBrightness[VoxelEngine::unpack_b(word)],
        VoxelEngine::kBlockBrightness[VoxelEngine::unpack_sky(word)]};
}

} // namespace

int32_t ItemDrops::merge_pass() {
    int32_t merges = 0;
    // `i` keeps taking on the piles after it, and each join makes it bigger, so three of one
    // kind in a heap become one pile in this one pass -- the game's own loop, on this list.
    for (int32_t i = 0; i < static_cast<int32_t>(drops_.size()); ++i) {
        for (int32_t j = i + 1; j < static_cast<int32_t>(drops_.size());) {
            if (!VoxelEngine::item_body::can_merge(pile_of(drops_[static_cast<size_t>(i)]),
                                                  pile_of(drops_[static_cast<size_t>(j)]))) {
                ++j;
                continue;
            }
            // The fuller pile stays; on a tie the older one. Its place, its lean and its tumble
            // are what the merged body keeps.
            if (VoxelEngine::item_body::is_more(pile_of(drops_[static_cast<size_t>(j)]),
                                                pile_of(drops_[static_cast<size_t>(i)]))) {
                std::swap(drops_[static_cast<size_t>(i)], drops_[static_cast<size_t>(j)]);
            }
            const auto survivor = pile_of(drops_[static_cast<size_t>(i)]);
            const ItemDrop joining = drops_[static_cast<size_t>(j)];
            const VoxelEngine::item_body::Motion motion =
                VoxelEngine::item_body::merge_motion(survivor, pile_of(joining));
            drops_[static_cast<size_t>(i)].velocity = motion.velocity;
            drops_[static_cast<size_t>(i)].spin = motion.spin;
            // The younger of the two clocks: a merge cannot be collected the instant the newer
            // part lands, and the pile lives out that part's own time.
            drops_[static_cast<size_t>(i)].age =
                VoxelEngine::item_body::merged_age(survivor, pile_of(joining));
            drops_[static_cast<size_t>(i)].count = survivor.count + joining.count;
            rebuild(i);
            const ItemDrop& merged = drops_[static_cast<size_t>(i)];
            std::printf("[v1] merge: %d + %d of block %d became one pile of %d at "
                        "%.2f,%.2f,%.2f\n",
                        survivor.count, joining.count, merged.block_id, merged.count,
                        merged.position.x, merged.position.y, merged.position.z);
            drops_.erase(drops_.begin() + j);
            ++merges;
        }
    }
    if (merges > 0) {
        std::fflush(stdout);
    }
    return merges;
}

void ItemDrops::step(VoxelEngine::CollisionResolver& resolver, double delta) {
    if (delta <= 0.0) {
        return;
    }
    if (!drops_.empty()) {
        if (!solver_ || resolver_ != &resolver) {
            solver_ = std::make_unique<VoxelEngine::ItemBodySolver>(&resolver);
            resolver_ = &resolver;
        }
        const int32_t wanted =
            static_cast<int32_t>(std::ceil(delta / VoxelEngine::item_body::kMaxSubstep));
        const int32_t slices = std::clamp(wanted, 1, kMaxSlices);
        const float slice = static_cast<float>(delta) / static_cast<float>(slices);
        for (int32_t i = 0; i < slices; ++i) {
            substep(slice);
        }
    }
    // The collect flights next: a pile on its way to the chest is out of `drops_` already, so
    // nothing below can touch it.
    for (size_t i = flights_.size(); i > 0; --i) {
        VoxelEngine::item_body::Flight& flight = flights_[i - 1];
        flight.t = VoxelEngine::item_body::flight_progress(flight, static_cast<float>(delta));
        if (flight.t >= 1.0f) {
            std::printf("[v1] collect: a pile reached the chest in %.2f s\n",
                        static_cast<double>(VoxelEngine::item_body::kCollectTime));
            std::fflush(stdout);
            flights_.erase(flights_.begin() + static_cast<std::ptrdiff_t>(i - 1));
            flight_blocks_.erase(flight_blocks_.begin() + static_cast<std::ptrdiff_t>(i - 1));
            flight_shapes_.erase(flight_shapes_.begin() + static_cast<std::ptrdiff_t>(i - 1));
            flight_lights_.erase(flight_lights_.begin() + static_cast<std::ptrdiff_t>(i - 1));
        }
    }
    // The merges come after the move, where the pairs actually are, and before the pickup, so
    // walking over a pair that has just met collects one pile and not two.
    merge_pass();
    // Age once a frame, not once a slice: the pickup's delay is in seconds of the world.
    for (size_t i = drops_.size(); i > 0; --i) {
        ItemDrop& drop = drops_[i - 1];
        drop.age += delta;
        // The cell light eases toward the pile's own cell, the game's `ease_light`
        // (`kLightEaseTime` 0.15 s): the first step takes the cell outright, as the game's
        // `item.get("light", cell_light)` does.
        const farlands::Vec4 target = cell_light_at(light_map_, drop.position);
        if (!drop.light_valid) {
            drop.light = target;
            drop.light_valid = true;
        } else {
            const float k = 1.0f - std::exp(-static_cast<float>(delta) / 0.15f);
            drop.light.x += (target.x - drop.light.x) * k;
            drop.light.y += (target.y - drop.light.y) * k;
            drop.light.z += (target.z - drop.light.z) * k;
            drop.light.w += (target.w - drop.light.w) * k;
        }
        if (drop.pop > 0.0) {
            drop.pop = std::max(0.0, drop.pop - delta);
        }
        const float fade = VoxelEngine::item_body::fade_of(drop.age);
        if (fade < 1.0f && !drop.fade_reported) {
            drop.fade_reported = true;
            std::printf("[v1] fade: block %d at %.1f s of %.0f, drawn at %.0f%%\n", drop.block_id,
                        drop.age, VoxelEngine::item_body::kLifetime,
                        static_cast<double>(fade) * 100.0);
            std::fflush(stdout);
        }
        if (VoxelEngine::item_body::expired(drop.age)) {
            std::printf("[v1] expire: block %d reached %.0f s and left the world\n", drop.block_id,
                        VoxelEngine::item_body::kLifetime);
            std::fflush(stdout);
            drops_.erase(drops_.begin() + static_cast<std::ptrdiff_t>(i - 1));
        }
    }
}

int32_t ItemDrops::take_near(const farlands::Vec3& feet, VoxelEngine::Inventory& inventory) {
    int32_t taken = 0;
    for (size_t i = drops_.size(); i > 0; --i) {
        ItemDrop& drop = drops_[i - 1];
        if (!VoxelEngine::item_body::within_pickup(drop.position, drop.age, feet)) {
            continue;
        }
        const auto block = static_cast<VoxelEngine::BlockID>(drop.block_id);
        // Nothing is lost: a pile the pack cannot take stays where it lies, which is what the
        // game's own drop node answers before it hands anything over.
        if (!inventory.can_add_block(block, drop.count)) {
            continue;
        }
        if (!inventory.add_block(block, drop.count)) {
            continue;
        }
        std::printf("[v1] pickup: %d of block %d\n", drop.count, drop.block_id);
        // The flight starts where the pile lay and ends at the chest, fixed at the start: a body
        // walking through a collection does not drag it around. Its scale is the drawn size
        // the game reads off the node -- the shape row's scale times the merge pop still
        // playing -- so the arc shrinks the same silhouette the pile had.
        float pop_factor = 1.0f;
        const float pop_left = static_cast<float>(std::max(0.0, drop.pop));
        if (pop_left > 0.0f) {
            const float merge = VoxelEngine::item_body::merge_scale(drop.count);
            const float growth = merge >= VoxelEngine::item_body::kMergeScaleMax - 0.001f
                                     ? 0.11f
                                     : 0.22f;
            pop_factor = 1.0f + growth * std::sin(3.14159265f *
                                                  (1.0f - pop_left /
                                                                   VoxelEngine::item_body::kPopTime));
        }
        VoxelEngine::item_body::Flight flight;
        flight.from = drop.position;
        flight.to = VoxelEngine::item_body::collect_target(feet);
        flight.scale = row_scale_.at(static_cast<std::size_t>(drop.shape)) * pop_factor;
        flights_.push_back(flight);
        flight_blocks_.push_back(drop.block_id);
        flight_shapes_.push_back(drop.shape);
        flight_lights_.push_back(drop.light);
        drops_.erase(drops_.begin() + static_cast<std::ptrdiff_t>(i - 1));
        ++taken;
    }
    return taken;
}

void ItemDrops::substep(float delta) {
    const size_t count = drops_.size();
    positions_.resize(count);
    rotations_.resize(count);
    velocities_.resize(count);
    spins_.resize(count);
    inertias_.resize(count);
    reaches_.resize(count);
    shapes_.resize(count);
    asleep_.resize(count);
    rests_.resize(count);
    touched_.resize(count);
    woken_.resize(count);
    grounded_.resize(count);
    for (size_t i = 0; i < count; ++i) {
        const ItemDrop& drop = drops_[i];
        positions_[i] = drop.position;
        rotations_[i] = drop.rotation;
        velocities_[i] = drop.velocity;
        spins_[i] = drop.spin;
        inertias_[i] = drop.inertia;
        reaches_[i] = drop.reach;
        shapes_[i] = drop.shape;
        asleep_[i] = drop.asleep;
        rests_[i] = drop.rest;
        touched_[i] = 0;
        woken_[i] = 0;
        grounded_[i] = 0;
    }

    VoxelEngine::ItemShapeTable table;
    table.box_offsets = box_offsets_.data();
    table.box_halves = box_halves_.data();
    table.box_start = box_start_.data();
    table.box_count = box_count_.data();
    table.points = points_.data();
    table.point_start = point_start_.data();
    table.point_count = point_count_.data();
    table.shape_count = static_cast<int32_t>(box_start_.size());

    VoxelEngine::ItemBodies bodies;
    bodies.positions = positions_.data();
    bodies.rotations = rotations_.data();
    bodies.velocities = velocities_.data();
    bodies.spins = spins_.data();
    bodies.inertia = inertias_.data();
    bodies.reach = reaches_.data();
    bodies.shapes = shapes_.data();
    bodies.asleep = asleep_.data();
    bodies.rest = rests_.data();
    bodies.touched = touched_.data();
    bodies.woken = woken_.data();
    bodies.grounded = grounded_.data();
    bodies.count = static_cast<int32_t>(count);

    solver_->step(table, bodies, delta);

    for (size_t i = 0; i < count; ++i) {
        ItemDrop& drop = drops_[i];
        drop.position = positions_[i];
        drop.rotation = rotations_[i];
        drop.velocity = velocities_[i];
        drop.spin = spins_[i];
        drop.asleep = asleep_[i];
        drop.rest = rests_[i];
    }
}


} // namespace detail
} // namespace vk1
