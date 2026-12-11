#ifndef FARLANDS_CORE_SKIN_MANAGER_HPP
#define FARLANDS_CORE_SKIN_MANAGER_HPP

// -----------------------------------------------------------------------------
// Which skin a body wears, and the four colours that skin gives its boxes.
//
// The game's manager keeps a list of skins found under `user://skins` plus the shipped
// one, the one the player selected, and a paint pass the maker edits. V1 needs the first
// two answers and not the third: the file this run draws, and the palette the body's
// head, torso, arms and legs take from it.
//
// Choosing is a rule over names, so it is engine-free and a test can pin the fallbacks: a
// preferred name wins when the list holds it, otherwise the shipped skin, otherwise the
// first file, otherwise the built-in palette that needs no file at all.
// -----------------------------------------------------------------------------

#include "core/skin_pixels.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace farlands {
namespace skin {

// The shipped skin, relative to `res://`; a run without it falls back to the palette below.
inline constexpr const char* kShippedSkin = "assets/textures/skin.png";

struct Choice {
    std::string name;   // "shipped" or the file's own name
    std::string path;   // where it was found; empty for the built-in palette
    bool from_user = false;
};

// The first file the list holds under `preferred`, else the entry named "skin" (the
// shipped one), else the first entry, else the built-in choice.
[[nodiscard]] inline Choice choose(const std::vector<Choice>& files,
                                   const std::string& preferred) {
    if (files.empty()) return Choice{"builtin", "", false};
    if (!preferred.empty()) {
        for (const Choice& file : files) {
            if (file.name == preferred) return file;
        }
    }
    for (const Choice& file : files) {
        if (file.name == "skin") return file;
    }
    return files.front();
}

// What the body's boxes are painted with. The built-in is a plain tan-and-blue set, used
// only when no file could be decoded.
struct Palette {
    std::array<std::uint8_t, 4> head{188, 152, 120, 255};
    std::array<std::uint8_t, 4> body{92, 132, 188, 255};
    std::array<std::uint8_t, 4> arm{188, 152, 120, 255};
    std::array<std::uint8_t, 4> leg{64, 72, 96, 255};
};

// The palette an image gives. A face with no painted texel keeps the built-in colour for
// that part, so a half-drawn skin does not turn a limb black.
[[nodiscard]] inline Palette palette_of(const Image& image) {
    Palette palette;
    if (!layout_supported(image)) return palette;
    const int size = image.width;
    const auto part = [&image, size](Rect rect, std::array<std::uint8_t, 4> fallback) {
        const std::array<std::uint8_t, 4> mean = mean_colour(image, scaled(rect, size));
        return mean[3] == 0 ? fallback : mean;
    };
    palette.head = part(kHeadFront, palette.head);
    palette.body = part(kBodyFront, palette.body);
    palette.arm = part(kArmFront, palette.arm);
    palette.leg = part(kLegFront, palette.leg);
    return palette;
}

} // namespace skin
} // namespace farlands

#endif // FARLANDS_CORE_SKIN_MANAGER_HPP
