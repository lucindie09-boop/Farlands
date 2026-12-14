#include "tools/vk/vk_player_body.hpp"

#include "render/player_model.hpp"
#include "render/walk_swing.hpp"
#include "tools/vk/vk_crosshair_target.hpp"
#include "tools/vk/vk_player_body_skin.hpp"
#include "tools/vk/vk_skin.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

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

// One face of the body, in world space with its shaded colour: what `draw` sorts and hands to
// the overlay.
struct BodyFace {
    Vec3 a;
    Vec3 b;
    Vec3 c;
    Vec3 d;
    float rgb[3];
};

// How one box turns, in the game's own pieces: the limb's swing about its pivot on X (the
// walk), the strike's roll on Z and its yaw on Y about that same pivot, and then the body's
// yaw -- plus the chest's twist -- about the body's vertical axis. `PlayerModel` composes the
// strike as X*Y*Z about the shoulder; the boxes compose X, then Z, then Y, which is the same
// within the stroke's small angles.
//
// `lean` is last because it is the only turn applied to the WHOLE body about its feet: a hit
// moves the figure, not one limb, so it is composed after every joint (`vk_player_body_motion.hpp`).
struct Turn {
    double swing = 0.0;
    double roll = 0.0;
    double yaw = 0.0;
    double turn = 0.0;
    double lean = 0.0;
};

// One box, in body-local space, turned by `turn` about its own pivot, then moved to the body's
// position. `pivot` is the node's own pivot in body-local space, so a limb turns about the hip
// or the shoulder it hangs from.
//
// Only the faces that turn toward `eye` are added. The overlay's pipeline tests depth but
// never writes it (a mark must not occlude anything), so a box's far faces would paint over
// its near ones and the body would read as a flat patchwork of shades instead of a solid
// box. The faces come back unsorted: `draw` paints them far to near, which is what makes one
// limb's face cover the box behind it.
void add_box_faces(std::vector<BodyFace>& out, const Vec3& centre, const Vec3& half,
                   const PartSkin& skin, const Vec3& pivot, const Turn& turn,
                   const Vec3& origin, const Vec3& eye) {
    const double cos_swing = std::cos(turn.swing);
    const double sin_swing = std::sin(turn.swing);
    const double cos_roll = std::cos(turn.roll);
    const double sin_roll = std::sin(turn.roll);
    const double cos_yaw = std::cos(turn.yaw);
    const double sin_yaw = std::sin(turn.yaw);
    const double cos_turn = std::cos(turn.turn);
    const double sin_turn = std::sin(turn.turn);

    // One body-local point to the world: up on X about the pivot, out on Z about the pivot,
    // across on Y about the pivot, then the body's turn about its vertical axis, then the
    // body's own position.
    const auto place = [&](double x, double y, double z) {
        const double dy = y - pivot.y;
        const double dz = z - pivot.z;
        const double swung_y = pivot.y + dy * cos_swing - dz * sin_swing;
        const double swung_z = pivot.z + dy * sin_swing + dz * cos_swing;
        const double rx = x - pivot.x;
        const double ry = swung_y - pivot.y;
        const double rolled_x = pivot.x + rx * cos_roll - ry * sin_roll;
        const double rolled_y = pivot.y + rx * sin_roll + ry * cos_roll;
        const double lx = rolled_x - pivot.x;
        const double lz = swung_z - pivot.z;
        const double yawed_x = pivot.x + lx * cos_yaw + lz * sin_yaw;
        const double yawed_z = pivot.z - lx * sin_yaw + lz * cos_yaw;
                const double turned_x = yawed_x * cos_turn + yawed_z * sin_turn;
        const double body_z = -yawed_x * sin_turn + yawed_z * cos_turn;
        // The hit's lean is the last turn, about the body's own feet: positive leans toward +Z,
        // which is backwards for a body that faces -Z, so the top of the figure goes away from
        // the blow and its feet stay where they are.
        double lean_y = rolled_y;
        double lean_z = body_z;
        if (turn.lean != 0.0) {
            const double cos_lean = std::cos(turn.lean);
            const double sin_lean = std::sin(turn.lean);
            lean_y = rolled_y * cos_lean - body_z * sin_lean;
            lean_z = rolled_y * sin_lean + body_z * cos_lean;
        }
        return Vec3{static_cast<float>(turned_x + origin.x), static_cast<float>(lean_y + origin.y),
                    static_cast<float>(lean_z + origin.z)};
    };

    Vec3 corners[8];
    for (int i = 0; i < 8; ++i) {
        const double sx = (i & 1) != 0 ? 1.0 : -1.0;
        const double sy = (i & 2) != 0 ? 1.0 : -1.0;
        const double sz = (i & 4) != 0 ? 1.0 : -1.0;
        corners[i] = place(centre.x + sx * half.x, centre.y + sy * half.y,
                           centre.z + sz * half.z);
    }
    const Vec3 middle = place(centre.x, centre.y, centre.z);

    struct Face {
        int a, b, c, d;
        float shade;
    };
    // The six faces, each as four corners in order AROUND the quad -- not corner to corner across
    // it. `add_quad` splits a face as (a, b, c) and (a, c, d), so a pair that is stored as
    // bottom-left, bottom-right, top-left, top-right makes two triangles that cross instead of
    // tiling the quad, and the face is drawn with a triangular hole in its right half.
    // The model faces -Z (the player's own forward), so the -Z face is the front -- the side the
    // head's face is on -- and it takes the brighter shade.
    static const Face kFaces[6] = {
        {3, 7, 6, 2, 1.00f},  // top
        {0, 1, 5, 4, 0.50f},  // bottom
        {0, 1, 3, 2, 0.80f},  // front, -Z
        {4, 5, 7, 6, 0.70f},  // back, +Z
        {1, 5, 7, 3, 0.75f},  // right, +X
        {0, 4, 6, 2, 0.75f},  // left, -X
    };
    for (int face_index = 0; face_index < 6; ++face_index) {
        const Face& face = kFaces[face_index];
        const Vec3& a = corners[face.a];
        const Vec3& b = corners[face.b];
        const Vec3& c = corners[face.c];
        const Vec3& d = corners[face.d];
        const Vec3 face_middle{(a.x + b.x + c.x + d.x) * 0.25f,
                               (a.y + b.y + c.y + d.y) * 0.25f,
                               (a.z + b.z + c.z + d.z) * 0.25f};
        // Outward is the face's own offset from the box's centre; the face is seen when the
        // eye is on that side of it.
        const float outward_x = face_middle.x - middle.x;
        const float outward_y = face_middle.y - middle.y;
        const float outward_z = face_middle.z - middle.z;
        const float to_eye_x = eye.x - face_middle.x;
        const float to_eye_y = eye.y - face_middle.y;
        const float to_eye_z = eye.z - face_middle.z;
        if (outward_x * to_eye_x + outward_y * to_eye_y + outward_z * to_eye_z <= 0.0f) {
            continue;
        }
        // This face's own colour from the atlas, then the shade: each face of a skin's box is
        // painted on its own island, so the head's brow is darker than its crown.
        const float* face_rgb = skin.face[face_index];
        out.push_back(BodyFace{a, b, c, d,
                               {face_rgb[0] * face.shade, face_rgb[1] * face.shade,
                                face_rgb[2] * face.shade}});
    }
}

// The game's inspect lift, `PlayerModelDetail::kHeldArmPitch`: 18 degrees, turned by the
// player's `inspect_sign` of -1 (`PlayerModel::inspect_sign`), so the arm comes up and forward.
constexpr double kHeldArmPitch = 18.0 * 3.14159265358979323846 / 180.0;
constexpr double kInspectSign = -1.0;
// The arc sine's own domain: the aim's elevation cannot pass straight up or down, which is the
// clamp `aim_pitch()` gets from `std::asin`.
constexpr double kHalfPi = 1.57079632679489661923;
constexpr double kPi = 3.14159265358979323846;

// The strike, every number from `PlayerModelDetail` (`src/godot_bindings/player_model_internal.hpp`):
// the third-person swing the hand's `swung` signal plays through `PlayerModel::apply_hand_swing`.
constexpr double kStrikeSeconds = 0.3;        // kHandSwingSeconds
constexpr double kStrikePitch = 1.2;          // kHandSwingPitch
constexpr double kStrikeYaw = 0.2;            // kHandSwingYaw
constexpr double kStrikeRoll = 0.4;           // kHandSwingRoll
constexpr double kStrikeAim = 0.75;           // kHandSwingAim
constexpr double kStrikeRiseMax = 2.6;        // kHandSwingRiseMax
constexpr double kStrikeRiseMin = -0.3;       // and the clamp's floor
constexpr double kStrikeLateral = -1.0;       // kHandSwingLateral
constexpr double kStrikeStartOut = 0.15;      // kHandSwingStartOut
constexpr double kStrikeStartSpan = 0.2;      // kHandSwingStartSpan
constexpr double kStrikeReleaseStart = 0.45;  // kHandSwingReleaseStart
constexpr double kStrikeReleaseEnd = 0.8;      // kHandSwingReleaseEnd
constexpr double kAimLevel = 0.7;             // kAimLevel
constexpr double kChestTwist = 0.2;           // kChestTwist
// The share of its swing the main arm keeps while the hand is filled: the game swaps in a
// half-length run clip (`kHeldArmSwing`).
constexpr double kHeldArmSwing = 0.5;

// The engine's own ease, which the strike's release uses: 0 below `lo`, 1 above `hi`.
double smoothstep(double lo, double hi, double x) {
    if (hi <= lo) {
        return x < lo ? 0.0 : 1.0;
    }
    const double t = std::clamp((x - lo) / (hi - lo), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

} // namespace

void ThirdPersonBody::load_skin(const std::string& preferred) {
    std::string error;
    const BodySkin skin = load_body_skin(preferred, &error);
    if (!error.empty()) std::printf("[v1] skin: %s\n", error.c_str());
    palette_ = skin.palette;
    face_ = vk1::detail::skin_face(skin);
    // The atlas itself, not only its four means: every face of every box is sampled from it where
    // it is drawn (`vk_player_body_skin.cpp`).
    skin_image_ = skin.image;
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
    // under it instead of freezing mid-stride. The game reads the speed alone -- no air pose
    // and no bob of its own, because its clips carry rotation tracks and no root motion.
    (void)grounded;
    swing_ = VoxelEngine::step_walk_swing(swing_, static_cast<double>(speed), dt);
    phase_ = VoxelEngine::walk_phase(phase_, swing_, dt);
    // The baked table at the phase, scaled by the retargeting rule: the clip was made
    // for a one-block hip and this body's legs are 0.75, so its stride is turned by the
    // same ratio (`src/core/clip_retarget.hpp`).
    leg_swing_ = static_cast<double>(VoxelEngine::mob_rig::sample(walk_.leg, phase_)) *
                 swing_ * (1.0 / 0.75);
    punch_ = std::max(0.0, punch_ - dt / kStrikeSeconds);
    // The idle's arm roll runs always, standing and walking alike, which is how the game's blend
    // tree adds it (`AnimationNodeAdd2` at a fixed weight); it is never a channel of a foot.
    idle_.advance(dt);
    // The torso's lag and the hit's lean are stepped HERE, once a frame, and read by `draw`: a
    // draw can run twice for one frame (the `--shot-alt` pass), and a rule stepped in a draw would
    // run at the redraw's rate.
    torso_.step(static_cast<double>(yaw_), dt);
    hurt_lean_.advance(dt);
}

void ThirdPersonBody::swing_hand(double strength) {
    punch_ = 1.0;
    punch_strength_ = std::clamp(strength, 0.0, 1.0);
}

void ThirdPersonBody::set_hurt(float amount) {
    // The caller feeds this every frame from the HUD's own number, so a zero is the ordinary case
    // and is not a hit: only a value above zero opens the ten-tick window again.
    hurt_lean_.set(amount);
}

void ThirdPersonBody::draw(Overlay& overlay, const Vec3& eye) const {
    if (!visible_) {
        return;
    }
    const Vec3 origin{x_, y_, z_};
    std::vector<BodyFace> faces;
    faces.reserve(24);
    const double arm_swing = -leg_swing_ * 0.8;
    // The strike, as `PlayerModel::apply_hand_swing` plays it: one curve over 0.3 s, every turn
    // of it scaled by the `swung` signal's strength. `punch_` counts down from the press, so
    // `progress` counts up from it.
    const double progress = 1.0 - punch_;
    const double strength = punch_strength_;
    const double towards = kInspectSign;  // the game's `inspect_sign()`: -1, the main hand's side
    const double snap = std::sin((1.0 - std::pow(1.0 - progress, 4.0)) * kPi);
    const double carry = std::sin(progress * kPi);
    const double hold = 1.0 - smoothstep(kStrikeReleaseStart, kStrikeReleaseEnd, progress);
    // The game's `aim_pitch()` is the aim's elevation with the sign flipped, because `pitch_` is
    // the camera's own, positive up: a strike made while looking up rises further.
    const double aim_pitch = -static_cast<double>(pitch_);
    const double rise =
        std::clamp(kStrikePitch * snap + (kAimLevel - aim_pitch) * kStrikeAim * carry,
                   kStrikeRiseMin, kStrikeRiseMax) *
        strength;
    const double turn = std::sin(std::sqrt(progress) * 2.0 * kPi);
    // The stroke's three turns about the shoulder, and the chest's twist about the body's own
    // vertical axis, which carries the head and both arms the way the game's chest pivot does.
    const double strike_pitch = rise * towards;
    const double strike_yaw = kStrikeYaw * turn * 2.0 * -towards * kStrikeLateral * strength;
    const double strike_roll =
        (kStrikeRoll * carry * hold * kStrikeLateral +
         kStrikeStartOut * std::sin(std::min(progress / kStrikeStartSpan, 1.0) * kPi)) *
        towards * strength;
    const double chest_angle = kChestTwist * turn * -towards * kStrikeLateral * strength;
    const double other_pitch = -chest_angle * towards;
    // The game swaps the run clip for a half-length one while the main hand is filled
    // (`PlayerModel::set_held_swing` and `kHeldArmSwing`), so the holding arm swings half.
    const double walk_arm = -arm_swing * (held_ > 0 ? kHeldArmSwing : 1.0);
    // The body's yaw, and the turn the chest carries: the torso follows the body's yaw instead of
    // snapping to it (`TorsoLag`), so the legs keep `body_turn` and everything above the waist
    // takes the lagged angle. That is the game's body-yaw lag, and it is what makes a turn read as
    // a body turning rather than a figure spinning on one axis.
    const double body_turn = static_cast<double>(yaw_);
    const double torso_turn = torso_.angle;
    const double chest_turn = torso_turn + chest_angle;
    // The idle layer's roll and the hit's lean, both added over the walk above.
    const double idle_roll = idle_.roll;
    const double lean = hurt_lean_.angle();
    // Every face of every box from the skin's own atlas, and the palette on a face the skin does
    // not paint (`vk_player_body_skin.cpp`). Recomputed a draw: 36 small rectangles, which is less
    // work than the triangles they colour, and it keeps a reloaded skin correct with no cache.
    PartSkin part_skins[pm::kPartCount];
    const std::array<std::uint8_t, 4>* const fallbacks[pm::kPartCount] = {
        &palette_.leg, &palette_.leg, &palette_.body, &palette_.arm, &palette_.arm, &palette_.head};
    for (int part = 0; part < pm::kPartCount; ++part) {
        body_part_skin(skin_image_, part, *fallbacks[part], part_skins[part]);
    }
    // One colour on all six faces, for the things that are not skin: the block in each hand.
    const auto plain_skin = [](const float rgb[3], PartSkin& out) {
        for (int face = 0; face < 6; ++face) {
            out.face[face][0] = rgb[0];
            out.face[face][1] = rgb[1];
            out.face[face][2] = rgb[2];
        }
    };

    // Every part from the model's own table (`src/render/player_model.hpp`, baked from
    // `assets/models/player.glb`): the box is the accessor's bounds, the swing is about the node's
    // own pivot, both in blocks and in body-local space. The glb carries no texture, so a face's
    // colour comes from the SKIN's atlas, which is where the game's body gets it too; the palette
    // only fills the faces the skin leaves unpainted.
    // A swinging limb turns about its node's own pivot, which is the hip, the shoulder or the
    // head's neck; the torso takes only the chest's twist.
    const auto joint = [](int part) {
        const pm::Part& p = pm::kParts[part];
        return Vec3{p.pivot[0], p.pivot[1], p.pivot[2]};
    };
    const auto add_part = [&](int part, const PartSkin& skin, const Turn& turn) {
        add_box_faces(faces, Vec3{pm::centre(part, 0), pm::centre(part, 1), pm::centre(part, 2)},
                      Vec3{pm::half(part, 0), pm::half(part, 1), pm::half(part, 2)}, skin,
                      joint(part), turn, origin, eye);
    };

    // The head turns with the aim, not with the camera: the game gives it the aim's own
    // elevation about the neck (`PlayerModel::track_head_look`), and `aim_pitch()` holds that
    // to the arc sine's domain, so the head never passes straight up or down.
    const double head_pitch = std::clamp(static_cast<double>(pitch_), -kHalfPi, kHalfPi);
    // The inspect pose lifts the main arm by the game's 18 degrees, held item and all.
    const double inspect_lift = inspect_ ? kHeldArmPitch * kInspectSign : 0.0;

    // Legs: hips at 0.75, the model's own boxes on either side of the torso, on the BODY's yaw.
    const Turn leg_turn{leg_swing_, 0.0, 0.0, body_turn, lean};
    add_part(kLeftLeg, part_skins[kLeftLeg], leg_turn);
    add_part(kRightLeg, part_skins[kRightLeg], Turn{-leg_swing_, 0.0, 0.0, body_turn, lean});
    // The torso does not swing; the head takes the aim's pitch about its own pivot.
    add_part(kTorso, part_skins[kTorso], Turn{0.0, 0.0, 0.0, chest_turn, lean});
    add_part(kHead, part_skins[kHead], Turn{head_pitch, 0.0, 0.0, chest_turn, lean});
    // Arms: shoulders at 1.5, swinging against the legs. The idle's roll is added over that swing
    // for both (mirrored, which is the hang the note measures), the main arm carries the strike,
    // and the other one answers the chest's twist, as `apply_hand_swing` turns both.
    const Turn off_turn{arm_swing + other_pitch, -idle_roll, 0.0, chest_turn, lean};
    add_part(kLeftArm, part_skins[kLeftArm], off_turn);
    const Turn main_turn{walk_arm + strike_pitch + inspect_lift, strike_roll + idle_roll,
                         strike_yaw, chest_turn, lean};
    add_part(kRightArm, part_skins[kRightArm], main_turn);
    // The main hand's held block: one cube at the arm's own end, turning with the arm it is in.
    // Its colour is the block's own layer mean, so stone reads grey and grass green; the measured
    // grip is the game's, expressed as the hand's own pivot.
    if (held_ > 0) {
        float rgb[3] = {0.75f, 0.70f, 0.60f};
        (void)vk1::aim_colour(held_, rgb);
        PartSkin block_skin;
        plain_skin(rgb, block_skin);
        const pm::Part& arm = pm::kParts[kRightArm];
        const Vec3 hand{pm::centre(kRightArm, 0), arm.pivot[1] + arm.min[1] - 0.05f,
                        arm.pivot[2] - 0.19f};
        add_box_faces(faces, hand, Vec3{0.11f, 0.11f, 0.11f}, block_skin, joint(kRightArm),
                      main_turn, origin, eye);
    }
    // The offhand: the same grip in the other hand, turned with that arm. The model's left arm
    // is mirrored, so the seat is its own centre and the same reach forward.
    if (offhand_ > 0) {
        float rgb[3] = {0.75f, 0.70f, 0.60f};
        (void)vk1::aim_colour(offhand_, rgb);
        PartSkin block_skin;
        plain_skin(rgb, block_skin);
        const pm::Part& arm = pm::kParts[kLeftArm];
        const Vec3 hand{pm::centre(kLeftArm, 0), arm.pivot[1] + arm.min[1] - 0.05f,
                        arm.pivot[2] - 0.19f};
        add_box_faces(faces, hand, Vec3{0.11f, 0.11f, 0.11f}, block_skin, joint(kLeftArm),
                      off_turn, origin, eye);
    }
    // Far to near: the overlay writes no depth, so the face drawn last is the one on top. The
    // parts overlap in projection (an arm's top face sits over the head's lower half from
    // above), and painting them in the order they were built made the body look cut open.
    const auto distance_to_eye = [&eye](const BodyFace& face) {
        const float x = 0.25f * (face.a.x + face.b.x + face.c.x + face.d.x) - eye.x;
        const float y = 0.25f * (face.a.y + face.b.y + face.c.y + face.d.y) - eye.y;
        const float z = 0.25f * (face.a.z + face.b.z + face.c.z + face.d.z) - eye.z;
        return x * x + y * y + z * z;
    };
    std::sort(faces.begin(), faces.end(), [&](const BodyFace& lhs, const BodyFace& rhs) {
        return distance_to_eye(lhs) > distance_to_eye(rhs);
    });
    for (const BodyFace& face : faces) {
        overlay.add_solid_quad(face.a, face.b, face.c, face.d, face.rgb);
    }
}

} // namespace detail
} // namespace vk1
