#ifndef FARLANDS_VK_LIQUID_SCREEN_INTERNAL_HPP
#define FARLANDS_VK_LIQUID_SCREEN_INTERNAL_HPP

// -----------------------------------------------------------------------------
// What the Liquid Lab's three .cpp files share: the `user://` path rule, the byte
// helpers, and the strip/sidecar writers. Split out at the line cap; everything
// here was file-local in vk_liquid_screen.cpp and is `inline` now that two files
// use it.
// -----------------------------------------------------------------------------

#include "render/liquid_texture.hpp"
#include "src/client/platform/vk_platform.hpp"

#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <vector>

namespace vk1 {
namespace detail {
namespace liquid_screen_detail {

namespace liquid = VoxelEngine::liquid;
namespace lab = VoxelEngine::liquid_lab;

// The world's liquid layer the Live answer measures against: the static 16 px atlas row.
inline constexpr int32_t kWorldLayerWidth = 16;
// The game's playback clock: `frame_time` ticks at 20 ticks a second
// (`liquid_texture_lab_internal.hpp` kTickRate).
inline constexpr double kTickRate = 20.0;

inline std::uint64_t digest_of(const std::vector<std::uint8_t>& bytes) {
    std::uint64_t hash = 1469598103934665603ull;
    for (const std::uint8_t byte : bytes) {
        hash ^= byte;
        hash *= 1099511628211ull;
    }
    return hash;
}

// `user://` becomes a real path: V1's own host when one is installed (a windowed run),
// and the plain `userdata/` a headless demo uses when it is not.
inline std::string real_path(const std::string& path) {
    const std::string prefix = "user://";
    if (path.rfind(prefix, 0) != 0) return path;
    std::string resolved;
    if (VkPlatform* host = VkPlatform::installed(); host != nullptr) {
        resolved = host->resolve("user://");
    }
    if (resolved.empty()) resolved = "userdata/";
    if (resolved.back() != '/' && resolved.back() != '\\') resolved += '/';
    return resolved + path.substr(prefix.size());
}

inline bool write_file(const std::string& path, const std::vector<std::uint8_t>& bytes) {
    const std::string real = real_path(path);
    std::error_code code;
    const std::filesystem::path parent = std::filesystem::path(real).parent_path();
    if (!parent.empty()) std::filesystem::create_directories(parent, code);
    std::ofstream out(real, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out.write(reinterpret_cast<const char*>(bytes.data()),
              static_cast<std::streamsize>(bytes.size()));
    return out.good();
}

inline bool read_file(const std::string& path, std::string& out) {
    const std::string real = real_path(path);
    std::ifstream in(real, std::ios::binary);
    if (!in) return false;
    out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return true;
}

inline bool remove_file(const std::string& path) {
    std::error_code code;
    return std::filesystem::remove(real_path(path), code);
}

inline double now_seconds() {
    return farlands::active_platform().monotonic_seconds();
}

// The strip file the animator reads: the header `vk_liquid.cpp` writes, then the RGBA
// pixels. V1's own format -- the game wrote a PNG strip; the `.rgba` is what V1's
// `vk_liquid` layer decodes.
inline std::vector<std::uint8_t> strip_file(const liquid::Strip& strip, int32_t frame_time) {
    std::vector<std::uint8_t> out;
    const auto put32 = [&out](std::uint32_t value) {
        for (int shift = 0; shift < 32; shift += 8) {
            out.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFu));
        }
    };
    for (const char c : std::string("FARLLIQ1")) out.push_back(static_cast<std::uint8_t>(c));
    put32(1);
    put32(static_cast<std::uint32_t>(strip.width));
    put32(static_cast<std::uint32_t>(strip.frames));
    put32(strip.looped ? 1u : 0u);
    put32(static_cast<std::uint32_t>(frame_time));
    put32(static_cast<std::uint32_t>(frame_time));
    out.insert(out.end(), strip.pixels.begin(), strip.pixels.end());
    return out;
}

// The sidecar's number formatting, shared by the writer below.
inline std::string json_number(double value) {
    char text[32] = {};
    std::snprintf(text, sizeof text, "%.6g", value);
    return std::string(text);
}

// The sidecar, in the game's own shape: one key a row, the style and the seed beside
// the switches, and the ramp as the flat 16-float array the game writes
// (`liquid_texture_gen.cpp` settings_to_dict).
inline std::vector<std::uint8_t> sidecar_json(const liquid::Settings& s,
                                              int32_t style_index) {
    const auto number = json_number;
    std::string out = "{\n";
    out += std::string("  \"style\": \"") + lab::kStyles[style_index] + "\",\n";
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
    out += std::string("  \"loop\": ") + (s.loop ? "true" : "false") + ",\n";
    out += "  \"ramp\": [";
    for (int stop = 0; stop < liquid::kMaxRampStops; ++stop) {
        for (int channel = 0; channel < 4; ++channel) {
            if (stop != 0 || channel != 0) out += ", ";
            out += number(s.ramp[stop][channel]);
        }
    }
    out += "]\n";
    out += "}\n";
    return std::vector<std::uint8_t>(out.begin(), out.end());
}

}  // namespace liquid_screen_detail
}  // namespace detail
}  // namespace vk1

#endif  // FARLANDS_VK_LIQUID_SCREEN_INTERNAL_HPP
