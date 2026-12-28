// The mobs' geometry: see vk_mobs.cpp. Split out at the 500-line cap.
//
// A body whose model has a loaded PNG is one instanced draw: its rest mesh was uploaded once
// (`vk_mobs_model.cpp` builds it, `SkinPass::register_mob_mesh` keeps it) and this frame sends a
// rigid transform for each of the body's parts plus one cell light. The old per-vertex path --
// a sin and a cos a corner, a normal a triangle, a sort a triangle -- is kept only for the run
// with no skin pass or a model whose picture never loaded, where the overlay's flat triangles are
// the only place the body can go. Both paths pose from the same matrices, so they cannot drift.
//
// What a frame does NOT redo: what a part is (`mob_pose::PartInfo`, read once with the model), the
// cell a body's light comes from (cached on the body until it crosses a cell), and the item in its
// hand (seated once a model/arm/item, `vk_mobs_held.*`). Those three were the per-body, per-frame
// work instancing left behind.

#include "src/client/mobs/vk_mobs.hpp"

#include "core/mob_hurt.hpp"
#include "core/skin_pixels.hpp"
#include "src/client/mobs/vk_mob_mesh.hpp"
#include "engine/mobs/mob_head.hpp"
#include "src/client/mobs/vk_mobs_held.hpp"
#include "src/client/mobs/vk_mobs_pose.hpp"
#include "src/client/mobs/vk_mobs_shade.hpp"
#include "src/client/mobs/vk_mobs_skin.hpp"
#include "src/client/render/vk_overlay.hpp"
#include "src/client/makers/vk_skin_pass.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace vk1 {
namespace detail {
namespace {

farlands::Vec3 sub(const farlands::Vec3& a, const farlands::Vec3& b) {
    return farlands::Vec3{a.x - b.x, a.y - b.y, a.z - b.z};
}

// The flat overlay's triangle: one colour, no texture, sorted back to front by the caller.
struct FlatTriangle {
    farlands::Vec3 a;
    farlands::Vec3 b;
    farlands::Vec3 c;
    float colour[3];
    float depth;
};

// Whether a body is worth posing: outside the view, or past the fog, is work it cannot show.
bool body_visible(const VoxelEngine::obj::Model& model, const farlands::Vec3& feet,
                  const farlands::Vec3& eye, const farlands::frustum::Planes* planes,
                  float draw_distance) {
    const float cx = feet.x;
    const float cy = feet.y + 0.5f * (model.min.y + model.max.y);
    const float cz = feet.z;
    if (draw_distance > 0.0f) {
        const float dx = cx - eye.x;
        const float dy = cy - eye.y;
        const float dz = cz - eye.z;
        if (dx * dx + dy * dy + dz * dz > draw_distance * draw_distance) return false;
    }
    if (planes == nullptr) return true;
    // A body turns, so its box is the widest horizontal extent the rest pose has, not the rest
    // box itself: a goblin's arm swinging out must not be clipped by a box it no longer fits.
    const float half_x =
        0.5f * std::max(model.max.x - model.min.x, model.max.z - model.min.z) + 0.3f;
    farlands::frustum::Aabb box;
    box.center[0] = cx;
    box.center[1] = cy;
    box.center[2] = cz;
    box.half_extents[0] = half_x;
    box.half_extents[1] = 0.5f * (model.max.y - model.min.y) + 0.3f;
    box.half_extents[2] = half_x;
    return farlands::frustum::visible(*planes, box);
}

// The seat's triangles as an instanced rest mesh: the item becomes one more model whose mesh is
// uploaded once and whose per-body data is a single matrix (the arm's). The vertices stay in the
// arm part's frame because the instance transform IS the arm matrix -- the same rigid transform the
// CPU path applied to each corner. `source` 1 reads the block array, `in_base` 1 and `tint` 1 leave
// the shade as the only colour factor, which is what the streamed path passed.
//
// The uv is pre-flipped: an item's uvs come from `build_box_mesh`/the sprite mesh, which the world
// reads top-down, while the instanced stage flips OBJ's bottom-up v (`skin_instanced.vert`).
int32_t register_held_mesh(SkinPass* skins, HeldSeat& seat) {
    if (seat.mesh != -2) return seat.mesh;
    std::vector<MobVertex> vertices;
    vertices.reserve(seat.triangles.size() * 3);
    for (const HeldTriangle& held : seat.triangles) {
        const farlands::Vec3 corners[3] = {held.a, held.b, held.c};
        for (int32_t corner = 0; corner < 3; ++corner) {
            MobVertex vertex{};
            vertex.x = corners[corner].x;
            vertex.y = corners[corner].y;
            vertex.z = corners[corner].z;
            vertex.u = held.uv[corner][0];
            vertex.v = 1.0f - held.uv[corner][1];
            vertex.nx = held.normal.x;
            vertex.ny = held.normal.y;
            vertex.nz = held.normal.z;
            vertex.tint = 1.0f;
            vertex.part = 0.0f;
            vertex.r = 1.0f;
            vertex.g = 1.0f;
            vertex.b = 1.0f;
            vertex.source = 1.0f;
            vertices.push_back(vertex);
        }
    }
    seat.mesh = vertices.empty() ? -1 : skins->register_mob_mesh(vertices);
    return seat.mesh;
}

// The CPU fallback: the same rest mesh and the same matrices, posed on the CPU for the overlay,
// whose pipeline takes one colour a triangle. Used only when the instanced pass cannot take the
// body (no skin pass, or no picture), so it keeps the per-triangle texel lookup the old path had.
void pose_flat(std::vector<FlatTriangle>& out, const std::vector<MobVertex>& mesh,
               const mob_pose::Rigid* parts, const MobSkin& skin, const float cell_rgb[3],
               const farlands::Vec3& eye, float flash) {
    for (size_t i = 0; i + 2 < mesh.size(); i += 3) {
        const MobVertex& v0 = mesh[i];
        const MobVertex& v1 = mesh[i + 1];
        const MobVertex& v2 = mesh[i + 2];
        const mob_pose::Rigid& m = parts[static_cast<size_t>(v0.part)];
        FlatTriangle triangle;
        triangle.a = mob_pose::apply(m, farlands::Vec3{v0.x, v0.y, v0.z});
        triangle.b = mob_pose::apply(m, farlands::Vec3{v1.x, v1.y, v1.z});
        triangle.c = mob_pose::apply(m, farlands::Vec3{v2.x, v2.y, v2.z});
        const farlands::Vec3 normal = mob_pose::rotate(m, farlands::Vec3{v0.nx, v0.ny, v0.nz});
        // A face with no area has no normal to shade by, which the shader also reads as 1.0.
        const float shade = normal.x * normal.x + normal.y * normal.y + normal.z * normal.z >
                                    1.0e-12f
                                ? mob_shade::face_shade(normal)
                                : 1.0f;
        float base[3] = {kMobFlatSkin[0], kMobFlatSkin[1], kMobFlatSkin[2]};
        if (v0.source < 0.5f && skin.loaded) {
            const float u = (v0.u + v1.u + v2.u) / 3.0f;
            const float v = (v0.v + v1.v + v2.v) / 3.0f;
            std::uint8_t texel[3] = {0, 0, 0};
            if (skin_texel(skin, u, v, texel)) {
                for (int channel = 0; channel < 3; ++channel) {
                    base[channel] = static_cast<float>(texel[channel]) / 255.0f;
                }
            }
        }
        for (int channel = 0; channel < 3; ++channel) {
            triangle.colour[channel] =
                std::min(1.0f, base[channel] * cell_rgb[channel] * shade * v0.tint);
        }
        mob_shade::hit_tint(triangle.colour, flash);
        const farlands::Vec3 centre{(triangle.a.x + triangle.b.x + triangle.c.x) / 3.0f,
                                    (triangle.a.y + triangle.b.y + triangle.c.y) / 3.0f,
                                    (triangle.a.z + triangle.b.z + triangle.c.z) / 3.0f};
        const farlands::Vec3 to_eye = sub(centre, eye);
        triangle.depth = to_eye.x * to_eye.x + to_eye.y * to_eye.y + to_eye.z * to_eye.z;
        out.push_back(triangle);
    }
}

} // namespace

int32_t MobDraw::instance_mesh_for(SkinPass* skins, size_t model_index) const {
    if (model_index >= instance_meshes_.size()) return -1;
    if (instance_meshes_[model_index] == -2) {
        instance_meshes_[model_index] =
            model_index < model_meshes_.size()
                ? skins->register_mob_mesh(model_meshes_[model_index])
                : -1;
    }
    return instance_meshes_[model_index];
}

int32_t MobDraw::skin_layer_for(SkinPass* skins, size_t model_index) const {
    if (model_index >= skin_layers_.size()) return -1;
    if (skin_layers_[model_index] == -2) {
        if (model_index >= skins_.size() || !skins_[model_index].loaded) {
            skin_layers_[model_index] = -1;
        } else {
            const MobSkin& skin = skins_[model_index];
            farlands::skin::Image image;
            image.width = skin.width;
            image.height = skin.height;
            image.pixels = skin.pixels;
            skin_layers_[model_index] = skins->register_skin(image);
        }
    }
    return skin_layers_[model_index];
}

void MobDraw::set_sky_light(float intensity, const float colour[3]) {
    // The runner's own sky: the daylight factor the terrain multiplies its sky channel by, and the
    // tint it adds. Clamped here because a body's colour has nowhere to go past 1.0 anyway.
    sky_light_intensity_ = std::clamp(intensity, 0.0f, 1.0f);
    for (int channel = 0; channel < 3; ++channel) {
        sky_light_colour_[channel] =
            std::clamp(colour != nullptr ? colour[channel] : 1.0f, 0.0f, 1.0f);
    }
}

void MobDraw::draw_parts(const MobSim& sim, Overlay& overlay, SkinPass* skins,
                         const farlands::Vec3& eye, const farlands::frustum::Planes* planes,
                         float draw_distance) {
    if (sim.bodies().empty() || models_.empty()) return;
    const VoxelEngine::ChunkMap* map = sim.world_map();
    const size_t model_count = models_.size();
    if (skin_layers_.size() != model_count) skin_layers_.assign(model_count, -2);
    if (instance_meshes_.size() != model_count) instance_meshes_.assign(model_count, -2);
    // Allocated only if a body actually takes the fallback: the crowd's path never touches it.
    std::vector<FlatTriangle> flat;
    bool flat_started = false;
    // The run's own line: how many parts were posed, and by how many different cells. A body that
    // silently went back to one flat light would otherwise look like a shading that works.
    int32_t parts_shaded = 0;
    int64_t lit_cells[64] = {};
    int32_t lit_count = 0;
    // A body whose picture never loaded samples nothing and keeps the flat tint.
    static const MobSkin kNoSkin;
    for (const std::unique_ptr<MobBody>& body : sim.bodies()) {
        // A body the sim spawned carries no model index: this is where the name becomes the
        // file, once, on the first frame it is posed.
        if (body->model_index == MobBody::kModelUnresolved) {
            body->model_index = model_for(body->name);
        }
        if (body->model_index < 0 || body->model_index >= static_cast<int32_t>(models_.size())) {
            continue;
        }
        // The body's own file: a zombie's parts are not the goblin's, and its own PNG is beside
        // it (`src/client/mobs/vk_mobs_skin.*`). An empty skin is the tint-only body.
        const size_t model_index = static_cast<size_t>(body->model_index);
        const VoxelEngine::obj::Model& model = models_[model_index];
        const mob_pose::ModelPose& pose = model_pose_[model_index];
        const MobSkin& skin = model_index < skins_.size() ? skins_[model_index] : kNoSkin;
        // Drawn between the last two ticks, not at the tick: the per-frame interpolation.
        const farlands::Vec3 feet = body->drawn_position();
        // Culled before any work: a body behind the camera or past the fog is not posed at all.
        if (!body_visible(model, feet, eye, planes, draw_distance)) continue;
        // The cell the body's middle is in: the rule for a body's light. The word only changes
        // when the body crosses a cell, so the map is asked on the crossing and not every frame.
        const farlands::Vec3 body_middle{feet.x, feet.y + 0.5f * (model.min.y + model.max.y),
                                         feet.z};
        const int32_t cell[3] = {static_cast<int32_t>(std::floor(body_middle.x)),
                                 static_cast<int32_t>(std::floor(body_middle.y)),
                                 static_cast<int32_t>(std::floor(body_middle.z))};
        if (cell[0] != body->light_cell[0] || cell[1] != body->light_cell[1] ||
            cell[2] != body->light_cell[2]) {
            body->light_cell[0] = cell[0];
            body->light_cell[1] = cell[1];
            body->light_cell[2] = cell[2];
            body->light_word = map == nullptr ? mob_shade::kOpenSkyWord
                                              : mob_shade::light_word_at(*map, body_middle);
        }
        const uint16_t body_word = body->light_word;
        float cell_rgb[3];
        mob_shade::cell_light(body_word, sky_light_intensity_, sky_light_colour_, cell_rgb);
        float cell_light[4];
        mob_shade::cell_light_word(body_word, cell_light);
        // The hit flash: the body's hurt window as a fraction, eased by the sim's own
        // accumulator so the fade runs at the render rate and not at the tick's.
        const float flash = VoxelEngine::mob_hurt::flash_amount(
            body->hurt_window, body->sim.get_accumulator_fraction());
        ++parts_shaded;
        const int64_t cell_key = static_cast<int64_t>(cell[0]) * 1000003 +
                                 static_cast<int64_t>(cell[1]) * 1009 +
                                 static_cast<int64_t>(cell[2]);
        bool seen = false;
        for (int32_t i = 0; i < lit_count; ++i) {
            if (lit_cells[i] == cell_key) {
                seen = true;
                break;
            }
        }
        if (!seen && lit_count < 64) lit_cells[lit_count++] = cell_key;
        // The body's whole pose, once: a matrix a part instead of a sin and a cos a corner.
        mob_pose::Rigid parts[kMobMaxParts];
        int32_t part_count = 0;
        build_part_matrices(*body, pose, feet, parts, part_count);
        // The crowd's path: the rest mesh was uploaded once, so a body is one instance record.
        int32_t mesh_id = -1;
        int32_t layer = -1;
        if (skins != nullptr && skin.loaded && !model_meshes_[model_index].empty()) {
            mesh_id = instance_mesh_for(skins, model_index);
            if (mesh_id >= 0) layer = skin_layer_for(skins, model_index);
        }
        if (mesh_id >= 0 && layer >= 0) {
            float rows[kMobMaxParts][12];
            for (int32_t part = 0; part < part_count; ++part) {
                mob_pose::write_rows(parts[part], rows[part]);
            }
            skins->add_mob_instance(mesh_id, &rows[0][0], part_count, cell_light, layer,
                                    flash);
        } else {
            if (!flat_started) {
                flat_started = true;
                flat.reserve(model_meshes_[model_index].size() / 3);
            }
            pose_flat(flat, model_meshes_[model_index], parts, skin, cell_rgb, eye, flash);
        }
        // A hand this arm carries: the seat is built once a (model, arm, item), and so is its rest
        // mesh, so this frame is one matrix for the whole item rather than a triangle a body
        // (`src/client/mobs/vk_mobs_held.*`). The first "arm" part (`arm`) is the offhand, the
        // second (`arm2`) the main hand.
        for (int32_t part_index = 0; part_index < part_count; ++part_index) {
            const mob_pose::PartInfo& info = pose.parts[static_cast<size_t>(part_index)];
            if (info.kind != mob_pose::PartInfo::Kind::Arm || info.ordinal > 1) continue;
            const int32_t hand_id = info.ordinal == 0 ? body->offhand : body->main_hand;
            if (hand_id <= 0) continue;
            HeldSeat* seat = nullptr;
            for (HeldSeat& cached : held_cache_) {
                if (cached.model_index == model_index && cached.arm_ordinal == info.ordinal &&
                    cached.item_id == hand_id) {
                    seat = &cached;
                    break;
                }
            }
            if (seat == nullptr) {
                held_cache_.push_back(build_held_seat(
                    model.parts[static_cast<size_t>(part_index)], model_index, info.ordinal,
                    hand_id));
                seat = &held_cache_.back();
            }
            if (seat->triangles.empty()) continue;
            const mob_pose::Rigid& arm_matrix = parts[static_cast<size_t>(part_index)];
            // The item rides the crowd's instance stream: its mesh is static and the arm matrix is
            // the only thing that changes, which is the whole cost of a body's held block.
            if (skins != nullptr && seat->hand_layer >= 0) {
                if (register_held_mesh(skins, *seat) >= 0) {
                    float rows[12];
                    mob_pose::write_rows(arm_matrix, rows);
                    skins->add_mob_instance(seat->mesh, rows, 1, cell_light, seat->hand_layer,
                                            flash);
                    continue;
                }
            }
            for (const HeldTriangle& held : seat->triangles) {
                const farlands::Vec3 a = mob_pose::apply(arm_matrix, held.a);
                const farlands::Vec3 b = mob_pose::apply(arm_matrix, held.b);
                const farlands::Vec3 c = mob_pose::apply(arm_matrix, held.c);
                const farlands::Vec3 turned_normal = mob_pose::rotate(arm_matrix, held.normal);
                const float shade =
                    turned_normal.x * turned_normal.x + turned_normal.y * turned_normal.y +
                                turned_normal.z * turned_normal.z >
                            1.0e-12f
                        ? mob_shade::face_shade(turned_normal)
                        : 1.0f;
                // The item is textured by the block array (source 1) when the pass exists, so it
                // needs no order: the pass writes depth. Without a pass it is an overlay mark.
                if (skins != nullptr && seat->hand_layer >= 0) {
                    float colour[3] = {shade, shade, shade};
                    mob_shade::hit_tint(colour, flash);
                    skins->add_triangle(a, b, c, held.uv, colour, seat->hand_layer, 1,
                                        cell_light);
                } else {
                    FlatTriangle triangle;
                    triangle.a = a;
                    triangle.b = b;
                    triangle.c = c;
                    triangle.colour[0] = triangle.colour[1] = triangle.colour[2] = shade;
                    mob_shade::hit_tint(triangle.colour, flash);
                    const farlands::Vec3 middle{(a.x + b.x + c.x) / 3.0f,
                                                (a.y + b.y + c.y) / 3.0f,
                                                (a.z + b.z + c.z) / 3.0f};
                    const farlands::Vec3 to_mid = sub(middle, eye);
                    triangle.depth = to_mid.x * to_mid.x + to_mid.y * to_mid.y +
                                     to_mid.z * to_mid.z;
                    flat.push_back(triangle);
                }
            }
        }
        // The offhand torch's flame and the light it throws are its own rows; the held
        // item itself is the seated mesh drawn with the arm above, not a mark beside it.
    }
    // One line a run: the parts were lit by the body's own cell, and by this many of them. Said
    // by the first frame that had a body in it, because the line is about the rule, not the frame.
    if (!shade_reported_ && parts_shaded > 0) {
        shade_reported_ = true;
        std::printf("[v1] mobs: one cell light a body + face shade (%d bodies, %d cells)\n",
                    parts_shaded, lit_count);
        std::fflush(stdout);
    }
    // Far first for the flat triangles: the overlay's pipeline tests the world's depth but writes
    // none of its own, so the order here is what decides which part covers which.
    std::sort(flat.begin(), flat.end(),
              [](const FlatTriangle& left, const FlatTriangle& right) {
                  return left.depth > right.depth;
              });
    for (const FlatTriangle& triangle : flat) {
        overlay.add_triangle(triangle.a, triangle.b, triangle.c, triangle.colour);
    }
}

} // namespace detail
} // namespace vk1
