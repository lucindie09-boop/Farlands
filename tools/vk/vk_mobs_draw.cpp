// The mobs' world-space triangles: see vk_mobs.cpp. Split out at the 500-line cap.
//
// A part with uvs and a loaded PNG goes to the textured pass, which samples the mob's own skin
// layer and writes depth; a part without either stays a flat overlay triangle. The light and the
// face shade are the same rules the flat path used, now multiplied by the picture.

#include "tools/vk/vk_mobs.hpp"

#include "core/base_types.hpp"
#include "core/skin_pixels.hpp"
#include "tools/vk/vk_mobs_head.hpp"
#include "tools/vk/vk_mobs_shade.hpp"
#include "tools/vk/vk_mobs_skin.hpp"
#include "tools/vk/vk_overlay.hpp"
#include "tools/vk/vk_skin_pass.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

namespace vk1 {
namespace detail {
namespace {

// The skin the parts are tinted with, before the light. `Goblin.png` is a greenish brown.
constexpr float kSkin[3] = {0.62f, 0.58f, 0.42f};

farlands::Vec3 cross(const farlands::Vec3& a, const farlands::Vec3& b) {
    return farlands::Vec3{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

farlands::Vec3 sub(const farlands::Vec3& a, const farlands::Vec3& b) {
    return farlands::Vec3{a.x - b.x, a.y - b.y, a.z - b.z};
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
        for (size_t part_index = 0; part_index < model.parts.size(); ++part_index) {
            const VoxelEngine::obj::Part& part = model.parts[part_index];
            double angle = 0.0;
            if (part.name == "leg") {
                angle = legs_seen++ == 0 ? leg : -leg;
            } else if (part.name == "arm") {
                angle = arms_seen++ == 0 ? -arm : arm;
            }
            // A limb turns about its own top: the hip of a leg, the shoulder of an arm -- where
            // Blockbench puts a limb's joint, and the reason the player's model has its pivots
            // re-baked.
            const double joint_y = static_cast<double>(part.max.y);
            const double joint_z = 0.5 * (static_cast<double>(part.min.z) + static_cast<double>(part.max.z));
            // `.mtl` is not read. A part with no uv keeps a share of the flat skin from its place
            // in the file, and every part keeps a step of shade so two neighbours read apart; a
            // part with the model's own uv takes the picture's colour under this shade. The
            // offhand torch's light is the pass's own now (`skin.frag`'s `entity_light`), so
            // the tint carries no light of its own.
            const float tint = 0.86f + 0.14f * static_cast<float>(part_index % 3);
            // A limb turns about its own joint, and the part's middle turns with it: the cell a
            // part stands in is the cell of the turned middle, not of where the file left it.
            const auto turn = [angle, joint_y, joint_z](const farlands::Vec3& local) {
                if (angle == 0.0) return local;
                const VoxelEngine::mob_rig::TurnedYZ turned = VoxelEngine::mob_rig::turn_about_x(
                    local.y, local.z, static_cast<float>(joint_y),
                    static_cast<float>(joint_z), angle);
                return farlands::Vec3{local.x, turned.y, turned.z};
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
        }
        // The offhand light: a flame where the left hand hangs, in its own colour rather than the
        // skin's, so a body with a torch reads as one from any side. It is a mark, not the game's
        // glow ("carried torches light the world" is its own row).
        if (body->offhand > 0) {
            const farlands::Vec3 hand{feet.x - 0.42f, feet.y + 1.05f, feet.z};
            const float flame[3] = {1.0f, 0.72f, 0.22f};
            overlay.add_triangle(farlands::Vec3{hand.x, hand.y + 0.26f, hand.z},
                                 farlands::Vec3{hand.x + 0.08f, hand.y - 0.06f, hand.z},
                                 farlands::Vec3{hand.x - 0.08f, hand.y - 0.06f, hand.z}, flame);
        }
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
                                triangle.layer, 0);
        } else {
            overlay.add_triangle(triangle.a, triangle.b, triangle.c, triangle.colour);
        }
    }
}

} // namespace detail
} // namespace vk1
