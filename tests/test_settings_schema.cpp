#include "ui/settings_schema.hpp"

#include "doctest.h"

#include <cmath>
#include <initializer_list>
#include <string>
#include <vector>

using farlands::Color;
using farlands::ui::base32_decode;
using farlands::ui::base32_encode;
using farlands::ui::cfg_path;
using farlands::ui::clamp_to_row;
using farlands::ui::default_value;
using farlands::ui::format_cs_code;
using farlands::ui::pack_color32;
using farlands::ui::pack_float16;
using farlands::ui::parse_cs_code;
using farlands::ui::Row;
using farlands::ui::RowKind;
using farlands::ui::unpack_color32;
using farlands::ui::unpack_float16;
using farlands::ui::Value;

namespace {

bool close(double a, double b, double epsilon = 1e-5) { return std::fabs(a - b) <= epsilon; }

std::vector<uint8_t> bytes(std::initializer_list<int> values) {
    std::vector<uint8_t> out;
    for (const int v : values) out.push_back(static_cast<uint8_t>(v));
    return out;
}

} // namespace

TEST_CASE("settings codec: base32 matches the stored alphabet bit for bit") {
    // Vectors worked out from the layout, not recorded from the implementation:
    // five bits per symbol, the tail's high bits kept and zero-filled.
    CHECK(base32_encode({}) == std::string());
    CHECK(base32_encode(bytes({0x00})) == "AA");
    CHECK(base32_encode(bytes({0xFF})) == "74");
    CHECK(base32_encode(bytes({0x00, 0xFF})) == "AD7Q");

    // Every byte survives a round trip, and the padding bits the decoder drops do
    // not change what it returns.
    bool round_trips = true;
    for (int i = 0; i < 256; ++i) {
        const std::vector<uint8_t> payload = bytes({i, 255 - i, i});
        const std::vector<uint8_t> back = base32_decode(base32_encode(payload));
        if (back.size() < payload.size()) round_trips = false;
        for (size_t b = 0; b < payload.size(); ++b) {
            if (back[b] != payload[b]) round_trips = false;
        }
    }
    CHECK(round_trips);

    // Lower case reads, because the native decoder upper-cases first.
    CHECK(base32_decode("ad7q") == bytes({0x00, 0xFF}));

    // One unknown symbol voids the whole code rather than shifting the rest.
    CHECK(base32_decode("AD7!").empty());
    CHECK(base32_decode("AD1Q").empty());  // 1 is not in the alphabet
}

TEST_CASE("settings codec: a float16 field clamps, scales and reads back") {
    const std::vector<uint8_t> packed = pack_float16(7.3, 0.0, 10.0, 100.0);
    CHECK(packed.size() == 2);
    CHECK(packed[0] == 0xDA);  // 730 = 0x02DA, low byte first
    CHECK(packed[1] == 0x02);
    CHECK(close(unpack_float16(packed, 0, 0.0, 10.0, 100.0), 7.3));

    // Out of range values clamp before they are packed, not after.
    CHECK(unpack_float16(pack_float16(99.0, 0.0, 10.0, 100.0), 0, 0.0, 10.0, 100.0) == 10.0);
    CHECK(unpack_float16(pack_float16(-5.0, 0.0, 10.0, 100.0), 0, 0.0, 10.0, 100.0) == 0.0);

    // A truncated payload yields the minimum, which is what the native unpacker
    // does: a cut code imports usable defaults instead of a wild value.
    CHECK(unpack_float16({}, 0, 2.5, 10.0, 100.0) == 2.5);
    CHECK(unpack_float16(bytes({0x10}), 0, 2.5, 10.0, 100.0) == 2.5);
    CHECK(unpack_float16(bytes({0x10, 0x00}), 1, 2.5, 10.0, 100.0) == 2.5);
}

TEST_CASE("settings codec: a colour round trips through four bytes") {
    const Color colour{0.5f, 0.25f, 0.75f, 1.0f};
    const std::vector<uint8_t> packed = pack_color32(colour);
    CHECK(packed == bytes({127, 63, 191, 255}));

    const Color back = unpack_color32(packed, 0);
    CHECK(close(back.r, 127.0 / 255.0));
    CHECK(close(back.b, 191.0 / 255.0));
    CHECK(close(back.a, 1.0));

    // A payload too short for the field reads as black, transparent-by-default as
    // the engine's Color() is -- not a partially read colour.
    const Color short_read = unpack_color32(bytes({10, 20}), 0);
    CHECK(close(short_read.r, 0.0));
    CHECK(close(short_read.a, 1.0));
}

TEST_CASE("settings codec: the code's shape is cosmetic and its prefix is not") {
    const std::vector<uint8_t> payload = bytes({0x00, 0xFF});
    const std::string code = format_cs_code("FS", base32_encode(payload));
    CHECK(code == "FS-AD7Q");

    // A longer payload groups into fives.
    CHECK(format_cs_code("FS", "ABCDEFG") == "FS-ABCDE-FG");

    // The dashes are stripped, so the same code reads back to the same bytes.
    CHECK(parse_cs_code(code, "FS") == payload);
    CHECK(parse_cs_code("fs-ad7q", "FS") == payload);

    // A code for another category is void, not partially applied.
    CHECK(parse_cs_code(code, "FAR").empty());
    CHECK(parse_cs_code("FS", "FS").empty());
    CHECK(parse_cs_code("XS-AD7Q", "FS").empty());
}

TEST_CASE("settings schema: a value is brought back inside its row") {
    Row slider;
    slider.kind = RowKind::kSlider;
    slider.min_value = 0.0;
    slider.max_value = 10.0;
    slider.step = 2.5;
    slider.default_number = 5.0;

    CHECK(close(default_value(slider).number, 5.0));
    // Off the grid snaps to it, so a code cannot carry a value the slider cannot make.
    CHECK(close(clamp_to_row(slider, Value::of_number(7.3)).number, 7.5));
    CHECK(close(clamp_to_row(slider, Value::of_number(11.0)).number, 10.0));
    CHECK(close(clamp_to_row(slider, Value::of_number(-1.0)).number, 0.0));

    // A zero step means continuous: clamp only, no snapping.
    slider.step = 0.0;
    CHECK(close(clamp_to_row(slider, Value::of_number(7.3)).number, 7.3));

    Row choice;
    choice.kind = RowKind::kChoice;
    choice.options = 3;
    choice.default_choice = 1;
    CHECK(clamp_to_row(choice, Value::of_choice(9)).choice == 2);
    CHECK(clamp_to_row(choice, Value::of_choice(-4)).choice == 0);
    CHECK(default_value(choice).choice == 1);

    Row toggle;
    toggle.kind = RowKind::kToggle;
    toggle.default_flag = true;
    CHECK(default_value(toggle).flag);
    CHECK(clamp_to_row(toggle, Value::of_flag(false)).flag == false);

    Row colour;
    colour.kind = RowKind::kColour;
    const Value clamped =
        clamp_to_row(colour, Value::of_colour(Color{2.0f, -1.0f, 0.5f, 1.5f}));
    CHECK(close(clamped.colour.r, 1.0));
    CHECK(close(clamped.colour.g, 0.0));
    CHECK(close(clamped.colour.a, 1.0));

    // An action carries nothing and stays that way.
    Row action;
    action.kind = RowKind::kAction;
    CHECK(clamp_to_row(action, Value::of_number(5.0)).number == 0.0);
}

TEST_CASE("settings schema: a row's address is the section and key settings.cfg uses") {
    CHECK(cfg_path("gui", "scale") == "gui/scale");
    CHECK(cfg_path("render", "lod_grid_spacing") == "render/lod_grid_spacing");
}
