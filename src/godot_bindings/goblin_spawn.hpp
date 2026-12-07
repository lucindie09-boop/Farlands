#ifndef FARLANDS_GODOT_BINDINGS_GOBLIN_SPAWN_HPP
#define FARLANDS_GODOT_BINDINGS_GOBLIN_SPAWN_HPP

#include <godot_cpp/classes/mesh.hpp>
#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/ref.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/string.hpp>
#include <godot_cpp/variant/vector3.hpp>

#include <cstdint>
#include <string>
#include <unordered_map>

// Debug tool: the pause menu's Tools page has a "Spawn Goblin" and a "Spawn Zombie" button,
// and G spawns a goblin -- either way it puts the mob's own mesh on the block the player is
// looking at.
//
// A mob is an ENTITY, not scenery: the body is the native `Goblin` node -- moved by the
// PLAYER's own movement simulation (`ChunkManager.make_mob_body`), with the health its
// data/mobs.json entry states -- standing in the `pose_clone` group, which is the group
// PlayerController punches. Left-clicking one knocks it back with the base 0.4 and the sprint
// bonus through the sim's own hurt window, and takes a half-heart, so it tumbles down a hill or
// off a ledge and dies on the twelfth hit instead of standing there. Nothing here builds the
// movement: the entity hands the world its wish direction and the world moves it.
//
// What makes one mob another is DATA, not a second build path: the body is told which entry in
// data/mobs.json it is (its attributes, its behaviour profile and its loot table all read that
// one name), and this tool hands it the mesh, model class, body offset and groups that entry's
// model needs. The table in `goblin_spawn.cpp` is the whole of the difference between a goblin
// and a zombie.
//
// The model is a child of that body, and it is a BODY of its own: the mob's model class extends
// the player's own body -- the walk blend tree, the idle added over it, the lit per-cell
// material (the native PlayerModel) -- and splits its mesh into the six parts the clips turn.
// The objs are Blockbench's own exports in blocks already (the goblin 1.44 tall, the zombie
// 2.0, feet on y = 0), so nothing is scaled: only the body's own centre is shifted onto the
// body's origin, and it is turned to face the player who spawned it.
//
// The lighting is that body's, not this tool's, so a mob in a cave is dark, one under the open
// sky is lit and one beside a torch is warm -- the same light the player's body and the dropped
// items are drawn with, re-read every frame so a knocked-back mob is lit where it lands.
//
// Ported from scripts/goblin_spawn.gd. ToolLoader makes this tool on first use (registered
// there as "goblin", the first mob it could spawn), so the meshes and their textures are not
// part of the launch. Every entry point keeps the script's name, because the Tools page's
// buttons, the G key, `/summon` and four probes reach them through `Node::call` -- including
// `_make_mob`, which `probes/probe_crowd_pair.gd` calls to put a body back in a freed slot.
class GoblinSpawn : public godot::Node {
    // NOLINTBEGIN(bugprone-unhandled-self-assignment) — GDCLASS macro generates operator=
    GDCLASS(GoblinSpawn, godot::Node)
    // NOLINTEND(bugprone-unhandled-self-assignment)

public:
    // The eye ray's reach, the same 10 blocks block placement uses.
    static constexpr double kReach = 10.0;
    // How far apart `spawn_many` stands its grid, in blocks: a body's own box is about 0.6 wide,
    // so one block is a crowd that is touching without overlapping.
    static constexpr double kSpacing = 1.0;
    // How many rings out `spawn_many` will look for ground: 24 blocks is a crowd the player is
    // standing in the middle of, and a summon that needs more room than that is a summon on a
    // featureless ledge.
    static constexpr int32_t kSummonRings = 24;
    // The band `spawn_many` looks for ground in, around the player's own feet: enough for a
    // slope or a step down, not enough to place a body on a cave floor under the hill.
    static constexpr int32_t kGroundUp = 4;
    static constexpr int32_t kGroundDown = 8;
    // `_ground_y`'s "nothing to stand on": a y no column can have.
    static constexpr int32_t kNoGround = -2147483648;
    // A body already standing within a body's width of a column owns it; a column within this
    // much of the player (in x/z) is the player's own, not a place for a body.
    static constexpr double kOccupiedRadius = 0.75;
    static constexpr double kPlayerRadius = 1.5;
    // Every body joins this group (the name predates the second mob: the punch, the debug HUD,
    // /clearmobs and the spikes logger all read it); the K dummy's group is `pose_clone`, which
    // is what PlayerController punches.
    static constexpr const char* kMobGroup = "goblin";
    static constexpr const char* kPunchableGroup = "pose_clone";
    // The mob whose attributes decide whether the registry is loaded at all: a host that loaded
    // no mobs (a probe's stub world) has neither, and then the name is not evidence against.
    static constexpr const char* kFallbackMob = "goblin";

    GoblinSpawn() = default;
    ~GoblinSpawn() override = default;

    static void _bind_methods();

    // One mob on the block being looked at. The whole entry point: the Tools page's buttons, the
    // G key and `/summon` all ask ToolLoader for the tool by name and then call this.
    void spawn(const godot::String& mob = "goblin");

    // `count` mobs in a block-apart grid around the PLAYER, each stood on its own column's
    // ground. What `/summon goblin 100` calls; answers how many landed.
    int32_t spawn_many(int32_t count, const godot::String& mob = "goblin");

    // The mesh and model class for one mob, read on first use. A mob name this tool does not
    // know is a refusal rather than a goblin: the alternative is a body whose type and whose
    // picture disagree.
    bool _load_mob(const godot::String& mob);
    // The cells of one square ring around the player, in blocks: ring 0 is nobody, ring 1 is the
    // eight around him, and ring n is the `max(|dx|, |dz|) == n` square. Vector2i is the (x, z)
    // offset.
    [[nodiscard]] godot::Array _ring(int32_t ring) const;
    // Whether a mob already stands within a body's width of this column.
    bool _occupied(godot::Node* scene_root, double x, double z);
    // The y of the highest block a body can stand on at this column, searched from `feet_y`
    // down: the first cell that is not air, with two cells of air above it. `kNoGround` where
    // the whole band is air or the column is solid to the top of the band.
    int32_t _ground_y(godot::Node* chunks, double x, double z, double feet_y);
    // One mob body at `at`, facing along `yaw`, with its own model on it. The one place a mob is
    // built: `spawn()` places one on the aimed block, `spawn_many()` places the crowd.
    godot::Node3D* _make_mob(godot::Node* scene_root, const godot::Vector3& at, double yaw,
                             const godot::String& mob);
    // Every mob's face looks down its own -Z, so this is the yaw that maps -Z onto the direction
    // from the spawn cell to the player.
    [[nodiscard]] double _yaw_facing_player(godot::Node* scene_root,
                                            const godot::Vector3& at) const;

    // The spec table as the script's `MOBS` const: mob name -> {model, model_class, offset}.
    // Built on every read rather than held, because a static Dictionary of godot types is a
    // crash at DLL load (AGENTS.md) and the table is two entries.
    [[nodiscard]] godot::Dictionary get_mobs() const;

private:
    // What each mob wears, keyed by its own name under `meshes_`/`model_classes_`. An invalid
    // Ref is a load that failed, which is cached too: the script cached it, and a miss is not
    // worth re-reading the .obj for on every summon.
    std::unordered_map<std::string, godot::Ref<godot::Mesh>> meshes_;
    std::unordered_map<std::string, std::string> model_classes_;
};

#endif // FARLANDS_GODOT_BINDINGS_GOBLIN_SPAWN_HPP
