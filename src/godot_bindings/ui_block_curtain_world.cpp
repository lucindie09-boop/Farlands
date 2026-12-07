#include "godot_bindings/ui_block_curtain.hpp"

#include "godot_bindings/ui_block_curtain_internal.hpp"

#include <godot_cpp/classes/collision_shape2d.hpp>
#include <godot_cpp/variant/typed_array.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <cmath>
#include <vector>

using namespace godot;
namespace curtain = VoxelEngine::curtain;

// The sheet and the box it falls into. Released all at once: the order they settle in is
// the physics' answer, not ours.
void UIBlockCurtain::build_world() {
    side_ = get_size().x / static_cast<double>(kGridCols);
    material_.instantiate();
    material_->set_friction(0.98F);
    material_->set_bounce(0.0F);

    // The box: a floor and two sides, tall enough to contain the whole fall and thick
    // enough that nothing can step through. A body arrives at a few thousand pixels per
    // second — tens of pixels per tick — so a thin wall is a wall with a gap in it; one
    // block that escaped that way free-fell for the rest of the transition and kept the
    // pile from ever coming to rest. The floor also runs wider than the box, so there is
    // no seam at either bottom corner.
    const double half = get_size().y;
    const double wall = 600.0;
    // The box is wider than the screen at each side: rotated squares pack less densely than
    // a grid, so a box exactly the screen's width leaves the pile under compression, and a
    // compressed pile is the limit cycle this effect must not have. The slack is off-screen,
    // so letting the pile spread costs no coverage.
    const double slack = side_ * 0.3;
    add_wall(Vector2(get_size().x * 0.5, get_size().y + half),
             Vector2(get_size().x + slack * 2.0 + wall * 4.0, half * 2.0), true);
    add_wall(Vector2(-slack - wall * 0.5, 0.0), Vector2(wall, half * 6.0), false);
    add_wall(Vector2(get_size().x + slack + wall * 0.5, 0.0), Vector2(wall, half * 6.0), false);

    const int rows_fit = static_cast<int>(std::ceil(get_size().y / side_));
    const int rows = rows_fit + curtain::kExtraRows;
    // The sheet is not a slab, and that is a physical property rather than a styling one:
    // bodies released from the same height with the same velocity fall as one object. Rows
    // are spaced wider than the DRAWN square, each column starts at its own height, and
    // every block gets a little vertical jitter — none of it is a schedule, they are all
    // released at the same instant, and the order they land in is the fall's answer.
    const double row_gap = side_ * 1.95;
    std::vector<double> column_drop(static_cast<size_t>(kGridCols));
    for (int col = 0; col < kGridCols; ++col) {
        column_drop[static_cast<size_t>(col)] =
            UtilityFunctions::randf_range(0.0, side_ * 1.6);
    }
    for (int row = 0; row < rows; ++row) {
        for (int col = 0; col < kGridCols; ++col) {
            // Alternate columns sit half a row lower, so no block falls directly under its
            // neighbour and the sheet is a bond rather than a grid of columns.
            const double bond = (col % 2 == 1) ? row_gap * 0.5 : 0.0;
            const Vector2 at(
                (static_cast<double>(col) + 0.5) * side_ +
                    UtilityFunctions::randf_range(-8.0, 8.0),
                -side_ * 0.5 - static_cast<double>(row) * row_gap - bond -
                    column_drop[static_cast<size_t>(col)] +
                    UtilityFunctions::randf_range(-0.18, 0.18) * side_);
            add_body(at);
        }
    }
}

void UIBlockCurtain::add_wall(const Vector2& centre, const Vector2& extents, bool is_floor) {
    StaticBody2D* wall = memnew(StaticBody2D);
    CollisionShape2D* shape = memnew(CollisionShape2D);
    Ref<RectangleShape2D> rect;
    rect.instantiate();
    rect->set_size(extents);
    shape->set_shape(rect);
    wall->add_child(shape);
    wall->set_position(centre);
    wall->set_physics_material_override(material_);
    add_child(wall);
    walls_.push_back(wall);
    if (is_floor) {
        floor_ = wall;
    }
}

void UIBlockCurtain::add_body(const Vector2& at) {
    RigidBody2D* body = memnew(RigidBody2D);
    body->set_gravity_scale(static_cast<float>(curtain::kGravityScale));
    // Almost no air drag: damping is what a feather has. Only the spin is damped, because
    // a block rocking in place is the thing that keeps a pile awake.
    body->set_linear_damp(0.08F);
    body->set_angular_damp(0.9F);
    body->set_contact_monitor(true);
    body->set_max_contacts_reported(4);
    // Shape-cast CCD. A block crosses tens of pixels per tick when it lands, and without
    // this the first contact is discovered after the fact: the block has already sunk a
    // third of a block in, and the correction that follows is the shake.
    body->set_continuous_collision_detection_mode(RigidBody2D::CCD_MODE_CAST_SHAPE);
    body->set_physics_material_override(material_);
    body->set_position(at);
    body->set_linear_velocity(
        Vector2(UtilityFunctions::randf_range(-18.0, 18.0),
                UtilityFunctions::randf_range(-curtain::kEntrySpeedVary,
                                              curtain::kEntrySpeedVary)));
    // Spun, not pre-rotated: no body starts overlapping its neighbour, and the tumble still
    // starts on the first frame.
    body->set_angular_velocity(
        static_cast<float>(UtilityFunctions::randf_range(curtain::kSpinMin, curtain::kSpinMax) *
                           (UtilityFunctions::randf() < 0.5 ? 1.0 : -1.0)));
    // Slightly uneven masses: a sheet of identical blocks reads as a pattern, and a pile of
    // them compacts the same way every time.
    body->set_mass(static_cast<float>(UtilityFunctions::randf_range(0.9, 1.1)));

    CollisionShape2D* shape = memnew(CollisionShape2D);
    Ref<RectangleShape2D> rect;
    rect.instantiate();
    rect->set_size(Vector2(side_ * curtain::kPhysScale, side_ * curtain::kPhysScale));
    shape->set_shape(rect);
    body->add_child(shape);
    add_child(body);
    bodies_.push_back(body);
}

void UIBlockCurtain::clear_world() {
    for (RigidBody2D* body : bodies_) {
        if (body != nullptr) {
            body->queue_free();
        }
    }
    for (StaticBody2D* wall : walls_) {
        if (wall != nullptr) {
            wall->queue_free();
        }
    }
    bodies_.clear();
    still_anchor_.clear();
    still_time_.clear();
    top_y_ = curtain::kInfinity;
    top_settled_ = 0.0;
    walls_.clear();
    floor_ = nullptr;
}

// True when the body is standing on something that will not move: the floor, a wall, or a
// block that has already landed. Support is what separates "landed" from "still falling":
// touching a block that is itself falling is not support, or the sheet would freeze in
// mid-air the moment its members touched each other.
bool UIBlockCurtain::has_support(const RigidBody2D* body) const {
    const TypedArray<Node2D> colliding = body->get_colliding_bodies();
    for (int i = 0; i < colliding.size(); ++i) {
        Object* const node = colliding[i];
        const StaticBody2D* const wall = Object::cast_to<StaticBody2D>(node);
        if (wall != nullptr) {
            return true;
        }
        const RigidBody2D* const other = Object::cast_to<RigidBody2D>(node);
        if (other != nullptr && other->is_freeze_enabled()) {
            return true;
        }
    }
    return false;
}

// How far the block is inside its worst neighbour, in pixels. Freezing is for a block that
// has come to rest, not for one the pile is still pushing out of itself: freeze a crushed
// block and the crush is permanent, which is how one unlucky landing becomes a block a third
// of the way inside another.
double UIBlockCurtain::overlap_with(const RigidBody2D* body) const {
    double worst = 0.0;
    const double half = side_ * curtain::kPhysScale * 0.5;
    const Vector2 right = Vector2(1.0, 0.0).rotated(body->get_rotation());
    const Vector2 down = Vector2(0.0, 1.0).rotated(body->get_rotation());
    const TypedArray<Node2D> colliding = body->get_colliding_bodies();
    for (int i = 0; i < colliding.size(); ++i) {
        const RigidBody2D* const other = Object::cast_to<RigidBody2D>(colliding[i]);
        if (other == nullptr) {
            continue;
        }
        const Vector2 right_b = Vector2(1.0, 0.0).rotated(other->get_rotation());
        const Vector2 down_b = Vector2(0.0, 1.0).rotated(other->get_rotation());
        const Vector2 delta = other->get_position() - body->get_position();
        double depth = curtain::kInfinity;
        const Vector2 axes[4] = {right, down, right_b, down_b};
        for (const Vector2& axis : axes) {
            const double ha = (std::abs(axis.dot(right)) + std::abs(axis.dot(down))) * half;
            const double hb =
                (std::abs(axis.dot(right_b)) + std::abs(axis.dot(down_b))) * half;
            depth = std::min(depth, ha + hb - std::abs(delta.dot(axis)));
        }
        worst = std::max(worst, depth);
    }
    return worst;
}

void UIBlockCurtain::freeze_bodies() {
    for (RigidBody2D* body : bodies_) {
        if (body != nullptr) {
            body->set_linear_velocity(Vector2(0.0, 0.0));
            body->set_angular_velocity(0.0F);
            body->set_freeze_enabled(true);
        }
    }
}
