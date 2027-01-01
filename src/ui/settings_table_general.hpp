#pragma once

// The General page's and the Graphics (Sky) page's settings rows, as data.
//
// Each row is a `farlands::ui::Row` -- its cfg key, its label, its
// kind, its range and its default -- and nothing else.
//
// The keys are the addresses `settings.cfg` and the share codes already use, so a
// saved setting and a row here are the same thing under the same name.
//
// A row states only the fields its kind uses. `unit` and `choices` are what the
// page prints beside the number and as the option names.

#include "ui/settings_schema.hpp"

#include <cstddef>

namespace farlands::ui::table {

// The General page: the interface scale, then the three performance numbers.
//
// GUI Scale is a `Button` that cycles 1x..4x, stored as `gui/scale`. The page shows the
// live scale, so the schema's default is the shipped one, 2x -- index 1 of the four.
//
// The four names are the four indices plus one.
inline constexpr const char* kGuiScaleNames[] = {"1x", "2x", "3x", "4x"};

inline constexpr Row kGeneralRows[] = {
    // The interface scale. Values are 1x..4x.
    {"scale", "GUI Scale", RowKind::kChoice, 0.0, 3.0, 0.0, 4, 1, 0.0, false,
     farlands::Color{1.0f, 1.0f, 1.0f, 1.0f}, {}, kGuiScaleNames},
    // The render distance, 2..64 chunks, snapped to whole chunks.
    {"distance", "Render Distance", RowKind::kSlider, 2.0, 64.0, 1.0, 0, 0, 32.0, false,
     farlands::Color{1.0f, 1.0f, 1.0f, 1.0f}, " chunks"},
    // The frame cap; 0 is "no cap", which is what the page shows at its left end.
    {"fps_cap", "FPS Cap", RowKind::kSlider, 0.0, 300.0, 1.0, 0, 0, 0.0, false,
     farlands::Color{1.0f, 1.0f, 1.0f, 1.0f}, " FPS"},
    // The FPS readout's repaint period, in seconds.
    {"fps_counter_interval", "FPS Counter Update Interval", RowKind::kSlider, 0.05, 2.0,
     0.05, 0, 0, 0.25, false, farlands::Color{1.0f, 1.0f, 1.0f, 1.0f}, " s"},
};

// The page's two titled groups: the scale on its own, then the three performance rows. Both
// point into `kGeneralRows`, so a row is written once and its two groups are views of it.
inline constexpr Section kGeneralSections[] = {
    {"Interface", "gui", kGeneralRows, static_cast<size_t>(1)},
    {"Performance", "render", kGeneralRows + 1, static_cast<size_t>(3)},
};

// The Graphics (Sky) page: the god rays, the six sky and cloud colours, and the two cloud
// knobs. The page draws them as one untitled list; the title below is the page's own name
// for it, not a new level.
//
// Two of the ten rows are stored under `[render]` and the other eight under `[lighting]`,
// so they are two sections here: a row's address is its section's prefix and its own key,
// and a section that claimed one prefix for a row stored under the other would write the
// wrong address.
// The god rays' three modes, as the row names them: off, the sun shadow-map march, and the
// older screen-space smear toward the sun's projected position.
inline constexpr const char* kGodRayModeNames[] = {"Off", "Shadow Shafts", "Radial Blur"};

inline constexpr Row kSkyRows[] = {
    // The god rays' mode, cycled by its button and stored as the index: Off, the shadow-map
    // march, or the screen-space smear. The stored default is 1, Shadow Shafts.
    {"godrays", "God Rays", RowKind::kChoice, 0.0, 2.0, 1.0, 3, 1, 0.0, false,
     farlands::Color{1.0f, 1.0f, 1.0f, 1.0f}, {}, kGodRayModeNames},
    // The god rays' quality, in percent, 25 at a step, clamped to 200.
    {"godrays_quality", "God Ray Quality", RowKind::kSlider, 25.0, 200.0, 25.0, 0, 0, 100.0},
    // The cheap sun-tinted haze, with no shadow map behind it.
    {"sun_haze", "Sun Haze", RowKind::kToggle, 0.0, 1.0, 0.0, 0, 0, 0.0, false},
};

// The same page's eight lighting rows, stored under `[lighting]`: the split is the cfg
// section's, not the page's, because a row's address is `section/key` and two of the ten
// live under `render`.
inline constexpr Row kLightingRows[] = {
    // The day sky's zenith colour -- the page's "Day Sky Color" picker.
    {"day_zenith_color", "Day Sky Color", RowKind::kColour, 0.0, 1.0, 0.0, 0, 0, 0.0,
     false, farlands::Color{0.06f, 0.20f, 0.85f, 1.0f}},
    // The day horizon colour. The saved presets are variants of this one value, not rows
    // of their own.
    {"day_horizon_color", "Day Horizon", RowKind::kColour, 0.0, 1.0, 0.0, 0, 0, 0.0,
     false, farlands::Color{0.1490196f, 0.3215686f, 0.6509804f, 1.0f}},
    // The night sky's zenith colour -- "Night Sky Color" on the page.
    {"night_zenith_color", "Night Sky Color", RowKind::kColour, 0.0, 1.0, 0.0, 0, 0, 0.0,
     false, farlands::Color{0.001f, 0.004f, 0.015f, 1.0f}},
    // The night horizon colour.
    {"night_horizon_color", "Night Horizon", RowKind::kColour, 0.0, 1.0, 0.0, 0, 0, 0.0,
     false, farlands::Color{0.0f, 0.0f, 0.0f, 1.0f}},
    // The cloud layer's tint by day.
    {"day_cloud_color", "Day Cloud Colour", RowKind::kColour, 0.0, 1.0, 0.0, 0, 0, 0.0,
     false, farlands::Color{1.0f, 1.0f, 1.0f, 1.0f}},
    // The cloud layer's tint by night.
    {"night_cloud_color", "Night Cloud Colour", RowKind::kColour, 0.0, 1.0, 0.0, 0, 0, 0.0,
     false, farlands::Color{0.0f, 0.0f, 0.0f, 1.0f}},
    // How many cloud layers the day draws: 0 is none, 3 the shipped default.
    {"cloud_layers", "Cloud Layers", RowKind::kSlider, 0.0, 3.0, 1.0, 0, 0, 3.0},
    // The gap between those layers, in blocks, on a 16-block grid.
    {"cloud_layer_spacing", "Cloud Layer Spacing", RowKind::kSlider, 16.0, 512.0, 16.0, 0,
     0, 256.0, false, farlands::Color{1.0f, 1.0f, 1.0f, 1.0f}, " blocks"},
};

inline constexpr Section kSkySections[] = {
    {"Sky", "render", kSkyRows, sizeof(kSkyRows) / sizeof(kSkyRows[0])},
};

inline constexpr Section kLightingSections[] = {
    {"Lighting", "lighting", kLightingRows, sizeof(kLightingRows) / sizeof(kLightingRows[0])},
};

} // namespace farlands::ui::table
