// The share codes' alphabet and packing, native. Every code the menu writes is
// a version byte, that area's bytes packed as tightly as their ranges allow, and
// base32 in fives; these four packers and the two codecs under them are the
// contract every stored code was written against, so the bit layouts are ported
// byte for byte -- no reordering and no rounding change.

#include "godot_bindings/settings_menu.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

using namespace godot;

namespace {

// RFC 4648's alphabet: A-Z then 2-7. The script built the same table as a String
// and looked characters up in it; a byte array avoids a godot String static.
constexpr char kBase32[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ234567";
constexpr int32_t kBase32Bits = 5;
constexpr int32_t kByteBits = 8;

}  // namespace

PackedByteArray SettingsMenu::pack_float16(double value, double min_value, double max_value,
                                           double scale_factor) {
    const double scaled = std::clamp(value, min_value, max_value) * scale_factor;
    const int64_t bits = static_cast<int64_t>(std::round(scaled));
    PackedByteArray out;
    out.push_back(bits & 0xFF);
    out.push_back((bits >> 8) & 0xFF);
    return out;
}

double SettingsMenu::unpack_float16(const PackedByteArray& data, int32_t index, double min_value,
                                    double max_value, double scale_factor) {
    if (index < 0 || index + 1 >= data.size()) {
        return min_value;
    }
    const int64_t bits = data.get(index) | (data.get(index + 1) << 8);
    return std::clamp(static_cast<double>(bits) / scale_factor, min_value, max_value);
}

PackedByteArray SettingsMenu::pack_color32(const Color& color) {
    PackedByteArray out;
    out.push_back(static_cast<int64_t>(color.r * 255.0));
    out.push_back(static_cast<int64_t>(color.g * 255.0));
    out.push_back(static_cast<int64_t>(color.b * 255.0));
    out.push_back(static_cast<int64_t>(color.a * 255.0));
    return out;
}

Color SettingsMenu::unpack_color32(const PackedByteArray& data, int32_t index) {
    if (index < 0 || index + 3 >= data.size()) {
        return Color();
    }
    return Color(static_cast<float>(data.get(index)) / 255.0F,
                 static_cast<float>(data.get(index + 1)) / 255.0F,
                 static_cast<float>(data.get(index + 2)) / 255.0F,
                 static_cast<float>(data.get(index + 3)) / 255.0F);
}

// The CS-style shape: PREFIX-XXXXX-XXXXX-..., so a code reads as words and can be
// read back by eye from a screenshot.
String SettingsMenu::format_cs_code(const String& prefix, const String& encoded) {
    constexpr int64_t kChunkSize = 5;
    String result = prefix + String("-");
    for (int64_t i = 0; i < encoded.length(); i += kChunkSize) {
        if (i > 0) {
            result += String("-");
        }
        const int64_t end = std::min<int64_t>(i + kChunkSize, encoded.length());
        result += encoded.substr(i, end - i);
    }
    return result;
}

String SettingsMenu::base32_encode(const PackedByteArray& data) {
    if (data.is_empty()) {
        return String();
    }
    String result;
    uint32_t buffer = 0;
    int32_t bits_left = 0;
    for (int64_t i = 0; i < data.size(); ++i) {
        buffer = (buffer << kByteBits) | static_cast<uint32_t>(data.get(i));
        bits_left += kByteBits;
        while (bits_left >= kBase32Bits) {
            bits_left -= kBase32Bits;
            const int32_t index = static_cast<int32_t>((buffer >> bits_left) & 0x1F);
            result += String::chr(static_cast<int64_t>(kBase32[index]));
        }
    }
    // The tail keeps its high bits and zero-fills: the decoder drops the padding
    // bits it cannot complete a byte from, so no length has to be stored.
    if (bits_left > 0) {
        const int32_t index = static_cast<int32_t>((buffer << (kBase32Bits - bits_left)) & 0x1F);
        result += String::chr(static_cast<int64_t>(kBase32[index]));
    }
    return result;
}

PackedByteArray SettingsMenu::base32_decode(const String& encoded) {
    if (encoded.is_empty()) {
        return PackedByteArray();
    }
    const String upper = encoded.to_upper();
    PackedByteArray data;
    uint32_t buffer = 0;
    int32_t bits_left = 0;
    for (int64_t i = 0; i < upper.length(); ++i) {
        const char32_t character = upper[i];
        int32_t index = -1;
        for (int32_t j = 0; j < 32; ++j) {
            if (static_cast<char32_t>(kBase32[j]) == character) {
                index = j;
                break;
            }
        }
        if (index < 0) {
            // An unknown character voids the whole code rather than shifting what
            // came before it: a half-decoded payload would import as real settings.
            return PackedByteArray();
        }
        buffer = (buffer << kBase32Bits) | static_cast<uint32_t>(index);
        bits_left += kBase32Bits;
        while (bits_left >= kByteBits) {
            bits_left -= kByteBits;
            data.push_back(static_cast<int64_t>((buffer >> bits_left) & 0xFF));
        }
    }
    return data;
}
