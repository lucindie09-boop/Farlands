#ifndef FARLANDS_VK_UI_FONT_HPP
#define FARLANDS_VK_UI_FONT_HPP

// -----------------------------------------------------------------------------
// The HUD's font, as an atlas of 8-bit coverage.
//
// The game uses `assets/fonts/munro.ttf` through Godot's font system. V1 has no engine,
// so the same TrueType file is rasterized by stb_truetype (`third_party/stb/`) into one
// 8-bit coverage atlas: 95 printable ASCII glyphs in a 16-by-6 grid of 32-pixel cells,
// antialiased, with each glyph's ink box and advance measured from the font itself.
//
// That is the same choice the texture decode makes (`vk_texture_image.cpp` uses
// stb_image): no platform API, so the HUD has its text on every platform the client is
// built for. Until the platform step this was `AddFontResourceEx` plus
// `GetGlyphOutline`, which is why a non-Windows build had no text at all.
// -----------------------------------------------------------------------------

#include <cstdint>
#include <vector>

namespace vk1 {
namespace detail {

// One glyph's place in the atlas and how to place it on a line. `u0..v1` are atlas
// coordinates in [0,1]; `width`/`height` are the ink box in pixels at `pixel_height`;
// `bearing_x`/`bearing_y` put the ink box relative to the pen, y up.
struct Glyph {
    float u0 = 0.0f;
    float v0 = 0.0f;
    float u1 = 0.0f;
    float v1 = 0.0f;
    int32_t width = 0;
    int32_t height = 0;
    int32_t bearing_x = 0;
    int32_t bearing_y = 0;
    int32_t advance = 0;
};

// ASCII 32..126, which is every glyph the HUD and the chat need.
inline constexpr int32_t kFirstGlyph = 32;
inline constexpr int32_t kGlyphCount = 95;

struct FontAtlas {
    int32_t width = 0;
    int32_t height = 0;
    int32_t ascent = 0;
    int32_t line_height = 0;
    // 8-bit coverage, width * height, one byte a pixel.
    std::vector<uint8_t> pixels;
    Glyph glyphs[kGlyphCount]{};
    bool valid = false;
};

// `path` is a .ttf on disk, `pixel_height` the em size to render at. False when the
// platform cannot do it or the file is missing; the caller draws without text then.
[[nodiscard]] bool build_font_atlas(const char* path, int32_t pixel_height, FontAtlas& out);

// The width a string occupies, in pixels, at the atlas's own size.
[[nodiscard]] int32_t text_width(const FontAtlas& atlas, const char* text);

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_UI_FONT_HPP
