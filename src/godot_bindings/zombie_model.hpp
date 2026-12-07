#ifndef FARLANDS_GODOT_BINDINGS_ZOMBIE_MODEL_HPP
#define FARLANDS_GODOT_BINDINGS_ZOMBIE_MODEL_HPP

#include "godot_bindings/goblin_model.hpp"

// The zombie's body: the goblin's rig, clips, walk blend and batch, wearing the zombie's
// own picture and its own six boxes. Replaces scripts/zombie_model.gd.
//
// Nothing here is a second model: a mob's model is the split of its source mesh into the
// six parts the player's clips turn, and a mob whose export was authored with the same six
// parts changes only the two things that are actually its own -- which surfaces are which
// part, and which picture they wear. The mesh itself (assets/models/zombie.obj) is handed
// over by the spawn tool, so this file states no path to it.
//
// Its export is ONE mesh of six surfaces, in order: leg, leg, torso, arm, arm, head. So the
// head is a box of its own here, and its joint is that box's (the neck); nothing rides on
// it -- no ears, chin or nose to average in.
class ZombieModel : public GoblinModel {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) — GDCLASS macro generates operator=
    GDCLASS(ZombieModel, GoblinModel)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    ZombieModel() = default;

    static void _bind_methods();

protected:
    [[nodiscard]] godot::Ref<godot::Texture2D> skin_texture() const override;
    [[nodiscard]] std::vector<GoblinPart> body_parts() const override;
};

#endif // FARLANDS_GODOT_BINDINGS_ZOMBIE_MODEL_HPP
