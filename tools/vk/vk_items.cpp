// V1's item drops: see vk_items.hpp. The body is the core's shape rule, the motion is the
// game's own solver, and the drawing is a projected billboard of the block's atlas layer.

#include "tools/vk/vk_items.hpp"

#include "core/block_types.hpp"
#include "core/inventory.hpp"
#include "engine/collision_resolver.hpp"
#include "engine/item_body_solver.hpp"
#include "tools/vk/vk_ui.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace vk1 {
namespace detail {
namespace {

// The most a frame is sliced into, so a long stall does not queue a second of physics.
constexpr int32_t kMaxSlices = 8;

// The projection: a world point to framebuffer pixels, or false when it is behind the eye
// or off the screen. The matrix is the one the frame's draws use, column-major.
bool project(const float m[16], const farlands::Vec3& at, float width, float height, float& x,
             float& y, float& depth) {
    const float cx = m[0] * at.x + m[4] * at.y + m[8] * at.z + m[12];
    const float cy = m[1] * at.x + m[5] * at.y + m[9] * at.z + m[13];
    const float cw = m[3] * at.x + m[7] * at.y + m[11] * at.z + m[15];
    if (cw <= 0.001f) {
        return false;
    }
    const float ndc_x = cx / cw;
    const float ndc_y = cy / cw;
    if (ndc_x < -1.2f || ndc_x > 1.2f || ndc_y < -1.2f || ndc_y > 1.2f) {
        return false;
    }
    x = (ndc_x * 0.5f + 0.5f) * width;
    y = (0.5f - ndc_y * 0.5f) * height;
    depth = cw;
    return true;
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
    // A block's boxes come from the registry: the same list the game's drop node asks for
    // through its chunk manager, in cell space.
    std::vector<VoxelEngine::item_body::Box> boxes;
    const VoxelEngine::BlockType& type = VoxelEngine::BlockRegistry::get_instance().get_block(
        static_cast<VoxelEngine::BlockID>(block_id));
    for (const VoxelEngine::BlockAABB& box : type.get_collision_boxes()) {
        boxes.push_back(VoxelEngine::item_body::Box{
            farlands::Vec3{box.min[0], box.min[1], box.min[2]},
            farlands::Vec3{box.max[0], box.max[1], box.max[2]}});
    }
    if (boxes.empty()) {
        // A block with no boxes at all: a full cell is what the world treats it as.
        boxes.push_back(VoxelEngine::item_body::Box{farlands::Vec3{0.0f, 0.0f, 0.0f},
                                                   farlands::Vec3{1.0f, 1.0f, 1.0f}});
    }
    const VoxelEngine::item_body::Shape body =
        VoxelEngine::item_body::build(boxes, VoxelEngine::item_body::body_scale(count));

    const int32_t row = static_cast<int32_t>(box_start_.size());
    box_start_.push_back(static_cast<int32_t>(box_offsets_.size()));
    box_count_.push_back(static_cast<int32_t>(body.offsets.size()));
    box_offsets_.insert(box_offsets_.end(), body.offsets.begin(), body.offsets.end());
    box_halves_.insert(box_halves_.end(), body.halves.begin(), body.halves.end());
    point_start_.push_back(static_cast<int32_t>(points_.size()));
    point_count_.push_back(static_cast<int32_t>(body.points.size()));
    points_.insert(points_.end(), body.points.begin(), body.points.end());
    row_block_.push_back(block_id);
    row_count_.push_back(count);
    return row;
}

void ItemDrops::spawn(int32_t block_id, int32_t count, const farlands::Vec3& at,
                      const farlands::Vec3& velocity) {
    ItemDrop drop;
    drop.block_id = block_id;
    drop.count = count;
    drop.position = at;
    drop.velocity = velocity;
    // A little spin, so a pile does not land perfectly square: the game's throws have one
    // and a body that never turns reads as a sprite pasted on the ground.
    drop.spin = farlands::Vec3{0.0f, 1.6f, 0.7f};
    drop.shape = shape_row(block_id, count);
    const VoxelEngine::item_body::Shape body = VoxelEngine::item_body::build(
        {VoxelEngine::item_body::Box{farlands::Vec3{0.0f, 0.0f, 0.0f},
                                     farlands::Vec3{1.0f, 1.0f, 1.0f}}},
        VoxelEngine::item_body::body_scale(count));
    drop.inertia = body.inertia;
    drop.reach = body.reach;
    drop.draw_size = body.size.x;
    drops_.push_back(drop);
}

bool ItemDrops::position_of(int32_t index, farlands::Vec3& out) const {
    if (index < 0 || index >= static_cast<int32_t>(drops_.size())) {
        return false;
    }
    out = drops_[static_cast<size_t>(index)].position;
    return true;
}

void ItemDrops::step(VoxelEngine::CollisionResolver& resolver, double delta) {
    if (drops_.empty() || delta <= 0.0) {
        return;
    }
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
    // Age once a frame, not once a slice: the pickup's delay is in seconds of the world.
    for (ItemDrop& drop : drops_) {
        drop.age += delta;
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

int32_t ItemDrops::draw(UiRenderer& ui, VkExtent2D extent, const float view_projection[16]) const {
    if (drops_.empty()) {
        return 0;
    }
    const float width = static_cast<float>(extent.width);
    const float height = static_cast<float>(extent.height);
    int32_t drawn = 0;
    for (const ItemDrop& drop : drops_) {
        float x = 0.0f;
        float y = 0.0f;
        float depth = 0.0f;
        if (!project(view_projection, drop.position, width, height, x, y, depth)) {
            continue;
        }
        // The icon's size is the body's own size at that distance: the projection's scale
        // for a 70-degree vertical field of view, which is the frame's (kFieldOfViewDegrees).
        const float scale = 0.5f * height / (depth * 0.7002f);
        const float size = std::max(6.0f, drop.draw_size * scale);
        const VoxelEngine::BlockType& type = VoxelEngine::BlockRegistry::get_instance().get_block(
            static_cast<VoxelEngine::BlockID>(drop.block_id));
        const auto layer = static_cast<uint8_t>(type.texture_indices[2]);
        ui.add_block_icon(x - size * 0.5f, y - size * 0.5f, size, layer, UiColour{});
        ++drawn;
    }
    return drawn;
}

void ItemDrops::print_summary() const {
    int32_t asleep = 0;
    for (const ItemDrop& drop : drops_) {
        if (drop.asleep != 0) ++asleep;
    }
    if (drops_.empty()) {
        std::printf("[v1] drops: none\n");
        std::fflush(stdout);
        return;
    }
    const ItemDrop& first = drops_[0];
    std::printf("[v1] drops: %d in the world, %d at rest; the first %d of block %d is at "
                "%.2f,%.2f,%.2f\n",
                static_cast<int>(drops_.size()), asleep, first.count, first.block_id,
                first.position.x, first.position.y, first.position.z);
    std::fflush(stdout);
}

} // namespace detail
} // namespace vk1
