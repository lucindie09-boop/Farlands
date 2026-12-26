#pragma once

// The settings screen's data, without the screen: what a row is, what a value is
// allowed to be, and the byte layout every stored share code was written against.
//
// This lives in src/ui because that directory is held Godot-free by
// `cmake --build --preset debug --target enginefree`, and it is header-only because the test binary links a fixed
// source list -- a new .cpp would compile into the extension and not into
// the test binary, so nothing here would ever be covered.
//
// Compatibility is the point of the codec half. The packing below is a port of
// src/godot_bindings/settings_menu_codec_bits.cpp, kept byte for byte: a code a
// user exported yesterday must import today. See tests/test_settings_schema.cpp
// for the pinned vectors, which were worked out from the bit layout rather than
// recorded from the code, because the code is what is being checked.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "core/base_types.hpp"

namespace farlands::ui {

// ---------------------------------------------------------------------------
// Rows and values
// ---------------------------------------------------------------------------

// What a row's control is, which decides both how it is drawn (the bindings'
// business) and how its value is clamped and serialised (this file's).
enum class RowKind : uint8_t {
    kToggle,   // on/off
    kSlider,   // numeric, min..max, stepped
    kChoice,   // one of options, by index
    kColour,   // RGBA
    kAction,   // a button; carries no value
};

struct Value {
    // One struct rather than a variant: a settings row is a few doubles at most,
    // and the flat form keeps this file free of std::variant's weight.
    double number = 0.0;
    int32_t choice = 0;
    bool flag = false;
    farlands::Color colour;

    [[nodiscard]] static Value of_number(double v) {
        Value value;
        value.number = v;
        return value;
    }
    [[nodiscard]] static Value of_choice(int32_t v) {
        Value value;
        value.choice = v;
        return value;
    }
    [[nodiscard]] static Value of_flag(bool v) {
        Value value;
        value.flag = v;
        return value;
    }
    [[nodiscard]] static Value of_colour(farlands::Color c) {
        Value value;
        value.colour = c;
        return value;
    }
};

// One row: the key settings.cfg stores it under is `section`/`key`, and `label`
// is what the page prints. `step` is the slider's quantum; a value off its grid is
// snapped, because a code that carries 7.3 where the UI can only make 7.0 would
// import settings the menu cannot reproduce.
struct Row {
    std::string_view key;
    std::string_view label;
    RowKind kind = RowKind::kToggle;
    double min_value = 0.0;
    double max_value = 1.0;
    double step = 0.0;
    int32_t options = 0;   // kChoice: how many
    int32_t default_choice = 0;
    double default_number = 0.0;
    bool default_flag = false;
    farlands::Color default_colour{1.0f, 1.0f, 1.0f, 1.0f};
    // What the page prints after a slider's number: the game's own suffix (" chunks",
    // " FPS", " s", " blocks"), empty when the page prints the number alone
    // (`make_slider`'s last argument in src/godot_bindings/settings_menu_pages_general.cpp).
    std::string_view unit{};
    // A choice row's option names, in order, `options` of them: "1x".."4x" for the GUI
    // scale, "Off".."Exponential" for the fog. Null means the row carries no names and the
    // page prints its index form ("2 / 4") as it did before the names were carried.
    const char* const* choices = nullptr;
};

struct Section {
    std::string_view title;
    std::string_view cfg_section;  // the [section] in settings.cfg
    const Row* rows = nullptr;
    size_t row_count = 0;
};

// The default a row starts at, before any file or code has been read.
[[nodiscard]] inline Value default_value(const Row& row) {
    switch (row.kind) {
        case RowKind::kToggle:
            return Value::of_flag(row.default_flag);
        case RowKind::kSlider:
            return Value::of_number(row.default_number);
        case RowKind::kChoice:
            return Value::of_choice(row.default_choice);
        case RowKind::kColour:
            return Value::of_colour(row.default_colour);
        case RowKind::kAction:
            break;
    }
    return Value{};
}

// A value brought back inside its row: a slider onto its grid and range, a choice
// into its option count, a colour into 0..1. An action carries nothing.
[[nodiscard]] inline Value clamp_to_row(const Row& row, Value value) {
    switch (row.kind) {
        case RowKind::kToggle:
            return Value::of_flag(value.flag);
        case RowKind::kSlider: {
            double number = std::clamp(value.number, row.min_value, row.max_value);
            if (row.step > 0.0) {
                // Snap to the grid anchored at min, which is how the slider moves.
                const double steps = std::round((number - row.min_value) / row.step);
                number = row.min_value + steps * row.step;
                number = std::clamp(number, row.min_value, row.max_value);
            }
            return Value::of_number(number);
        }
        case RowKind::kChoice: {
            const int32_t last = row.options > 0 ? row.options - 1 : 0;
            // Both bounds are int32_t: std::clamp deduces one type from all three.
            return Value::of_choice(std::clamp(value.choice, int32_t{0}, last));
        }
        case RowKind::kColour: {
            Value out = Value::of_colour(value.colour);
            out.colour.r = std::clamp(out.colour.r, 0.0f, 1.0f);
            out.colour.g = std::clamp(out.colour.g, 0.0f, 1.0f);
            out.colour.b = std::clamp(out.colour.b, 0.0f, 1.0f);
            out.colour.a = std::clamp(out.colour.a, 0.0f, 1.0f);
            return out;
        }
        case RowKind::kAction:
            break;
    }
    return Value{};
}

// `section/key`, the address settings.cfg uses.
[[nodiscard]] inline std::string cfg_path(std::string_view cfg_section, std::string_view key) {
    std::string path(cfg_section);
    path += '/';
    path.append(key.data(), key.size());
    return path;
}

// ---------------------------------------------------------------------------
// Share codes
// ---------------------------------------------------------------------------

// RFC 4648's alphabet: A-Z then 2-7. Same table as the native codec, because the
// alphabet is part of what a stored code means.
inline constexpr char kBase32Alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ234567";
inline constexpr int32_t kBase32Bits = 5;
inline constexpr int32_t kByteBits = 8;

// Packs five-bit symbols over the byte stream; the tail keeps its high bits and
// zero-fills, so the decoder drops the padding it cannot complete a byte from and
// no length has to be stored.
[[nodiscard]] inline std::string base32_encode(const std::vector<uint8_t>& data) {
    if (data.empty()) return std::string();
    std::string result;
    uint32_t buffer = 0;
    int32_t bits_left = 0;
    for (const uint8_t byte : data) {
        buffer = (buffer << kByteBits) | static_cast<uint32_t>(byte);
        bits_left += kByteBits;
        while (bits_left >= kBase32Bits) {
            bits_left -= kBase32Bits;
            result += kBase32Alphabet[(buffer >> bits_left) & 0x1F];
        }
    }
    if (bits_left > 0) {
        result += kBase32Alphabet[(buffer << (kBase32Bits - bits_left)) & 0x1F];
    }
    return result;
}

// An unknown character voids the whole code rather than shifting what came before
// it: a half-decoded payload would import as real settings.
[[nodiscard]] inline std::vector<uint8_t> base32_decode(std::string_view encoded) {
    std::vector<uint8_t> data;
    if (encoded.empty()) return data;
    uint32_t buffer = 0;
    int32_t bits_left = 0;
    for (const char raw : encoded) {
        const char upper = (raw >= 'a' && raw <= 'z') ? static_cast<char>(raw - 'a' + 'A') : raw;
        int32_t index = -1;
        for (int32_t j = 0; j < 32; ++j) {
            if (kBase32Alphabet[j] == upper) {
                index = j;
                break;
            }
        }
        if (index < 0) return std::vector<uint8_t>();
        buffer = (buffer << kBase32Bits) | static_cast<uint32_t>(index);
        bits_left += kBase32Bits;
        while (bits_left >= kByteBits) {
            bits_left -= kByteBits;
            data.push_back(static_cast<uint8_t>((buffer >> bits_left) & 0xFF));
        }
    }
    return data;
}

// A value scaled by `scale_factor` and rounded into two bytes. The scale is part of
// each category's layout, which is why it is a parameter and not a constant here.
[[nodiscard]] inline std::vector<uint8_t> pack_float16(double value, double min_value,
                                                      double max_value, double scale_factor) {
    const double scaled = std::clamp(value, min_value, max_value) * scale_factor;
    const int64_t bits = static_cast<int64_t>(std::round(scaled));
    return {static_cast<uint8_t>(bits & 0xFF), static_cast<uint8_t>((bits >> 8) & 0xFF)};
}

// A short or missing field reads as the minimum, which is what the native unpacker
// does -- a truncated code yields usable defaults instead of a wild value.
[[nodiscard]] inline double unpack_float16(const std::vector<uint8_t>& data, size_t index,
                                           double min_value, double max_value,
                                           double scale_factor) {
    if (index + 1 >= data.size()) return min_value;
    const int64_t bits = static_cast<int64_t>(data[index]) |
                         (static_cast<int64_t>(data[index + 1]) << 8);
    return std::clamp(static_cast<double>(bits) / scale_factor, min_value, max_value);
}

[[nodiscard]] inline std::vector<uint8_t> pack_color32(farlands::Color colour) {
    return {static_cast<uint8_t>(colour.r * 255.0f), static_cast<uint8_t>(colour.g * 255.0f),
            static_cast<uint8_t>(colour.b * 255.0f), static_cast<uint8_t>(colour.a * 255.0f)};
}

[[nodiscard]] inline farlands::Color unpack_color32(const std::vector<uint8_t>& data, size_t index) {
    if (index + 3 >= data.size()) return farlands::Color{};
    return farlands::Color{static_cast<float>(data[index]) / 255.0f,
                           static_cast<float>(data[index + 1]) / 255.0f,
                           static_cast<float>(data[index + 2]) / 255.0f,
                           static_cast<float>(data[index + 3]) / 255.0f};
}

// PREFIX-XXXXX-XXXXX-...: a code reads as words and can be read back by eye from
// a screenshot. The groups are cosmetic; the decoder strips the dashes.
[[nodiscard]] inline std::string format_cs_code(std::string_view prefix,
                                                std::string_view encoded) {
    constexpr size_t kChunk = 5;
    std::string result(prefix);
    result += '-';
    for (size_t i = 0; i < encoded.size(); i += kChunk) {
        if (i > 0) result += '-';
        result.append(encoded.substr(i, std::min(kChunk, encoded.size() - i)));
    }
    return result;
}

// The letters after the first dash, as the byte payload, for a code that carries
// the expected prefix. A mismatched prefix is rejected the same way an unknown
// symbol is: the whole code is void rather than partially applied. The prefix is
// compared without case, because a code pasted from chat may arrive folded.
[[nodiscard]] inline std::vector<uint8_t> parse_cs_code(std::string_view code, std::string_view prefix) {
    if (code.size() < prefix.size() + 2) return {};
    auto fold = [](char c) { return (c >= 'a' && c <= 'z') ? static_cast<char>(c - 'a' + 'A') : c; };
    for (size_t i = 0; i < prefix.size(); ++i) {
        if (fold(code[i]) != fold(prefix[i])) return {};
    }
    if (code[prefix.size()] != '-') return {};
    std::string symbols;
    symbols.reserve(code.size());
    for (size_t i = prefix.size() + 1; i < code.size(); ++i) {
        if (code[i] != '-') symbols += code[i];
    }
    return base32_decode(symbols);
}

// ---------------------------------------------------------------------------
// The category prefixes
// ---------------------------------------------------------------------------

// One per category. These are stored in the codes users have, so they are not
// free to rename; the list is here so a caller cannot invent a seventh.
inline constexpr std::string_view kCodePrefixControls = "FC";
inline constexpr std::string_view kCodePrefixOutline = "FO";
inline constexpr std::string_view kCodePrefixGraphics = "FG";
inline constexpr std::string_view kCodePrefixShaders = "FS";
inline constexpr std::string_view kCodePrefixWorld = "FAR";
inline constexpr std::string_view kCodePrefixRender = "FR";

} // namespace farlands::ui
