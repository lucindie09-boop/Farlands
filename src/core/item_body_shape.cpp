// The dropped item's body rule: see core/item_body_shape.hpp. The maths is the game's
// own, moved from `godot_bindings/dropped_items_body.cpp` with no change of arithmetic
// -- same order of operations, same floors, same constants -- so that a body solved by
// either renderer is the same body.

#include "core/item_body_shape.hpp"

#include <algorithm>
#include <cmath>

namespace VoxelEngine {
namespace item_body {
namespace {

float dmax(float a, float b) { return a > b ? a : b; }

farlands::Vec3 min_of(const farlands::Vec3& a, const farlands::Vec3& b) {
    return farlands::Vec3{std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)};
}

farlands::Vec3 max_of(const farlands::Vec3& a, const farlands::Vec3& b) {
    return farlands::Vec3{std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)};
}

farlands::Vec3 abs_of(const farlands::Vec3& v) {
    return farlands::Vec3{std::fabs(v.x), std::fabs(v.y), std::fabs(v.z)};
}

float length_of(const farlands::Vec3& v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }

} // namespace

float merge_scale(int32_t count) {
    if (count <= 1) {
        return 1.0f;
    }
    // Per doubling of the count, so a pile of eight is visibly bigger than one of two
    // and the growth stops before a pile stops looking like a pile.
    const float log2_count = static_cast<float>(std::log(static_cast<double>(count)) / std::log(2.0));
    const float grown = 1.0f + kMergeScaleStep * log2_count;
    return grown < kMergeScaleMax ? grown : kMergeScaleMax;
}

float body_scale(int32_t count) { return kBaseScale * merge_scale(count); }

farlands::Vec3 bounds_centre(const std::vector<Box>& boxes) {
    if (boxes.empty()) {
        return farlands::Vec3{0.0f, 0.0f, 0.0f};
    }
    farlands::Vec3 lo = boxes[0].lo;
    farlands::Vec3 hi = boxes[0].hi;
    for (const Box& box : boxes) {
        lo = min_of(lo, box.lo);
        hi = max_of(hi, box.hi);
    }
    return farlands::Vec3{(lo.x + hi.x) * 0.5f, (lo.y + hi.y) * 0.5f, (lo.z + hi.z) * 0.5f};
}

std::vector<Box> scaled_boxes(const std::vector<Box>& boxes, float scale) {
    std::vector<Box> out;
    if (boxes.empty()) {
        return out;
    }
    const farlands::Vec3 centre = bounds_centre(boxes);
    out.reserve(boxes.size());
    for (const Box& box : boxes) {
        // About the centre, not about the cell's origin: a slab's boxes are not
        // symmetric about zero, and scaling about zero would move the body sideways.
        out.push_back(Box{farlands::Vec3{centre.x + (box.lo.x - centre.x) * scale,
                                         centre.y + (box.lo.y - centre.y) * scale,
                                         centre.z + (box.lo.z - centre.z) * scale},
                          farlands::Vec3{centre.x + (box.hi.x - centre.x) * scale,
                                         centre.y + (box.hi.y - centre.y) * scale,
                                         centre.z + (box.hi.z - centre.z) * scale}});
    }
    return out;
}

farlands::Vec3 floored_size(const farlands::Vec3& size) {
    const farlands::Vec3 abs = abs_of(size);
    return farlands::Vec3{dmax(abs.x, kItemThickness), dmax(abs.y, kItemThickness),
                          dmax(abs.z, kItemThickness)};
}

bool within_pickup(const farlands::Vec3& at, double age, const farlands::Vec3& feet) {
    if (age < static_cast<double>(kPickupDelay)) {
        return false;
    }
    const float dx = at.x - feet.x;
    const float dz = at.z - feet.z;
    const float flat = std::sqrt(dx * dx + dz * dz);
    if (flat > kPickupRadius) {
        return false;
    }
    const float dy = std::fabs(at.y - feet.y);
    return dy <= kPickupRadius + 1.0f;
}

Shape build(const std::vector<Box>& input, float scale) {
    Shape shape;
    if (input.empty()) {
        return shape;
    }
    shape.centre = bounds_centre(input);
    shape.boxes = scaled_boxes(input, scale);

    // The bounds of the scaled boxes, which is what the body spans and what its size
    // is measured from.
    farlands::Vec3 lo = shape.boxes[0].lo;
    farlands::Vec3 hi = shape.boxes[0].hi;
    for (const Box& box : shape.boxes) {
        lo = min_of(lo, box.lo);
        hi = max_of(hi, box.hi);
    }
    shape.size = floored_size(farlands::Vec3{hi.x - lo.x, hi.y - lo.y, hi.z - lo.z});
    shape.half = farlands::Vec3{shape.size.x * 0.5f, shape.size.y * 0.5f, shape.size.z * 0.5f};

    // Inertia about the origin: each box's own formula moved out to where that box
    // sits (the parallel axis theorem), summed and divided by the total volume.
    farlands::Vec3 total{0.0f, 0.0f, 0.0f};
    float volume = 0.0f;
    for (const Box& box : shape.boxes) {
        const farlands::Vec3 box_centre{(box.lo.x + box.hi.x) * 0.5f - shape.centre.x,
                                        (box.lo.y + box.hi.y) * 0.5f - shape.centre.y,
                                        (box.lo.z + box.hi.z) * 0.5f - shape.centre.z};
        const farlands::Vec3 box_half{(box.hi.x - box.lo.x) * 0.5f, (box.hi.y - box.lo.y) * 0.5f,
                                      (box.hi.z - box.lo.z) * 0.5f};
        const float m = dmax(box_half.x * box_half.y * box_half.z * 8.0f, 0.0001f);
        volume += m;
        total.x += m * (box_half.y * box_half.y + box_half.z * box_half.z) / 3.0f +
                   m * (box_centre.y * box_centre.y + box_centre.z * box_centre.z);
        total.y += m * (box_half.x * box_half.x + box_half.z * box_half.z) / 3.0f +
                   m * (box_centre.x * box_centre.x + box_centre.z * box_centre.z);
        total.z += m * (box_half.x * box_half.x + box_half.y * box_half.y) / 3.0f +
                   m * (box_centre.x * box_centre.x + box_centre.y * box_centre.y);

        // The shape table's rows: the box relative to the origin, and its half extents.
        // Only the table's halves are floored -- the points below stay on the box's own
        // surface, where the game's own row keeps them.
        shape.offsets.push_back(box_centre);
        shape.halves.push_back(farlands::Vec3{dmax(box_half.x, kMinHalfExtent),
                                              dmax(box_half.y, kMinHalfExtent),
                                              dmax(box_half.z, kMinHalfExtent)});
        shape.reach = dmax(shape.reach, length_of(box_centre) + length_of(box_half));

        // The points: every box's surface laid out `kSurfacePoints` to an axis. Only
        // the shell -- the inside of a box never touches anything.
        const int32_t n = kSurfacePoints;
        const float span = static_cast<float>(n - 1);
        for (int32_t ix = 0; ix < n; ++ix) {
            for (int32_t iy = 0; iy < n; ++iy) {
                for (int32_t iz = 0; iz < n; ++iz) {
                    if (ix != 0 && ix != n - 1 && iy != 0 && iy != n - 1 && iz != 0 &&
                        iz != n - 1) {
                        continue;
                    }
                    const float fx = static_cast<float>(ix) / span * 2.0f - 1.0f;
                    const float fy = static_cast<float>(iy) / span * 2.0f - 1.0f;
                    const float fz = static_cast<float>(iz) / span * 2.0f - 1.0f;
                    shape.points.push_back(farlands::Vec3{box_centre.x + box_half.x * fx,
                                                          box_centre.y + box_half.y * fy,
                                                          box_centre.z + box_half.z * fz});
                }
            }
        }
    }
    const float divisor = dmax(volume, 0.0001f);
    total = farlands::Vec3{total.x / divisor, total.y / divisor, total.z / divisor};
    // A numerical floor per axis, as a share of the body's largest one: a very thin
    // axis would otherwise take a contact the way a bare rod does and drill.
    const float floor_m = dmax(total.x, dmax(total.y, total.z)) * 0.1f;
    shape.inertia = farlands::Vec3{dmax(total.x, floor_m), dmax(total.y, floor_m),
                                   dmax(total.z, floor_m)};
    return shape;
}

} // namespace item_body
} // namespace VoxelEngine
