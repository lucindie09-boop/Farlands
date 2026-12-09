// The font atlas. See vk_ui_font.hpp for why the platform builds it.

#include "tools/vk/vk_ui_font.hpp"

#ifdef _WIN32
#include <windows.h>

#include <cstring>
#include <string>
#endif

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

#ifdef _WIN32

namespace {

// A cell has to hold the widest glyph at this size; 2x the em is past anything Munro
// draws at this scale, and the 95 cells are laid out in a 16-wide grid.
constexpr int32_t kColumns = 16;
constexpr int32_t kCell = 32;

// The DIB a glyph is asked for into. GGO_GRAY8_BITMAP answers a 4-byte-aligned
// coverage bitmap, so the row padding has to be undone when it is copied out.
struct GlyphBitmap {
    GLYPHMETRICS metrics{};
    std::vector<uint8_t> coverage;
};

bool read_glyph(HDC dc, uint32_t character, GlyphBitmap& out) {
    MAT2 identity{};
    identity.eM11.value = 1;
    identity.eM22.value = 1;
    const DWORD size = GetGlyphOutlineW(dc, character, GGO_GRAY8_BITMAP, &out.metrics, 0,
                                       nullptr, &identity);
    if (size == GDI_ERROR) {
        return false;
    }
    out.coverage.assign(size, 0);
    if (size == 0) {
        return true;  // a blank glyph, such as the space
    }
    return GetGlyphOutlineW(dc, character, GGO_GRAY8_BITMAP, &out.metrics, size,
                            out.coverage.data(), &identity) != GDI_ERROR;
}

} // namespace

bool build_font_atlas(const char* path, int32_t pixel_height, FontAtlas& out) {
    out = FontAtlas{};
    if (path == nullptr || pixel_height <= 0) {
        return false;
    }

    const int wide_length = MultiByteToWideChar(CP_UTF8, 0, path, -1, nullptr, 0);
    if (wide_length <= 0) {
        return false;
    }
    std::vector<wchar_t> wide_path(static_cast<std::size_t>(wide_length));
    MultiByteToWideChar(CP_UTF8, 0, path, -1, wide_path.data(), wide_length);
    // Private to this process: the user's font list is not the place for it.
    const int loaded = AddFontResourceExW(wide_path.data(), FR_PRIVATE | FR_NOT_ENUM, nullptr);
    if (loaded == 0) {
        return false;
    }

    HDC dc = CreateCompatibleDC(nullptr);
    if (dc == nullptr) {
        RemoveFontResourceExW(wide_path.data(), FR_PRIVATE | FR_NOT_ENUM, nullptr);
        return false;
    }

    // Munro by name, which is what the file calls itself; the size is negative because
    // a character-cell height is what the HUD wants to reason about.
    HFONT font = CreateFontW(-pixel_height, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                             DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
                             ANTIALIASED_QUALITY, FF_DONTCARE, L"Munro");
    if (font == nullptr) {
        DeleteDC(dc);
        RemoveFontResourceExW(wide_path.data(), FR_PRIVATE | FR_NOT_ENUM, nullptr);
        return false;
    }
    const HGDIOBJ previous = SelectObject(dc, font);

    TEXTMETRICW metrics{};
    if (GetTextMetricsW(dc, &metrics) == 0) {
        SelectObject(dc, previous);
        DeleteObject(font);
        DeleteDC(dc);
        RemoveFontResourceExW(wide_path.data(), FR_PRIVATE | FR_NOT_ENUM, nullptr);
        return false;
    }
    out.ascent = static_cast<int32_t>(metrics.tmAscent);
    out.line_height = static_cast<int32_t>(metrics.tmHeight + metrics.tmExternalLeading);
    out.width = kColumns * kCell;
    out.height = ((kGlyphCount + kColumns - 1) / kColumns) * kCell;
    out.pixels.assign(static_cast<std::size_t>(out.width) * out.height, 0);

    for (int32_t i = 0; i < kGlyphCount; ++i) {
        const uint32_t character = static_cast<uint32_t>(kFirstGlyph + i);
        GlyphBitmap glyph;
        if (!read_glyph(dc, character, glyph)) {
            continue;
        }
        Glyph& slot = out.glyphs[i];
        slot.width = static_cast<int32_t>(glyph.metrics.gmBlackBoxX);
        slot.height = static_cast<int32_t>(glyph.metrics.gmBlackBoxY);
        slot.bearing_x = static_cast<int32_t>(glyph.metrics.gmptGlyphOrigin.x);
        slot.bearing_y = static_cast<int32_t>(glyph.metrics.gmptGlyphOrigin.y);

        ABC abc{};
        if (GetCharABCWidthsW(dc, character, character, &abc) != 0) {
            slot.advance = static_cast<int32_t>(abc.abcA + static_cast<int>(abc.abcB) + abc.abcC);
        } else {
            slot.advance = static_cast<int32_t>(glyph.metrics.gmCellIncX);
        }

        const int32_t cell_x = (i % kColumns) * kCell;
        const int32_t cell_y = (i / kColumns) * kCell;
        const int32_t stride =
            ((static_cast<int32_t>(glyph.metrics.gmBlackBoxX) + 3) / 4) * 4;
        for (int32_t row = 0; row < slot.height; ++row) {
            for (int32_t column = 0; column < slot.width; ++column) {
                const std::size_t from = static_cast<std::size_t>(row) * stride + column;
                if (from >= glyph.coverage.size()) continue;
                // GGO_GRAY8_BITMAP is 0..64; four of them is a byte.
                const uint8_t value =
                    static_cast<uint8_t>(std::min(255, glyph.coverage[from] * 4));
                const int32_t x = cell_x + column;
                const int32_t y = cell_y + row;
                if (x < out.width && y < out.height) {
                    out.pixels[static_cast<std::size_t>(y) * out.width + x] = value;
                }
            }
        }
        slot.u0 = static_cast<float>(cell_x) / static_cast<float>(out.width);
        slot.v0 = static_cast<float>(cell_y) / static_cast<float>(out.height);
        slot.u1 = static_cast<float>(cell_x + slot.width) / static_cast<float>(out.width);
        slot.v1 = static_cast<float>(cell_y + slot.height) / static_cast<float>(out.height);
    }

    SelectObject(dc, previous);
    DeleteObject(font);
    DeleteDC(dc);
    RemoveFontResourceExW(wide_path.data(), FR_PRIVATE | FR_NOT_ENUM, nullptr);
    out.valid = true;
    return true;
}

#else

bool build_font_atlas(const char*, int32_t, FontAtlas& out) {
    // No rasterizer on this platform yet: the HUD draws its bars and icons and no
    // text, which is what the caller's `valid` check is for.
    out = FontAtlas{};
    return false;
}

#endif // _WIN32

} // namespace detail
} // namespace vk1
