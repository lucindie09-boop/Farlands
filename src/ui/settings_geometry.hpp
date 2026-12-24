#pragma once

// The settings page's measurements, in the game's interface units: one unit is `ui_scale()`
// screen pixels, and these are the numbers `src/godot_bindings/settings_menu.hpp` carries as
// `SettingsMenu::kUnit*`. They live here, engine-free, so the game's page and V1's page are laid
// out from one list: `src/ui` is held Godot-free by `cmake --build --preset debug --target enginefree`, so nothing below names
// the engine.
//
// The game's own constants must agree with these: `settings_menu.hpp` declares kUnitButtonH,
// kUnitButtonW, kUnitOptionW, kUnitUndoW, kUnitGap, kUnitColGap, kUnitMargin, kUnitScrollbarW,
// kUnitSectionGap, kUnitSectionShadowAlpha, kUnitSectionShadowBlur, kUnitSectionShadowCorner,
// kUnitSectionShadowOffset, kUnitPaneFade, kUnitHeadingH and kUnitFont. A change here is a change
// there; the page that reads the game's class keeps its `kUnit*` names and a `static_assert`
// beside them would pin the pair.
//
// Derived values the two pages both need are here too: a row's advance (the row plus the gap of
// the row under it), and the two columns' arithmetic, which is an option column, the reset
// column and their gap (`kUnitOptionW + kUnitUndoW + kUnitRowGap` = 172). The 400-unit box
// centres the two of them and their 8-unit gap: 352 units, 24 in from each edge.

namespace farlands::ui::geometry {

// A row and the space under it: the game's button height and its row gap.
inline constexpr float kRowH = 20.0f;
inline constexpr float kRowGap = 4.0f;
inline constexpr float kRowAdvance = kRowH + kRowGap;

// The gap between two sections, and a heading's own band.
inline constexpr float kSectionGap = 24.0f;
inline constexpr float kHeadingH = 24.0f;
inline constexpr float kFontH = 8.0f;

// A row's three widths: its option, the reset button at its right end, and the gap between them.
// The gap is the game's `kUnitRowGap`, 2, and not the page's 4-unit `kUnitGap`: the reset stands
// close to the control it undoes (`make_row_cell`'s `row_gap`).
inline constexpr float kOptionW = 150.0f;
inline constexpr float kResetW = 20.0f;
inline constexpr float kOptionGap = 2.0f;
inline constexpr float kGap = 4.0f;
inline constexpr float kColGap = 8.0f;
inline constexpr float kCellW = kOptionW + kResetW + kOptionGap;

// The page's box and the grid of cells inside it: the game's 400-unit box centres a 352-unit
// grid -- two cells and their column gap -- so the grid stands `kGridInset` in from each edge.
inline constexpr float kPanelW = 400.0f;
inline constexpr float kGridW = kCellW * 2.0f + kColGap;
inline constexpr float kGridInset = (kPanelW - kGridW) * 0.5f;

// The page's own parts.
inline constexpr float kMargin = 8.0f;
inline constexpr float kScrollbarW = 6.0f;
inline constexpr float kSearchW = 172.5f;
inline constexpr float kSearchH = 20.0f;
inline constexpr float kButtonW = 200.0f;
inline constexpr float kButtonH = 20.0f;
inline constexpr float kHeadingIconW = 10.0f;
inline constexpr float kPaneFade = 12.0f;
inline constexpr float kPaneGrow = 4.0f;
inline constexpr float kBoxPad = 4.0f;

// A section's plate: the soft rounded shadow the rows stand on.
inline constexpr float kSectionShadowAlpha = 0.3375f;
inline constexpr float kSectionShadowBlur = 10.0f;
inline constexpr float kSectionShadowCorner = 6.0f;
inline constexpr float kSectionShadowOffset = 2.0f;

} // namespace farlands::ui::geometry
