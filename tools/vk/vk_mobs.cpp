// V1's mob bodies: see vk_mobs.hpp. The data is the game's, the movement is the game's, the pace
// is the game's rule, the parts are the game's model; only the wish and the tint are V1's.

#include "tools/vk/vk_mobs.hpp"

#include "tools/vk/vk_mob_files.hpp"

#include "core/mob_equipment.hpp"
#include "core/mob_loot.hpp"

#include "core/block_types.hpp"
#include "core/item_registry.hpp"
#include "core/loot_table.hpp"
#include "core/mob_behavior.hpp"
#include "core/mob_jump.hpp"
#include "core/mob_pace.hpp"
#include "core/mob_stroll.hpp"
#include "core/mob_swim.hpp"
#include "engine/collision_resolver.hpp"
#include "engine/player_damage.hpp"
#include "tools/vk/vk_scene.hpp"
#include "tools/vk/vk_items.hpp"
#include "tools/vk/vk_mobs_shade.hpp"
#include "tools/vk/vk_overlay.hpp"
#include "tools/vk/vk_player.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>

namespace vk1 {
namespace detail {
namespace {

using mob_files::read_text;

// The body's light is the light of the CELL each part stands in, through the game's own rule -- the
// packed word, the mesher's brightness curve and the face table. Those three steps live in
// `tools/vk/vk_mobs_shade.hpp`, beside the file that uses them.

// The skin the parts are tinted with, before the light. `Goblin.png` is a greenish brown.
constexpr float kSkin[3] = {0.62f, 0.58f, 0.42f};

// Radians to degrees, for the rig's own line: a reader checks 80 and 57, not 1.396 and 0.995.
farlands::Vec3 cross(const farlands::Vec3& a, const farlands::Vec3& b) {
    return farlands::Vec3{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

farlands::Vec3 sub(const farlands::Vec3& a, const farlands::Vec3& b) {
    return farlands::Vec3{a.x - b.x, a.y - b.y, a.z - b.z};
}

} // namespace

bool Mobs::load() {
    if (loaded_) return true;
    // The kit's names are items: `data/items.json` through the game's own registry, so
    // `torch` resolves to the item the game's mobs carry.
    const std::string items_text = read_text("data/items.json");
    if (!items_text.empty()) {
        std::string items_error;
        if (!VoxelEngine::ItemRegistry::get_instance().load_from_json(items_text, &items_error)) {
            std::printf("[v1] mob: data/items.json did not load: %s\n", items_error.c_str());
        }
    }
    const std::string mobs_text = read_text("data/mobs.json");
    const std::string behaviors_text = read_text("data/behaviors.json");
    if (mobs_text.empty()) {
        std::printf("[v1] mob: data/mobs.json not found, no body to walk\n");
        std::fflush(stdout);
        return false;
    }
    std::string error;
    if (!VoxelEngine::load_mob_config(mobs_text, behaviors_text, &error)) {
        std::printf("[v1] mob: data/mobs.json and data/behaviors.json did not load: %s\n",
                    error.c_str());
        std::fflush(stdout);
        return false;
    }
    // The loot tables, so a death has something to roll: the game's file, the game's parser.
    const std::string loot_text = read_text("data/loot_tables.json");
    if (loot_text.empty() ||
        !VoxelEngine::LootRegistry::get_instance().load_from_json(loot_text, &error)) {
        std::printf("[v1] mob: data/loot_tables.json did not load (%s), a death leaves nothing\n",
                    error.c_str());
    }
    loaded_ = true;
    std::printf("[v1] mob: %d mobs, %d behaviour profiles, from the game's own two-file load\n",
                static_cast<int>(VoxelEngine::MobRegistry::get_instance().mob_count()),
                static_cast<int>(
                    VoxelEngine::BehaviorRegistry::get_instance().active().profile_count()));

    // The body itself, from the file the game imports. Its parts are drawn by `draw_parts`; the
    // print is the number that says the reader found them.
    const std::string obj_text = read_text("assets/models/Goblin.obj");
    if (obj_text.empty()) {
        std::printf("[v1] mob: assets/models/Goblin.obj not found, no parts to draw\n");
        std::fflush(stdout);
        return false;
    }
    if (!VoxelEngine::obj::parse(obj_text, model_, &error)) {
        std::printf("[v1] mob: Goblin.obj did not parse: %s\n", error.c_str());
        std::fflush(stdout);
        return false;
    }
    model_loaded_ = true;
    // The goblin's file is the one `load` reads; a second name reads its own on the way in.
    push_model("assets/models/Goblin.obj", "goblin", model_);
    std::printf("[v1] mob: Goblin.obj -- %d parts, %d triangles, bounds "
                "x %.2f..%.2f, y %.2f..%.2f, z %.2f..%.2f, %.3f blocks tall\n",
                static_cast<int>(model_.parts.size()), static_cast<int>(model_.triangle_count()),
                static_cast<double>(model_.min.x), static_cast<double>(model_.max.x),
                static_cast<double>(model_.min.y), static_cast<double>(model_.max.y),
                static_cast<double>(model_.min.z), static_cast<double>(model_.max.z),
                static_cast<double>(model_.height()));
    std::fflush(stdout);
    return true;
}


bool Mobs::spawn_at(const std::string& name, const farlands::Vec3& feet) {
    if (!load()) return false;
    if (!model_loaded_) {
        std::printf("[v1] mob: no model loaded, %s cannot be placed\n", name.c_str());
        std::fflush(stdout);
        return false;
    }
    const VoxelEngine::MobAttributes* attributes =
        VoxelEngine::MobRegistry::get_instance().find(name);
    if (attributes == nullptr) {
        std::printf("[v1] mob: no entry '%s' in data/mobs.json\n", name.c_str());
        std::fflush(stdout);
        return false;
    }
    auto body = std::make_unique<Body>();
    body->name = name;
    body->attributes = attributes;
    body->spawn = feet;
    body->sim.reset(feet);
    body->model_index = model_for(name);
    if (body->model_index < 0) return false;
    roll_kit(*body);
    body->fight.health = attributes->health;
    // The mob's own numbers, the same knobs the first body sets: a body that turns up on its own
    // is the body the file describes, not a second kind.
    body->sim.set_body_height(attributes->height);
    body->sim.set_safe_fall_distance(attributes->safe_fall_distance);
    body->sim.set_fall_damage_multiplier(attributes->fall_damage_multiplier);
    body->sim.set_knockback_resistance(attributes->knockback_resistance);
    std::printf("[v1] mob: %s turns up at %.2f,%.2f,%.2f, health %.1f\n", name.c_str(),
                static_cast<double>(feet.x), static_cast<double>(feet.y),
                static_cast<double>(feet.z), static_cast<double>(attributes->health));
    std::fflush(stdout);
    bodies_.push_back(std::move(body));
    return true;
}

farlands::Vec3 Mobs::first_body_feet() const {
    for (const std::unique_ptr<Body>& body : bodies_) {
        if (!body->dead) return body->sim.get_position();
    }
    return farlands::Vec3{0.0f, 0.0f, 0.0f};
}

farlands::Vec3 Mobs::body_feet(int32_t index) const {
    int32_t seen = 0;
    for (const std::unique_ptr<Body>& body : bodies_) {
        if (body->dead) continue;
        if (seen == index) return body->sim.get_position();
        ++seen;
    }
    return farlands::Vec3{0.0f, 0.0f, 0.0f};
}

int32_t Mobs::carried_lights(const farlands::Vec3& eye, VoxelEngine::EntityLight* out,
                             int32_t capacity) const {
    if (out == nullptr || capacity <= 0) return 0;
    // Nearest first: the shader's array is the four closest, so a crowd's far torches fall off
    // rather than the near ones.
    struct Found {
        VoxelEngine::EntityLight light;
        float distance = 0.0f;
    };
    Found found[VoxelEngine::kMaxEntityLights];
    int32_t count = 0;
    for (const std::unique_ptr<Body>& body : bodies_) {
        if (body->dead || body->offhand <= 0) continue;
        const farlands::Vec3 at = body->sim.get_position();
        Found candidate;
        candidate.light = VoxelEngine::pack_entity_light(at.x, at.y + 1.0f, at.z, 14, 1.0f, 0.86f,
                                                         0.55f);
        const float dx = at.x - eye.x;
        const float dy = at.y + 1.0f - eye.y;
        const float dz = at.z - eye.z;
        candidate.distance = dx * dx + dy * dy + dz * dz;
        // Insert in order, dropping the farthest once the array is full.
        int32_t slot = count < VoxelEngine::kMaxEntityLights ? count : VoxelEngine::kMaxEntityLights - 1;
        if (count == VoxelEngine::kMaxEntityLights && candidate.distance >= found[slot].distance) {
            continue;
        }
        while (slot > 0 && found[slot - 1].distance > candidate.distance) {
            found[slot] = found[slot - 1];
            --slot;
        }
        found[slot] = candidate;
        if (count < VoxelEngine::kMaxEntityLights) ++count;
    }
    const int32_t written = count < capacity ? count : capacity;
    for (int32_t i = 0; i < written; ++i) out[i] = found[i].light;
    return written;
}

bool Mobs::kill_first(ItemDrops& drops) {
    for (const std::unique_ptr<Body>& body : bodies_) {
        if (body->dead) continue;
        body->fight.health = 0.0f;
        body->fight.dead = true;
        finish_death(*body, drops);
        return true;
    }
    return false;
}

int32_t Mobs::alive_count() const {
    int32_t alive = 0;
    for (const std::unique_ptr<Body>& body : bodies_) {
        if (!body->dead) ++alive;
    }
    return alive;
}

void Mobs::roll_kit(Body& body) {
    const VoxelEngine::MobAttributes& attributes = *body.attributes;
    if (attributes.offhand_item.empty()) return;
    // The item's id: a block first, then an item, the game's own order (`core/crafting.cpp`).
    int32_t id = VoxelEngine::BlockRegistry::get_instance().get_block_id_by_name(
        attributes.offhand_item.c_str());
    if (id == static_cast<int32_t>(VoxelEngine::BlockIDs::AIR)) {
        id = VoxelEngine::ItemRegistry::get_instance().get_item_id_by_name(
            attributes.offhand_item.c_str());
    }
    if (id <= 0) {
        std::printf("[v1] mob: %s names an offhand '%s' nothing knows\n", body.name.c_str(),
                    attributes.offhand_item.c_str());
        std::fflush(stdout);
        return;
    }
    const bool forced = forced_offhand_roll_ >= 0.0f;
    const double roll = forced ? static_cast<double>(forced_offhand_roll_)
                               : std::uniform_real_distribution<double>(0.0, 1.0)(rng_);
    body.offhand = VoxelEngine::mob_equipment::roll(id, attributes.offhand_chance, roll).offhand;
    body.kit_reported = true;
    // The dice line either way: a run with an empty hand is a roll that lost, not a mob with no
    // entry, and a screenshot cannot tell those apart.
    std::printf("[v1] mob: %s offhand roll %.3f%s of %.2f for %s -- %s\n", body.name.c_str(), roll,
                forced ? " (forced)" : "",
                static_cast<double>(attributes.offhand_chance), attributes.offhand_item.c_str(),
                body.offhand > 0 ? "carries it" : "empty hand");
    std::fflush(stdout);
}

void Mobs::set_sky_light(float intensity, const float colour[3]) {
    // The runner's own sky: the daylight factor the terrain multiplies its sky channel by, and the
    // tint it adds. Clamped here because a body's colour has nowhere to go past 1.0 anyway.
    sky_light_intensity_ = std::clamp(intensity, 0.0f, 1.0f);
    for (int channel = 0; channel < 3; ++channel) {
        sky_light_colour_[channel] =
            std::clamp(colour != nullptr ? colour[channel] : 1.0f, 0.0f, 1.0f);
    }
}

void Mobs::draw_parts(Overlay& overlay, const farlands::Vec3& eye) const {
    if (bodies_.empty() || models_.empty()) return;
    struct Triangle {
        farlands::Vec3 a;
        farlands::Vec3 b;
        farlands::Vec3 c;
        float colour[3];
        float depth;
    };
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
        const farlands::Vec3 feet = body->sim.get_position();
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
            // part with the model's own uv takes the picture's colour under this shade.
            // A torch in the offhand lights the carrier's own faces (`vk_mobs_crowd.cpp`); the
            // pool it would throw on the ground is the part V1's chunk shader cannot take.
            const float tint = (0.86f + 0.14f * static_cast<float>(part_index % 3)) *
                               (1.0f + body->carried_light * 0.6f);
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
    // Far first: the overlay's pipeline tests the world's depth but writes none of its own, so the
    // order here is what decides which part of the body covers which.
    std::sort(triangles.begin(), triangles.end(),
              [](const Triangle& left, const Triangle& right) { return left.depth > right.depth; });
    for (const Triangle& triangle : triangles) {
        overlay.add_triangle(triangle.a, triangle.b, triangle.c, triangle.colour);
    }
}

} // namespace detail
} // namespace vk1
