#include "tools/vk/vk_player_body.hpp"

#include "render/player_model.hpp"
#include "render/walk_swing.hpp"
#include "tools/vk/vk_crosshair_target.hpp"
#include "tools/vk/vk_skin.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

// The third-person body. See the header for why it is the model's boxes, not its skin.

namespace vk1 {
namespace detail {

namespace {

using farlands::Vec3;
namespace pm = VoxelEngine::player_model;

// The model's own node order, named: the glb calls both legs "leg", so the index is the limb.
constexpr int kLeftLeg = 0;
constexpr int kRightLeg = 1;
constexpr int kTorso = 2;
constexpr int kLeftArm = 3;
constexpr int kRightArm = 4;  // the main hand: the punch and the held block are here
constexpr int kHead = 5;

// One palette colour as the overlay's three floats, so a texel's byte is its shading.
void to_float(const std::array<std::uint8_t, 4>& texel, float out[3]) {
    out[0] = static_cast<float>(texel[0]) / 255.0f;
    out[1] = static_cast<float>(texel[1]) / 255.0f;
    out[2] = static_cast<float>(texel[2]) / 255.0f;
}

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

// The game's inspect lift, `PlayerModelDetail::kHeldArmPitch`: 18 degrees, turned by the
// player's `inspect_sign` of -1 (`PlayerModel::inspect_sign`), so the arm comes up and forward.
constexpr double kHeldArmPitch = 18.0 * 3.14159265358979323846 / 180.0;
constexpr double kInspectSign = -1.0;
// The arc sine's own domain: the aim's elevation cannot pass straight up or down, which is the
// clamp `aim_pitch()` gets from `std::asin`.
constexpr double kHalfPi = 1.57079632679489661923;

} // namespace

void ThirdPersonBody::load_skin(const std::string& preferred) {
    std::string error;
    const BodySkin skin = load_body_skin(preferred, &error);
    if (!error.empty()) std::printf("[v1] skin: %s\n", error.c_str());
    palette_ = skin.palette;
    face_ = vk1::detail::skin_face(skin);
    print_skin_line(skin);
}

void ThirdPersonBody::update(double dt, float x, float y, float z, float yaw, float speed,
                        bool grounded) {
    update(dt, x, y, z, yaw, 0.0f, speed, grounded);
}

void ThirdPersonBody::update(double dt, float x, float y, float z, float yaw, float pitch,
                        float speed, bool grounded) {
    x_ = x;
    y_ = y;
    z_ = z;
    yaw_ = yaw;
    pitch_ = pitch;
    // The game's own walk blend: the swing eases toward the speed's share of a full swing,
    // and the phase advances by that blend's rate. A body that stops lets the legs come back
    // under it instead of freezing mid-stride.
    swing_ = VoxelEngine::step_walk_swing(swing_, static_cast<double>(speed), dt);
    if (grounded) {
        phase_ = VoxelEngine::walk_phase(phase_, swing_, dt);
        // The baked table at the phase, scaled by the retargeting rule: the clip was made
        // for a one-block hip and this body's legs are 0.75, so its stride is turned by the
        // same ratio (`src/core/clip_retarget.hpp`).
        leg_swing_ = static_cast<double>(VoxelEngine::mob_rig::sample(walk_.leg, phase_)) *
                     swing_ * (1.0 / 0.75);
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
    float skin_rgb[3] = {};
    float shirt_rgb[3] = {};
    float trousers_rgb[3] = {};
    to_float(palette_.head, skin_rgb);
    to_float(palette_.body, shirt_rgb);
    to_float(palette_.leg, trousers_rgb);
    float arm_rgb[3] = {};
    to_float(palette_.arm, arm_rgb);

    // Every part from the model's own table (`src/render/player_model.hpp`, baked from
    // `assets/models/player.glb`): the box is the accessor's bounds, the swing is about the node's
    // own pivot, both in blocks and in body-local space. The glb has no texture, so the colour is
    // the skin palette's, as the game does it.
    const auto add_part = [&](int part, const float colour[3], double swing, double pivot_y) {
        add_box(overlay, Vec3{pm::centre(part, 0), pm::centre(part, 1), pm::centre(part, 2)},
                Vec3{pm::half(part, 0), pm::half(part, 1), pm::half(part, 2)}, colour, swing,
                pivot_y, static_cast<double>(yaw_), origin);
    };
    // A swinging limb turns about its node's height, which is the head's neck too; the torso
    // does not turn at all.
    const auto joint = [](int part) { return static_cast<double>(pm::kParts[part].pivot[1]); };

    // The head turns with the aim, not with the camera: the game gives it the aim's own
    // elevation about the neck (`PlayerModel::track_head_look`), and `aim_pitch()` holds that
    // to the arc sine's domain, so the head never passes straight up or down.
    const double head_pitch = std::clamp(static_cast<double>(pitch_), -kHalfPi, kHalfPi);
    // The inspect pose lifts the main arm by the game's 18 degrees, held item and all.
    const double inspect_lift = inspect_ ? kHeldArmPitch * kInspectSign : 0.0;

    // Legs: hips at 0.75, the model's own boxes on either side of the torso.
    add_part(kLeftLeg, trousers_rgb, leg_swing_, joint(kLeftLeg));
    add_part(kRightLeg, trousers_rgb, -leg_swing_, joint(kRightLeg));
    // The torso does not swing; the head takes the aim's pitch about its own pivot.
    add_part(kTorso, shirt_rgb, 0.0, 0.0);
    add_part(kHead, skin_rgb, head_pitch, joint(kHead));
    // Arms: shoulders at 1.5, swinging against the legs; the main arm carries the punch.
    add_part(kLeftArm, arm_rgb, arm_swing, joint(kLeftArm));
    add_part(kRightArm, arm_rgb, -arm_swing - strike + inspect_lift, joint(kRightArm));
    // The main hand's held block: one cube at the arm's own end, turning with the arm it is in.
    // Its colour is the block's own layer mean, so stone reads grey and grass green; the measured
    // grip is the game's, expressed as the hand's own pivot.
    if (held_ > 0) {
        float rgb[3] = {0.75f, 0.70f, 0.60f};
        (void)vk1::aim_colour(held_, rgb);
        const pm::Part& arm = pm::kParts[kRightArm];
        const Vec3 hand{pm::centre(kRightArm, 0), arm.pivot[1] + arm.min[1] - 0.05f,
                        arm.pivot[2] - 0.19f};
        add_box(overlay, hand, Vec3{0.11f, 0.11f, 0.11f}, rgb,
                -arm_swing - strike + inspect_lift, joint(kRightArm), yaw_, origin);
    }
    // The offhand: the same grip in the other hand, turned with that arm. The model's left arm
    // is mirrored, so the seat is its own centre and the same reach forward.
    if (offhand_ > 0) {
        float rgb[3] = {0.75f, 0.70f, 0.60f};
        (void)vk1::aim_colour(offhand_, rgb);
        const pm::Part& arm = pm::kParts[kLeftArm];
        const Vec3 hand{pm::centre(kLeftArm, 0), arm.pivot[1] + arm.min[1] - 0.05f,
                        arm.pivot[2] - 0.19f};
        add_box(overlay, hand, Vec3{0.11f, 0.11f, 0.11f}, rgb, arm_swing, joint(kLeftArm), yaw_,
                origin);
    }
}

} // namespace detail
} // namespace vk1
