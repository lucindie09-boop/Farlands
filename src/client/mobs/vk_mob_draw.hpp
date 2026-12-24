#ifndef FARLANDS_VK_MOB_DRAW_HPP
#define FARLANDS_VK_MOB_DRAW_HPP

// -----------------------------------------------------------------------------
// V1's mob DRAWING: the models, the poses, the held items and the skin pass --
// and nothing that decides where a body walks. This is the other half of what
// was `Mobs`: it reads `MobSim`'s bodies (`vk_mob_sim.hpp`) and turns them into
// triangles. It owns every .obj it has parsed, every rest mesh, every skin
// layer and every seated held item; the simulation owns none of them.
// -----------------------------------------------------------------------------

#include "core/base_types.hpp"
#include "core/frustum_planes.hpp"
#include "core/obj_model.hpp"
#include "src/client/mobs/vk_mob_body.hpp"
#include "src/client/mobs/vk_mob_mesh.hpp"
#include "src/client/mobs/vk_mobs_held.hpp"
#include "src/client/mobs/vk_mobs_pose.hpp"
#include "src/client/mobs/vk_mobs_skin.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace vk1 {

class Overlay;
class SkinPass;

namespace detail {

class MobSim;
struct Camera;

class MobDraw {
public:
    // Reads `assets/models/Goblin.obj` and the PNG beside it, so the first body has its
    // parts before it is asked for. Other names read their own file on the way in
    // (`model_for`). False with a printed reason when the file is missing or does not
    // parse; a body whose model never loaded draws nothing and says so once.
    bool load();

    // The frame's sky terms -- the daylight factor and the tint the terrain multiplies its
    // sky channel by -- so a body's cells are lit by the same sky as the ground it stands on.
    // A run that never calls this keeps full daylight and white.
    void set_sky_light(float intensity, const float colour[3]);

    // Every body's parts as geometry in world space. A body whose model loaded is one instanced
    // draw: its rest mesh was uploaded once and this frame's part matrices go to the skin pass.
    // A run with no skin pass, or a body whose mesh did not register, keeps the posed flat
    // triangles on the overlay. `planes` culls the bodies wholly outside the view and
    // `draw_distance` (0 = no limit) drops the ones past the fog. Call before the overlay's draw.
    void draw_parts(const MobSim& sim, Overlay& overlay, SkinPass* skins,
                    const farlands::Vec3& eye, const farlands::frustum::Planes* planes,
                    float draw_distance);

    // What the model came out as, for the run's own line: a body whose file lost its parts would
    // otherwise look like a thin thing nobody could see.
    [[nodiscard]] size_t part_count() const { return model_.parts.size(); }
    [[nodiscard]] size_t triangle_count() const { return model_.triangle_count(); }
    // The goblin's parsed model, for the sim's rig report (`print_summary`): null-safe
    // because a run with no draw side has no parts to measure.
    [[nodiscard]] const VoxelEngine::obj::Model* goblin_model() const {
        return model_loaded_ ? &model_ : nullptr;
    }

private:
    // The model for a mob's name, read once and kept (`src/client/mobs/vk_mobs_model.cpp`). -1 with a
    // printed reason when the tree has no file for it. Called lazily by `draw_parts` for a
    // body whose `model_index` is still `MobBody::kModelUnresolved`.
    int32_t model_for(const std::string& name);
    // One model and the PNG beside it, in the order they were read: the name, the picture and the
    // run's line about both (`src/client/mobs/vk_mobs_model.cpp`).
    void push_model(const std::string& model_path, const std::string& name,
                    const VoxelEngine::obj::Model& model);
    // One body's pose as a rigid transform a part (`vk_mobs_pose.cpp`): the walk's swing, the
    // idle clip, the head's look and the body's facing, in the order the per-vertex path used.
    // The part table is the model's, so a limb's kind, joint and shoulder are not re-derived from
    // its name every frame.
    void build_part_matrices(const MobBody& body, const mob_pose::ModelPose& pose,
                             const farlands::Vec3& feet, mob_pose::Rigid* out,
                             int32_t& count) const;
    // The skin pass's mesh id for a model, registered on first use: -2 not asked, -1 refused.
    [[nodiscard]] int32_t instance_mesh_for(SkinPass* skins, size_t model_index) const;
    // The skin atlas layer for a model, registered on first use: -2 not asked, -1 refused.
    [[nodiscard]] int32_t skin_layer_for(SkinPass* skins, size_t model_index) const;

    VoxelEngine::obj::Model model_;
    // The skin array layer of each loaded model, -2 until asked and -1 when the picture did not
    // load. `draw_parts` is const; registering a layer is a startup cost, not a per-frame one.
    mutable std::vector<int32_t> skin_layers_;
    // One model a name, in the order they were read; a body draws `models_[model_index]` and
    // samples `skins_[model_index]` when that picture loaded.
    std::vector<VoxelEngine::obj::Model> models_;
    // The rest-pose vertex list of each model, in the same order: the instanced draw uploads it
    // once, and the flat CPU fallback poses the same list (so the two cannot drift).
    std::vector<std::vector<MobVertex>> model_meshes_;
    // What each part of each model IS (kind, joint, shoulder, tint), decided when the file was
    // read: the pose reads this instead of comparing names a part a body a frame.
    std::vector<mob_pose::ModelPose> model_pose_;
    // The seated held-item triangles, one entry a (model, arm, item) seen: an item's mesh, seat
    // and grip are the same every frame, so they are built once and only re-posed (`vk_mobs_held.*`).
    mutable std::vector<HeldSeat> held_cache_;
    std::vector<MobSkin> skins_;
    // The skin pass's mesh id per model, -2 until asked and -1 when the pass refused one.
    mutable std::vector<int32_t> instance_meshes_;
    std::vector<std::string> model_names_;
    bool model_loaded_ = false;
    // One line a run about how the bodies are shaded, said by the first draw that had parts.
    mutable bool shade_reported_ = false;
    // The frame's sky, as `set_sky_light` was last given it. Full daylight, white, until then.
    float sky_light_intensity_ = 1.0f;
    float sky_light_colour_[3] = {1.0f, 1.0f, 1.0f};
};

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_MOB_DRAW_HPP
