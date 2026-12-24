#ifndef FARLANDS_RENDER_WAND_GHOST_HPP
#define FARLANDS_RENDER_WAND_GHOST_HPP

// -----------------------------------------------------------------------------
// The wand's ghost as arithmetic: where it stands, how big its outline is, and what a click
// means. No world, no window and no paste.
//
// The game (`src/godot_bindings/wand.cpp`, `wand_ghost.cpp`) anchors the ghost on the cell a
// block would be placed in: `ChunkManager.raycast_from_camera` answers a `place_position`, the
// wand floors it, and `preview_schematic` plans the build there without writing a cell. The
// outline is the plan's own `min` and `max`, with the far corner moved one cell out, so the box
// encloses the cells instead of ending inside the last one. The clicks are the wand item's four
// signals, and the menu owns them while it is open.
//
// V1 draws the ghost as one wire box through `Overlay::add_box_outline`
// (`src/client/makers/vk_block_tools.cpp`) and does not draw the cells: a translucent cube a cell is a
// second pipeline, and the box is what answers "where, and how big". The plan is the schematic
// preview's (`src/client/player/vk_paste.cpp`), which is the same plan `/paste` writes.
// -----------------------------------------------------------------------------

#include <cstdint>

namespace VoxelEngine::wand_ghost {

// A block cell, in whole blocks, which is what the game's `Vector3i` origin holds.
struct Cell {
    int32_t x = 0;
    int32_t y = 0;
    int32_t z = 0;
};

// The cell the ghost stands on: the cell that was hit, moved one step along the hit face's
// normal -- the cell a placed block would fill. The game reads the same cell from the raycast's
// `place_position` and floors it, because a ray answers a point, not a cell.
[[nodiscard]] inline Cell anchor_from_hit(const Cell& hit, int32_t nx, int32_t ny, int32_t nz) {
    return Cell{hit.x + nx, hit.y + ny, hit.z + nz};
}

// The outline's far corner: the plan's own `max`, moved one cell out on every axis. The game's
// box is `min` to `max + 1`, because a box that ended where its cells end would cut the last
// cell in half.
[[nodiscard]] inline Cell outline_max(const Cell& max) {
    return Cell{max.x + 1, max.y + 1, max.z + 1};
}

// The cells a plan covers, for the hint line's own count: `(max - min + 1)` on each axis,
// multiplied. A plan whose corners are the wrong way round has no cells.
[[nodiscard]] inline int32_t cells_of(const Cell& min, const Cell& max) {
    const int32_t dx = max.x - min.x + 1;
    const int32_t dy = max.y - min.y + 1;
    const int32_t dz = max.z - min.z + 1;
    if (dx <= 0 || dy <= 0 || dz <= 0) return 0;
    return dx * dy * dz;
}

// The wand item's four signals, as the buttons that raise them: middle opens the menu, right
// anchors (and moves an anchor that is already there), left places, Escape drops the ghost.
enum class Button : std::uint8_t {
    kMiddle,
    kLeft,
    kRight,
    kEscape,
};

// What a click does. `kAnchor` and `kMove` are one call in the game -- the anchor is planned
// again where the crosshair points -- and they are separate here because the hint line says a
// different thing the first time.
enum class Answer : std::uint8_t {
    kNothing,
    kOpenMenu,
    kAnchor,
    kMove,
    kPlace,
    kCancel,
};

// One click's answer. The menu takes every click while it is open, which is the game's own
// early return, so nothing reaches the world behind it. Left and Escape with no ghost do
// nothing rather than place or cancel something that is not there.
[[nodiscard]] inline Answer answer_for(Button button, bool has_ghost, bool menu_open) {
    if (menu_open) return Answer::kNothing;
    switch (button) {
        case Button::kMiddle:
            return Answer::kOpenMenu;
        case Button::kRight:
            return has_ghost ? Answer::kMove : Answer::kAnchor;
        case Button::kLeft:
            return has_ghost ? Answer::kPlace : Answer::kNothing;
        case Button::kEscape:
            return has_ghost ? Answer::kCancel : Answer::kNothing;
    }
    return Answer::kNothing;
}

}  // namespace VoxelEngine::wand_ghost

#endif  // FARLANDS_RENDER_WAND_GHOST_HPP
