#pragma once

// The game's sixth settings area, "Advanced Rendering", without the page.
//
// Pulled out of `src/godot_bindings/settings_menu_render.cpp`
// (`SettingsMenu::build_lighting_sections`, line 261), which builds each row as a Godot
// ColorPickerButton, HSlider or Button wired to `on_lighting_color`, `on_lighting_slider`,
// `on_smooth_lighting_pressed` and `on_far_mode_pressed`. What is data here is what the table
// holds: the stored address, the label, the control's kind and the numbers its widget is
// created with.
//
// The area is three lists under one heading (`settings_areas`, settings_menu_pages.cpp:135):
//
//   Light             6 rows   [lighting]
//   Image             2 rows   [lighting]
//   Level of Detail   7 rows   [render]
//
// Two prefixes, because the cfg section is the save path's, not the page's: the light and
// tone knobs are written under `[lighting]` and the detail ladder under `[render]`
// (`settings_menu_save.cpp:40-56`), so a row's address is its own section's prefix plus its
// key. A section that claimed one prefix for a row stored under the other would write the
// wrong address.
//
// The keys are the field names the save path writes, and the labels are the page's own
// (`light_row("Day Ground Light", ...)` at :420-440).
//
// The two ground lights are the old Sky -> Day/Night Sky Color rows: they tint the ground's
// sky light rather than the zenith, so they sit here with the other light controls
// (`settings_menu_render.cpp:266-292`).

#include "ui/settings_schema.hpp"

namespace farlands::ui::table {

// `build_lighting_sections`, the Light section: three colours, a strength, the darkness the
// face falls to, and the smooth-lighting switch.
//
// The colour defaults are the world's own: white by day, black by night, black for AO and for
// darkness (`src/world/day_night_cycle.hpp`, `src/render/environment_controller.hpp`).
inline constexpr Row kAdvancedLightRows[] = {
    // `on_lighting_color("day_ground")` -> ChunkManager::set_day_sky_color.
    {"day_sky_color", "Day Ground Light", RowKind::kColour, 0.0, 1.0, 0.0, 0, 0, 0.0, false,
     farlands::Color{1.0f, 1.0f, 1.0f, 1.0f}},
    // `on_lighting_color("night_ground")` -> set_night_sky_color.
    {"night_sky_color", "Night Ground Light", RowKind::kColour, 0.0, 1.0, 0.0, 0, 0, 0.0,
     false, farlands::Color{0.0f, 0.0f, 0.0f, 1.0f}},
    // `on_lighting_color("ao_color")` -> set_ao_color.
    {"ao_color", "AO Colour", RowKind::kColour, 0.0, 1.0, 0.0, 0, 0, 0.0, false,
     farlands::Color{0.0f, 0.0f, 0.0f, 1.0f}},
    // `on_lighting_slider("ao_strength")` -> set_ao_strength, 0..2 on a 0.05 step.
    {"ao_strength", "AO Strength", RowKind::kSlider, 0.0, 2.0, 0.05, 0, 0, 1.0},
    // `on_lighting_color("darkness")` -> set_darkness_color.
    {"darkness_color", "Darkness Colour", RowKind::kColour, 0.0, 1.0, 0.0, 0, 0, 0.0, false,
     farlands::Color{0.0f, 0.0f, 0.0f, 1.0f}},
    // `on_smooth_lighting_pressed`: the world's smooth face shading, on by default. It takes
    // effect on the next world load, which is the game's own note on the row.
    {"smooth_lighting", "Smooth Lighting", RowKind::kToggle, 0.0, 1.0, 0.0, 0, 0, 0.0, true},
};

// `build_lighting_sections`, the Image section: the two knobs of the material's grade.
inline constexpr Row kAdvancedImageRows[] = {
    // `on_lighting_slider("contrast")` -> set_contrast, 0..2 on a 0.05 step.
    {"contrast", "Contrast", RowKind::kSlider, 0.0, 2.0, 0.05, 0, 0, 1.0},
    // `on_lighting_slider("saturation")` -> set_saturation, the same ramp.
    {"saturation", "Saturation", RowKind::kSlider, 0.0, 2.0, 0.05, 0, 0, 1.0},
};

// `build_lighting_sections`, the Level of Detail section: the chunk ladder, the far field's
// ladder, and the seed grid the far field is drawn as. Moved here from Render, which is why
// their stored prefix is still `[render]`.
inline constexpr Row kAdvancedLodRows[] = {
    // `on_lighting_slider("lod_distance")` -> set_lod_distance, whole chunks. The default is
    // `Main.tscn`'s own 6: a ladder that starts at 0 meshes every chunk at full detail, which
    // is the picture V1 shipped before the tiers were wired, not the game's.
    {"lod_distance", "LOD Distance", RowKind::kSlider, 0.0, 64.0, 1.0, 0, 0, 6.0, false,
     farlands::Color{1.0f, 1.0f, 1.0f, 1.0f}, " chunks"},
    // `on_lighting_slider("lod_detail")` -> set_lod_detail_level, 0.125..1 on 0.005.
    {"lod_detail_level", "LOD Detail Level", RowKind::kSlider, 0.125, 1.0, 0.005, 0, 0, 0.5},
    // `on_lighting_slider("far_lod_distance")` -> set_far_lod_distance, whole chunks.
    {"far_lod_distance", "Far LOD Distance", RowKind::kSlider, 0.0, 64.0, 1.0, 0, 0, 16.0,
     false, farlands::Color{1.0f, 1.0f, 1.0f, 1.0f}, " chunks"},
    // `on_lighting_slider("far_lod_detail")` -> set_far_lod_detail_level.
    {"far_lod_detail_level", "Far LOD Detail Level", RowKind::kSlider, 0.125, 1.0, 0.005, 0,
     0, 0.25},
    // `on_far_mode_pressed`: the far field drawn as a seed grid ("Seed Grid") or not at all.
    // The page prints the two names in one button; the stored value is the bool.
    {"lod_grid_enabled", "Far Mode", RowKind::kToggle, 0.0, 1.0, 0.0, 0, 0, 0.0, false},
    // `on_lighting_slider("far_spacing")` -> set_lod_grid_spacing, on an 8-block grid: a
    // spacing only builds when it divides a 256-block tile.
    {"lod_grid_spacing", "Far Grid Spacing", RowKind::kSlider, 8.0, 128.0, 8.0, 0, 0, 32.0,
     false, farlands::Color{1.0f, 1.0f, 1.0f, 1.0f}, " blocks"},
    // `on_lighting_slider("far_reach")` -> set_lod_grid_outer_rings(value / 256): the stored
    // number is rings of 256-block tiles, which is why the page's slider is 0..100 of them.
    {"lod_grid_outer_rings", "Far Reach", RowKind::kSlider, 0.0, 100.0, 1.0, 0, 0, 0.0, false,
     farlands::Color{1.0f, 1.0f, 1.0f, 1.0f}, " rings"},
};

inline constexpr Section kAdvancedLightSections[] = {
    {"Light", "lighting", kAdvancedLightRows,
     sizeof(kAdvancedLightRows) / sizeof(kAdvancedLightRows[0])},
};

inline constexpr Section kAdvancedImageSections[] = {
    {"Image", "lighting", kAdvancedImageRows,
     sizeof(kAdvancedImageRows) / sizeof(kAdvancedImageRows[0])},
};

inline constexpr Section kAdvancedLodSections[] = {
    {"Level of Detail", "render", kAdvancedLodRows,
     sizeof(kAdvancedLodRows) / sizeof(kAdvancedLodRows[0])},
};

} // namespace farlands::ui::table
