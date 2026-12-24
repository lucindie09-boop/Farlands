#ifndef FARLANDS_UI_BLOCK_MAKER_PAGE_HPP
#define FARLANDS_UI_BLOCK_MAKER_PAGE_HPP

// -----------------------------------------------------------------------------
// The block maker's page, as data: its rows, what a click on one answers, and the gallery's
// grid. No window and no viewport.
//
// The game's maker (`src/godot_bindings/settings_menu_maker.cpp`, `_blocks.cpp`,
// `_callbacks.cpp`) is a settings page with a gallery of every block along the top and, under
// it, the preview cube and its rows: the painting tool (draw, fill, box), the colour wheel, the
// noise slider, the texel grid's switch, undo, save and load. A gallery tile picks the block the
// page then paints; the rows act on the preview the page owns.
//
// V1 draws the page from this table (`src/client/makers/vk_block_tools.cpp` draws the gallery's cubes and
// prints what a click answers), so a row and its answer can be pinned by a test without a menu.
// What the port does not have: the painting itself. The preview's texels are the block's atlas
// layer, which V1 draws and does not edit, so save and load answer `kSave` and `kLoad` and the
// adapter says there is no painter behind them yet.
// -----------------------------------------------------------------------------

#include <cmath>
#include <cstdint>
#include <cstring>

namespace farlands::ui::block_maker {

// The kinds of row the page has. The gallery is not a row: it is the grid above them, and it is
// named here so a caller walks one list.
enum class Kind : std::uint8_t {
    kTool,
    kColour,
    kNoise,
    kUvOverlay,
    kUndo,
    kSave,
    kLoad,
};

struct Row {
    const char* key;
    const char* label;
    Kind kind;
    // Sliders and toggles only: the range, the step, and what the page opens with. The three
    // actions carry zeros.
    double min;
    double max;
    double step;
    double value;
};

// Every row the page draws, in the order it draws them.
inline constexpr int32_t kRowCount = 7;

[[nodiscard]] inline const Row* rows() {
    // A function-local static: the table is built once, and a caller's pointer stays valid.
    static const Row table[kRowCount] = {
        {"maker_tool", "Tool", Kind::kTool, 0.0, 2.0, 1.0, 0.0},
        {"maker_colour", "Colour", Kind::kColour, 0.0, 0.0, 0.0, 0.0},
        {"maker_noise", "Noise", Kind::kNoise, 0.0, 100.0, 1.0, 0.0},
        {"maker_uv", "Show grid", Kind::kUvOverlay, 0.0, 1.0, 1.0, 1.0},
        {"maker_undo", "Undo", Kind::kUndo, 0.0, 0.0, 0.0, 0.0},
        {"maker_save", "Save", Kind::kSave, 0.0, 0.0, 0.0, 0.0},
        {"maker_load", "Load", Kind::kLoad, 0.0, 0.0, 0.0, 0.0},
    };
    return table;
}

// One row by its key, or null. The page's rows are addressed by key everywhere else in the
// settings code, so a key that is not in the table is a caller's mistake and not a page.
[[nodiscard]] inline const Row* row_for(const char* key) {
    if (key == nullptr) return nullptr;
    const Row* table = rows();
    for (int32_t i = 0; i < kRowCount; ++i) {
        if (std::strcmp(table[i].key, key) == 0) return &table[i];
    }
    return nullptr;
}

// What a click on a row answers. A gallery tile is `kPickBlock`; the rows answer their own kind.
enum class Answer : std::uint8_t {
    kNone,
    kPickBlock,
    kSetTool,
    kSetColour,
    kSetNoise,
    kToggleGrid,
    kUndo,
    kSave,
    kLoad,
};

[[nodiscard]] inline Answer answer_for(const char* key) {
    const Row* row = row_for(key);
    if (row == nullptr) return Answer::kNone;
    switch (row->kind) {
        case Kind::kTool:
            return Answer::kSetTool;
        case Kind::kColour:
            return Answer::kSetColour;
        case Kind::kNoise:
            return Answer::kSetNoise;
        case Kind::kUvOverlay:
            return Answer::kToggleGrid;
        case Kind::kUndo:
            return Answer::kUndo;
        case Kind::kSave:
            return Answer::kSave;
        case Kind::kLoad:
            return Answer::kLoad;
    }
    return Answer::kNone;
}

// The tool a value names: 0 draw, 1 fill, 2 box, rounded to the row's step and held inside its
// own range, which is what a slider does before the page reads it.
[[nodiscard]] inline const char* tool_name(double value) {
    const double clamped = value < 0.0 ? 0.0 : (value > 2.0 ? 2.0 : value);
    const int32_t index = static_cast<int32_t>(std::lround(clamped));
    if (index == 1) return "fill";
    if (index == 2) return "box";
    return "draw";
}

// The gallery's columns: as many 24-unit tiles with a 4-unit gap as the page's body holds, and
// never zero, because a page narrower than one tile still shows one column.
[[nodiscard]] inline int32_t gallery_columns(int32_t width, int32_t tile = 24, int32_t gap = 4) {
    if (tile <= 0) return 1;
    const int32_t stride = tile + gap;
    if (stride <= 0) return 1;
    const int32_t columns = width / stride;
    return columns < 1 ? 1 : columns;
}

}  // namespace farlands::ui::block_maker

#endif  // FARLANDS_UI_BLOCK_MAKER_PAGE_HPP
