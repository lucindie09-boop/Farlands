// The font atlas. See vk_ui_font.hpp for why the platform builds it.

#include "src/client/ui/vk_ui_font.hpp"

// The one translation unit that compiles stb_truetype's body (see `third_party/stb/README.md`).
#define STB_TRUETYPE_IMPLEMENTATION
#include "third_party/stb/stb_truetype.h"

#include <cmath>
#include <cstdio>
#include <cstddef>
#include <fstream>
#include <iterator>
#include <vector>

namespace vk1 {
namespace detail {

int32_t text_width(const FontAtlas& atlas, const char* text) {
    if (!atlas.valid || text == nullptr) {
        return 0;
    }
    int32_t width = 0;
    for (const char* c = text; *c != '\0'; ++c) {
        const int index = static_cast<int>(static_cast<unsigned char>(*c)) - kFirstGlyph;
        if (index >= 0 && index < kGlyphCount) {
            width += atlas.glyphs[index].advance;
        }
    }
    return width;
}

namespace {

// A cell has to hold the widest glyph at this size; 1.5x the em is past anything Munro
// draws at this scale, and the 95 cells are laid out in a 16-wide grid. The cell follows the
// raster height `vk_ui_device.cpp` builds at (36), so a glyph's ink is never clipped.
constexpr int32_t kColumns = 16;
constexpr int32_t kCell = 48;

std::vector<uint8_t> read_file(const char* path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return {};
    }
    return std::vector<uint8_t>(std::istreambuf_iterator<char>(file),
                                std::istreambuf_iterator<char>());
}

} // namespace

bool build_font_atlas(const char* path, int32_t pixel_height, FontAtlas& out) {
    out = FontAtlas{};
    if (path == nullptr || pixel_height <= 0) {
        return false;
    }
    const std::vector<uint8_t> file = read_file(path);
    if (file.empty()) {
        std::fprintf(stderr, "[v1] font: could not read %s\n", path);
        return false;
    }

    stbtt_fontinfo info{};
    if (stbtt_InitFont(&info, file.data(), stbtt_GetFontOffsetForIndex(file.data(), 0)) == 0) {
        std::fprintf(stderr, "[v1] font: %s is not a font stb_truetype reads\n", path);
        return false;
    }

    // The scale that makes one em `pixel_height` pixels tall, which is what the caller's negative
    // GDI height meant: a character cell, not a point size.
    const float scale = stbtt_ScaleForPixelHeight(&info, static_cast<float>(pixel_height));
    int ascent = 0;
    int descent = 0;
    int line_gap = 0;
    stbtt_GetFontVMetrics(&info, &ascent, &descent, &line_gap);
    out.ascent = static_cast<int32_t>(std::lround(static_cast<float>(ascent) * scale));
    out.line_height = static_cast<int32_t>(
        std::lround(static_cast<float>(ascent - descent + line_gap) * scale));
    out.width = kColumns * kCell;
    out.height = ((kGlyphCount + kColumns - 1) / kColumns) * kCell;
    out.pixels.assign(static_cast<std::size_t>(out.width) * out.height, 0);

    for (int32_t i = 0; i < kGlyphCount; ++i) {
        const int glyph_index = stbtt_FindGlyphIndex(&info, kFirstGlyph + i);
        Glyph& slot = out.glyphs[i];
        if (glyph_index == 0 && kFirstGlyph + i != 32) {
            continue;  // missing from the font: no ink and no advance
        }

        int advance = 0;
        int left_side_bearing = 0;
        stbtt_GetGlyphHMetrics(&info, glyph_index, &advance, &left_side_bearing);
        slot.advance = static_cast<int32_t>(std::lround(static_cast<float>(advance) * scale));

        // The ink box against the pen: x to the right, y up from the baseline (so the box's top is
        // `-y0`, which is what the drawing code adds up).
        int x0 = 0;
        int y0 = 0;
        int x1 = 0;
        int y1 = 0;
        stbtt_GetGlyphBitmapBox(&info, glyph_index, scale, scale, &x0, &y0, &x1, &y1);
        slot.width = x1 - x0;
        slot.height = y1 - y0;
        slot.bearing_x = x0;
        slot.bearing_y = -y0;

        const int32_t cell_x = (i % kColumns) * kCell;
        const int32_t cell_y = (i / kColumns) * kCell;
        if (slot.width > 0 && slot.height > 0) {
            // Antialiased 8-bit coverage, straight into the cell: the same kind of bitmap GDI's
            // GGO_GRAY8_BITMAP answered, without the row padding to undo.
            const std::size_t offset = static_cast<std::size_t>(cell_y) *
                                       static_cast<std::size_t>(out.width) +
                                       static_cast<std::size_t>(cell_x);
            stbtt_MakeGlyphBitmap(&info, out.pixels.data() + offset, slot.width, slot.height,
                                  out.width, scale, scale, glyph_index);
        }
        slot.u0 = static_cast<float>(cell_x) / static_cast<float>(out.width);
        slot.v0 = static_cast<float>(cell_y) / static_cast<float>(out.height);
        slot.u1 = static_cast<float>(cell_x + slot.width) / static_cast<float>(out.width);
        slot.v1 = static_cast<float>(cell_y + slot.height) / static_cast<float>(out.height);
    }

    out.valid = true;
    return true;
}

} // namespace detail
} // namespace vk1
