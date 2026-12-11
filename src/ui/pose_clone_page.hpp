#ifndef FARLANDS_UI_POSE_CLONE_PAGE_HPP
#define FARLANDS_UI_POSE_CLONE_PAGE_HPP

// -----------------------------------------------------------------------------
// The pose clone tool's own rows, as data.
//
// The game's half is `pose_clone_debug.cpp`: K puts a frozen clone of the player model on the
// aimed block (and takes it away again), P asks the planner for a route from the clone to the
// player and clears it when one is already up, and L switches the overlay between the raw grid
// and the string-pulled waypoints. The clone is frozen on purpose -- `skip_head_look` stops the
// body's clip player -- so the pose it was spawned with is the pose the markers are read against.
//
// V1's clone is the box rig, not `player.glb`, so the page says so: the markers sit on the rig's
// own joints (`render/pose_marker.hpp`), and the route comes from the same planner the crowd
// walks (`vk_mob_route.hpp`).
// -----------------------------------------------------------------------------

#include <cstdint>

namespace farlands::ui::pose_clone {

// One row of the tool's page. `key` is the action's own name, `label` what the page draws, and
// `answer` what a press says, which is the same sentence the chat would print.
struct Entry {
    const char* key;
    const char* label;
    const char* answer;
};

inline constexpr Entry kEntries[] = {
    {"pose_clone_spawn", "Spawn Clone", "Pose clone spawned at the aimed block"},
    {"pose_clone_path", "Plan Path", "Planning a route from the clone to the player"},
    {"pose_clone_path_toggle", "Raw Grid / Waypoints", "The overlay draws the other point set"},
    {"pose_clone_clear", "Clear Path", "Pose clone removed"},
};
inline constexpr int32_t kEntryCount = static_cast<int32_t>(sizeof(kEntries) / sizeof(kEntries[0]));

// The two keys the game binds, under the game's own action names.
inline constexpr const char* kSpawnAction = "pose_clone";
inline constexpr const char* kPathAction = "pose_clone_path";
inline constexpr const char* kPathToggleAction = "pose_clone_path_toggle";

// The clone is frozen: no head look, no walk, no swing. A page that said otherwise would promise
// a moving clone the tool does not make.
inline constexpr bool kFrozen = true;

// The row a key names, or null when the page has no such row.
[[nodiscard]] inline const Entry* find(const char* key) {
    if (key == nullptr) return nullptr;
    for (int32_t i = 0; i < kEntryCount; ++i) {
        const char* a = kEntries[i].key;
        const char* b = key;
        while (*a != '\0' && *a == *b) {
            ++a;
            ++b;
        }
        if (*a == '\0' && *b == '\0') return &kEntries[i];
    }
    return nullptr;
}

}  // namespace farlands::ui::pose_clone

#endif  // FARLANDS_UI_POSE_CLONE_PAGE_HPP
