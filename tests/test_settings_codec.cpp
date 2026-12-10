// The settings codec: one row's value as `settings.cfg` stores it, and back.

#include "doctest.h"

#include "ui/settings_codec.hpp"
#include "ui/settings_schema.hpp"

#include <string>

using farlands::ui::Row;
using farlands::ui::RowKind;
using farlands::ui::Value;

namespace {

Row toggle_row() {
    Row row;
    row.key = "smooth_lighting";
    row.label = "Smooth Lighting";
    row.kind = RowKind::kToggle;
    return row;
}

Row slider_row() {
    Row row;
    row.key = "distance";
    row.label = "Render Distance";
    row.kind = RowKind::kSlider;
    row.min_value = 2.0;
    row.max_value = 32.0;
    row.step = 1.0;
    return row;
}

Row colour_row() {
    Row row;
    row.key = "ao_color";
    row.label = "AO Color";
    row.kind = RowKind::kColour;
    return row;
}

Row choice_row() {
    Row row;
    row.key = "fog_mode";
    row.label = "Fog";
    row.kind = RowKind::kChoice;
    row.options = 3;
    return row;
}

} // namespace

TEST_CASE("toggle rows store the game's two words, not V1's old digits") {
    const Row row = toggle_row();
    CHECK(farlands::ui::cfg::format_value(row, Value::of_flag(true)) == "true");
    CHECK(farlands::ui::cfg::format_value(row, Value::of_flag(false)) == "false");
    // The old file's digits are still read, so an imported line is not refused.
    Value parsed;
    CHECK(farlands::ui::cfg::parse_value(row, "1", parsed));
    CHECK(parsed.flag);
    CHECK(farlands::ui::cfg::parse_value(row, "0", parsed));
    CHECK_FALSE(parsed.flag);
    CHECK_FALSE(farlands::ui::cfg::parse_value(row, "yes", parsed));
}

TEST_CASE("a slider stores its shortest number and reads back clamped to its grid") {
    const Row row = slider_row();
    CHECK(farlands::ui::cfg::format_value(row, Value::of_number(16.0)) == "16");
    Value parsed;
    CHECK(farlands::ui::cfg::parse_value(row, "40", parsed));
    CHECK(parsed.number == 32.0);
    CHECK_FALSE(farlands::ui::cfg::parse_value(row, "16 blocks", parsed));
}

TEST_CASE("a choice stores its index and refuses an index past its options") {
    const Row row = choice_row();
    CHECK(farlands::ui::cfg::format_value(row, Value::of_choice(2)) == "2");
    Value parsed;
    CHECK(farlands::ui::cfg::parse_value(row, "1", parsed));
    CHECK(parsed.choice == 1);
    CHECK(farlands::ui::cfg::parse_value(row, "9", parsed));
    CHECK(parsed.choice == 2);
}

TEST_CASE("a colour stores four numbers and refuses three") {
    const Row row = colour_row();
    const farlands::Color colour{0.25f, 0.5f, 0.75f, 1.0f};
    const std::string text = farlands::ui::cfg::format_value(row, Value::of_colour(colour));
    CHECK(text == "0.250000,0.500000,0.750000,1.000000");
    Value parsed;
    CHECK(farlands::ui::cfg::parse_value(row, text, parsed));
    CHECK(parsed.colour.r == 0.25f);
    CHECK(parsed.colour.b == 0.75f);
    CHECK_FALSE(farlands::ui::cfg::parse_value(row, "0.25,0.5,0.75", parsed));
}

TEST_CASE("a settings address splits into its section and its key") {
    CHECK(farlands::ui::cfg::section_of("render/distance") == "render");
    CHECK(farlands::ui::cfg::key_of("render/distance") == "distance");
    CHECK(farlands::ui::cfg::section_of("scale") == "scale");
    CHECK(farlands::ui::cfg::key_of("scale").empty());
}
