#ifndef FARLANDS_UI_SKIN_MAKER_PAGE_HPP
#define FARLANDS_UI_SKIN_MAKER_PAGE_HPP

// -----------------------------------------------------------------------------
// The skin maker's page, as data: its rows, its swatches, its gallery, and what a click answers.
//
// The game's page (`src/godot_bindings/settings_menu_maker.cpp`, `_gallery.cpp`,
// `settings_menu_palette.cpp`) is a white-or-near-black canvas around a live 3D skin: a colour
// wheel and a hex field, the texel grid's switch, dark mode, undo, save and load, and a gallery
// of the skins in `user://skins` that a tile loads. The palette file re-tints every control when
// dark mode flips, which is why dark mode is the page's one setting.
//
// V1 draws the page from this table (`src/client/makers/vk_skin_tools.cpp`), so a row and its answer can
// be pinned by a test without a menu. Two differences, both stated in the rows: the colour wheel
// is eight fixed swatches, because V1 has no wheel widget, and the paint pass is not there --
// V1 draws the skin's own texels and does not edit them, so save and load answer and the adapter
// says there is no painter behind them.
// -----------------------------------------------------------------------------

#include <cstdint>
#include <cstring>

namespace farlands::ui::skin_maker {

// The kinds of row the page has. The gallery is not a row: it is the grid above them.
enum class Kind : std::uint8_t {
    kColour,
    kGrid,
    kDark,
    kUndo,
    kSave,
    kLoad,
    kExit,
};

struct Row {
    const char* key;
    const char* label;
    Kind kind;
    // The grid and dark mode are switches: 0 or 1, and what the page opens with. The rest carry
    // zeros.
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
        {"skin_colour", "Colour", Kind::kColour, 0.0, 0.0, 0.0, 0.0},
        {"skin_grid", "Show grid", Kind::kGrid, 0.0, 1.0, 1.0, 1.0},
        {"skin_dark", "Dark mode", Kind::kDark, 0.0, 1.0, 1.0, 0.0},
        {"skin_undo", "Undo", Kind::kUndo, 0.0, 0.0, 0.0, 0.0},
        {"skin_save", "Save", Kind::kSave, 0.0, 0.0, 0.0, 0.0},
        {"skin_load", "Load", Kind::kLoad, 0.0, 0.0, 0.0, 0.0},
        {"skin_exit", "Done", Kind::kExit, 0.0, 0.0, 0.0, 0.0},
    };
    return table;
}

// One row by its key, or null. The page's rows are addressed by key everywhere else in the
// settings code, so a key that is not in the table is a caller's mistake.
[[nodiscard]] inline const Row* row_for(const char* key) {
    if (key == nullptr) return nullptr;
    const Row* table = rows();
    for (int32_t i = 0; i < kRowCount; ++i) {
        if (std::strcmp(table[i].key, key) == 0) return &table[i];
    }
    return nullptr;
}

// What a click on a row answers. A gallery tile is `kPickSkin`; the rows answer their own kind.
enum class Answer : std::uint8_t {
    kNone,
    kPickSkin,
    kSetColour,
    kToggleGrid,
    kToggleDark,
    kUndo,
    kSave,
    kLoad,
    kExit,
};

[[nodiscard]] inline Answer answer_for(const char* key) {
    const Row* row = row_for(key);
    if (row == nullptr) return Answer::kNone;
    switch (row->kind) {
        case Kind::kColour:
            return Answer::kSetColour;
        case Kind::kGrid:
            return Answer::kToggleGrid;
        case Kind::kDark:
            return Answer::kToggleDark;
        case Kind::kUndo:
            return Answer::kUndo;
        case Kind::kSave:
            return Answer::kSave;
        case Kind::kLoad:
            return Answer::kLoad;
        case Kind::kExit:
            return Answer::kExit;
    }
    return Answer::kNone;
}

// One swatch of the picker. The game's wheel is every colour; V1 offers these eight, which are
// the skin palette's own four plus the four a painter reaches for first.
struct Swatch {
    const char* name;
    std::uint8_t r;
    std::uint8_t g;
    std::uint8_t b;
};

inline constexpr int32_t kSwatchCount = 8;

[[nodiscard]] inline const Swatch* swatches() {
    static const Swatch table[kSwatchCount] = {
        {"white", 255, 255, 255}, {"black", 0, 0, 0},
        {"skin", 188, 152, 120},  {"hair", 64, 44, 32},
        {"shirt", 92, 132, 188},  {"trousers", 64, 72, 96},
        {"red", 196, 64, 56},     {"green", 88, 152, 72},
    };
    return table;
}

// The swatch a name picks, or null.
[[nodiscard]] inline const Swatch* swatch_for(const char* name) {
    if (name == nullptr) return nullptr;
    const Swatch* table = swatches();
    for (int32_t i = 0; i < kSwatchCount; ++i) {
        if (std::strcmp(table[i].name, name) == 0) return &table[i];
    }
    return nullptr;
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

// What a gallery tile answers: a saved skin loads, and a name the folder does not hold is
// refused rather than loaded as the shipped skin.
enum class Pick : std::uint8_t {
    kLoad,
    kMissing,
};

[[nodiscard]] inline Pick pick_of(const char* name, const char* const* saved, int32_t saved_count) {
    if (name == nullptr) return Pick::kMissing;
    for (int32_t i = 0; i < saved_count; ++i) {
        if (saved[i] != nullptr && std::strcmp(saved[i], name) == 0) return Pick::kLoad;
    }
    return Pick::kMissing;
}

}  // namespace farlands::ui::skin_maker

#endif  // FARLANDS_UI_SKIN_MAKER_PAGE_HPP
