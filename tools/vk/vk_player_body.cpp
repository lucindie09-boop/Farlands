#include "tools/vk/vk_player_body.hpp"

#include "core/block_types.hpp"
#include "engine/body_yaw.hpp"
#include "render/player_model.hpp"
#include "tools/vk/vk_item_art.hpp"
#include "tools/vk/vk_skin_pass.hpp"
#include "render/player_animation.hpp"
#include "render/walk_swing.hpp"
#include "tools/vk/vk_crosshair_target.hpp"
#include "tools/vk/vk_player_body_geometry.hpp"
#include "tools/vk/vk_player_body_skin.hpp"
#include "tools/vk/vk_skin.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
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
    // A loaded skin is a new atlas layer the next time the body is drawn.
    skin_layer_ = -1;
    // The held item's pose names come from the same file the game reads; without it an item
    // still seats as ITEM, which is the common case.
    std::ifstream poses("data/items.json");
    if (poses) {
        std::ostringstream text;
        text << poses.rdbuf();
        std::string error;
        if (!item_poses_.load_from_json(text.str(), &error)) {
            std::printf("[v1] item poses: %s\n", error.c_str());
        }
    }
    print_skin_line(skin);
}

void ThirdPersonBody::update(double dt, float x, float y, float z, float yaw, float speed,
                        bool grounded, const farlands::Vec3& move_direction) {
    update(dt, x, y, z, yaw, 0.0f, speed, grounded, move_direction);
}

void ThirdPersonBody::update(double dt, float x, float y, float z, float yaw, float pitch,
                        float speed, bool grounded, const farlands::Vec3& move_direction) {
    x_ = x;
    y_ = y;
    z_ = z;
    yaw_ = yaw;
    pitch_ = pitch;
    // The game's own walk blend: the swing eases toward the speed's share of a full swing,
    // and the run clip's phase advances by that blend's own rate (one 0.4716 s cycle at full
    // speed). A body that stops lets the legs come back under it instead of freezing mid-stride.
    // The game reads the speed alone -- no air pose and no bob of its own, because its clips
    // carry rotation tracks and no root motion.
    (void)grounded;
    swing_ = VoxelEngine::step_walk_swing(swing_, static_cast<double>(speed), dt);
    phase_ = VoxelEngine::player_anim::advance_run_phase(phase_, swing_, dt);
    // The idle clip runs at one second a second, standing and walking alike, which is how the
    // game's `AnimationNodeAdd2` layer behaves; it is never a channel of a foot.
    idle_time_ += dt;
    punch_ = std::max(0.0, punch_ - dt / kStrikeSeconds);
    // The body's yaw eases toward the travel direction through the game's own rule, and does
    // not snap to the look. V1's yaw is the mirror of the engine's, so the angles are negated in
    // and out; the first frame starts the body where it already faces.
    if (!body_started_) {
        body_yaw_ = yaw;
        body_started_ = true;
    }
    body_yaw_ = -VoxelEngine::step_body_yaw(-body_yaw_, -yaw, move_direction,
                                           static_cast<float>(dt));
    // The hit's lean is stepped HERE, once a frame, and read by `draw`: a draw can run twice for
    // one frame (the `--shot-alt` pass), and a rule stepped in a draw would run at the redraw's
    // rate.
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

void ThirdPersonBody::draw(SkinPass& skins, const Vec3& eye) const {
    (void)eye;
    if (!visible_) {
        return;
    }
    if (skin_layer_ < 0) {
        skin_layer_ = skins.register_skin(skin_image_);
    }
    const Vec3 origin{x_, y_, z_};
    std::vector<BodyFace> faces;
    faces.reserve(24);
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
    // (`PlayerModel::set_held_swing` and `kHeldArmSwing`), so the holding arm's run is slerped
    // halfway out of rest (`player_anim::part_pose`'s `half_run`).
    // The body's own yaw (`engine/body_yaw.hpp`): the legs, torso and arms all ride it, so a
    // turn reads as a body turning. The chest's twist from the strike is added on top.
    // The chest's twist is the game's own angle (its positive turns the front toward -X), so it
    // is subtracted from a V1 angle (`vk_player_body_geometry.hpp`).
    const double body_turn = static_cast<double>(body_yaw_);
    const double chest_turn = body_turn - chest_angle;
    // The blend's inputs: the run's phase and the idle's own clock, plus the hit's lean.
    const double idle_phase = idle_time_ /
                              static_cast<double>(VoxelEngine::player_anim::kIdleLength);
    const double lean = hurt_lean_.angle();
    // A part's baked turn: the clip's quaternion, before the strike and the chest twist are
    // added on top. `half_run` is the main hand's halved run while it carries something.
    const auto clip_turn = [&](int part, bool half_run) {
        const VoxelEngine::player_anim::Quat q = VoxelEngine::player_anim::part_pose(
            part, swing_, phase_, idle_phase, half_run);
        Turn turn;
        turn.has_quat = true;
        turn.quat[0] = q.x;
        turn.quat[1] = q.y;
        turn.quat[2] = q.z;
        turn.quat[3] = q.w;
        turn.turn = body_turn;
        turn.lean = lean;
        return turn;
    };
    // Every face of every box from the skin's own atlas, and the palette on a face the skin does
    // not paint (`vk_player_body_skin.cpp`). Recomputed a draw: 36 small rectangles, which is less
    // work than the triangles they colour, and it keeps a reloaded skin correct with no cache.
    PartSkin part_skins[pm::kPartCount];
    const std::array<std::uint8_t, 4>* const fallbacks[pm::kPartCount] = {
        &palette_.leg, &palette_.leg, &palette_.body, &palette_.arm, &palette_.arm, &palette_.head};
    for (int part = 0; part < pm::kPartCount; ++part) {
        body_part_skin(skin_image_, part, *fallbacks[part], part_skins[part]);
        for (int face = 0; face < 6; ++face) {
            if (part_skins[part].source[face] == 0) part_skins[part].layer[face] = skin_layer_;
        }
    }
    // One painted rectangle on all six faces, for the things that are not skin: a held block
    // reads the block array on each face, an item reads its own sprite layer on every face.
    const auto textured_skin = [](const int32_t layers[6], PartSkin& out) {
        for (int face = 0; face < 6; ++face) {
            out.source[face] = 1;
            out.layer[face] = layers[face];
            out.from_atlas[face] = true;
            out.face[face][0] = 1.0f;
            out.face[face][1] = 1.0f;
            out.face[face][2] = 1.0f;
            out.uv[face][0][0] = 0.0f;
            out.uv[face][0][1] = 1.0f;
            out.uv[face][1][0] = 1.0f;
            out.uv[face][1][1] = 1.0f;
            out.uv[face][2][0] = 1.0f;
            out.uv[face][2][1] = 0.0f;
            out.uv[face][3][0] = 0.0f;
            out.uv[face][3][1] = 0.0f;
        }
    };
    const auto plain_skin = [](const float rgb[3], PartSkin& out) {
        for (int face = 0; face < 6; ++face) {
            out.source[face] = 2;
            out.layer[face] = 0;
            out.from_atlas[face] = false;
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

    // Legs: the baked run's own two tracks, on the BODY's yaw. The clip's legs are already
    // opposed, so they are not negated here the way the old cosine pair was.
    add_part(kLeftLeg, part_skins[kLeftLeg], clip_turn(kLeftLeg, false));
    add_part(kRightLeg, part_skins[kRightLeg], clip_turn(kRightLeg, false));
    // The torso's own track (a still key in both clips) plus the chest's twist. The head takes
    // the aim itself -- its yaw AND its pitch, in world space, which is the game's
    // `PlayerModel::track_head_look` (`player_model.cpp:275`). Riding the body's yaw here would
    // leave the head trailing every turn.
    Turn torso_turn = clip_turn(kTorso, false);
    torso_turn.turn = chest_turn;
    add_part(kTorso, part_skins[kTorso], torso_turn);
    // The head rides the BODY, as it does in the game: the controller turns the model's pivot by
    // the body's yaw (`player_controller_input.cpp`), so the head's box swings with the shoulders
    // and only the gap between the body and the look is its own turn about the neck. A head whose
    // box-turn was 0 stayed at the body's UNTURNED spot while the shoulders turned under it, and
    // its yaw then swung it about a neck that was no longer where the torso's was.
    // The chest's twist is NOT the head's carrier: the game turns the torso and the two arms in
    // `ChestTwist` and leaves the head out of it, so the body's own yaw is what the head rides.
    const double head_yaw = static_cast<double>(yaw_) - body_turn;
    add_part(kHead, part_skins[kHead],
             Turn{head_pitch, 0.0, head_yaw, body_turn, lean});
    // Arms: the baked run's tracks plus the idle's hang, the main arm carrying the strike and
    // the holding arm's halved run, and the other one answering the chest's twist.
    Turn off_turn = clip_turn(kLeftArm, false);
    off_turn.swing += other_pitch;
    off_turn.turn = chest_turn;
    add_part(kLeftArm, part_skins[kLeftArm], off_turn);
    Turn main_turn = clip_turn(kRightArm, held_ > 0);
    main_turn.swing += strike_pitch + inspect_lift;
    main_turn.roll += strike_roll;
    // The strike's yaw is the game's angle too, so it enters V1's turn with its sign flipped.
    main_turn.yaw -= strike_yaw;
    main_turn.turn = chest_turn;
    add_part(kRightArm, part_skins[kRightArm], main_turn);
    // The game's `PlayerModel::seat`, ported: the holding arm's own box is the ruler. A block
    // is scaled to `kHeldBlockArmLengths` of the arm's height and turned 45 degrees; an item
    // to `kHeldItemArmLengths` (or ITEM2's shorter arm) and turned on three axes. The reach,
    // back-off and rise are the same fractions the game measures, and the seat is the hand's
    // own point in the arm's space, so it follows every swing of the arm.
    const auto seat_held = [&](int32_t id, int arm_index, const Turn& arm_turn, bool mirror) {
        if (id <= 0) return;
        const auto& definition = VoxelEngine::BlockRegistry::get_instance().get_block(id);
        const int32_t sprite = vk1::item_art::layer_for_item_id(id);
        const bool is_item = sprite >= 0;
        const pm::Part& arm = pm::kParts[arm_index];
        const double arm_h = static_cast<double>(arm.max[1]) - static_cast<double>(arm.min[1]);
        const double arm_depth = static_cast<double>(arm.max[2]) - static_cast<double>(arm.min[2]);
        const bool item2 = is_item && pose_name(item_poses_.pose_for_id(id)) ==
                                        std::string("ITEM2");
        const double size = arm_h * (is_item ? (item2 ? 0.52 / 0.675 : 0.855712 / 0.675)
                                              : 0.3588 / 0.675);
        // Our held sprite is a 1x1 plane 0.06 thick, so its turned depth is that thickness.
        const double reach = is_item ? 0.06 : 1.41421356;
        double forward = reach * size * 0.5;
        if (is_item) {
            forward += arm_h * (item2 ? 0.22 : 0.48);
        } else {
            forward -= arm_h * (0.05 / 0.675);
        }
        const double rise = is_item ? arm_h * (0.05 / 0.675) : size * (1.0 / 6.0);
        // V1's body faces -Z, the game's model +Z: the seat's forward reach is therefore
        // subtracted here, so the held thing sits in front of the hand and not through it.
        const Vec3 hand{arm.pivot[0], static_cast<float>(arm.min[1] + rise),
                        static_cast<float>(arm.min[2] + arm_depth - forward)};
        // The item's own turn in degrees: (0,45,0) for a block, (180,90,135) for an item and
        // (90,0,0) for ITEM2, the game's three cases. The offhand is the mirror of the main.
        double turn_degrees[3] = {0.0, 45.0, 0.0};
        if (is_item) {
            turn_degrees[0] = item2 ? 90.0 : 180.0;
            turn_degrees[1] = item2 ? 0.0 : 90.0;
            turn_degrees[2] = item2 ? 0.0 : 135.0;
        }
        if (mirror) turn_degrees[1] += 180.0;
        const double local[3] = {turn_degrees[0] * kPi / 180.0,
                                 turn_degrees[1] * kPi / 180.0,
                                 turn_degrees[2] * kPi / 180.0};
        PartSkin held_skin;
        int32_t layers[6] = {};
        if (is_item) {
            for (int face = 0; face < 6; ++face) layers[face] = sprite;
            textured_skin(layers, held_skin);
        } else {
            bool painted = false;
            for (int face = 0; face < 6; ++face) {
                layers[face] = definition.texture_indices[face];
                painted = painted || layers[face] > 0;
            }
            if (painted) {
                textured_skin(layers, held_skin);
            } else {
                float rgb[3] = {0.75f, 0.70f, 0.60f};
                (void)vk1::aim_colour(id, rgb);
                plain_skin(rgb, held_skin);
            }
        }
        const Vec3 half{static_cast<float>(size * 0.5), static_cast<float>(size * 0.5),
                        static_cast<float>(is_item ? size * 0.03 : size * 0.5)};
        add_box_faces(faces, hand, half, held_skin, joint(arm_index), arm_turn, origin, eye,
                      local);
    };
    seat_held(held_, kRightArm, main_turn, false);
    seat_held(offhand_, kLeftArm, off_turn, true);
    // The pass writes depth and culls nothing, so the body needs no painter's sort: a near
    // face hides a far one by the depth test, the way a solid box should.
    for (const BodyFace& face : faces) {
        skins.add_quad(face.a, face.b, face.c, face.d, face.uv, face.rgb, face.layer,
                       face.source);
    }
}

} // namespace detail
} // namespace vk1
