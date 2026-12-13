// The share codes: the crosshair's `FC-` and the block outline's `FO-`, in the game's own
// byte layout, read from and written to the menu's rows.
//
// The layout is the game's (`src/godot_bindings/settings_menu_codec.cpp`): a version byte,
// one flags byte, the numbers as scaled 16-bit little-endian words, then the colours as
// four bytes each. The order of the fields is that file's order, and the ranges are its
// ranges, so a code crosses between the two programs unchanged.
//
// An import writes rows, not a node: every field goes through `set_number` and `set_colour`,
// which record the change in the list the parent already applies. The screen still owns no
// knob, and one code reaches the world on the same path one arrow key does.

#include "tools/vk/vk_menu_codes.hpp"

#include "tools/vk/vk_menu.hpp"
#include "tools/vk/vk_menu_internal.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace vk1 {
namespace detail {
namespace {

// The version both areas write, and the payload sizes that go with it. A code whose
// version byte is not this one is from a newer writer and is refused rather than read
// at the wrong offsets.
constexpr uint8_t kCodeVersion = 1;
constexpr size_t kCrosshairBytes = 26;  // version + flags + 8 words + 2 colours
constexpr size_t kOutlineBytes = 30;    // version + flags + 10 words + 2 colours

// The reach the game stores beside the outline's rows. V1's reach is its edit distance
// (`kReach` in `vk_edit.hpp`), which is not a settings row, so an export writes that and
// an import reads the field and leaves the reach where it is.
constexpr double kOutlineReach = 5.0;

// RFC 4648's alphabet, the game's table.
constexpr char kBase32[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ234567";

void push_word(std::vector<uint8_t>& out, double value, double lo, double hi, double scale) {
    const double clamped = std::clamp(value, lo, hi) * scale;
    const int32_t bits = static_cast<int32_t>(std::lround(clamped));
    out.push_back(static_cast<uint8_t>(bits & 0xFF));
    out.push_back(static_cast<uint8_t>((bits >> 8) & 0xFF));
}

double read_word(const std::vector<uint8_t>& data, size_t index, double lo, double hi,
                 double scale) {
    if (index + 1 >= data.size()) return lo;
    const int32_t bits = static_cast<int32_t>(data[index]) |
                         (static_cast<int32_t>(data[index + 1]) << 8);
    return std::clamp(static_cast<double>(bits) / scale, lo, hi);
}

void push_colour(std::vector<uint8_t>& out, const farlands::Color& colour) {
    const auto byte = [](float channel) {
        const float clamped = channel < 0.0f ? 0.0f : (channel > 1.0f ? 1.0f : channel);
        return static_cast<uint8_t>(clamped * 255.0f);
    };
    out.push_back(byte(colour.r));
    out.push_back(byte(colour.g));
    out.push_back(byte(colour.b));
    out.push_back(byte(colour.a));
}

farlands::Color read_colour(const std::vector<uint8_t>& data, size_t index) {
    if (index + 3 >= data.size()) return farlands::Color{1.0f, 1.0f, 1.0f, 1.0f};
    return farlands::Color{static_cast<float>(data[index]) / 255.0f,
                           static_cast<float>(data[index + 1]) / 255.0f,
                           static_cast<float>(data[index + 2]) / 255.0f,
                           static_cast<float>(data[index + 3]) / 255.0f};
}

std::string encode_base32(const std::vector<uint8_t>& data) {
    std::string out;
    uint32_t buffer = 0;
    int32_t bits = 0;
    for (const uint8_t byte : data) {
        buffer = (buffer << 8) | byte;
        bits += 8;
        while (bits >= 5) {
            bits -= 5;
            out.push_back(kBase32[(buffer >> bits) & 0x1F]);
        }
    }
    // The tail keeps its high bits and zero-fills: the decoder drops the bits it cannot
    // complete a byte from, so no length has to be stored.
    if (bits > 0) out.push_back(kBase32[(buffer << (5 - bits)) & 0x1F]);
    return out;
}

std::vector<uint8_t> decode_base32(const std::string& text) {
    std::vector<uint8_t> out;
    uint32_t buffer = 0;
    int32_t bits = 0;
    for (const char raw : text) {
        const char c = static_cast<char>(std::toupper(static_cast<unsigned char>(raw)));
        if (c == '\0') continue;
        const char* found = std::strchr(kBase32, c);
        // One unknown character voids the code: half a payload would import as real
        // settings.
        if (found == nullptr || c == '\0') return {};
        buffer = (buffer << 5) | static_cast<uint32_t>(found - kBase32);
        bits += 5;
        while (bits >= 8) {
            bits -= 8;
            out.push_back(static_cast<uint8_t>((buffer >> bits) & 0xFF));
        }
    }
    return out;
}

// `PREFIX-XXXXX-XXXXX-...`: the dashes are for reading, and the decoder drops them.
std::string formatted(const char* prefix, const std::string& encoded) {
    std::string out(prefix);
    out.push_back('-');
    constexpr size_t kChunk = 5;
    for (size_t i = 0; i < encoded.size(); i += kChunk) {
        if (i > 0) out.push_back('-');
        out += encoded.substr(i, kChunk);
    }
    return out;
}

std::string trimmed(const std::string& text) {
    const size_t first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    const size_t last = text.find_last_not_of(" \t\r\n");
    return text.substr(first, last - first + 1);
}

bool has_prefix(const std::string& text, const char* prefix) {
    const size_t length = std::strlen(prefix);
    if (text.size() < length + 1 || text[length] != '-') return false;
    for (size_t i = 0; i < length; ++i) {
        const char c = static_cast<char>(std::toupper(static_cast<unsigned char>(text[i])));
        if (c != prefix[i]) return false;
    }
    return true;
}

// The bytes of a code whose prefix and size are right, or an empty vector. A code that is
// this area's but short, or written by a newer version, is refused here and not applied
// halfway.
std::vector<uint8_t> payload_of(const std::string& text, const char* prefix, size_t need) {
    const std::string clean = trimmed(text);
    if (!has_prefix(clean, prefix)) return {};
    std::string joined;
    for (size_t i = std::strlen(prefix) + 1; i < clean.size(); ++i) {
        if (clean[i] != '-') joined.push_back(clean[i]);
    }
    std::vector<uint8_t> data = decode_base32(joined);
    if (data.size() < need || data[0] != kCodeVersion) return {};
    return data;
}

int32_t flag_at(const std::vector<uint8_t>& data, size_t index, int32_t bit) {
    return index < data.size() && (data[index] & (1 << bit)) != 0 ? 1 : 0;
}

} // namespace

int32_t share_area_of_category(int32_t category) {
    if (category < 0 || category >= kSettingsCategoryCount) return -1;
    const std::string_view title = kSettingsCategories[category].title;
    // The game hangs a codec on two of its sections, and the titles are the page's own.
    if (title == "Crosshair") return 0;
    if (title == "Block Outline") return 1;
    return -1;
}

std::string Menu::export_share_code(bool outline) const {
    std::vector<uint8_t> data;
    data.push_back(kCodeVersion);
    if (!outline) {
        int32_t flags = 0;
        flags |= (value_of("cross_enabled") != 0.0 ? 1 : 0) << 0;
        flags |= (value_of("top_line_enabled") != 0.0 ? 1 : 0) << 1;
        flags |= (value_of("cross_contrast") != 0.0 ? 1 : 0) << 2;
        flags |= (value_of("dot_enabled") != 0.0 ? 1 : 0) << 3;
        flags |= (value_of("dot_contrast") != 0.0 ? 1 : 0) << 4;
        flags |= (value_of("cross_dot_collision") != 0.0 ? 1 : 0) << 5;
        data.push_back(static_cast<uint8_t>(flags));
        push_word(data, value_of("cross_length"), 0.0, 40.0, 100.0);
        push_word(data, value_of("cross_thickness"), 0.0, 10.0, 100.0);
        push_word(data, value_of("cross_opacity"), 0.0, 1.0, 100.0);
        push_word(data, value_of("cross_spacing"), 0.0, 10.0, 100.0);
        push_word(data, value_of("cross_rotation"), 0.0, 360.0, 10.0);
        push_word(data, value_of("dot_size"), 0.0, 40.0, 100.0);
        push_word(data, value_of("dot_opacity"), 0.0, 1.0, 100.0);
        push_word(data, value_of("dot_rotation"), 0.0, 45.0, 10.0);
        push_colour(data, colour_of("cross_color"));
        push_colour(data, colour_of("dot_color"));
        return formatted("FC", encode_base32(data));
    }
    int32_t flags = 0;
    flags |= (value_of("outline_enabled") != 0.0 ? 1 : 0) << 0;
    flags |= (value_of("outline_pulse_enabled") != 0.0 ? 1 : 0) << 1;
    flags |= (value_of("fill_enabled") != 0.0 ? 1 : 0) << 2;
    flags |= (value_of("fill_pulse_enabled") != 0.0 ? 1 : 0) << 3;
    data.push_back(static_cast<uint8_t>(flags));
    push_word(data, value_of("outline_thickness"), 0.0, 0.99, 100.0);
    push_word(data, value_of("outline_opacity"), 0.0, 1.0, 100.0);
    push_word(data, value_of("outline_pulse_speed"), 0.5, 10.0, 10.0);
    push_word(data, value_of("outline_pulse_min_opacity"), 0.0, 1.0, 100.0);
    push_word(data, value_of("outline_pulse_max_opacity"), 0.0, 1.0, 100.0);
    push_word(data, value_of("fill_opacity"), 0.0, 1.0, 100.0);
    push_word(data, value_of("fill_pulse_speed"), 0.5, 10.0, 10.0);
    push_word(data, value_of("fill_pulse_min_opacity"), 0.0, 1.0, 100.0);
    push_word(data, value_of("fill_pulse_max_opacity"), 0.0, 1.0, 100.0);
    push_word(data, kOutlineReach, 0.0, 10.0, 10.0);
    push_colour(data, colour_of("outline_color"));
    push_colour(data, colour_of("fill_color"));
    return formatted("FO", encode_base32(data));
}

bool Menu::import_share_code(const std::string& text) {
    std::vector<uint8_t> data = payload_of(text, "FC", kCrosshairBytes);
    if (!data.empty()) {
        int32_t index = 1;
        set_number("cross_enabled", flag_at(data, static_cast<size_t>(index), 0));
        set_number("top_line_enabled", flag_at(data, static_cast<size_t>(index), 1));
        set_number("cross_contrast", flag_at(data, static_cast<size_t>(index), 2));
        set_number("dot_enabled", flag_at(data, static_cast<size_t>(index), 3));
        set_number("dot_contrast", flag_at(data, static_cast<size_t>(index), 4));
        set_number("cross_dot_collision", flag_at(data, static_cast<size_t>(index), 5));
        index += 1;
        set_number("cross_length", read_word(data, static_cast<size_t>(index), 0.0, 40.0, 100.0));
        index += 2;
        set_number("cross_thickness",
                   read_word(data, static_cast<size_t>(index), 0.0, 10.0, 100.0));
        index += 2;
        set_number("cross_opacity", read_word(data, static_cast<size_t>(index), 0.0, 1.0, 100.0));
        index += 2;
        set_number("cross_spacing", read_word(data, static_cast<size_t>(index), 0.0, 10.0, 100.0));
        index += 2;
        set_number("cross_rotation",
                   read_word(data, static_cast<size_t>(index), 0.0, 360.0, 10.0));
        index += 2;
        set_number("dot_size", read_word(data, static_cast<size_t>(index), 0.0, 40.0, 100.0));
        index += 2;
        set_number("dot_opacity", read_word(data, static_cast<size_t>(index), 0.0, 1.0, 100.0));
        index += 2;
        set_number("dot_rotation", read_word(data, static_cast<size_t>(index), 0.0, 45.0, 10.0));
        index += 2;
        set_colour("cross_color", read_colour(data, static_cast<size_t>(index)));
        index += 4;
        set_colour("dot_color", read_colour(data, static_cast<size_t>(index)));
        share_note_ = "Crosshair code imported";
        std::printf("[v1] code: crosshair imported, 16 rows\n");
        return true;
    }
    data = payload_of(text, "FO", kOutlineBytes);
    if (!data.empty()) {
        int32_t index = 1;
        set_number("outline_enabled", flag_at(data, static_cast<size_t>(index), 0));
        set_number("outline_pulse_enabled", flag_at(data, static_cast<size_t>(index), 1));
        set_number("fill_enabled", flag_at(data, static_cast<size_t>(index), 2));
        set_number("fill_pulse_enabled", flag_at(data, static_cast<size_t>(index), 3));
        index += 1;
        set_number("outline_thickness",
                   read_word(data, static_cast<size_t>(index), 0.0, 0.99, 100.0));
        index += 2;
        set_number("outline_opacity", read_word(data, static_cast<size_t>(index), 0.0, 1.0, 100.0));
        index += 2;
        set_number("outline_pulse_speed",
                   read_word(data, static_cast<size_t>(index), 0.5, 10.0, 10.0));
        index += 2;
        set_number("outline_pulse_min_opacity",
                   read_word(data, static_cast<size_t>(index), 0.0, 1.0, 100.0));
        index += 2;
        set_number("outline_pulse_max_opacity",
                   read_word(data, static_cast<size_t>(index), 0.0, 1.0, 100.0));
        index += 2;
        set_number("fill_opacity", read_word(data, static_cast<size_t>(index), 0.0, 1.0, 100.0));
        index += 2;
        set_number("fill_pulse_speed",
                   read_word(data, static_cast<size_t>(index), 0.5, 10.0, 10.0));
        index += 2;
        set_number("fill_pulse_min_opacity",
                   read_word(data, static_cast<size_t>(index), 0.0, 1.0, 100.0));
        index += 2;
        set_number("fill_pulse_max_opacity",
                   read_word(data, static_cast<size_t>(index), 0.0, 1.0, 100.0));
        index += 2;
        // The reach is the code's, not a row's: read so the offsets after it stay right,
        // and left alone because V1's reach is its edit distance.
        (void)read_word(data, static_cast<size_t>(index), 0.0, 10.0, 10.0);
        index += 2;
        set_colour("outline_color", read_colour(data, static_cast<size_t>(index)));
        index += 4;
        set_colour("fill_color", read_colour(data, static_cast<size_t>(index)));
        share_note_ = "Outline code imported";
        std::printf("[v1] code: outline imported, 16 rows\n");
        return true;
    }
    // Anything else is not a code of either area: the page says so and no row moves.
    share_note_ = "Invalid code";
    std::printf("[v1] code: rejected '%s' -- not a crosshair (FC-) or outline (FO-) code\n",
                trimmed(text).c_str());
    return false;
}

void run_codes_demo() {
    // The menu's tables and no window: the rows are the page's own values, so a code written
    // and read back here is the one the page would write.
    Menu menu;
    const std::string crosshair = menu.export_share_code(false);
    const std::string outline = menu.export_share_code(true);
    std::printf("[v1] codes: crosshair %s (%d bytes)\n", crosshair.c_str(),
                static_cast<int>(kCrosshairBytes));
    std::printf("[v1] codes: outline %s (%d bytes)\n", outline.c_str(),
                static_cast<int>(kOutlineBytes));
    // Move both areas off their defaults, then import the codes back: every row a code
    // carries has to come back to the value it was written with.
    const double length = menu.value_of("cross_length");
    const double thickness = menu.value_of("outline_thickness");
    menu.set_number("cross_length", 25.0);
    menu.set_number("outline_thickness", 0.5);
    const bool crosshair_ok = menu.import_share_code(crosshair);
    const bool outline_ok = menu.import_share_code(outline);
    const bool crosshair_back = menu.value_of("cross_length") == length;
    const bool outline_back = menu.value_of("outline_thickness") == thickness;
    std::printf("[v1] codes: imported %s and %s, cross length back at %.0f %s, outline "
                "thickness back at %.2f %s\n",
                crosshair_ok ? "crosshair" : "NOT crosshair",
                outline_ok ? "outline" : "NOT outline", length,
                crosshair_back ? "yes" : "NO", thickness, outline_back ? "yes" : "NO");
    const bool matches = crosshair_ok && outline_ok && crosshair_back && outline_back;
    std::printf("[v1] codes: round trip -- %s\n", matches ? "matches" : "DOES NOT MATCH");
    std::fflush(stdout);
}

} // namespace detail
} // namespace vk1
