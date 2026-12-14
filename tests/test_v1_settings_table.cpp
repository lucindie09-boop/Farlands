#include "doctest.h"

#include <cmath>
#include <string>
#include <vector>

#include "core/platform.hpp"
#include "ui/v1_settings_table.hpp"

using farlands::Color;
using farlands::StdPlatform;
using farlands::ui::cfg_path;
using farlands::ui::default_value;
using farlands::ui::Row;
using farlands::ui::RowKind;
using farlands::ui::Value;
using farlands::ui::table::kGeneralRows;
using farlands::ui::table::kLightingRows;
using farlands::ui::table::kRenderQualityRows;
using farlands::ui::table_file::default_store;
using farlands::ui::table_file::format_file;
using farlands::ui::table_file::format_value;
using farlands::ui::table_file::parse_file;
using farlands::ui::table_file::parse_value;
using farlands::ui::table_file::Store;

namespace {

bool same_value(const Value& a, const Value& b) {
    return std::fabs(a.number - b.number) <= 1e-6 && a.choice == b.choice && a.flag == b.flag &&
           std::fabs(a.colour.r - b.colour.r) <= 1e-5f &&
           std::fabs(a.colour.g - b.colour.g) <= 1e-5f &&
           std::fabs(a.colour.b - b.colour.b) <= 1e-5f &&
           std::fabs(a.colour.a - b.colour.a) <= 1e-5f;
}

// The row a key names, so a test can ask for one by the address the file carries.
const Row* row_at(const std::string& path) {
    const Row* found = nullptr;
    farlands::ui::table_file::for_each_row([&](const Row& row, const std::string& address) {
        if (address == path) found = &row;
    });
    return found;
}

std::string address_of(const Row& row) {
    std::string address;
    farlands::ui::table_file::for_each_row([&](const Row& candidate, const std::string& path) {
        if (&candidate == &row) address = path;
    });
    return address;
}

} // namespace

TEST_CASE("v1 settings table: every row's default survives its own text") {
    size_t checked = 0;
    farlands::ui::table_file::for_each_row([&checked](const Row& row, const std::string& path) {
        const Value start = default_value(row);
        const std::string text = format_value(row, start);
        Value back;
        CHECK_MESSAGE(parse_value(row, text, back), "path ", path, " text ", text);
        CHECK_MESSAGE(same_value(start, back), "path ", path, " text ", text);
        ++checked;
    });
    // 43 rows less the action buttons: the table's own count, not a number worked out by hand.
    CHECK(checked == farlands::ui::table_file::settable_row_count());
    CHECK(checked > 40);
}

TEST_CASE("v1 settings table: a slider snaps to its grid and clamps to its range") {
    const Row& distance = kGeneralRows[1];
    CHECK(std::string(distance.key) == "distance");
    Value out;
    CHECK(distance.kind == RowKind::kSlider);
    CHECK(parse_value(distance, "9999", out));
    CHECK(out.number == distance.max_value);
    CHECK(parse_value(distance, "0", out));
    CHECK(out.number == distance.min_value);
    // A value off the grid comes back on it: 3.4 is 3, because the step is 1.
    CHECK(parse_value(distance, "3.4", out));
    CHECK(out.number == 3.0);
    CHECK_FALSE(parse_value(distance, "salted", out));
}

TEST_CASE("v1 settings table: a thumb from 0 to 100 keeps six digits, and a colour is four") {
    const Row& noise = kRenderQualityRows[2];
    CHECK(std::string(noise.key) == "mipmap_bias");
    CHECK(std::string(format_value(noise, Value::of_number(0.1))) == "0.1");
    CHECK(std::string(format_value(noise, Value::of_number(-1.23))) == "-1.23");

    const Row& colour = kLightingRows[0];
    CHECK(std::string(colour.key) == "day_zenith_color");
    const Value start = default_value(colour);
    CHECK(std::string(format_value(colour, start)) == "0.060000,0.200000,0.850000,1.000000");
    Value back;
    CHECK(parse_value(colour, format_value(colour, start), back));
    CHECK(same_value(start, back));
    CHECK_FALSE(parse_value(colour, "0.1,0.2,0.3", back));
    CHECK_FALSE(parse_value(colour, "red,green,blue,alpha", back));
}

TEST_CASE("v1 settings table: a written table reads back as itself") {
    Store store = default_store();
    // A default is not a stored row: the file carries what someone chose, so a run does not
    // apply a default over its own flags.
    CHECK(format_file(store).find("render/distance") == std::string::npos);
    CHECK_FALSE(store.find("render/distance")->stored);
    store.set("render/distance", "16");
    store.set("gui/scale", "3");
    CHECK(store.find("render/distance")->stored);

    const std::string text = format_file(store);
    const auto load = parse_file(text, default_store());
    CHECK(load.messages.empty());
    CHECK(load.set_rows == 2);
    CHECK(load.store.find("render/distance")->stored);
    CHECK(load.store.find("render/distance")->text == "16");
    CHECK_FALSE(load.store.find("lighting/cloud_layers")->stored);
    CHECK(format_file(load.store) == text);
}

TEST_CASE("v1 settings table: one changed row leaves the rest at their defaults") {
    Store defaults = default_store();
    const std::string text = std::string("# a comment\n") +
                             "render/distance=16\n" +
                             "gui/scale=3\n" +
                             "render/fog_mode=1\n";
    const auto load = parse_file(text, defaults);
    CHECK(load.messages.empty());
    CHECK(load.set_rows == 3);
    // The three the file named.
    CHECK(load.store.find("render/distance")->text == "16");
    CHECK(load.store.find("gui/scale")->text == "3");
    CHECK(load.store.find("render/fog_mode")->text == "1");
    // And one it did not: the default's own text, unchanged.
    CHECK(load.store.find("lighting/cloud_layers")->text ==
          defaults.find("lighting/cloud_layers")->text);

    // Read the values back through the rows: distance 16, scale 3, fog mode 1.
    const Row* distance = row_at("render/distance");
    CHECK(distance != nullptr);
    const Row* scale = row_at("gui/scale");
    CHECK(scale != nullptr);
    const Row* fog = row_at("render/fog_mode");
    CHECK(fog != nullptr);
    if (distance != nullptr && scale != nullptr && fog != nullptr) {
        Value value;
        CHECK(parse_value(*distance, load.store.find("render/distance")->text, value));
        CHECK(value.number == 16.0);
        CHECK(parse_value(*scale, load.store.find("gui/scale")->text, value));
        CHECK(value.choice == 3);
        CHECK(parse_value(*fog, load.store.find("render/fog_mode")->text, value));
        CHECK(value.choice == 1);
    }
}

TEST_CASE("v1 settings table: a file with one bad line keeps the rest and says why") {
    const std::string text = "render/distance=12\n"
                             "render/distance\n"
                             "render/no_such_row=1\n"
                             "lighting/cloud_layers=many\n";
    const auto load = parse_file(text, default_store());
    CHECK(load.set_rows == 1);
    CHECK(load.messages.size() == 3);
    CHECK(load.store.find("render/distance")->text == "12");
    // The row whose value was not a number keeps the table's default.
    const Row* layers = row_at("lighting/cloud_layers");
    CHECK(layers != nullptr);
    if (layers != nullptr) {
        CHECK(load.store.find("lighting/cloud_layers")->text ==
              format_value(*layers, farlands::ui::default_value(*layers)));
    }
}

TEST_CASE("v1 settings table: a file written through a platform reads back as itself") {
    // The same file the run writes, through the same two calls and a real filesystem: the
    // text round trip above cannot catch an atomic write that lands nowhere.
    StdPlatform platform;
    const char* path = "build/quick/v1_table_test.cfg";
    (void)platform.remove_file(path);

    Store store = default_store();
    store.set("render/distance", "16");
    store.set("gui/scale", "3");
    std::string error;
    CHECK(save_file(platform, path, store, &error));
    CHECK(error.empty());

    const auto load = load_file(platform, path, default_store());
    CHECK(load.messages.empty());
    CHECK(load.set_rows == 2);
    CHECK(load.store.find("render/distance")->text == "16");
    CHECK(load.store.find("gui/scale")->text == "3");
    CHECK_FALSE(load.store.find("render/fog_mode")->stored);
    (void)platform.remove_file(path);
}

TEST_CASE("v1 settings table: V1's own four keys are not this table's business") {
    const std::string text = "look_sensitivity=0.004\n"
                             "frustum_culling=0\n"
                             "render/distance=8\n";
    const auto load = parse_file(text, default_store());
    // The two V1 keys carry no section, so this parser skips them silently: the launcher's
    // own reader owns them.
    CHECK(load.messages.empty());
    CHECK(load.set_rows == 1);
    CHECK(load.store.find("render/distance")->text == "8");
}

TEST_CASE("v1 settings table: the address of a row is its section and its key") {
    // Two of the Sky page's rows live under [render] and the rest under [lighting]; a table
    // that called them all one section would write the wrong address.
    CHECK(address_of(kLightingRows[0]) == "lighting/day_zenith_color");
    CHECK(cfg_path("render", "distance") == "render/distance");
    CHECK(row_at("render/godrays") != nullptr);
    CHECK(row_at("gui/scale") != nullptr);
}

TEST_CASE("v1 settings table: the makers' three gui rows are stored like the table's") {
    // The game saves the makers' rows with the settings table (`settings_menu_save.cpp:86-88`) and
    // no page of the table holds them, so they are rows here rather than page rows.
    const auto store = farlands::ui::table_file::default_store();
    CHECK(store.find("gui/skin_dark_mode") != nullptr);
    CHECK(store.find("gui/skin_noise") != nullptr);
    CHECK(store.find("gui/block_noise") != nullptr);
    // The game's own defaults: dark mode off, both noise sliders at 0.
    CHECK(store.find("gui/skin_dark_mode")->text == "0");
    CHECK(store.find("gui/block_noise")->text == "0");
    // They parse beside the shaders' block, which is not V1's `[gui]` rows' business.
    const auto loaded = farlands::ui::table_file::parse_file(
        "gui/skin_dark_mode=1\ngui/block_noise=40\n[shaders]\nshader_crt_on=1\n", store);
    CHECK(loaded.set_rows == 2);
    CHECK(loaded.messages.empty());
    CHECK(loaded.store.find("gui/skin_dark_mode")->text == "1");
    CHECK(loaded.store.find("gui/block_noise")->text == "40");
    // A value past the slider's end is the slider's end, as the page would clamp it.
    const auto clamped = farlands::ui::table_file::parse_file("gui/block_noise=500\n", store);
    CHECK(clamped.store.find("gui/block_noise")->text == "100");
    // And the rows the file carried are in the body a save writes.
    CHECK(farlands::ui::table_file::format_body(loaded.store).find("gui/block_noise=40") !=
          std::string::npos);
}
