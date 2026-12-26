#pragma once

// The Render page's rows, without the page.
//
// Pulled out of `src/godot_bindings/settings_menu_render_page.cpp`
// (`SettingsMenu::build_render_sections`), which builds each row as a Godot Button or
// HSlider wired to a callback and an undo callable. What is data here is what the table
// holds: the stored address, the label, the control's kind and the numbers its widget is
// created with. What stays in the page is the widget, the display text and the callback.
//
// The keys are the field names the save path writes under `[render]`
// (`settings_menu_save.cpp`), and a row's address is `Section::cfg_section` + `/` + key
// (`ui::cfg_path`), so a value read through this table is the value a settings file
// already carries.
//
// Sections the page also builds and this table leaves out: the codec section and the hint
// span. They carry the export/import buttons and a feedback label, not settings.

#include "ui/settings_schema.hpp"

#include <cstddef>

namespace farlands::ui::table {

// `build_render_sections`, the Atmosphere section. One row: the fog mode, cycled through
// Off, Edge, Linear, Exponential by its button, and stored as that index.
//
// The four names are the button's own text (`settings_menu_render_page.cpp:50`), so the row
// prints `Fog Mode: Exponential` rather than its index.
inline constexpr const char* kFogModeNames[] = {"Off", "Edge", "Linear", "Exponential"};

inline constexpr Row kRenderAtmosphereRows[] = {
    // `on_fog_pressed`: advances ChunkManager::get/set_fog_mode and wraps at four. The
    // stored default is 3, Exponential, which is the FogController's own mode.
    {"fog_mode", "Fog Mode", RowKind::kChoice, 0.0, 3.0, 1.0, 4, 3, 0.0, false,
     farlands::Color{1.0f, 1.0f, 1.0f, 1.0f}, {}, kFogModeNames},
};

// `build_render_sections`, the Quality section.
//
// Viewport.msaa_3d's four values as the page names them (`settings_menu_render_page.cpp:62`).
inline constexpr const char* kMsaaNames[] = {"Off", "2x", "4x", "8x"};

inline constexpr Row kRenderQualityRows[] = {
    // `on_msaa_pressed`: cycles Viewport.msaa_3d, whose enum values 0..3 are the labels
    // Off, 2x, 4x, 8x, so the index is the property value. Off is the stored default.
    {"msaa_3d", "MSAA 3D", RowKind::kChoice, 0.0, 3.0, 1.0, 4, 0, 0.0, false,
     farlands::Color{1.0f, 1.0f, 1.0f, 1.0f}, {}, kMsaaNames},
    // `on_mipmaps_pressed`: flips ChunkManager::get/set_mipmaps_enabled. On by default,
    // and the switch also decides whether the bias row below is editable.
    {"mipmaps_enabled", "Mipmaps", RowKind::kToggle, 0.0, 1.0, 0.0, 0, 0, 0.0, true},
    // `on_render_slider("mipmap_bias")`: ChunkManager::set_mipmap_bias, a -4..4 slider in
    // steps of 0.01 opened at 0.1 -- the same four numbers the page passes to make_slider.
    {"mipmap_bias", "Mipmap Bias", RowKind::kSlider, -4.0, 4.0, 0.01, 0, 0, 0.1},
    // `on_textures_pressed`: flips ChunkManager::get/set_textures_enabled, on by default.
    {"textures_enabled", "Textures", RowKind::kToggle, 0.0, 1.0, 0.0, 0, 0, 0.0, true},
    // `on_compression_pressed`: flips ChunkManager::get/set_compression_enabled. Off by
    // default, which is the page's own fallback when the world is not there yet.
    {"compression_enabled", "Compression", RowKind::kToggle, 0.0, 1.0, 0.0, 0, 0, 0.0,
     false},
};

// Both sections store under `[render]`: the section titles are page headings, and the
// cfg_section is the address prefix the keys above are already written against.
inline constexpr Section kRenderSections[] = {
    {"Atmosphere", "render", kRenderAtmosphereRows,
     sizeof(kRenderAtmosphereRows) / sizeof(kRenderAtmosphereRows[0])},
    {"Quality", "render", kRenderQualityRows,
     sizeof(kRenderQualityRows) / sizeof(kRenderQualityRows[0])},
};

inline constexpr size_t kRenderSectionCount =
    sizeof(kRenderSections) / sizeof(kRenderSections[0]);

} // namespace farlands::ui::table
