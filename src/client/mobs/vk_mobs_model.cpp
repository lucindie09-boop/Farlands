// The bodies' models and the run's rig line: one OBJ per mob name, and what the walk did to the
// parts. Split out of vk_mobs.cpp when that file reached the line cap, along the responsibility the
// split should follow: vk_mobs.cpp owns the body in the world, this file owns the file each name
// reads and the line a run prints about its walk.

#include "src/client/mobs/vk_mobs.hpp"

#include "engine/mobs/mob_files.hpp"
#include "engine/mobs/mob_head.hpp"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>

namespace vk1 {
namespace detail {

using mob_files::read_text;

namespace {

// What each part is, decided once from its name (`mob_pose::PartInfo`), plus the neck the head
// features turn about. The draw and the pose both read this, so a part called "arm" is compared
// once when the file is read instead of once a part a body a frame.
mob_pose::ModelPose build_model_pose(const VoxelEngine::obj::Model& model) {
    mob_pose::ModelPose pose;
    pose.parts.reserve(model.parts.size());
    pose.neck[0] = 0.0f;
    pose.neck[1] = model.max.y;
    pose.neck[2] = 0.0f;
    int32_t legs = 0;
    int32_t arms = 0;
    for (size_t part_index = 0; part_index < model.parts.size(); ++part_index) {
        const VoxelEngine::obj::Part& part = model.parts[part_index];
        mob_pose::PartInfo info;
        info.joint_y = part.max.y;
        info.joint_z = 0.5f * (part.min.z + part.max.z);
        info.centre_x = 0.5f * (part.min.x + part.max.x);
        info.tint = 0.86f + 0.14f * static_cast<float>(part_index % 3);
        if (part.name == "head") {
            pose.neck[0] = 0.5f * (part.min.x + part.max.x);
            pose.neck[1] = part.min.y;
            pose.neck[2] = 0.5f * (part.min.z + part.max.z);
        }
        if (mob_head::is_head_part(part.name)) {
            info.kind = mob_pose::PartInfo::Kind::Head;
        } else if (part.name == "leg") {
            info.kind = mob_pose::PartInfo::Kind::Leg;
            info.ordinal = legs++;
        } else if (part.name == "arm") {
            info.kind = mob_pose::PartInfo::Kind::Arm;
            info.ordinal = arms++;
            // The idle clip's shoulder: the arm box's top edge on the torso's side, which is the
            // inner one -- the game's own `part_pivot` for an arm.
            const float model_cx = 0.5f * (model.min.x + model.max.x);
            const float part_cx = 0.5f * (part.min.x + part.max.x);
            info.shoulder_x = part_cx < model_cx ? part.max.x : part.min.x;
            info.front_z = part.min.z;
        }
        pose.parts.push_back(info);
    }
    return pose;
}

// The model's triangles as the rest mesh the draw poses (`detail::MobVertex`): each face's
// outward unit normal is fixed here, once, so a limb's turn can carry the shade with it and the
// frame costs a matrix a part instead of a cross product a triangle.
std::vector<detail::MobVertex> rest_mesh(const VoxelEngine::obj::Model& model,
                                         const mob_pose::ModelPose& pose) {
    std::vector<detail::MobVertex> mesh;
    mesh.reserve(model.triangle_count() * 3);
    for (size_t part_index = 0; part_index < model.parts.size(); ++part_index) {
        const VoxelEngine::obj::Part& part = model.parts[part_index];
        const farlands::Vec3 middle{0.5f * (part.min.x + part.max.x),
                                    0.5f * (part.min.y + part.max.y),
                                    0.5f * (part.min.z + part.max.z)};
        const float tint = pose.parts[part_index].tint;
        const bool textured = part.has_uvs();
        // A model with more parts than the shader's array is clamped rather than reading past
        // it; `push_model` says so, because the extra parts would be posed by the wrong matrix.
        const float slot = static_cast<float>(
            part_index < static_cast<size_t>(detail::kMobMaxParts) ? part_index
                                                                  : detail::kMobMaxParts - 1);
        for (size_t i = 0; i + 2 < part.triangles.size(); i += 3) {
            const farlands::Vec3& a = part.triangles[i];
            const farlands::Vec3& b = part.triangles[i + 1];
            const farlands::Vec3& c = part.triangles[i + 2];
            const farlands::Vec3 ab{b.x - a.x, b.y - a.y, b.z - a.z};
            const farlands::Vec3 ac{c.x - a.x, c.y - a.y, c.z - a.z};
            farlands::Vec3 normal{ab.y * ac.z - ab.z * ac.y, ab.z * ac.x - ab.x * ac.z,
                                  ab.x * ac.y - ab.y * ac.x};
            const float length =
                std::sqrt(normal.x * normal.x + normal.y * normal.y + normal.z * normal.z);
            farlands::Vec3 unit{0.0f, 0.0f, 0.0f};
            if (length > 1.0e-6f) {
                unit = farlands::Vec3{normal.x / length, normal.y / length, normal.z / length};
                // The winding is the exporter's business, so the face's direction comes from its
                // own part: a box face points away from the part's middle. Static, so this is
                // decided once here rather than every frame.
                const farlands::Vec3 centre{(a.x + b.x + c.x) / 3.0f, (a.y + b.y + c.y) / 3.0f,
                                            (a.z + b.z + c.z) / 3.0f};
                const float away = unit.x * (centre.x - middle.x) +
                                   unit.y * (centre.y - middle.y) +
                                   unit.z * (centre.z - middle.z);
                if (away < 0.0f) unit = farlands::Vec3{-unit.x, -unit.y, -unit.z};
            }
            for (int corner = 0; corner < 3; ++corner) {
                const farlands::Vec3& point = part.triangles[i + static_cast<size_t>(corner)];
                const farlands::Vec2 uv = textured ? part.uvs[i + static_cast<size_t>(corner)]
                                                    : farlands::Vec2{0.0f, 0.0f};
                detail::MobVertex vertex{};
                vertex.x = point.x;
                vertex.y = point.y;
                vertex.z = point.z;
                vertex.u = uv.x;
                vertex.v = uv.y;
                vertex.nx = unit.x;
                vertex.ny = unit.y;
                vertex.nz = unit.z;
                vertex.tint = tint;
                vertex.part = slot;
                vertex.r = detail::kMobFlatSkin[0];
                vertex.g = detail::kMobFlatSkin[1];
                vertex.b = detail::kMobFlatSkin[2];
                vertex.source = textured ? 0.0f : 2.0f;
                mesh.push_back(vertex);
            }
        }
    }
    return mesh;
}

} // namespace

bool MobDraw::load() {
    // The body itself, from the file the game imports. Its parts are drawn by `draw_parts`; the
    // print is the number that says the reader found them.
    const std::string obj_text = read_text("assets/models/Goblin.obj");
    if (obj_text.empty()) {
        std::printf("[v1] mob: assets/models/Goblin.obj not found, no parts to draw\n");
        std::fflush(stdout);
        return false;
    }
    std::string error;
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

// The model for `name`: `Goblin.obj` and `zombie.obj` are the game's own two files, and a third
// mob is its name as the file case has it. Read once per name and kept, because a spawn of six
// bodies parses the file once. False (`-1`) with one printed reason when the file is missing.
int32_t MobDraw::model_for(const std::string& name) {
    for (size_t i = 0; i < model_names_.size(); ++i) {
        if (model_names_[i] == name) return static_cast<int32_t>(i);
    }
    const std::string flat = name + ".obj";
    std::string capital = flat;
    if (!capital.empty() && capital[0] >= 'a' && capital[0] <= 'z') {
        capital[0] = static_cast<char>(capital[0] - 'a' + 'A');
    }
    for (const std::string& file : {flat, capital}) {
        const std::string text = read_text(("assets/models/" + file).c_str());
        if (text.empty()) continue;
        VoxelEngine::obj::Model model;
        std::string error;
        if (!VoxelEngine::obj::parse(text, model, &error)) {
            std::printf("[v1] mob: %s did not parse: %s\n", file.c_str(), error.c_str());
            std::fflush(stdout);
            return -1;
        }
        std::printf("[v1] mob: %s -- %d parts, %d triangles, %.3f blocks tall\n", file.c_str(),
                    static_cast<int>(model.parts.size()),
                    static_cast<int>(model.triangle_count()),
                    static_cast<double>(model.height()));
        std::fflush(stdout);
        push_model("assets/models/" + file, name, model);
        return static_cast<int32_t>(models_.size()) - 1;
    }
    std::printf("[v1] mob: no model for '%s' (assets/models/%s)\n", name.c_str(), flat.c_str());
    std::fflush(stdout);
    return -1;
}

void MobDraw::push_model(const std::string& model_path, const std::string& name,
                         const VoxelEngine::obj::Model& model) {
    if (model.parts.size() > static_cast<size_t>(detail::kMobMaxParts)) {
        std::printf("[v1] mob: %s has %d parts, more than the %d the pose buffer carries; the "
                    "extra parts take the last slot\n",
                    model_path.c_str(), static_cast<int>(model.parts.size()),
                    detail::kMobMaxParts);
        std::fflush(stdout);
    }
    models_.push_back(model);
    model_pose_.push_back(build_model_pose(model));
    // The zombie's own stance: arms out in front, the game's classic tell. It is the model's,
    // not the behaviour's -- a second mob on zombie.obj would wear it too.
    model_pose_.back().arms_up = name == "zombie";
    // Kicks is the mob's own attribute (`data/mobs.json`): the pose and the fight's roll
    // read the same flag, so a mob that jumps its kick cannot be drawn without it. A name
    // the registry does not know keeps the goblin's own answer, the way it always was.
    const VoxelEngine::MobAttributes* mob =
        VoxelEngine::MobRegistry::get_instance().find(name);
    model_pose_.back().kicks = mob != nullptr ? mob->kicks : name == "goblin";
    model_meshes_.push_back(rest_mesh(model, model_pose_.back()));
    // The picture is read beside the model, in the same call: a body whose PNG went missing says
    // so on the way in rather than turning up flat-shaded with no explanation.
    skins_.push_back(load_mob_skin(model_path, model));
    model_names_.push_back(name);
    print_mob_skin(skins_.back(), model_path);
}


} // namespace detail
} // namespace vk1
