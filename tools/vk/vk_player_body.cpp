#include "tools/vk/vk_player_body.hpp"

#include "render/walk_swing.hpp"
#include "tools/vk/vk_crosshair_target.hpp"

#include <algorithm>
#include <cmath>

// The third-person body, as boxes. See the header for why it is boxes and not the rig.

namespace vk1 {
namespace detail {

namespace {

using farlands::Vec3;

constexpr float kSkin[3] = {0.85f, 0.65f, 0.50f};
constexpr float kShirt[3] = {0.25f, 0.45f, 0.75f};
constexpr float kTrousers[3] = {0.20f, 0.25f, 0.40f};

// One box, in body-local space, turned about its own pivot on the X axis (a limb's swing),
// then by the body's yaw, then moved to the body's position. `pivot_y` is the hip or the
// shoulder; a box that does not swing passes the same angle to both and a pivot of 0.
void add_box(Overlay& overlay, const Vec3& centre, const Vec3& half, const float colour[3],
             double swing, double pivot_y, double yaw, const Vec3& origin) {
    const double cos_swing = std::cos(swing);
    const double sin_swing = std::sin(swing);
    const double cos_yaw = std::cos(yaw);
    const double sin_yaw = std::sin(yaw);

    Vec3 corners[8];
    for (int i = 0; i < 8; ++i) {
        const double sx = (i & 1) != 0 ? 1.0 : -1.0;
        const double sy = (i & 2) != 0 ? 1.0 : -1.0;
        const double sz = (i & 4) != 0 ? 1.0 : -1.0;
        double x = centre.x + sx * half.x;
        double y = centre.y + sy * half.y;
        double z = centre.z + sz * half.z;
        // The limb's swing about its pivot, on the X axis.
        const double dy = y - pivot_y;
        const double turned_y = pivot_y + dy * cos_swing - z * sin_swing;
        const double turned_z = dy * sin_swing + z * cos_swing;
        y = turned_y;
        z = turned_z;
        // The body's own turn about the vertical axis.
        const double turned_x = x * cos_yaw + z * sin_yaw;
        const double yawed_z = -x * sin_yaw + z * cos_yaw;
        corners[i] = Vec3{static_cast<float>(turned_x + origin.x),
                          static_cast<float>(y + origin.y),
                          static_cast<float>(yawed_z + origin.z)};
    }

    struct Face {
        int a, b, c, d;
        float shade;
    };
    // The six faces, each as four corners seen from outside. The overlay does not cull, so
    // the winding only has to be consistent, not clockwise.
    static const Face kFaces[6] = {
        {3, 7, 6, 2, 1.00f},  // top
        {0, 1, 5, 4, 0.50f},  // bottom
        {4, 5, 6, 7, 0.80f},  // front
        {1, 0, 3, 2, 0.70f},  // back
        {1, 5, 6, 2, 0.75f},  // right
        {0, 4, 7, 3, 0.75f},  // left
    };
    for (const Face& face : kFaces) {
        const float shaded[3] = {colour[0] * face.shade, colour[1] * face.shade,
                                 colour[2] * face.shade};
        overlay.add_triangle(corners[face.a], corners[face.b], corners[face.c], shaded);
        overlay.add_triangle(corners[face.a], corners[face.c], corners[face.d], shaded);
    }
}

} // namespace

void ThirdPersonBody::update(double dt, float x, float y, float z, float yaw, float speed,
                        bool grounded) {
    x_ = x;
    y_ = y;
    z_ = z;
    yaw_ = yaw;
    // The game's own walk blend: the swing eases toward the speed's share of a full swing,
    // and the phase advances by that blend's rate. A body that stops lets the legs come back
    // under it instead of freezing mid-stride.
    swing_ = VoxelEngine::step_walk_swing(swing_, static_cast<double>(speed), dt);
    if (grounded) {
        phase_ = VoxelEngine::walk_phase(phase_, swing_, dt);
        leg_swing_ = 0.5 * swing_ * std::sin(phase_ * 6.283185307179586);
        bob_ = 0.03 * std::fabs(std::sin(phase_ * 2.0 * 6.283185307179586)) * swing_;
    } else {
        leg_swing_ *= 0.8;
    }
    punch_ = std::max(0.0, punch_ - dt / 0.225);
}

void ThirdPersonBody::draw(Overlay& overlay) const {
    if (!visible_) {
        return;
    }
    const Vec3 origin{x_, static_cast<float>(y_ + bob_), z_};
    const double arm_swing = -leg_swing_ * 0.8;
    // The strike: the main arm reaches forward and the whole arm turns with it.
    const double strike = punch_ * 1.1;

    // Legs: hips at 0.75, half a block of swing each way.
    add_box(overlay, Vec3{-0.12f, 0.375f, 0.0f}, Vec3{0.11f, 0.375f, 0.11f}, kTrousers,
            leg_swing_, 0.75, yaw_, origin);
    add_box(overlay, Vec3{0.12f, 0.375f, 0.0f}, Vec3{0.11f, 0.375f, 0.11f}, kTrousers,
            -leg_swing_, 0.75, yaw_, origin);
    // Torso: 0.75 to 1.35, no swing.
    add_box(overlay, Vec3{0.0f, 1.05f, 0.0f}, Vec3{0.25f, 0.30f, 0.125f}, kShirt, 0.0, 0.0,
            yaw_, origin);
    // Head: 1.35 to 1.80.
    add_box(overlay, Vec3{0.0f, 1.575f, 0.0f}, Vec3{0.225f, 0.225f, 0.225f}, kSkin, 0.0, 0.0,
            yaw_, origin);
    // Arms: shoulders at 1.30, swinging against the legs.
    add_box(overlay, Vec3{-0.34f, 1.0f, 0.0f}, Vec3{0.09f, 0.30f, 0.09f}, kSkin, arm_swing,
            1.30, yaw_, origin);
    add_box(overlay, Vec3{0.34f, 1.0f, 0.0f}, Vec3{0.09f, 0.30f, 0.09f}, kSkin,
            -arm_swing - strike, 1.30, yaw_, origin);
    // The main hand's held block: one cube at the arm's end, turned with the same swing as the
    // arm it is in. Its colour is the block's own layer mean, so stone reads grey and grass
    // green; the measured grip is the game's, expressed as the hand's own pivot.
    if (held_ > 0) {
        float rgb[3] = {0.75f, 0.70f, 0.60f};
        (void)vk1::aim_colour(held_, rgb);
        add_box(overlay, Vec3{0.34f, 0.70f, -0.10f}, Vec3{0.11f, 0.11f, 0.11f}, rgb,
                -arm_swing - strike, 1.30, yaw_, origin);
    }
}

} // namespace detail
} // namespace vk1
