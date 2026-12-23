#ifndef FARLANDS_VK_NAV_TRACE_INTERNAL_HPP
#define FARLANDS_VK_NAV_TRACE_INTERNAL_HPP

// The session recorder's shared half (`vk_nav_trace.cpp` and `vk_nav_trace_piles.cpp`): the
// one Recorder a run fills, its clock and its caps. Split out when the file cap forced the
// pile census into a file of its own; what was anonymous-namespace state is `internal::` now.

#include "core/base_types.hpp"

#include <chrono>
#include <cstdio>
#include <string>
#include <unordered_map>
#include <vector>

namespace vk1 {
namespace detail {
namespace nav_trace {
namespace internal {

// The game's own numbers (`nav_trace.hpp`): the file's caps.
inline constexpr int32_t kMaxLines = 4000;
inline constexpr double kSampleSeconds = 1.0;

struct Recorder {
    bool enabled = false;
    std::chrono::steady_clock::time_point start{};
    int32_t job = 0;
    int32_t plans = 0;
    int32_t found = 0;
    int32_t truncated = 0;
    int32_t failed = 0;
    std::vector<std::string> events;
    std::vector<std::string> player_lines;
    std::vector<std::string> samples;
    std::unordered_map<std::string, int32_t> drops;
    // The player tracker (`nav_trace_player.cpp`): last feet, last map, the still clock and
    // the sample clock.
    bool has_last = false;
    farlands::Vec3 last_at{};
    std::string last_map;
    double still_timer = 0.0;
    double next_sample = 0.0;
    double next_pile = 0.0;
};

inline Recorder& rec() {
    static Recorder state;
    return state;
}

inline double now_seconds(const Recorder& r) {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - r.start).count();
}

inline std::string stamp(const Recorder& r) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%7.2fs ", now_seconds(r));
    return buf;
}

inline void append_capped(std::vector<std::string>& lines, const std::string& line,
                          int32_t cap) {
    lines.push_back(line);
    while (static_cast<int32_t>(lines.size()) > cap) lines.erase(lines.begin());
}

} // namespace internal
} // namespace nav_trace
} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_NAV_TRACE_INTERNAL_HPP
