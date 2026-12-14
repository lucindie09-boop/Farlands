#include "doctest.h"

#include "ui/v1_settings_file.hpp"

#include <cstdio>
#include <string>

using farlands::StdPlatform;
using farlands::ui::launcher::format_v1_settings;
using farlands::ui::launcher::load_v1_settings;
using farlands::ui::launcher::parse_v1_settings;
using farlands::ui::launcher::save_v1_settings;
using farlands::ui::launcher::V1Settings;

namespace {

const char* kPath = "build/quick/v1_settings_test.cfg";
const char* kTemp = "build/quick/v1_settings_test.cfg.tmp";
const char* kOther = "build/quick/v1_settings_other.cfg";

void clear_files() {
    StdPlatform platform;
    (void)platform.remove_file(kPath);
    (void)platform.remove_file(kTemp);
    (void)platform.remove_file(kOther);
}

} // namespace

TEST_CASE("v1 settings: a missing file is the defaults and says nothing") {
    clear_files();
    StdPlatform platform;
    V1Settings defaults;
    defaults.look_sensitivity = 0.004f;
    defaults.noisy_blocks = 40.0f;
    const auto loaded = load_v1_settings(platform, kPath, defaults);
    CHECK(loaded.known == 0);
    CHECK(loaded.messages.empty());
    CHECK(loaded.values.look_sensitivity == doctest::Approx(0.004f));
    CHECK(loaded.values.noisy_blocks == doctest::Approx(40.0f));
    CHECK(loaded.values.frustum_culling);
    CHECK_FALSE(loaded.values.far_field);
}

TEST_CASE("v1 settings: a save and a load round trip every field") {
    clear_files();
    StdPlatform platform;
    (void)platform.create_directories("build/quick");
    V1Settings written;
    written.look_sensitivity = 0.0065f;
    written.frustum_culling = false;
    written.noisy_blocks = 12.0f;
    written.far_field = true;
    std::string error;
    CHECK(save_v1_settings(platform, kPath, written, &error));
    CHECK(error.empty());

    // The file is text a person can read: one key a line, and a comment saying which file
    // it is -- the game's own, adopted at cut-over (D6), not a second one beside it.
    std::string text;
    CHECK(platform.read_text(kPath, text));
    CHECK(text.find("look_sensitivity=0.0065") != std::string::npos);
    CHECK(text.find("frustum_culling=0") != std::string::npos);
    CHECK(text.find("noisy_blocks=12") != std::string::npos);
    CHECK(text.find("far_field=1") != std::string::npos);
    CHECK(text.find("This is the game's settings.cfg") != std::string::npos);

    const auto loaded = load_v1_settings(platform, kPath, V1Settings{});
    CHECK(loaded.known == 4);
    CHECK(loaded.messages.empty());
    CHECK(loaded.values.look_sensitivity == doctest::Approx(0.0065f));
    CHECK_FALSE(loaded.values.frustum_culling);
    CHECK(loaded.values.noisy_blocks == doctest::Approx(12.0f));
    CHECK(loaded.values.far_field);
}

TEST_CASE("v1 settings: a kill mid-write leaves the previous file intact") {
    clear_files();
    StdPlatform platform;
    (void)platform.create_directories("build/quick");
    V1Settings first;
    first.look_sensitivity = 0.002f;
    first.noisy_blocks = 55.0f;
    CHECK(save_v1_settings(platform, kPath, first, nullptr));

    // The atomic write's shape: the bytes go to `<path>.tmp` and are renamed over the
    // target. A process killed between the two leaves the temp file, and the old file
    // is what the next launch reads.
    CHECK(platform.write_text(kTemp, "look_sensitivity=0.0"));
    const auto loaded = load_v1_settings(platform, kPath, V1Settings{});
    CHECK(loaded.values.look_sensitivity == doctest::Approx(0.002f));
    CHECK(loaded.values.noisy_blocks == doctest::Approx(55.0f));
    // The stray temp file is not the settings file, so it changed nothing: all four
    // lines of the previous file are still what loads.
    CHECK(loaded.known == 4);
    (void)platform.remove_file(kTemp);
}

TEST_CASE("v1 settings: a half-written file keeps what parses and reports the rest") {
    clear_files();
    StdPlatform platform;
    (void)platform.create_directories("build/quick");
    // The last line is cut off mid-value, exactly what a power failure leaves behind.
    const std::string text =
        "# Farlands V1 settings\n"
        "look_sensitivity=0.0050\n"
        "noisy_blocks=30\n"
        "frustum_cull";
    (void)platform.write_text(kPath, text);
    const auto loaded = load_v1_settings(platform, kPath, V1Settings{});
    CHECK(loaded.known == 2);
    CHECK(loaded.values.look_sensitivity == doctest::Approx(0.005f));
    CHECK(loaded.values.noisy_blocks == doctest::Approx(30.0f));
    // The truncated line is not a known key, so the default stands and one line says so.
    CHECK(loaded.values.frustum_culling);
    CHECK(loaded.messages.size() == 1);
    CHECK(loaded.messages[0].find("v1_settings.cfg:4") != std::string::npos);
}

TEST_CASE("v1 settings: unknown keys, bad values and range are each reported once") {
    clear_files();
    StdPlatform platform;
    (void)platform.create_directories("build/quick");
    const std::string text =
        "look_sensitivity=0.5000\n"   // beyond the maximum: clamped
        "frustum_culling=maybe\n"     // not a boolean: default kept
        "noisy_blocks=-40\n"          // under the minimum: clamped
        "resolution=1920x1080\n"      // unknown key: ignored
        "far_field=true_ish\n"        // not a boolean
        "\n"
        "# a comment\n"
        "far_field=on\n";
    (void)platform.write_text(kPath, text);
    auto loaded = parse_v1_settings(text, V1Settings{});

    // The clamp is the rule's, not the parser's: a value out of range is brought into it.
    CHECK(loaded.values.look_sensitivity == doctest::Approx(0.01f));
    CHECK(loaded.values.noisy_blocks == doctest::Approx(0.0f));
    CHECK(loaded.values.far_field);  // the later, valid line won
    // Three lines set a value (the two clamped ones and the last far_field); the other
    // three are one message each.
    CHECK(loaded.known == 3);
    CHECK(loaded.messages.size() == 3);
    bool saw_unknown = false;
    bool saw_bad_bool = false;
    for (const std::string& message : loaded.messages) {
        if (message.find("unknown key 'resolution'") != std::string::npos) saw_unknown = true;
        if (message.find("'frustum_culling=maybe'") != std::string::npos) saw_bad_bool = true;
    }
    CHECK(saw_unknown);
    CHECK(saw_bad_bool);
    clear_files();
}

TEST_CASE("v1 settings: the formatter and the parser agree on the round trip") {
    V1Settings settings;
    settings.look_sensitivity = 0.0012f;
    settings.frustum_culling = true;
    settings.noisy_blocks = 100.0f;
    settings.far_field = false;
    const std::string text = format_v1_settings(settings);
    const auto parsed = parse_v1_settings(text, V1Settings{});
    CHECK(parsed.messages.empty());
    CHECK(parsed.known == 4);
    CHECK(parsed.values.look_sensitivity == doctest::Approx(0.0012f).epsilon(0.01));
    CHECK(parsed.values.frustum_culling);
    CHECK(parsed.values.noisy_blocks == doctest::Approx(100.0f));
    CHECK_FALSE(parsed.values.far_field);
}

TEST_CASE("v1 settings: the file is the game's settings.cfg, the old name only imported") {
    // Adopted at cut-over (D6): V1's rows live in the game's own `settings.cfg`, so both
    // builds share one file and one compatibility surface. `v1_settings.cfg` is the one-time
    // import -- read while the new file is absent, never written again.
    const std::string path = farlands::ui::launcher::kV1SettingsPath;
    const std::string legacy = farlands::ui::launcher::kV1LegacySettingsPath;
    CHECK(path == "user://settings.cfg");
    CHECK(legacy == "user://v1_settings.cfg");
    CHECK(path != legacy);
}

TEST_CASE("v1 settings: a [shaders] block is not V1's rows and is not a mistake") {
    // The file now carries the Shaders page's rows in the game's own shape. They are neither one of
    // V1's four keys nor a malformed line, so this reader passes them by without a message -- the
    // block's own reader (`ui/shaders_page.hpp`) is the one that reads them.
    std::string text = format_v1_settings(V1Settings{});
    text += "render/distance=16\n";
    text += "[shaders]\nshader_crt_on=1\nanime_anime_flatten=0.50\n";
    const auto parsed = parse_v1_settings(text, V1Settings{});
    CHECK(parsed.messages.empty());
    CHECK(parsed.known == 4);
}
