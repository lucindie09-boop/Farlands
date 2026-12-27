#pragma once

// The game's sixth settings area, "Advanced Rendering", without the page.
//
// The game built each row as a colour picker, slider or button wired to its apply
// callbacks. What is data here is what the table
// holds: the stored address, the label, the control's kind and the numbers its widget is
// created with. The client applies the values in `src/client/platform/vk_apply_advanced.cpp`.
//
// The area is three lists under one heading:
//
//   Light             6 rows   [lighting]
//   Image             2 rows   [lighting]
//   Level of Detail   4 rows   [render]
//
// Two prefixes, because the cfg section is the save path's, not the page's: the light and
// tone knobs are written under `[lighting]` and the detail ladder under `[render]`,
// so a row's address is its own section's prefix plus its
// key. A section that claimed one prefix for a row stored under the other would write the
// wrong address.
//
// The keys are the field names the save path writes, and the labels are the page's own.
//
// The two ground lights are the game's old sky day/night colour rows: they tint the ground's
// sky light rather than the zenith, so they sit here with the other light controls.

#include "ui/settings_schema.hpp"

namespace farlands::ui::table {

// The game's Light section: three colours, a strength, the darkness the
// face falls to, and the smooth-lighting switch.
//
// The colour defaults are the world's own: white by day, black by night, black for AO and for
// darkness (`src/world/day_night_cycle.hpp`, `src/client/render/vk_environment.hpp`).
inline constexpr Row kAdvancedLightRows[] = {
    // "day_sky_color" -> the cycle's day ground light.
    {"day_sky_color", "Day Ground Light", RowKind::kColour, 0.0, 1.0, 0.0, 0, 0, 0.0, false,
     farlands::Color{1.0f, 1.0f, 1.0f, 1.0f}},
    // "night_sky_color" -> the night ground light.
    {"night_sky_color", "Night Ground Light", RowKind::kColour, 0.0, 1.0, 0.0, 0, 0, 0.0,
     false, farlands::Color{0.0f, 0.0f, 0.0f, 1.0f}},
    // "ao_color" -> the ambient-occlusion tint.
    {"ao_color", "AO Colour", RowKind::kColour, 0.0, 1.0, 0.0, 0, 0, 0.0, false,
     farlands::Color{0.0f, 0.0f, 0.0f, 1.0f}},
    // "ao_strength", 0..2 on a 0.05 step.
    {"ao_strength", "AO Strength", RowKind::kSlider, 0.0, 2.0, 0.05, 0, 0, 1.0},
    // "darkness_color" -> the darkness tint.
    {"darkness_color", "Darkness Colour", RowKind::kColour, 0.0, 1.0, 0.0, 0, 0, 0.0, false,
     farlands::Color{0.0f, 0.0f, 0.0f, 1.0f}},
    // The world's smooth face shading, on by default. It takes
    // effect on the next world load, which is the game's own note on the row.
    {"smooth_lighting", "Smooth Lighting", RowKind::kToggle, 0.0, 1.0, 0.0, 0, 0, 0.0, true},
};

// The game's Image section: the two knobs of the material's grade.
inline constexpr Row kAdvancedImageRows[] = {
    // "contrast", 0..2 on a 0.05 step.
    {"contrast", "Contrast", RowKind::kSlider, 0.0, 2.0, 0.05, 0, 0, 1.0},
    // "saturation", the same ramp.
    {"saturation", "Saturation", RowKind::kSlider, 0.0, 2.0, 0.05, 0, 0, 1.0},
};

// The game's Level of Detail section: the chunk ladder and the far
// ladder. Moved here from Render, which is why their stored prefix is still `[render]`.
inline constexpr Row kAdvancedLodRows[] = {
    // "lod_distance", whole chunks. The default is
    // the game's own 6: a ladder that starts at 0 meshes every chunk at full detail, which
    // is the picture the port shipped before the tiers were wired, not the game's.
    {"lod_distance", "LOD Distance", RowKind::kSlider, 0.0, 64.0, 1.0, 0, 0, 6.0, false,
     farlands::Color{1.0f, 1.0f, 1.0f, 1.0f}, " chunks"},
    // "lod_detail_level", 0.125..1 on 0.005.
    {"lod_detail_level", "LOD Detail Level", RowKind::kSlider, 0.125, 1.0, 0.005, 0, 0, 0.5},
    // "far_lod_distance", whole chunks.
    {"far_lod_distance", "Far LOD Distance", RowKind::kSlider, 0.0, 64.0, 1.0, 0, 0, 16.0,
     false, farlands::Color{1.0f, 1.0f, 1.0f, 1.0f}, " chunks"},
    // "far_lod_detail" -> the far ladder's detail level.
    {"far_lod_detail_level", "Far LOD Detail Level", RowKind::kSlider, 0.125, 1.0, 0.005, 0,
     0, 0.25},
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
