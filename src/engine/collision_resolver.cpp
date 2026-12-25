#include "engine/collision_resolver.hpp"
#include "engine/collision_resolver_internal.hpp"
#include "core/chunk_map.hpp"
#include "core/chunk_coords.hpp"
#include "core/block_types.hpp"
#include "core/shape_resolver.hpp"
#include <cmath>
#include <algorithm>
#include <vector>

namespace VoxelEngine {

// The shape neighbour context, the neighbour reader and the chunk key set live
// in collision_resolver_internal.hpp: the turned-box translation unit needs them
// too, so they are inline there rather than file-local here.

namespace {

// farlands::Vec3 has no `operator[]`, and the sweep below is written per axis on
// purpose (it is the vanilla axis order, not a loop over components). These two
// read and write the component the index names, so the sweep keeps its shape.
inline float axis_of(const farlands::Vec3& v, int axis) {
    return axis == 0 ? v.x : (axis == 1 ? v.y : v.z);
}

inline void set_axis(farlands::Vec3& v, int axis, float value) {
    if (axis == 0) {
        v.x = value;
    } else if (axis == 1) {
        v.y = value;
    } else {
        v.z = value;
    }
}

} // namespace

template<typename Pred>
static void resolve_axis(const farlands::Vec3& /*position*/,
                         const farlands::Vec3& motion,
                         const farlands::Vec3& size,
                         int axis,
                         farlands::Vec3& result,
                         bool& collided,
                         Pred is_solid) {
    const float motion_axis = axis_of(motion, axis);
    if (motion_axis == 0.0f) {
        collided = false;
        return;
    }
    const float size_axis = axis_of(size, axis);
    float direction = motion_axis > 0.0f ? 1.0f : -1.0f;
    float remaining = std::abs(motion_axis);

    while (remaining > 0.001f) {

        float leading_edge = axis_of(result, axis) + (direction > 0.0f ? size_axis : 0.0f);
        float next_boundary = (direction > 0.0f) ? (std::floor(leading_edge) + 1.0f) : std::ceil(leading_edge);
        float dist = std::abs(next_boundary - leading_edge);
        if (dist < 0.001f) {
            dist = 1.0f;
        }
        float current_step = std::min(dist, remaining);
        farlands::Vec3 test_pos = result;
        set_axis(test_pos, axis, axis_of(test_pos, axis) + direction * current_step);
        farlands::Aabb test_aabb{test_pos, size};
        if (is_solid(test_aabb)) {
            collided = true;
            float low = axis_of(result, axis);
            float high = axis_of(test_pos, axis);
            float best = axis_of(result, axis);
            for (int i = 0; i < 10; ++i) {
                float mid = (low + high) * 0.5f;
                farlands::Vec3 mid_pos = result;
                set_axis(mid_pos, axis, mid);
                farlands::Aabb mid_aabb{mid_pos, size};
                if (is_solid(mid_aabb)) {
                    high = mid;
                } else {
                    best = mid;
                    low = mid;
                }
            }
            set_axis(result, axis, best);
            break;
        }
        set_axis(result, axis, axis_of(result, axis) + direction * current_step);
        remaining -= current_step;
    }
}

std::vector<CollisionResolver::PointContact> CollisionResolver::contacts_for_points(
    const farlands::Vec3* points, size_t count, float radius) const {
    std::vector<PointContact> out;
    if (!chunk_map_ || count == 0) return out;

    const BlockRegistry& registry = BlockRegistry::get_instance();

    // The union of everything any point can touch, read under ONE lock. The
    // visit ring below reaches one cell past a point, and a shape rule reaches
    // one cell past the cell it resolves, so the lock is padded by two.
    farlands::Vec3 lo = points[0];
    farlands::Vec3 hi = points[0];
    for (size_t i = 1; i < count; ++i) {
        lo = lo.min(points[i]);
        hi = hi.max(points[i]);
    }
    const float pad = 2.0f + radius;
    auto lock = chunk_map_->lock_keys(chunk_keys_for_box(
        chunk_map_, farlands::Vec3{lo.x - pad, lo.y - pad, lo.z - pad},
        farlands::Vec3{hi.x + pad, hi.y + pad, hi.z + pad}));

    // Every solid cell a point could touch, resolved ONCE to the boxes it really
    // collides as. The contact a point makes is with the block's own shape -- a
    // torch is a post and a slab is half a cell -- and answering from the cell
    // around them is what had a dropped item rest on the torch's cell boundary
    // instead of on the ground beside it. A full cube answers as its own cell box,
    // so the common case still costs no resolution.
    struct CellBoxes {
        int32_t x = 0;
        int32_t y = 0;
        int32_t z = 0;
        ShapeBoxes boxes;
    };
    std::vector<CellBoxes> cells;
    const int32_t min_x = static_cast<int32_t>(std::floor(lo.x - radius)) - 1;
    const int32_t min_y = static_cast<int32_t>(std::floor(lo.y - radius)) - 1;
    const int32_t min_z = static_cast<int32_t>(std::floor(lo.z - radius)) - 1;
    const int32_t max_x = static_cast<int32_t>(std::floor(hi.x + radius)) + 1;
    const int32_t max_y = static_cast<int32_t>(std::floor(hi.y + radius)) + 1;
    const int32_t max_z = static_cast<int32_t>(std::floor(hi.z + radius)) + 1;
    for (int32_t y = min_y; y <= max_y; ++y) {
        for (int32_t z = min_z; z <= max_z; ++z) {
            for (int32_t x = min_x; x <= max_x; ++x) {
                const BlockID bid = static_cast<BlockID>(chunk_map_->get_block_world_fast(x, y, z));
                if (bid == BlockIDs::AIR) continue;
                const BlockType& bt = registry.get_block_fast(bid);
                if (!bt.stops_bodies()) continue;
                CellBoxes cell;
                cell.x = x;
                cell.y = y;
                cell.z = z;
                if (bt.is_full_cube()) {
                    // A full cube is the cell's own box, whatever its static list
                    // says: the built-in default registry (tests, headless tools)
                    // never fills one in, and a body still has to stand on it.
                    BlockAABB& full = cell.boxes.resolved[0];
                    for (int axis = 0; axis < 3; ++axis) {
                        full.min[axis] = 0.0f;
                        full.max[axis] = 1.0f;
                    }
                    cell.boxes.resolved_count = 1;
                } else {
                    CollisionShapeContext shape_ctx{chunk_map_, x, y, z};
                    resolve_shape_boxes(bt, registry,
                                        ShapeNeighborFn{&collision_shape_neighbor, &shape_ctx},
                                        ShapeBoxKind::Collision, cell.boxes);
                    if (cell.boxes.empty()) continue;
                }
                cells.push_back(cell);
            }
        }
    }

    // The point is inside (or within `radius` of) one of these boxes: pushed out
    // of the face it is nearest, which is the shortest way out.
    auto append = [&out](const farlands::Vec3& p, const farlands::Vec3& local,
                         const BlockAABB& box) {
        const float ox = std::min(local.x - box.min[0], box.max[0] - local.x);
        const float oy = std::min(local.y - box.min[1], box.max[1] - local.y);
        const float oz = std::min(local.z - box.min[2], box.max[2] - local.z);
        PointContact contact;
        contact.point = p;
        contact.normal = farlands::Vec3{0.0f, 1.0f, 0.0f};
        contact.depth = oy;
        if (ox <= oy && ox <= oz) {
            const float cx = (box.min[0] + box.max[0]) * 0.5f;
            contact.normal = farlands::Vec3{local.x < cx ? -1.0f : 1.0f, 0.0f, 0.0f};
            contact.depth = ox;
        } else if (oz <= oy && oz <= ox) {
            const float cz = (box.min[2] + box.max[2]) * 0.5f;
            contact.normal = farlands::Vec3{0.0f, 0.0f, local.z < cz ? -1.0f : 1.0f};
            contact.depth = oz;
        } else {
            const float cy = (box.min[1] + box.max[1]) * 0.5f;
            contact.normal = farlands::Vec3{0.0f, local.y < cy ? -1.0f : 1.0f, 0.0f};
        }
        out.push_back(contact);
    };

    for (size_t i = 0; i < count; ++i) {
        const farlands::Vec3 p = points[i];
        for (const CellBoxes& cell : cells) {
            const farlands::Vec3 local = p - farlands::Vec3(static_cast<float>(cell.x),
                                                            static_cast<float>(cell.y),
                                                            static_cast<float>(cell.z));
            for (uint8_t bi = 0; bi < cell.boxes.count(); ++bi) {
                const BlockAABB& box = cell.boxes[bi];
                if (local.x < box.min[0] - radius || local.x > box.max[0] + radius ||
                    local.y < box.min[1] - radius || local.y > box.max[1] + radius ||
                    local.z < box.min[2] - radius || local.z > box.max[2] + radius) {
                    continue;
                }
                append(p, local, box);
            }
        }
    }
    return out;
}

bool CollisionResolver::is_aabb_solid(const farlands::Aabb& aabb) const {
    constexpr float kPad = 1.0f;
    auto lock = chunk_map_->lock_keys(chunk_keys_for_box(
        chunk_map_,
        farlands::Vec3{aabb.position.x - kPad, aabb.position.y - kPad, aabb.position.z - kPad},
        farlands::Vec3{aabb.position.x + aabb.size.x + kPad,
                       aabb.position.y + aabb.size.y + kPad,
                       aabb.position.z + aabb.size.z + kPad}));
    return is_aabb_solid_fast(aabb);
}

CollisionResolver::CollisionResult CollisionResolver::resolve(
    const farlands::Vec3& position,
    const farlands::Vec3& motion,
    const farlands::Vec3& size,
    float step_height
) const {
    // `position` is Minecraft-style: X/Z at the CENTER of the footprint,
    // Y at the feet (min corner). An AABB(origin, size) wants a min-corner
    // origin, so shift into "corner space" for the sweep/step math below,
    // then shift back out before returning.
    const farlands::Vec3 half_xz(size.x * 0.5f, 0.0f, size.z * 0.5f);
    farlands::Vec3 result = position - half_xz;
    CollisionResult out;

    // Conservative swept volume (corner space) that every solid probe below can
    // touch: the 3-axis sweep over `motion`, the floor probe (y-0.05), and the
    // step-up assist (raised body + settle down). Shared-lock only the shards of
    // chunks intersecting this box instead of the whole map.
    constexpr float kPad = 1.0f;
    farlands::Vec3 box_lo = result;
    farlands::Vec3 box_hi = result + size;
    box_lo.x = std::min(box_lo.x, box_lo.x + motion.x) - kPad;
    box_hi.x = std::max(box_hi.x, box_hi.x + motion.x) + kPad;
    box_lo.z = std::min(box_lo.z, box_lo.z + motion.z) - kPad;
    box_hi.z = std::max(box_hi.z, box_hi.z + motion.z) + kPad;
    box_lo.y = std::min(box_lo.y, box_lo.y + motion.y) - 0.05f - kPad;
    box_hi.y = std::max(box_hi.y, box_hi.y + motion.y) + step_height + kPad;

    auto lock = chunk_map_->lock_keys(chunk_keys_for_box(
        chunk_map_, farlands::Vec3{box_lo.x, box_lo.y, box_lo.z},
        farlands::Vec3{box_hi.x, box_hi.y, box_hi.z}));

    auto is_solid = [this](const farlands::Aabb& aabb) { return is_aabb_solid_fast(aabb); };

    // Vanilla: Y first, then whichever horizontal axis has the LARGER motion magnitude.
    int axis_order[3] = {1, 0, 2};
    if (std::abs(motion.x) < std::abs(motion.z)) {
        axis_order[1] = 2;
        axis_order[2] = 0;
    }
    farlands::Vec3 result_after_y;

    for (int i = 0; i < 3; ++i) {
        int axis = axis_order[i];
        bool collided = false;
        resolve_axis(position, motion, size, axis, result, collided, is_solid);
        if (axis == 1) {
            out.collided_y = collided;
            result_after_y = result;
        } else if (axis == 0) {
            out.collided_x = collided;
        } else {
            out.collided_z = collided;
        }
    }

    // Floor probe: check final resolved position only (matches the vanilla grounded state)
    farlands::Aabb floor_aabb{result, size};
    floor_aabb.position.y -= 0.05f;
    out.on_floor = is_solid(floor_aabb);

    // Step-up assist: if grounded and collided horizontally, try raising position.
    // Only accept the step if it actually lets the player travel further horizontally
    // than not stepping — this correctly rejects full-block walls (step doesn't help)
    // while allowing slabs, snow layers, etc. (step clears the obstruction).
    if (step_height > 0.0f && out.on_floor && (out.collided_x || out.collided_z)) {
        // Raised-body check: the player's FULL AABB moved up by step_height must be
        // clear. (The old probe of just [feet, feet+step_height) always contained the
        // obstruction being stepped onto — and the floor beneath — so step-up could
        // never succeed; the raised body clears both once the feet pass the top.)
        farlands::Vec3 stepped_pos = result_after_y;
        stepped_pos.y += step_height;
        farlands::Aabb raised{stepped_pos, size};

        if (!is_solid(raised)) {
            farlands::Vec3 stepped_result = stepped_pos;
            bool sx = false, sz = false;
            resolve_axis(result_after_y, motion, size, 0, stepped_result, sx, is_solid);
            resolve_axis(result_after_y, motion, size, 2, stepped_result, sz, is_solid);

            float unstepped_d2 = (result.x - result_after_y.x) * (result.x - result_after_y.x)
                                + (result.z - result_after_y.z) * (result.z - result_after_y.z);
            float stepped_d2 = (stepped_result.x - result_after_y.x) * (stepped_result.x - result_after_y.x)
                              + (stepped_result.z - result_after_y.z) * (stepped_result.z - result_after_y.z);
            bool made_progress = stepped_d2 > unstepped_d2 + 0.0001f;

            if (made_progress) {
                farlands::Aabb player_at_stepped{stepped_result, size};
                if (!is_solid(player_at_stepped)) {
                    farlands::Vec3 settle_result = stepped_result;
                    bool settled = false;
                    resolve_axis(stepped_result, farlands::Vec3(0.0f, -step_height, 0.0f), size, 1,
                                 settle_result, settled, is_solid);

                    out.position = settle_result + half_xz;
                    out.collided_x = sx;
                    out.collided_z = sz;
                    out.stepped_up = true;
                    farlands::Aabb stepped_floor{settle_result, size};
                    stepped_floor.position.y -= 0.05f;
                    out.on_floor = is_solid(stepped_floor);
                    return out;
                }
            }
        }
    }

    out.position = result + half_xz;
    return out;
}

bool CollisionResolver::is_aabb_solid_fast(const farlands::Aabb& aabb) const {
    if (!chunk_map_) return false;
    const BlockRegistry& registry = BlockRegistry::get_instance();
    int32_t min_x = static_cast<int32_t>(std::floor(aabb.position.x));
    int32_t min_y = static_cast<int32_t>(std::floor(aabb.position.y));
    int32_t min_z = static_cast<int32_t>(std::floor(aabb.position.z));
    // Each max edge is taken a hair INSIDE the box: `floor(hi)` counts a cell the
    // box only TOUCHES, and the low edge already excludes its mirror image, so
    // without this a body exactly as tall as the gap it enters reads the
    // ceiling's cell as solid -- a 2.0 zombie can never fit a 2-block gap -- and
    // a body flush against a step's face cannot move while it jumps. The pad is
    // a centimetre, not float dust: a jump's tick moves up to 0.42 blocks
    // vertically and the vertical sweep runs before the horizontal one, so the
    // tick that reaches the lip of a 2-block gap overshoots the ceiling boundary
    // by the sweep's remainder (a few millimetres) and the horizontal sweep then
    // reads the ceiling as solid. One centimetre clears that remainder; it is
    // still far below anything visible.
    constexpr float kFaceEps = 0.01f;
    int32_t max_x = static_cast<int32_t>(
        std::floor(aabb.position.x + aabb.size.x - kFaceEps));
    int32_t max_y = static_cast<int32_t>(
        std::floor(aabb.position.y + aabb.size.y - kFaceEps));
    int32_t max_z = static_cast<int32_t>(
        std::floor(aabb.position.z + aabb.size.z - kFaceEps));

    for (int32_t y = min_y; y <= max_y; ++y) {
        for (int32_t z = min_z; z <= max_z; ++z) {
            for (int32_t x = min_x; x <= max_x; ++x) {
                BlockID bid = static_cast<BlockID>(chunk_map_->get_block_world_fast(x, y, z));
                if (bid == BlockIDs::AIR) continue;
                const BlockType& bt = registry.get_block_fast(bid);
                // A liquid's shape is a surface height, not a wall: a body swims
                // through it. Skipping before the full-cube test covers both
                // registries, since the built-in defaults describe water as a
                // full cube while the JSON gives it a lowered shape.
                if (!bt.stops_bodies()) continue;
                if (bt.is_full_cube()) return true;
                // A neighbour-dependent shape collides only with the parts that
                // are present: an isolated fence post is a post, a run is a wall.
                // Shapes without parts borrow their static list, so the common
                // path costs no resolution at all.
                CollisionShapeContext shape_ctx{chunk_map_, x, y, z};
                ShapeBoxes collision_boxes;
                resolve_shape_boxes(bt, registry,
                                    ShapeNeighborFn{&collision_shape_neighbor, &shape_ctx},
                                    ShapeBoxKind::Collision, collision_boxes);
                for (uint8_t bi = 0; bi < collision_boxes.count(); ++bi) {
                    const BlockAABB& box = collision_boxes[bi];
                    farlands::Aabb cell_aabb(
                        farlands::Vec3(x + box.min[0], y + box.min[1], z + box.min[2]),
                        farlands::Vec3(box.max[0] - box.min[0], box.max[1] - box.min[1], box.max[2] - box.min[2]));
                    if (aabb.intersects(cell_aabb)) return true;
                }
            }
        }
    }
    return false;
}

bool CollisionResolver::is_solid_at(int32_t wx, int32_t wy, int32_t wz) const {
    if (!chunk_map_) return false;
    const BlockID id = static_cast<BlockID>(chunk_map_->get_block_world(wx, wy, wz));
    if (id == BlockIDs::AIR) return false;
    // "Solid" here means "stops a body", not "is not air": both callers want to
    // know what the body collides with (the sneak edge-guard above a drop and the
    // third-person camera's clear distance), and a liquid is neither footing nor
    // a camera wall.
    return BlockRegistry::get_instance().get_block(id).stops_bodies();
}

bool CollisionResolver::is_suffocating_at(int32_t wx, int32_t wy, int32_t wz) const {
    if (!chunk_map_) return false;
    const BlockID id = static_cast<BlockID>(chunk_map_->get_block_world(wx, wy, wz));
    if (id == BlockIDs::AIR) return false;
    const BlockType& bt = BlockRegistry::get_instance().get_block(id);
    // A full solid cube fills the whole cell, so a head in it has nowhere to be;
    // a slab or a liquid leaves the upper part of the cell empty.
    return bt.stops_bodies() && bt.is_full_cube();
}

// Reads the cells the box spans under the caller-held lock. farlands::Aabb's test
// is strict, so a box resting exactly on a cell's top face does not count as
// overlapping it.
int CollisionResolver::contact_damage_for_aabb_fast(const farlands::Aabb& aabb) const {
    if (!chunk_map_) return 0;
    const BlockRegistry& registry = BlockRegistry::get_instance();
    const int32_t min_x = static_cast<int32_t>(std::floor(aabb.position.x));
    const int32_t min_y = static_cast<int32_t>(std::floor(aabb.position.y));
    const int32_t min_z = static_cast<int32_t>(std::floor(aabb.position.z));
    const int32_t max_x = static_cast<int32_t>(std::floor(aabb.position.x + aabb.size.x));
    const int32_t max_y = static_cast<int32_t>(std::floor(aabb.position.y + aabb.size.y));
    const int32_t max_z = static_cast<int32_t>(std::floor(aabb.position.z + aabb.size.z));
    int worst = 0;
    for (int32_t y = min_y; y <= max_y; ++y) {
        for (int32_t z = min_z; z <= max_z; ++z) {
            for (int32_t x = min_x; x <= max_x; ++x) {
                const BlockID id = static_cast<BlockID>(chunk_map_->get_block_world_fast(x, y, z));
                if (id == BlockIDs::AIR) continue;
                const BlockType& bt = registry.get_block_fast(id);
                if (bt.contact_damage <= worst) continue;
                const farlands::Aabb cell(
                    farlands::Vec3(static_cast<float>(x), static_cast<float>(y), static_cast<float>(z)),
                    farlands::Vec3(1.0f, 1.0f, 1.0f));
                if (aabb.intersects(cell)) worst = bt.contact_damage;
            }
        }
    }
    return worst;
}

int CollisionResolver::contact_damage_for_aabb(const farlands::Aabb& aabb) const {
    if (!chunk_map_) return 0;
    constexpr float kPad = 1.0f;
    auto lock = chunk_map_->lock_keys(chunk_keys_for_box(
        chunk_map_,
        farlands::Vec3{aabb.position.x - kPad, aabb.position.y - kPad, aabb.position.z - kPad},
        farlands::Vec3{aabb.position.x + aabb.size.x + kPad,
                       aabb.position.y + aabb.size.y + kPad,
                       aabb.position.z + aabb.size.z + kPad}));
    return contact_damage_for_aabb_fast(aabb);
}

bool CollisionResolver::is_liquid_at(int32_t wx, int32_t wy, int32_t wz) const {
    if (!chunk_map_) return false;
    const BlockID id = static_cast<BlockID>(chunk_map_->get_block_world(wx, wy, wz));
    if (id == BlockIDs::AIR) return false;
    return BlockRegistry::get_instance().get_block(id).is_liquid();
}

float CollisionResolver::get_slipperiness_at(int32_t wx, int32_t wy, int32_t wz) const {
    if (!chunk_map_) return 0.6f;
    BlockID block = static_cast<BlockID>(chunk_map_->get_block_world(wx, wy, wz));
    return BlockRegistry::get_instance().get_block(block).slipperiness;
}

} // namespace VoxelEngine
