// The Liquid Texture Lab's files and fields. See vk_liquid_screen.hpp.
//
// Split from `vk_liquid_screen.cpp` at the line cap: that file owns the state and the
// generation, this one the `.rgba`/`.json` pair under user://liquids, the load list
// scanned from the sidecars, the game's load/delete rules and the seed/name fields'
// commit path. The headless demo wrapper moved to
// `src/client/probes/vk_liquid_lab_screen_demo.cpp`.

#include "src/client/makers/vk_liquid_screen.hpp"

#include "core/platform.hpp"
#include "schematic/minimal_json.hpp"
#include "src/client/makers/vk_liquid_screen_internal.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

namespace vk1 {
namespace detail {

namespace {

namespace lab = VoxelEngine::liquid_lab;
namespace liquid = VoxelEngine::liquid;
namespace schematic = VoxelEngine::schematic;
namespace fd = liquid_screen_detail;

// One numeric member of a sidecar, or the fallback when absent or not a number.
double member_number(const schematic::JsonValue& root, const char* key, double fallback) {
    const schematic::JsonValue* value = root.member(key);
    return value != nullptr && value->is_number() ? value->as_number() : fallback;
}
bool member_bool(const schematic::JsonValue& root, const char* key, bool fallback) {
    const schematic::JsonValue* value = root.member(key);
    return value != nullptr && value->is_bool() ? value->as_bool() : fallback;
}

}  // namespace

void LiquidLabScreen::save() {
    if (!generated_) regenerate();
    const std::string base = lab::save_base(name_field_.text);
    const std::string pixels_path = lab::strip_path(base, "rgba");
    const std::string sidecar_path = lab::strip_path(base, "json");
    const std::vector<std::uint8_t> pixels = fd::strip_file(strip_, settings_.frame_time);
    const std::vector<std::uint8_t> sidecar = fd::sidecar_json(settings_, style_index_);
    if (!fd::write_file(pixels_path, pixels) || !fd::write_file(sidecar_path, sidecar)) {
        live_line_ = "save failed: " + pixels_path;
        std::printf("[v1] liquid lab screen: cannot save %s\n", pixels_path.c_str());
        std::fflush(stdout);
        return;
    }
    live_line_ = "saved " + base + " (.rgba + .json)";
    std::printf("[v1] liquid lab screen: saved %s (%zu bytes) and %s (%zu bytes)\n",
                pixels_path.c_str(), pixels.size(), sidecar_path.c_str(), sidecar.size());
    std::fflush(stdout);
    refresh_load_list();
}

void LiquidLabScreen::refresh_load_list() {
    load_names_.clear();
    const std::string dir = fd::real_path(std::string(lab::kSaveDir));
    std::error_code code;
    if (!std::filesystem::is_directory(dir, code)) return;
    for (const auto& entry : std::filesystem::directory_iterator(dir, code)) {
        if (!entry.is_regular_file(code)) continue;
        const std::string name = entry.path().filename().string();
        if (name.size() > 5 && name.substr(name.size() - 5) == ".json") {
            load_names_.push_back(name.substr(0, name.size() - 5));
        }
    }
    std::sort(load_names_.begin(), load_names_.end());
    // Land on the strip the name box is showing, as the game's refresh_load_list does.
    const std::string wanted = lab::save_base(name_field_.text);
    load_index_ = 0;
    for (int32_t i = 0; i < static_cast<int32_t>(load_names_.size()); ++i) {
        if (load_names_[static_cast<std::size_t>(i)] == wanted) {
            load_index_ = i;
            break;
        }
    }
    if (load_index_ >= static_cast<int32_t>(load_names_.size())) {
        load_index_ = load_names_.empty() ? 0 : static_cast<int32_t>(load_names_.size()) - 1;
    }
}

void LiquidLabScreen::apply_loaded_settings(const schematic::JsonValue& root) {
    // Every field the sidecar can carry, read back into the live Settings. Unknown keys
    // are ignored, as the game's Dictionary assignment would leave them unread.
    // The slider keys in the table's own order: the nine shape ints, the ten floats,
    // then the two ramp ints.
    static const char* const kKeys[] = {
        "resolution", "frames", "frame_time", "interpolate", "warmup_steps",
        "steps_per_frame", "shift_rows", "shift_period", "loop_window",
        "surface_divisor", "flow_coupling", "flow_gain", "surge_decay",
        "excite_chance", "excite_strength", "warp_shift", "field_scale",
        "ramp_curve", "grain", "ramp_stops", "posterize",
    };
    for (int32_t i = 0; i < lab::kSliderCount; ++i) {
        const double v = member_number(root, kKeys[i], -1.0);
        if (v >= 0.0) set_slider_value(i, v);
    }
    if (const schematic::JsonValue* k = root.member("kernel");
        k != nullptr && k->is_string()) {
        const std::string name = k->as_string();
        for (int32_t i = 0; i < 4; ++i) {
            if (name == liquid::kernel_name(static_cast<liquid::Kernel>(i))) {
                settings_.kernel = static_cast<liquid::Kernel>(i);
            }
        }
    }
    settings_.flow_box = member_bool(root, "flow_box", settings_.flow_box);
    settings_.wrap = member_bool(root, "wrap", settings_.wrap);
    settings_.loop = member_bool(root, "loop", settings_.loop);
    settings_.seed = static_cast<std::uint32_t>(
        static_cast<std::int64_t>(member_number(root, "seed", settings_.seed)));
    // The style name picks the preset index; the ramp is the flat 16-float array.
    if (const schematic::JsonValue* s = root.member("style");
        s != nullptr && s->is_string()) {
        const std::string name = s->as_string();
        for (int32_t i = 0; i < liquid::kStyleCount; ++i) {
            if (name == lab::kStyles[i]) style_index_ = i;
        }
    }
    if (const schematic::JsonValue* ramp = root.member("ramp");
        ramp != nullptr && ramp->is_array()) {
        const auto& items = ramp->items();
        for (int stop = 0; stop < liquid::kMaxRampStops &&
                            static_cast<int>(stop * 4) < static_cast<int>(items.size());
             ++stop) {
            for (int channel = 0; channel < 4; ++channel) {
                const std::size_t at = static_cast<std::size_t>(stop) * 4u +
                                       static_cast<std::size_t>(channel);
                if (at < items.size() && items[at].is_number()) {
                    settings_.ramp[stop][channel] =
                        static_cast<float>(items[at].as_number());
                }
            }
        }
    }
}

void LiquidLabScreen::load_selected() {
    if (load_names_.empty() || load_index_ < 0 ||
        load_index_ >= static_cast<int32_t>(load_names_.size())) {
        live_line_ = "load: nothing saved";
        return;
    }
    const std::string& name = load_names_[static_cast<std::size_t>(load_index_)];
    const std::string path = lab::strip_path(name, "json");
    std::string text;
    if (!fd::read_file(path, text)) {
        live_line_ = "load failed: " + path;
        std::printf("[v1] liquid lab screen: %s\n", live_line_.c_str());
        std::fflush(stdout);
        return;
    }
    schematic::JsonValue root;
    std::string error;
    if (!schematic::parse_json(text, root, &error) || !root.is_object()) {
        live_line_ = "load failed: " + name + ".json is not a settings object";
        std::printf("[v1] liquid lab screen: %s\n", live_line_.c_str());
        std::fflush(stdout);
        return;
    }
    apply_loaded_settings(root);
    // The name box follows the loaded strip, as the game's does.
    name_field_.clear();
    name_field_.insert(name);
    {
        char seed_text[24] = {};
        std::snprintf(seed_text, sizeof seed_text, "%u", settings_.seed);
        seed_field_.clear();
        seed_field_.insert(seed_text);
        seed_dirty_ = false;
    }
    live_line_ = "loaded " + name;
    std::printf("[v1] liquid lab screen: loaded %s\n", name.c_str());
    std::fflush(stdout);
    regenerate();
}

void LiquidLabScreen::delete_selected() {
    if (load_names_.empty() || load_index_ < 0 ||
        load_index_ >= static_cast<int32_t>(load_names_.size())) {
        live_line_ = "delete: nothing saved";
        return;
    }
    const std::string& name = load_names_[static_cast<std::size_t>(load_index_)];
    // V1 writes .rgba + .json; a strip the game saved leaves .png + .json, so both
    // pixel extensions go.
    fd::remove_file(lab::strip_path(name, "rgba"));
    fd::remove_file(lab::strip_path(name, "png"));
    fd::remove_file(lab::strip_path(name, "json"));
    live_line_ = "deleted " + name;
    std::printf("[v1] liquid lab screen: deleted %s\n", name.c_str());
    std::fflush(stdout);
    refresh_load_list();
}

void LiquidLabScreen::commit_seed() {
    // The game's LineEdit commits its text as the seed on submit and on focus exit:
    // the WHOLE trimmed text must be an integer (`is_valid_int`), and an invalid one
    // is thrown away by `refresh_widgets` rather than partially read.
    const std::string text = lab::trimmed(seed_field_.text);
    std::size_t at = 0;
    bool negative = false;
    if (at < text.size() && (text[at] == '-' || text[at] == '+')) {
        negative = text[at] == '-';
        ++at;
    }
    bool valid = at < text.size();
    std::uint64_t value = 0;
    for (; valid && at < text.size(); ++at) {
        const char c = text[at];
        if (c < '0' || c > '9') {
            valid = false;
            break;
        }
        value = value * 10u + static_cast<unsigned>(c - '0');
        if (value > 0xFFFFFFFFull) value = 0xFFFFFFFFull;
    }
    if (valid) {
        // `abs(to_int())`: the game's seed is an int64; V1's is a u32, so the same
        // wrap the roll's mask implies. The sign parses but abs() drops it.
        (void)negative;
        settings_.seed = static_cast<std::uint32_t>(value & 0x7FFFFFFFull);
        mark_changed();
    } else {
        // Invalid: the field goes back to showing the setting it holds.
        char back[24] = {};
        std::snprintf(back, sizeof back, "%u", settings_.seed);
        seed_field_.clear();
        seed_field_.insert(back);
    }
    seed_dirty_ = false;
}

void LiquidLabScreen::field_submit() { commit_seed(); }

void LiquidLabScreen::type_char(uint32_t codepoint) {
    if (!open_) return;
    if (seed_field_.focused) {
        if (seed_field_.insert(codepoint)) seed_dirty_ = true;
    } else if (name_field_.focused) {
        name_field_.insert(codepoint);
    }
}

void LiquidLabScreen::field_backspace() {
    if (!open_) return;
    if (seed_field_.focused) {
        if (seed_field_.backspace()) seed_dirty_ = true;
    } else if (name_field_.focused) {
        name_field_.backspace();
    }
}

bool LiquidLabScreen::text_focused() const {
    return open_ && (seed_field_.focused || name_field_.focused);
}

void LiquidLabScreen::scroll(double notches) {
    if (!open_ || notches == 0.0 || !laid_out_) return;
    const float most = std::max(0.0f, lay_.column_content_h - lay_.settings.h);
    // The ScrollContainer's own step: about a row a notch.
    scroll_ = std::clamp(scroll_ - static_cast<float>(notches) * panel::kSliderH,
                         0.0f, most);
}

int LiquidLabScreen::demo() {
    layout(VkExtent2D{1280, 720});
    layout_footer(nullptr);
    std::printf("[v1] liquid lab screen: panel %.0fx%.0f at %.0f,%.0f; settings %.0fx%.0f, "
                "preview %.0fx%.0f, footer %.0fx%.0f, column %.0f content %.0f, "
                "footer widgets %d\n",
                static_cast<double>(lay_.panel.w), static_cast<double>(lay_.panel.h),
                static_cast<double>(lay_.panel.x), static_cast<double>(lay_.panel.y),
                static_cast<double>(lay_.settings.w), static_cast<double>(lay_.settings.h),
                static_cast<double>(lay_.preview.w), static_cast<double>(lay_.preview.h),
                static_cast<double>(lay_.footer.w), static_cast<double>(lay_.footer.h),
                static_cast<double>(lay_.column_w), static_cast<double>(lay_.column_content_h),
                static_cast<int>(foot_.size()));
    settings_ = liquid::style_settings(liquid::Style::Water, 16);
    {
        char seed_text[24] = {};
        std::snprintf(seed_text, sizeof seed_text, "%u", settings_.seed);
        seed_field_.clear();
        seed_field_.insert(seed_text);
    }
    regenerate();
    const int32_t after_last = lab::next_frame(strip_.frames - 1, strip_.frames, strip_.looped);
    std::printf("[v1] liquid lab screen: after frame %d comes %d, thumbnails %d, "
                "load list %d\n",
                strip_.frames - 1, after_last, static_cast<int>(lab::kThumbnails),
                static_cast<int>(load_names_.size()));
    save();
    std::printf("[v1] liquid lab screen: %s\n",
                lab::live_answer(fd::kWorldLayerWidth, strip_.width).c_str());
    std::fflush(stdout);
    return 0;
}

}  // namespace detail
}  // namespace vk1
