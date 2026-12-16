// The mobs' world-space triangles: see vk_mobs.cpp. Split out at the 500-line cap.
//
// A part with uvs and a loaded PNG goes to the textured pass, which samples the mob's own skin
// layer and writes depth; a part without either stays a flat overlay triangle. The light and the
// face shade are the same rules the flat path used, now multiplied by the picture.

#include "tools/vk/vk_mobs.hpp"

#include "core/base_types.hpp"
#include "core/block_types.hpp"
#include "core/item_pose_table.hpp"
#include "core/skin_pixels.hpp"
#include "core/viewmodel_meshes.hpp"
#include "render/player_animation.hpp"
#include "render/player_grip.hpp"
#include "tools/vk/vk_item_art.hpp"
#include "tools/vk/vk_mobs_head.hpp"
#include "tools/vk/vk_mobs_shade.hpp"
#include "tools/vk/vk_mobs_skin.hpp"
#include "tools/vk/vk_overlay.hpp"
#include "tools/vk/vk_skin_pass.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <vector>

namespace vk1 {
namespace detail {
namespace {

// The skin the parts are tinted with, before the light. `Goblin.png` is a greenish brown.
constexpr float kSkin[3] = {0.62f, 0.58f, 0.42f};
// The held arm's own lift (`PlayerModel::pose_held_arm`, `kHeldArmPitch`): 18 degrees about
// the shoulder, forward, while the main hand carries something. Positive is `turn_about_x`'s
// forward swing; the mobs' `inspect_sign` is +1.
constexpr double kHeldArmPitch = 18.0 * 3.14159265358979323846 / 180.0;
// The inspection pose (`Goblin::kInspectArmPitch`, `PlayerModel::hold_inspect_pose`): 80
// degrees at the shoulder, the hand in front of the face, raised over 0.2 s and lowered over
// 0.28 s (`kInspectRaiseSeconds`, `kInspectLowerSeconds`). The held 18-degree lift is the
// complement of this share, so the two never add up to the hand over the face.
constexpr double kInspectArmPitch = 80.0 * 3.14159265358979323846 / 180.0;
constexpr double kInspectRaiseSeconds = 0.2;
constexpr double kInspectLowerSeconds = 0.28;

farlands::Vec3 cross(const farlands::Vec3& a, const farlands::Vec3& b) {
    return farlands::Vec3{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

farlands::Vec3 sub(const farlands::Vec3& a, const farlands::Vec3& b) {
    return farlands::Vec3{a.x - b.x, a.y - b.y, a.z - b.z};
}

// The held item's pose names, from the same file the body and the viewmodel read. A run
// without it still seats every item as ITEM, which is the common case.
const VoxelEngine::ItemPoseTable& item_poses() {
    static VoxelEngine::ItemPoseTable table;
    static bool loaded = false;
    if (!loaded) {
        loaded = true;
        std::ifstream poses("data/items.json");
        if (poses) {
            std::ostringstream text;
            text << poses.rdbuf();
            std::string error;
            (void)table.load_from_json(text.str(), &error);
        }
    }
    return table;
}

} // namespace

void Mobs::draw_parts(Overlay& overlay, SkinPass* skins, const farlands::Vec3& eye) const {
    if (bodies_.empty() || models_.empty()) return;
    struct Triangle {
        farlands::Vec3 a;
        farlands::Vec3 b;
        farlands::Vec3 c;
        float colour[3];
        float depth;
        float uv[3][2] = {};
        int32_t layer = -1;
        int32_t source = 0;
    };
    if (skin_layers_.size() != models_.size()) {
        skin_layers_.assign(models_.size(), -2);
    }
    std::vector<Triangle> triangles;
    triangles.reserve(model_.triangle_count() * bodies_.size());
    // The run's own line: how many parts were shaded, and by how many different cells. A body that
    // silently went back to one flat light would otherwise look like a shading that works.
    int32_t parts_shaded = 0;
    std::vector<int64_t> lit_cells;
    // A body whose picture never loaded samples nothing and keeps the flat tint.
    static const MobSkin kNoSkin;
    for (const std::unique_ptr<Body>& body : bodies_) {
        if (body->model_index < 0 || body->model_index >= static_cast<int32_t>(models_.size())) {
            continue;
        }
        // The body's own file: a zombie's parts are not the goblin's, and its own PNG is beside
        // it (`tools/vk/vk_mobs_skin.*`). An empty skin is the tint-only body.
        const VoxelEngine::obj::Model& model = models_[static_cast<size_t>(body->model_index)];
        const MobSkin& skin =
            static_cast<size_t>(body->model_index) < skins_.size()
                ? skins_[static_cast<size_t>(body->model_index)]
                : kNoSkin;
        // Drawn between the last two ticks, not at the tick: the game's `_process` lerp.
        const farlands::Vec3 feet = body->drawn_position();
        // The cell the body's middle is in: the game's own rule for a body, and this file's
        // fallback for a part whose own cell answers nothing (an unloaded chunk, or a cell no
        // light reached). With no world at all the open sky is the light.
        const farlands::Vec3 body_middle{feet.x, feet.y + 0.5f * (model.min.y + model.max.y),
                                        feet.z};
        const uint16_t body_word = map_ == nullptr
                                       ? mob_shade::kOpenSkyWord
                                       : mob_shade::light_word_at(*map_, body_middle);
        // The limbs, in the file's own order: the two `leg` parts and the two `arm` parts swing
        // opposed, the legs with the arms. Everything else is drawn where the file put it.
        // The neck: the head part's own bottom centre, which is where the game turns a head. A file
        // with no part called `head` keeps the neck at the body's top, so nothing breaks and nothing
        // turns without a head to turn.
        farlands::Vec3 neck{0.0f, model.max.y, 0.0f};
        for (const VoxelEngine::obj::Part& candidate : model.parts) {
            if (candidate.name != "head") continue;
            neck = farlands::Vec3{0.5f * (candidate.min.x + candidate.max.x), candidate.min.y,
                                  0.5f * (candidate.min.z + candidate.max.z)};
            break;
        }
        int32_t legs_seen = 0;
        int32_t arms_seen = 0;
        const double leg = VoxelEngine::mob_rig::leg_angle(body->swing);
        const double arm = VoxelEngine::mob_rig::arm_angle(body->swing);
        // The idle clip's phase, the same clock the player body reads (`pose_crowd`'s
        // `_idle_time / idle_length`). Only the arm tracks of the bake carry a delta -- legs,
        // torso and head are the identity -- so only an arm pays for the sample.
        const double idle_phase =
            body->idle_time / static_cast<double>(VoxelEngine::player_anim::kIdleLength);
        for (size_t part_index = 0; part_index < model.parts.size(); ++part_index) {
            const VoxelEngine::obj::Part& part = model.parts[part_index];
            double angle = 0.0;
            int32_t arm_ordinal = -1;
            if (part.name == "leg") {
                angle = legs_seen++ == 0 ? leg : -leg;
            } else if (part.name == "arm") {
                arm_ordinal = arms_seen;
                ++arms_seen;
                // The main-hand arm (this file's second `arm`, the game's `arm2`) wears the
                // held pose the player's body also wears: `HeldArmPivot` lifts it
                // `kHeldArmPitch` while the main hand is full, and the run clip's own stride
                // on that arm is halved (`set_held_swing`, `kHeldArmSwing`). Both rigs' mobs
                // inspect with sign +1 (`GoblinModel::kInspectSign`), so the lift pitches the
                // arm forward, the same direction `turn_about_x`'s positive angle takes.
                // A torch kept in the offhand (`offhand`, arm 0) lifts the same way: any hand
                // that carries something wears the pose.
                const bool held_arm = (arm_ordinal == 0 ? body->offhand : body->main_hand) > 0;
                const double swing_angle =
                    arm * (held_arm ? VoxelEngine::player_anim::kHeldArmSwing : 1.0);
                angle = arm_ordinal == 0 ? -swing_angle : swing_angle;
                if (held_arm) angle += kHeldArmPitch;
                // The inspection (`hold_inspect_pose`): the main-hand arm turns to 80 degrees
                // over `kInspectRaiseSeconds` and back over `kInspectLowerSeconds`; the held
                // lift is the complement, so emptying the hand does not snap the shoulder up
                // first. `inspect_share` is advanced once a frame in `Mobs::drive`.
                if (arm_ordinal == 1) {
                    const double share = body->inspect_share;
                    const double lift = held_arm ? kHeldArmPitch * (1.0 - share) : 0.0;
                    angle += lift - (held_arm ? kHeldArmPitch : 0.0);
                    angle += kInspectArmPitch * share;
                }
            }
            // A limb turns about its own top: the hip of a leg, the shoulder of an arm -- where
            // Blockbench puts a limb's joint, and the reason the player's model has its pivots
            // re-baked.
            const double joint_y = static_cast<double>(part.max.y);
            const double joint_z = 0.5 * (static_cast<double>(part.min.z) + static_cast<double>(part.max.z));
            // The idle clip's own turn for an arm: the baked `Idle.anim` delta the game multiplies
            // over every body's pose (`pose_crowd`'s `rest.slerp(run, swing) * idle`), sampled at
            // the body's own clock. The delta table is in the PLAYER rig's frame, whose front is
            // +Z; this file's front is -Z, so the same X-rotation swings the other way: the
            // model's -X arm (`arm`, ordinal 0) takes the track of the player's +X arm (part 3)
            // and the +X arm (`arm2`, ordinal 1) the track of the player's -X arm (part 4).
            int idle_part = -1;
            VoxelEngine::player_anim::Sample idle_q{};
            farlands::Vec3 idle_pivot{};
            if (arm_ordinal == 0 || arm_ordinal == 1) {
                idle_part = arm_ordinal == 0 ? 3 : 4;
                idle_q = VoxelEngine::player_anim::table_sample(
                    &VoxelEngine::player_anim::kIdleDelta[0][0], idle_part, idle_phase);
                // The shoulder pivot is the part's top on the edge the torso is on -- the game's
                // own `part_pivot` for an arm.
                const float model_cx = 0.5f * (model.min.x + model.max.x);
                const float part_cx = 0.5f * (part.min.x + part.max.x);
                idle_pivot = farlands::Vec3{part_cx < model_cx ? part.max.x : part.min.x,
                                            part.max.y,
                                            static_cast<float>(joint_z)};
            }
            // `.mtl` is not read. A part with no uv keeps a share of the flat skin from its place
            // in the file, and every part keeps a step of shade so two neighbours read apart; a
            // part with the model's own uv takes the picture's colour under this shade. The
            // offhand torch's light is the pass's own now (`skin.frag`'s `entity_light`), so
            // the tint carries no light of its own.
            const float tint = 0.86f + 0.14f * static_cast<float>(part_index % 3);
            // A limb turns about its own joint, and the part's middle turns with it: the cell a
            // part stands in is the cell of the turned middle, not of where the file left it.
            const auto turn = [angle, joint_y, joint_z, idle_part, idle_pivot, idle_q](
                                  const farlands::Vec3& local) {
                farlands::Vec3 point = local;
                if (idle_part >= 0) {
                    // The idle delta about the shoulder, applied before the swing the way the
                    // game's `pose * idle` puts the clip's own turn under the walk's.
                    const double qx = idle_q.x, qy = idle_q.y, qz = idle_q.z, qw = idle_q.w;
                    const double vx = point.x - idle_pivot.x;
                    const double vy = point.y - idle_pivot.y;
                    const double vz = point.z - idle_pivot.z;
                    const double tx = 2.0 * (qy * vz - qz * vy);
                    const double ty = 2.0 * (qz * vx - qx * vz);
                    const double tz = 2.0 * (qx * vy - qy * vx);
                    point = farlands::Vec3{
                        static_cast<float>(idle_pivot.x + vx + qw * tx + qy * tz - qz * ty),
                        static_cast<float>(idle_pivot.y + vy + qw * ty + qz * tx - qx * tz),
                        static_cast<float>(idle_pivot.z + vz + qw * tz + qx * ty - qy * tx)};
                }
                if (angle == 0.0) return point;
                const VoxelEngine::mob_rig::TurnedYZ turned = VoxelEngine::mob_rig::turn_about_x(
                    point.y, point.z, static_cast<float>(joint_y),
                    static_cast<float>(joint_z), angle);
                return farlands::Vec3{point.x, turned.y, turned.z};
            };
            // The head's own turn sits on top of the body's: a yaw and a nod about the neck, for the
            // head and every feature it carries (`vk_mobs_head.hpp`). Every part then turns by the
            // body's own facing -- the sim's yaw, from `update_look` -- so a walking body faces where
            // it walks, which is what the game's torso does and what this port did not do before.
            const bool head_part = mob_head::is_head_part(part.name);
            const auto to_world = [&turn, &neck, head_part, &body, &feet](const farlands::Vec3& local) {
                farlands::Vec3 point = turn(local);
                if (head_part) {
                    point = mob_head::turn_yaw_about(point, body->head.yaw, neck);
                    point = mob_head::turn_pitch_about(point, body->head.pitch, neck);
                }
                point = mob_head::turn_yaw(point, body->facing);
                return farlands::Vec3{feet.x + point.x, feet.y + point.y, feet.z + point.z};
            };
            const farlands::Vec3 part_middle =
                to_world(farlands::Vec3{0.5f * (part.min.x + part.max.x),
                                        0.5f * (part.min.y + part.max.y),
                                        0.5f * (part.min.z + part.max.z)});
            const uint16_t part_word = map_ == nullptr
                                           ? mob_shade::kOpenSkyWord
                                           : mob_shade::light_word_at(*map_, part_middle);
            float cell_rgb[3];
            mob_shade::cell_light(part_word != 0 ? part_word : body_word, sky_light_intensity_,
                                  sky_light_colour_, cell_rgb);
            ++parts_shaded;
            const int64_t cell_key = static_cast<int64_t>(std::floor(part_middle.x)) * 1000003 +
                                     static_cast<int64_t>(std::floor(part_middle.y)) * 1009 +
                                     static_cast<int64_t>(std::floor(part_middle.z));
            if (std::find(lit_cells.begin(), lit_cells.end(), cell_key) == lit_cells.end()) {
                lit_cells.push_back(cell_key);
            }
            for (size_t i = 0; i + 2 < part.triangles.size(); i += 3) {
                Triangle triangle;
                triangle.a = to_world(part.triangles[i]);
                triangle.b = to_world(part.triangles[i + 1]);
                triangle.c = to_world(part.triangles[i + 2]);
                const farlands::Vec3 centre{(triangle.a.x + triangle.b.x + triangle.c.x) / 3.0f,
                                            (triangle.a.y + triangle.b.y + triangle.c.y) / 3.0f,
                                            (triangle.a.z + triangle.b.z + triangle.c.z) / 3.0f};
                const farlands::Vec3 normal =
                    cross(sub(triangle.b, triangle.a), sub(triangle.c, triangle.a));
                const float length =
                    std::sqrt(normal.x * normal.x + normal.y * normal.y + normal.z * normal.z);
                // A model's winding is the exporter's business, so the face's direction comes from
                // the part the face belongs to: a box face points away from its own part's middle.
                // The sign is what the shade reads -- a top face is 1.0 and a bottom face 0.5 -- so
                // the normal is turned outward before it is shaded, whichever way it was wound.
                float shade = 1.0f;
                if (length > 1e-6f) {
                    const farlands::Vec3 unit{normal.x / length, normal.y / length,
                                              normal.z / length};
                    const farlands::Vec3 outward = sub(centre, part_middle);
                    const float away = unit.x * outward.x + unit.y * outward.y + unit.z * outward.z;
                    shade = mob_shade::face_shade(away < 0.0f
                                                      ? farlands::Vec3{-unit.x, -unit.y, -unit.z}
                                                      : unit);
                }
                // The model's own picture where its corners name a uv: the texel under this
                // triangle's uv centroid, lit and tinted like the flat colour it replaces. A file
                // with no uv, or a model with no PNG beside it, keeps `kSkin`.
                float base[3] = {kSkin[0], kSkin[1], kSkin[2]};
                if (part.has_uvs() && part.uvs.size() >= i + 3) {
                    const float u =
                        (part.uvs[i].x + part.uvs[i + 1].x + part.uvs[i + 2].x) / 3.0f;
                    const float v =
                        (part.uvs[i].y + part.uvs[i + 1].y + part.uvs[i + 2].y) / 3.0f;
                    std::uint8_t texel[3] = {0, 0, 0};
                    if (skin_texel(skin, u, v, texel)) {
                        for (int channel = 0; channel < 3; ++channel) {
                            base[channel] = static_cast<float>(texel[channel]) / 255.0f;
                        }
                    }
                }
                for (int channel = 0; channel < 3; ++channel) {
                    triangle.colour[channel] = std::min(
                        1.0f, base[channel] * cell_rgb[channel] * shade * tint);
                }
                // A part with uvs AND a loaded picture goes to the textured pass, which samples
                // the mob's own skin layer per pixel. OBJ's `v` runs bottom-up and a PNG's row 0
                // is its top, so the v is flipped once here. A part without either keeps the
                // flat overlay triangle below.
                const size_t model_index = static_cast<size_t>(body->model_index);
                if (skins != nullptr && part.has_uvs() && part.uvs.size() >= i + 3 &&
                    skin.loaded) {
                    if (skin_layers_[model_index] == -2) {
                        farlands::skin::Image image;
                        image.width = skin.width;
                        image.height = skin.height;
                        image.pixels = skin.pixels;
                        skin_layers_[model_index] = skins->register_skin(image);
                    }
                    if (skin_layers_[model_index] >= 0) {
                        triangle.layer = skin_layers_[model_index];
                        for (int corner = 0; corner < 3; ++corner) {
                            triangle.uv[corner][0] = part.uvs[i + corner].x;
                            triangle.uv[corner][1] = 1.0f - part.uvs[i + corner].y;
                        }
                        // The picture supplies the colour and the pass supplies the light:
                        // this is only the part's shade and tint (`item_lighting`'s
                        // `tex * combined * face_shade`, with the shade folded in here
                        // because the pass carries no normals).
                        for (int channel = 0; channel < 3; ++channel) {
                            triangle.colour[channel] = std::min(1.0f, shade * tint);
                        }
                    }
                }
                const farlands::Vec3 to_eye = sub(centre, eye);
                triangle.depth = to_eye.x * to_eye.x + to_eye.y * to_eye.y + to_eye.z * to_eye.z;
                triangles.push_back(triangle);
            }
            // A hand this arm carries, seated the game's way (`PlayerModel::seat`, ported in
            // `render/player_grip.hpp`): the arm's own box is the ruler and the item is a
            // child of the arm node -- so it takes this part's swing, the body's facing and
            // the feet through the same `to_world` the arm's own vertices just took. The
            // first "arm" part is the game's "arm" (the offhand), the second its "arm2";
            // both face -1, the game's `kOffhandFacing`/`kMainFacing`.
            if (arm_ordinal >= 0 && arm_ordinal <= 1) {
                const int32_t hand_id = arm_ordinal == 0 ? body->offhand : body->main_hand;
                if (hand_id > 0) {
                    const int32_t sprite = item_art::layer_for_item_id(hand_id);
                    const bool is_item = sprite >= 0;
                    const bool item2 =
                        is_item &&
                        std::string(VoxelEngine::pose_name(item_poses().pose_for_id(
                            static_cast<VoxelEngine::BlockID>(hand_id)))) == "ITEM2";
                    // The held mesh, as the game's `held_mesh_of` builds it: an item is the
                    // sprite's own voxel columns (`item_art::sprite_mesh` caches the same
                    // `build_sprite_mesh`), a block its selection boxes through
                    // `build_box_mesh` -- and like a dropped block, one texture, the side's,
                    // on every face.
                    const VoxelEngine::MeshGeometry* mesh = nullptr;
                    VoxelEngine::MeshGeometry block_mesh;
                    int32_t hand_layer = sprite;
                    if (is_item) {
                        mesh = item_art::sprite_mesh(hand_id);
                    } else {
                        const VoxelEngine::BlockType& type =
                            VoxelEngine::BlockRegistry::get_instance().get_block(
                                static_cast<VoxelEngine::BlockID>(hand_id));
                        std::vector<float> flat;
                        if (type.selection_boxes.empty()) {
                            flat = {0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f};
                        } else {
                            for (const VoxelEngine::BlockAABB& box : type.selection_boxes) {
                                flat.insert(flat.end(), {box.min[0], box.min[1], box.min[2],
                                                         box.max[0], box.max[1], box.max[2]});
                            }
                        }
                        block_mesh = VoxelEngine::build_box_mesh(flat);
                        mesh = &block_mesh;
                        hand_layer = type.texture_indices[0] > 0 ? type.texture_indices[0] : 0;
                    }
                    if (mesh != nullptr && mesh->verts.size() >= 3 &&
                        mesh->indices.size() >= 3) {
                        // The shoulder pivot and the arm box in the arm's own frame, the
                        // game's `part_pivot`/`surfaces_box`: the top INNER edge -- the +X
                        // end for the left arm, the -X end for the right.
                        const float pz = 0.5f * (part.min.z + part.max.z);
                        const farlands::Vec3 pivot =
                            arm_ordinal == 0 ? farlands::Vec3{part.max.x, part.max.y, pz}
                                             : farlands::Vec3{part.min.x, part.max.y, pz};
                        const double arm_min[3] = {static_cast<double>(part.min.x) - pivot.x,
                                                   static_cast<double>(part.min.y) - pivot.y,
                                                   static_cast<double>(part.min.z) - pivot.z};
                        const double arm_max[3] = {static_cast<double>(part.max.x) - pivot.x,
                                                   static_cast<double>(part.max.y) - pivot.y,
                                                   static_cast<double>(part.max.z) - pivot.z};
                        // The held mesh's own bounds, the ruler `seat_of` measures the grip
                        // and the reach from.
                        VoxelEngine::player_grip::MeshBox mesh_box{{1e9, 1e9, 1e9}, {-1e9, -1e9, -1e9}};
                        for (size_t v = 0; v + 2 < mesh->verts.size(); v += 3) {
                            for (int a = 0; a < 3; ++a) {
                                const double c = mesh->verts[v + a];
                                mesh_box.min[a] = std::min(mesh_box.min[a], c);
                                mesh_box.max[a] = std::max(mesh_box.max[a], c);
                            }
                        }
                        const double seat_pivot[3] = {0.0, 0.0, 0.0};
                        const VoxelEngine::player_grip::Grip seat =
                            VoxelEngine::player_grip::seat_of(seat_pivot, arm_min, arm_max, mesh_box,
                                                 is_item, item2, true);
                        const std::size_t held_tris = mesh->indices.size() / 3;
                        {
                            static bool held_reported = false;
                            if (!held_reported) {
                                held_reported = true;
                                std::printf("[v1] mobs: held %d on arm %d, grip %.3f,%.3f,%.3f "
                                            "size %.3f reach %.3f tris %zu\n",
                                            hand_id, arm_ordinal, seat.grip[0], seat.grip[1],
                                            seat.grip[2], seat.size, seat.reach, held_tris);
                                std::fflush(stdout);
                            }
                        }
                        for (std::size_t t = 0; t < held_tris; ++t) {
                            Triangle held;
                            for (int32_t k = 0; k < 3; ++k) {
                                const std::size_t vi =
                                    static_cast<std::size_t>(mesh->indices[t * 3 + k]);
                                const double sx = mesh->verts[vi * 3] * seat.size;
                                const double sy = mesh->verts[vi * 3 + 1] * seat.size;
                                const double sz = mesh->verts[vi * 3 + 2] * seat.size;
                                const VoxelEngine::player_grip::Vec3 turned =
                                    VoxelEngine::player_grip::turn_point(sx, sy, sz, seat.turn);
                                const farlands::Vec3 arm_pt{
                                    static_cast<float>(seat.grip[0] + turned.x),
                                    static_cast<float>(seat.grip[1] + turned.y),
                                    static_cast<float>(seat.grip[2] + turned.z)};
                                const farlands::Vec3 world = to_world(farlands::Vec3{
                                    pivot.x + arm_pt.x, pivot.y + arm_pt.y,
                                    pivot.z + arm_pt.z});
                                switch (k) {
                                    case 0: held.a = world; break;
                                    case 1: held.b = world; break;
                                    default: held.c = world; break;
                                }
                                held.uv[k][0] =
                                    mesh->uvs.size() >= vi * 2 + 2 ? mesh->uvs[vi * 2] : 0.0f;
                                held.uv[k][1] =
                                    mesh->uvs.size() >= vi * 2 + 2 ? mesh->uvs[vi * 2 + 1] : 0.0f;
                            }
                            const farlands::Vec3 e1 = sub(held.b, held.a);
                            const farlands::Vec3 e2 = sub(held.c, held.a);
                            farlands::Vec3 n = cross(e1, e2);
                            const float nl = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
                            const float shade =
                                nl > 1.0e-6f ? mob_shade::face_shade(
                                                   farlands::Vec3{n.x / nl, n.y / nl,
                                                                  n.z / nl})
                                             : 1.0f;
                            held.colour[0] = held.colour[1] = held.colour[2] = shade;
                            const farlands::Vec3 mid{(held.a.x + held.b.x + held.c.x) / 3.0f,
                                                     (held.a.y + held.b.y + held.c.y) / 3.0f,
                                                     (held.a.z + held.b.z + held.c.z) / 3.0f};
                            const farlands::Vec3 to_mid = sub(mid, eye);
                            held.depth = to_mid.x * to_mid.x + to_mid.y * to_mid.y +
                                         to_mid.z * to_mid.z;
                            held.layer = hand_layer;
                            held.source = 1;
                            triangles.push_back(held);
                        }
                    }
                }
            }
        }
        // The offhand torch's flame and the light it throws are the game's own rows
        // ("carried torches light the world" is one of them); the held item itself is the
        // seated mesh drawn with the arm above, not a mark beside it.
    }
    // One line a run: the parts were shaded by their own cells, and by this many of them. Said by
    // the first frame that had a body in it, because the line is about the rule, not the frame.
    if (!shade_reported_ && parts_shaded > 0) {
        shade_reported_ = true;
        std::printf("[v1] mobs: per-part cell light + face shade (%d parts, %d cells)\n",
                    parts_shaded, static_cast<int>(lit_cells.size()));
        std::fflush(stdout);
    }
    // Far first for the flat triangles: the overlay's pipeline tests the world's depth but writes
    // none of its own, so the order here is what decides which part of the body covers which. The
    // textured ones need no order: their pass writes depth.
    std::sort(triangles.begin(), triangles.end(),
              [](const Triangle& left, const Triangle& right) { return left.depth > right.depth; });
    for (const Triangle& triangle : triangles) {
        if (triangle.layer >= 0 && skins != nullptr) {
            skins->add_triangle(triangle.a, triangle.b, triangle.c, triangle.uv, triangle.colour,
                                triangle.layer, triangle.source);
        } else {
            overlay.add_triangle(triangle.a, triangle.b, triangle.c, triangle.colour);
        }
    }
}

} // namespace detail
} // namespace vk1
