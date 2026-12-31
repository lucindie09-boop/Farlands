#pragma once

// The Render page's rows, without the page.
//
// Each row is a `farlands::ui::Row`: the stored address, the label, the control's kind and
// the numbers its widget is created with. What stays in the page is the widget, the display
// text and the callback.
//
// The keys are the field names the save path writes under `[render]`
// (`settings.cfg`'s `[render]` section), and a row's address is `Section::cfg_section` + `/` + key
// (`ui::cfg_path`), so a value read through this table is the value a settings file
// already carries.
//
// Sections the page also builds and this table leaves out: the codec section and the hint
// span. They carry the export/import buttons and a feedback label, not settings.

#include "ui/settings_schema.hpp"

#include <cstddef>

namespace farlands::ui::table {

// The Atmosphere section. One row: the fog mode, cycled through
// Off, Edge, Linear, Exponential, Sky by its button, and stored as that index.
//
// The five names are the button's own text, so the row
// prints `Fog Mode: Exponential` rather than its index.
inline constexpr const char* kFogModeNames[] = {"Off", "Edge", "Linear", "Exponential", "Sky"};

inline constexpr Row kRenderAtmosphereRows[] = {
    // Cycled through Off, Edge, Linear, Exponential, Sky by its button and stored as that
    // index. The stored default is 3, Exponential.
    {"fog_mode", "Fog Mode", RowKind::kChoice, 0.0, 4.0, 1.0, 5, 3, 0.0, false,
     farlands::Color{1.0f, 1.0f, 1.0f, 1.0f}, {}, kFogModeNames},
};

// The Quality section.
//
// Viewport.msaa_3d's four values as the page names them.
inline constexpr const char* kMsaaNames[] = {"Off", "2x", "4x", "8x"};

inline constexpr Row kRenderQualityRows[] = {
    // Cycled through the four MSAA levels by its button; the index is the stored value.
    // Off is the stored default.
    {"msaa_3d", "MSAA 3D", RowKind::kChoice, 0.0, 3.0, 1.0, 4, 0, 0.0, false,
     farlands::Color{1.0f, 1.0f, 1.0f, 1.0f}, {}, kMsaaNames},
    // Toggles mipmapping. On by default, and the switch also decides whether the bias row
    // below is editable.
    {"mipmaps_enabled", "Mipmaps", RowKind::kToggle, 0.0, 1.0, 0.0, 0, 0, 0.0, true},
    // The mipmap bias: a -4..4 slider in steps of 0.01, opened at 0.1.
    {"mipmap_bias", "Mipmap Bias", RowKind::kSlider, -4.0, 4.0, 0.01, 0, 0, 0.1},
    // Toggles texturing, on by default.
    {"textures_enabled", "Textures", RowKind::kToggle, 0.0, 1.0, 0.0, 0, 0, 0.0, true},
    // Toggles compression. Off by default.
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
