#include "src/client/player/vk_player_body.hpp"

#include "core/block_types.hpp"
#include "engine/body_yaw.hpp"
#include "render/player_model.hpp"
#include "src/client/base/vk_item_art.hpp"
#include "src/client/mobs/vk_mobs_shade.hpp"
#include "src/client/makers/vk_skin_pass.hpp"
#include "render/player_animation.hpp"
#include "render/player_grip.hpp"
#include "render/walk_swing.hpp"
#include "src/client/ui/vk_crosshair_target.hpp"
#include "src/client/player/vk_player_body_geometry.hpp"
#include "src/client/player/vk_player_body_strike.hpp"
#include "src/client/player/vk_player_body_skin.hpp"
#include "src/client/makers/vk_skin.hpp"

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
namespace pa = VoxelEngine::player_anim;

// The model's own node order, named: the glb calls both legs "leg" and both arms "arm", so the
// index is the limb. The names are the DRAWN body's, and Main.tscn's 180-degree turn puts the
// file's -X parts on the player's +X side: the game's own `arm` -- its main hand, the first of the
// two arm nodes -- is node 3, and that is the arm the punch and the held block belong to.
constexpr int kLeftLeg = 1;
constexpr int kRightLeg = 0;
constexpr int kTorso = 2;
constexpr int kLeftArm = 4;
constexpr int kRightArm = 3;  // the main hand: the punch and the held block are here
constexpr int kHead = 5;
// The strike's own numbers and its quaternion arithmetic are `vk_player_body_strike.hpp`'s: the
// clock it runs on, the rise and the roll it turns by, and the 18 degrees a full hand holds the
// arm at. The arc sine's own domain follows -- the aim's elevation cannot pass straight up or
// down, which is the clamp `aim_pitch()` gets from `std::asin`.
constexpr double kHalfPi = 1.57079632679489661923;
constexpr double kPi = 3.14159265358979323846;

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
        std::string pose_error;
        if (!item_poses_.load_from_json(text.str(), &pose_error)) {
            std::printf("[v1] item poses: %s\n", pose_error.c_str());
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
    punch_ = std::max(0.0, punch_ - dt / stroke::kSeconds);
    // A re-punch's blend runs on the frame clock, not on the draw's: a draw can run twice a frame.
    if (restart_blend_ < 1.0) {
        restart_blend_ = std::min(1.0, restart_blend_ + dt / stroke::kBlendSeconds);
    }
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
    // of it scaled by the `swung` signal's strength. It is one quaternion, because the game turns
    // its swing pivot by one: a punch that lands mid-stroke is a slerp out of the pose it
    // interrupted (`on_swung` keeps it), so the stroke is composed first and the three angles are
    // read back out of it for the boxes.
    const Stroke blow = stroke();
    // The main hand's own 18 degrees: the game raises the holding arm whenever that hand holds
    // something (`PlayerModel::pose_held_arm`), not only while inspecting.
    const double held_lift = held_ > 0 ? stroke::kHeldArmPitch * stroke::kInspectSign : 0.0;
    pa::Quat stroke_q = stroke::euler_turn(blow.pitch, blow.yaw, blow.roll);
    // The chest's twist and the other arm's answer are single-axis turns, so a slerp of them is
    // the straight line between the two numbers.
    double chest_angle = blow.chest;
    double other_pitch = blow.other;
    if (restart_blend_ < 1.0) {
        const double share = stroke::smoothstep(0.0, 1.0, restart_blend_);
        stroke_q = pa::slerp(
            pa::Quat{restart_quat_[0], restart_quat_[1], restart_quat_[2], restart_quat_[3]},
            stroke_q, share);
        chest_angle = restart_chest_ + (chest_angle - restart_chest_) * share;
        other_pitch = restart_other_ + (other_pitch - restart_other_) * share;
    }
    // The held hand's lift sits OUTSIDE the stroke -- the game's held pivot is a parent of its
    // swing pivot -- and a stroke that pitches first takes one more pitch exactly.
    double strike_pitch = 0.0;
    double strike_yaw = 0.0;
    double strike_roll = 0.0;
    stroke::turns_of(pa::multiply(stroke::axis_turn(0, held_lift), stroke_q), strike_pitch,
                     strike_yaw, strike_roll);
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
    // elevation about the neck (`PlayerModel::track_head_look`), and `aim_pitch()` holds that off
    // the straight up and down so the head never passes them. The game writes Qx(-pitch) on the
    // head -- its rig's front is +Z, so looking up tips the top backwards -- and V1's parts take
    // the rig's own angles, so the sign is the game's.
    const double head_pitch = std::clamp(-static_cast<double>(pitch_), -kHalfPi, kHalfPi);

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
    main_turn.swing += strike_pitch;
    main_turn.roll += strike_roll;
    // The strike's yaw is a plain Y angle, and V1's own yaw grows the other way, so it enters the
    // turn with its sign flipped (`vk_player_body_geometry.hpp`'s `Turn`).
    main_turn.yaw -= strike_yaw;
    main_turn.turn = chest_turn;
    add_part(kRightArm, part_skins[kRightArm], main_turn);
    // The game's `PlayerModel::seat`, ported (`render/player_grip.hpp`): the holding arm's own
    // box is the ruler. The grip is the arm's bottom on its +Z face -- the model's front in the
    // pre-turn frame both sides share -- and the item is centred there, turned on its own axes,
    // and pushed out by half its turned depth less the measured back-off. A block is drawn as
    // its own shape's boxes (a slab is held as a slab), an item as its extruded card.
    namespace grip = VoxelEngine::player_grip;
    const auto seat_held = [&](int32_t id, int arm_index, const Turn& arm_turn, bool mirror) {
        if (id <= 0) return;
        const int32_t sprite = vk1::item_art::layer_for_item_id(id);
        const bool is_item = sprite >= 0;
        const pm::Part& arm = pm::kParts[arm_index];
        const bool item2 =
            is_item && pose_name(item_poses_.pose_for_id(
                                     static_cast<VoxelEngine::BlockID>(id))) ==
                               std::string("ITEM2");
        // The held mesh's box, as the game builds it (`held_mesh_of`): an item is the extruded
        // card 1 x 1 x `kSpriteDepth`; a block is its selection shape in the cell centred on
        // the origin, and a block with no boxes keeps the unit cube.
        std::vector<VoxelEngine::BlockAABB> shape;
        grip::MeshBox mesh{{-0.5, -0.5, -grip::kSpriteDepth * 0.5},
                           {0.5, 0.5, grip::kSpriteDepth * 0.5}};
        const VoxelEngine::BlockType* definition = nullptr;
        if (!is_item) {
            definition = &VoxelEngine::BlockRegistry::get_instance().get_block(
                static_cast<VoxelEngine::BlockID>(id));
            // The game's `held_mesh_of` asks only for the selection boxes and falls back to
            // the unit cube -- never the collision boxes, which can disagree with them.
            shape = definition->selection_boxes;
            if (shape.empty()) {
                shape.push_back(VoxelEngine::BlockAABB{{0.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 1.0f}});
            }
            mesh = grip::MeshBox{{1e9, 1e9, 1e9}, {-1e9, -1e9, -1e9}};
            for (const VoxelEngine::BlockAABB& box : shape) {
                for (int a = 0; a < 3; ++a) {
                    mesh.min[a] = std::min(mesh.min[a], static_cast<double>(box.min[a]) - 0.5);
                    mesh.max[a] = std::max(mesh.max[a], static_cast<double>(box.max[a]) - 0.5);
                }
            }
        }
        const double pivot[3] = {arm.pivot[0], arm.pivot[1], arm.pivot[2]};
        const double arm_min[3] = {arm.min[0], arm.min[1], arm.min[2]};
        const double arm_max[3] = {arm.max[0], arm.max[1], arm.max[2]};
        const grip::Grip seat = grip::seat_of(pivot, arm_min, arm_max, mesh, is_item, item2,
                                              mirror);
        if (!grip_reported_) {
            grip_reported_ = true;
            std::printf("[v1] body: held grip at %.3f,%.3f,%.3f, arm %.3f, size %.3f, forward "
                        "%.3f\n",
                        seat.grip[0], seat.grip[1], seat.grip[2], arm_max[1] - arm_min[1],
                        seat.size, seat.forward);
            std::fflush(stdout);
        }
        const double local[3] = {seat.turn[0] * kPi / 180.0, seat.turn[1] * kPi / 180.0,
                                 seat.turn[2] * kPi / 180.0};
        PartSkin held_skin;
        int32_t layers[6] = {};
        if (is_item) {
            for (int face = 0; face < 6; ++face) layers[face] = sprite;
            textured_skin(layers, held_skin);
        } else {
            bool painted = false;
            for (int face = 0; face < 6; ++face) {
                layers[face] = definition->texture_indices[face];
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
        const Vec3 hand{static_cast<float>(seat.grip[0]), static_cast<float>(seat.grip[1]),
                        static_cast<float>(seat.grip[2])};
        if (is_item) {
            // The game's held item is the sprite's own extruded card (`held_mesh_of` ->
            // `build_item_mesh`), not a box: every vertex takes the seat's turn about the
            // grip and then the identical arm-and-body map a box face takes -- `body_place`
            // is `add_box_faces`' own transform, shared so the card cannot drift from it.
            const VoxelEngine::MeshGeometry* sprite_mesh =
                vk1::item_art::sprite_mesh(id);
            if (sprite_mesh != nullptr && sprite_mesh->indices.size() >= 3) {
                const BodyXform xf = body_xform(arm_turn, joint(arm_index), origin, hand, local);
                const std::size_t tris = sprite_mesh->indices.size() / 3;
                for (std::size_t t = 0; t < tris; ++t) {
                    Vec3 world[3];
                    float uv[3][2];
                    for (int32_t k = 0; k < 3; ++k) {
                        const std::size_t vi =
                            static_cast<std::size_t>(sprite_mesh->indices[t * 3 + k]);
                        world[k] = body_place(xf,
                                              hand.x + sprite_mesh->verts[vi * 3] * seat.size,
                                              hand.y + sprite_mesh->verts[vi * 3 + 1] * seat.size,
                                              hand.z + sprite_mesh->verts[vi * 3 + 2] * seat.size);
                        uv[k][0] = sprite_mesh->uvs.size() >= vi * 2 + 2
                                       ? sprite_mesh->uvs[vi * 2]
                                       : 0.0f;
                        uv[k][1] = sprite_mesh->uvs.size() >= vi * 2 + 2
                                       ? sprite_mesh->uvs[vi * 2 + 1]
                                       : 0.0f;
                    }
                    const float e1[3] = {world[1].x - world[0].x, world[1].y - world[0].y,
                                         world[1].z - world[0].z};
                    const float e2[3] = {world[2].x - world[0].x, world[2].y - world[0].y,
                                         world[2].z - world[0].z};
                    const float nx = e1[1] * e2[2] - e1[2] * e2[1];
                    const float ny = e1[2] * e2[0] - e1[0] * e2[2];
                    const float nz = e1[0] * e2[1] - e1[1] * e2[0];
                    const float nl =
                        std::sqrt(nx * nx + ny * ny + nz * nz);
                    const float shade =
                        nl > 1.0e-6f
                            ? mob_shade::face_shade(Vec3{nx / nl, ny / nl, nz / nl})
                            : 1.0f;
                    const float rgb[3] = {shade, shade, shade};
                    skins.add_triangle(world[0], world[1], world[2], uv, rgb, sprite, 1);
                }
                return;
            }
        }
        // One box per shape box, each turned about the item's origin: its centre is the hand
        // plus its own turned offset, and its half is its own box's half times the scale.
        const auto add_held_box = [&](double cx, double cy, double cz, double hx, double hy,
                                      double hz) {
            const grip::Vec3 at = grip::turn_point(cx, cy, cz, seat.turn);
            const Vec3 centre{hand.x + static_cast<float>(at.x * seat.size),
                              hand.y + static_cast<float>(at.y * seat.size),
                              hand.z + static_cast<float>(at.z * seat.size)};
            const Vec3 half{static_cast<float>(hx * seat.size),
                            static_cast<float>(hy * seat.size),
                            static_cast<float>(hz * seat.size)};
            add_box_faces(faces, centre, half, held_skin, joint(arm_index), arm_turn, origin,
                          eye, local);
        };
        if (is_item) {
            add_held_box(0.0, 0.0, 0.0, 0.5, 0.5, grip::kSpriteDepth * 0.5);
        } else {
            for (const VoxelEngine::BlockAABB& box : shape) {
                const double cx = 0.5 * (box.min[0] + box.max[0]) - 0.5;
                const double cy = 0.5 * (box.min[1] + box.max[1]) - 0.5;
                const double cz = 0.5 * (box.min[2] + box.max[2]) - 0.5;
                add_held_box(cx, cy, cz, 0.5 * (box.max[0] - box.min[0]),
                             0.5 * (box.max[1] - box.min[1]),
                             0.5 * (box.max[2] - box.min[2]));
            }
        }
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
