// The Liquid Texture Lab, headless. See vk_liquid_lab.hpp.
//
// The panel's table and its three decisions are `render/liquid_lab_state.hpp`; the layout is
// `ui/liquid_lab_panel.hpp`; the strip is the same generator `--liquid-demo` plays. What this
// file adds is the reading: the rows with their ranges, a generated strip's digest, the seam's
// next frame, the two files a save writes, the live push's answer, and the settings sidecar
// itself -- the one part of a save V1 can write without an image encoder.

#include "tools/vk/vk_liquid_lab.hpp"

#include "render/liquid_lab_state.hpp"
#include "render/liquid_texture.hpp"
#include "ui/liquid_lab_panel.hpp"

#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <system_error>
#include <string>
#include <vector>

namespace vk1 {
namespace detail {

namespace {

namespace lab = VoxelEngine::liquid_lab;
namespace liquid = VoxelEngine::liquid;

// FNV-1a over the strip's pixels: two runs of one preset must hash alike, and a different
// preset must not. The same digest `--liquid-demo` prints, so the two runs can be compared.
std::uint64_t digest_of(const std::vector<std::uint8_t>& bytes) {
    std::uint64_t hash = 1469598103934665603ull;
    for (const std::uint8_t byte : bytes) {
        hash ^= byte;
        hash *= 1099511628211ull;
    }
    return hash;
}

// The settings sidecar, in the game's own shape: one object, one key a row, the seed and the
// three switches beside them. The game wrote `JSON::stringify(settings_)`; V1 has no JSON
// writer, so the same keys are written by hand, in the panel's order.
std::string sidecar_json(const liquid::Settings& s) {
    const auto number = [](double value) {
        char text[32] = {};
        std::snprintf(text, sizeof text, "%.4g", value);
        return std::string(text);
    };
    std::string out = "{\n";
    out += "  \"resolution\": " + std::to_string(s.resolution) + ",\n";
    out += "  \"frames\": " + std::to_string(s.frames) + ",\n";
    out += "  \"frame_time\": " + std::to_string(s.frame_time) + ",\n";
    out += "  \"interpolate\": " + std::to_string(s.interpolate) + ",\n";
    out += "  \"warmup_steps\": " + std::to_string(s.warmup_steps) + ",\n";
    out += "  \"steps_per_frame\": " + std::to_string(s.steps_per_frame) + ",\n";
    out += "  \"shift_rows\": " + std::to_string(s.shift_rows) + ",\n";
    out += "  \"shift_period\": " + std::to_string(s.shift_period) + ",\n";
    out += "  \"loop_window\": " + std::to_string(s.loop_window) + ",\n";
    out += "  \"surface_divisor\": " + number(s.surface_divisor) + ",\n";
    out += "  \"flow_coupling\": " + number(s.flow_coupling) + ",\n";
    out += "  \"flow_gain\": " + number(s.flow_gain) + ",\n";
    out += "  \"surge_decay\": " + number(s.surge_decay) + ",\n";
    out += "  \"excite_chance\": " + number(s.excite_chance) + ",\n";
    out += "  \"excite_strength\": " + number(s.excite_strength) + ",\n";
    out += "  \"warp_shift\": " + number(s.warp_shift) + ",\n";
    out += "  \"field_scale\": " + number(s.field_scale) + ",\n";
    out += "  \"ramp_curve\": " + number(s.ramp_curve) + ",\n";
    out += "  \"grain\": " + number(s.grain) + ",\n";
    out += "  \"ramp_stops\": " + std::to_string(s.ramp_stops) + ",\n";
    out += "  \"posterize\": " + std::to_string(s.posterize) + ",\n";
    out += "  \"seed\": " + std::to_string(s.seed) + ",\n";
    out += std::string("  \"kernel\": \"") + liquid::kernel_name(s.kernel) + "\",\n";
    out += std::string("  \"flow_box\": ") + (s.flow_box ? "true" : "false") + ",\n";
    out += std::string("  \"wrap\": ") + (s.wrap ? "true" : "false") + ",\n";
    out += std::string("  \"loop\": ") + (s.loop ? "true" : "false") + "\n";
    out += "}\n";
    return out;
}

// `user://` becomes `user/`, the same prefix the platform resolves, and the directory is made
// first: a headless demo has no platform set up to do either.
bool write_sidecar(const std::string& path, const std::string& text) {
    std::string real = path;
    const std::string prefix = "user://";
    if (real.rfind(prefix, 0) == 0) real = "user/" + real.substr(prefix.size());
    std::error_code code;
    std::filesystem::create_directories(std::filesystem::path(real).parent_path(), code);
    std::ofstream file(real, std::ios::binary);
    if (!file) return false;
    file.write(text.data(), static_cast<std::streamsize>(text.size()));
    return file.good();
}

} // namespace

int run_liquid_lab_demo() {
    // --- the panel ------------------------------------------------------------
    std::printf("[v1] liquid lab: %d sliders in %d sections, %d checks, %d kernels, %d styles, "
                "%d targets\n",
                static_cast<int>(lab::kSliderCount), static_cast<int>(lab::kSectionCount),
                static_cast<int>(lab::kCheckCount + lab::kLoopCheckCount),
                static_cast<int>(lab::kKernelCount), static_cast<int>(lab::kStyleCount),
                static_cast<int>(lab::kTargetCount));
    for (int32_t i = 0; i < lab::kSectionCount; ++i) {
        const lab::Section& section = lab::kSections[i];
        std::printf("[v1] liquid lab: section '%s' rows %d-%d\n", section.title,
                    static_cast<int>(section.first),
                    static_cast<int>(section.first + section.count - 1));
    }
    for (int32_t i = 0; i < lab::kSliderCount; ++i) {
        const lab::SliderRow& row = lab::kSliders[i];
        std::printf("[v1] liquid lab: row '%s' key '%s' %.3g..%.3g step %.3g%s\n", row.label,
                    row.key, row.low, row.high, row.step, row.integral ? " whole" : "");
    }
    for (int32_t i = 0; i < lab::kCheckCount; ++i) {
        std::printf("[v1] liquid lab: check '%s' key '%s'\n", lab::kChecks[i].label,
                    lab::kChecks[i].key);
    }
    std::printf("[v1] liquid lab: check '%s' key '%s'\n", lab::kLoopChecks[0].label,
                lab::kLoopChecks[0].key);

    // --- the panel's layout ---------------------------------------------------
    const farlands::ui::liquid_lab_panel::Layout layout =
        farlands::ui::liquid_lab_panel::layout_of(1280.0f, 720.0f);
    std::printf("[v1] liquid lab: layout panel %.0fx%.0f, settings %.0fx%.0f, preview "
                "%.0fx%.0f, footer %.0fx%.0f, column %.0f content %.0f, live %.0fx%.0f, "
                "tiled %.0fx%.0f, sheet %.0fx%.0f, %d thumbs of %.0f\n",
                static_cast<double>(layout.panel.w), static_cast<double>(layout.panel.h),
                static_cast<double>(layout.settings.w), static_cast<double>(layout.settings.h),
                static_cast<double>(layout.preview.w), static_cast<double>(layout.preview.h),
                static_cast<double>(layout.footer.w), static_cast<double>(layout.footer.h),
                static_cast<double>(layout.column_w),
                static_cast<double>(layout.column_content_h),
                static_cast<double>(layout.live_box.w), static_cast<double>(layout.live_box.h),
                static_cast<double>(layout.tiled_box.w),
                static_cast<double>(layout.tiled_box.h),
                static_cast<double>(layout.sheet_box.w),
                static_cast<double>(layout.sheet_box.h),
                static_cast<int>(lab::kThumbnails),
                static_cast<double>(layout.thumbs[0].w));

    // --- a strip, through the same generator the animator plays ---------------
    const liquid::Settings settings = liquid::style_settings(liquid::Style::Water, 16);
    const liquid::Strip strip = liquid::generate(settings);
    std::printf("[v1] liquid lab: strip %dx%d, %d frames, %s, digest %016llx\n", strip.width,
                strip.frame_size, strip.frames, strip.looped ? "looped" : "not looped",
                static_cast<unsigned long long>(digest_of(strip.pixels)));

    // --- the seam -------------------------------------------------------------
    const int32_t after_last = lab::next_frame(strip.frames - 1, strip.frames, strip.looped);
    std::printf("[v1] liquid lab: after frame %d comes %d (loop %d, frames %d)\n",
                strip.frames - 1, after_last, strip.looped ? 1 : 0, strip.frames);

    // --- the save -------------------------------------------------------------
    const std::string base = lab::save_base("  ");
    const std::string pixels = lab::strip_path(base, "rgba");
    const std::string sidecar = lab::strip_path(base, "json");
    std::printf("[v1] liquid lab: save '%s' -> %s + %s\n", base.c_str(), pixels.c_str(),
                sidecar.c_str());
    if (!write_sidecar(sidecar, sidecar_json(settings))) {
        std::fprintf(stderr, "vulkan_v1: cannot write %s\n", sidecar.c_str());
        return 1;
    }
    std::printf("[v1] liquid lab: wrote %s (%zu bytes)\n", sidecar.c_str(),
                sidecar_json(settings).size());

    // --- the live push --------------------------------------------------------
    std::printf("[v1] liquid lab: %s\n", lab::live_answer(strip.width, strip.width).c_str());
    std::printf("[v1] liquid lab: %s\n", lab::live_answer(strip.width * 2, strip.width).c_str());
    std::fflush(stdout);
    return 0;
}

} // namespace detail
} // namespace vk1
