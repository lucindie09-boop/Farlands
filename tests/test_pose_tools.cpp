// The pose clone's markers, the dummy's knockback and the path debug's two point sets: the
// rules, with no window and no engine. Plain numbers, so a test can pin them.

#include "doctest.h"

#include "engine/dummy_knockback.hpp"
#include "render/pose_marker.hpp"
#include "ui/pose_clone_page.hpp"

#include <cmath>
#include <string>

namespace marker = VoxelEngine::pose_marker;
namespace dummy = farlands::engine::dummy;
namespace page = farlands::ui::pose_clone;

TEST_CASE("the rig's five pivots are the joints the box body turns about") {
    CHECK(marker::kPivotCount == 5);
    // The legs swing about 0.675, the torso's pivot is 1.0125, the head's neck is 1.35 -- the
    // body's own joints at the game's 0.05625 blocks a glb unit, in a body 1.8 blocks tall.
    CHECK(marker::kPivots[0].kind == marker::Kind::kHips);
    CHECK(marker::kPivots[0].y == doctest::Approx(0.675f));
    CHECK(marker::kPivots[1].y == doctest::Approx(1.0125f));
    CHECK(marker::kPivots[2].y == doctest::Approx(1.35f));
    // The shoulders are 0.309375 of a block out, level with the neck, 0.084375 forward.
    CHECK(marker::kPivots[3].x == doctest::Approx(-0.309375f));
    CHECK(marker::kPivots[4].x == doctest::Approx(0.309375f));
    CHECK(marker::kPivots[4].y == doctest::Approx(1.35f));
    CHECK(marker::kPivots[4].z == doctest::Approx(0.084375f));
    // The game's marker: 2 glb units at the player's scale, bright red.
    CHECK(marker::kMarkerSize == doctest::Approx(0.1125f));
    CHECK(marker::kMarkerColour[0] == doctest::Approx(1.0f));
    CHECK(marker::kMarkerColour[1] == doctest::Approx(0.15f));
}

TEST_CASE("a pivot turns with the body about the feet") {
    const farlands::Vec3 feet{10.0f, 64.0f, -3.0f};
    // At yaw 0 the left shoulder is to the body's left, which is -x.
    const farlands::Vec3 left = marker::world_pivot(marker::kPivots[3], feet, 0.0);
    CHECK(left.x == doctest::Approx(9.690625f));
    CHECK(left.y == doctest::Approx(65.35f));
    CHECK(left.z == doctest::Approx(-2.915625f));
    // A quarter turn puts it on -z, and the height does not move.
    const farlands::Vec3 turned = marker::world_pivot(marker::kPivots[3], feet, 1.5707963267948966);
    CHECK(turned.x == doctest::Approx(9.915625f));
    CHECK(turned.z == doctest::Approx(-3.309375f));
    CHECK(turned.y == doctest::Approx(65.35f));
    // A pivot on the body's own axis -- the torso's, the one part the file puts at z 0 -- does not
    // move at all.
    const farlands::Vec3 spine = marker::world_pivot(marker::kPivots[1], feet, 2.0);
    CHECK(spine.x == doctest::Approx(10.0f));
    CHECK(spine.z == doctest::Approx(-3.0f));
    // The neck sits 0.084375 toward the face, so a turn carries it round that far.
    const farlands::Vec3 neck = marker::world_pivot(marker::kPivots[2], feet, 2.0);
    CHECK(neck.x == doctest::Approx(9.92328f));
    CHECK(neck.z == doctest::Approx(-3.03511f));
}

TEST_CASE("a marker is a cube centred on its pivot") {
    farlands::Vec3 min;
    farlands::Vec3 max;
    marker::marker_box(farlands::Vec3{0.0f, 1.0f, 0.0f}, min, max);
    CHECK(max.x - min.x == doctest::Approx(0.1125f));
    CHECK(min.y == doctest::Approx(1.0f - 0.05625f));
    CHECK(max.y == doctest::Approx(1.0f + 0.05625f));
}

TEST_CASE("the path debug's keys clear, plan and switch the point set") {
    // P on nothing plans a route, and P on a route clears it.
    CHECK(marker::after_key(marker::Trace::kNone, true, false) == marker::Trace::kRawGrid);
    CHECK(marker::after_key(marker::Trace::kRawGrid, true, false) == marker::Trace::kNone);
    // L switches between the two sets, and does nothing when there is no route.
    CHECK(marker::after_key(marker::Trace::kRawGrid, false, true) == marker::Trace::kWaypoints);
    CHECK(marker::after_key(marker::Trace::kWaypoints, false, true) == marker::Trace::kRawGrid);
    CHECK(marker::after_key(marker::Trace::kNone, false, true) == marker::Trace::kNone);
    // A key that is neither leaves the trace alone.
    CHECK(marker::after_key(marker::Trace::kWaypoints, false, false) ==
          marker::Trace::kWaypoints);
    // The trace draws one point a node, or the smoothed set, and nothing when it is off.
    CHECK(marker::trace_points(marker::Trace::kRawGrid, 40, 9) == 40);
    CHECK(marker::trace_points(marker::Trace::kWaypoints, 40, 9) == 9);
    CHECK(marker::trace_points(marker::Trace::kNone, 40, 9) == 0);
}

TEST_CASE("a punch halves the motion and pushes away from the attacker") {
    const farlands::Vec3 victim{2.0f, 64.0f, 0.0f};
    const farlands::Vec3 attacker{0.0f, 64.0f, 0.0f};
    const dummy::Motion still;
    const dummy::Hit hit = dummy::hit_by(still, 0, victim, attacker, dummy::Motion{}, {});
    CHECK_FALSE(hit.resisted);
    // Away from the attacker is +x, and the launch is 0.4 up.
    CHECK(hit.motion.x == doctest::Approx(0.4));
    CHECK(hit.motion.y == doctest::Approx(0.4));
    CHECK(hit.motion.z == doctest::Approx(0.0));
    CHECK(hit.hurt_ticks == dummy::kHurtWindow);
    // A body already moving at 1 a tick halves first: 0.5 + 0.4.
    const dummy::Motion moving{1.0, 0.0, 0.0};
    const dummy::Hit again = dummy::hit_by(moving, 0, victim, attacker, dummy::Motion{}, {});
    CHECK(again.motion.x == doctest::Approx(0.9));
    // The vertical cap is a ceiling, not a floor: a body falling at 1 a tick halves to -0.5 and
    // the punch adds 0.4, so it still falls at 0.1 -- the cap only stops a launch above 0.4.
    const dummy::Motion falling{0.0, -1.0, 0.0};
    const dummy::Hit capped = dummy::hit_by(falling, 0, victim, attacker, dummy::Motion{}, {});
    CHECK(capped.motion.y == doctest::Approx(-0.1));
    // A body already rising at 1 a tick is capped back to 0.4.
    const dummy::Motion rising{0.0, 1.0, 0.0};
    const dummy::Hit held = dummy::hit_by(rising, 0, victim, attacker, dummy::Motion{}, {});
    CHECK(held.motion.y == doctest::Approx(0.4));
}

TEST_CASE("a hit inside the first ten ticks of the window is resisted") {
    const farlands::Vec3 victim{2.0f, 64.0f, 0.0f};
    const farlands::Vec3 attacker{0.0f, 64.0f, 0.0f};
    const dummy::Motion still;
    // Eleven ticks left is inside the window: no knockback, and the count does not restart.
    const dummy::Hit resisted = dummy::hit_by(still, 11, victim, attacker, dummy::Motion{}, {});
    CHECK(resisted.resisted);
    CHECK(resisted.motion.x == doctest::Approx(0.0));
    CHECK(resisted.hurt_ticks == 11);
    // Ten ticks left is outside it: the punch lands.
    const dummy::Hit lands = dummy::hit_by(still, 10, victim, attacker, dummy::Motion{}, {});
    CHECK_FALSE(lands.resisted);
    CHECK(lands.hurt_ticks == dummy::kHurtWindow);
}

TEST_CASE("two bodies in one place take the drawn direction") {
    const farlands::Vec3 same{1.0f, 64.0f, 1.0f};
    const dummy::Motion still;
    // The game draws a random direction; the caller's draw is what the rule uses.
    const dummy::Hit hit =
        dummy::hit_by(still, 0, same, same, dummy::Motion{}, farlands::Vec3{0.0f, 0.0f, 3.0f});
    CHECK(hit.motion.x == doctest::Approx(0.0));
    CHECK(hit.motion.z == doctest::Approx(0.4));
    // A draw of nothing is still no direction: the punch pushes nowhere horizontally.
    const dummy::Hit none =
        dummy::hit_by(still, 0, same, same, dummy::Motion{}, farlands::Vec3{0.0f, 0.0f, 0.0f});
    CHECK(none.motion.x == doctest::Approx(0.0));
    CHECK(none.motion.z == doctest::Approx(0.0));
    CHECK(none.motion.y == doctest::Approx(0.4));
}

TEST_CASE("the sprint bonus comes after the cap") {
    const farlands::Vec3 victim{0.0f, 64.0f, 2.0f};
    const farlands::Vec3 attacker{0.0f, 64.0f, 0.0f};
    const dummy::Motion still;
    // A sprinting attacker facing +z adds half a block a tick along it and a tenth up.
    const dummy::Motion bonus = dummy::sprint_bonus(true, 0.0);
    CHECK(bonus.x == doctest::Approx(0.0));
    CHECK(bonus.z == doctest::Approx(0.5));
    CHECK(bonus.y == doctest::Approx(0.1));
    const dummy::Hit hit = dummy::hit_by(still, 0, victim, attacker, bonus, {});
    // The base push is 0.4 up and the bonus lifts it to 0.5, past the cap.
    CHECK(hit.motion.y == doctest::Approx(0.5));
    CHECK(hit.motion.z == doctest::Approx(0.9));
    // Walking adds nothing.
    const dummy::Motion walking = dummy::sprint_bonus(false, 0.0);
    CHECK(walking.x == doctest::Approx(0.0));
    CHECK(walking.y == doctest::Approx(0.0));
    CHECK(walking.z == doctest::Approx(0.0));
}

TEST_CASE("a tick's drag is read from the pre-move ground state") {
    const dummy::Motion launch{0.4, 0.4, 0.0};
    // On the ground the horizontal drag is 0.546, not the air's 0.91.
    const dummy::Motion grounded = dummy::drag(launch, true);
    CHECK(grounded.x == doctest::Approx(0.4 * 0.546));
    CHECK(grounded.y == doctest::Approx((0.4 - 0.08) * 0.98));
    const dummy::Motion airborne = dummy::drag(launch, false);
    CHECK(airborne.x == doctest::Approx(0.4 * 0.91));
    // The cull: a motion under 0.005 on an axis becomes nothing.
    const dummy::Motion tiny{0.004, 0.004, 0.004};
    const dummy::Motion culled = dummy::drag(tiny, false);
    CHECK(culled.x == doctest::Approx(0.0));
    CHECK(culled.z == doctest::Approx(0.0));
    // The vertical axis keeps its gravity, so it does not cull at the same size.
    CHECK(culled.y < 0.0);
}

TEST_CASE("the hurt window counts down to zero and stops") {
    CHECK(dummy::tick_hurt(20) == 19);
    CHECK(dummy::tick_hurt(1) == 0);
    CHECK(dummy::tick_hurt(0) == 0);
}

TEST_CASE("the tool's page keeps the game's four rows") {
    CHECK(page::kEntryCount == 4);
    CHECK(std::string(page::kEntries[0].key) == "pose_clone_spawn");
    CHECK(std::string(page::kEntries[1].key) == "pose_clone_path");
    CHECK(std::string(page::kEntries[2].key) == "pose_clone_path_toggle");
    CHECK(page::find("pose_clone_clear") != nullptr);
    CHECK(page::find("pose_clone_nothing") == nullptr);
    CHECK(page::find(nullptr) == nullptr);
    // The clone is frozen, and the page says so.
    CHECK(page::kFrozen);
    CHECK(std::string(page::kPathAction) == "pose_clone_path");
}
