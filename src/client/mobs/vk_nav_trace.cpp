// The navigation trace: the breadcrumb the frame walk keeps and the line the summary prints.
// See vk_nav_trace.hpp for what it is and what it deliberately cannot say.

#include "src/client/mobs/vk_nav_trace.hpp"

#include "src/client/render/vk_ghost.hpp"
#include "src/client/mobs/vk_mobs.hpp"
#include "src/client/mobs/vk_nav_trace_internal.hpp"
#include "src/client/ui/vk_overlay.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <string>
#include <unordered_map>
#include <vector>

#include "core/block_types.hpp"
#include "core/chunk_map.hpp"

namespace vk1 {
namespace detail {
namespace nav_trace {

using internal::append_capped;
using internal::kMaxLines;
using internal::kSampleSeconds;
using internal::Recorder;
using internal::rec;
using internal::stamp;

namespace {

// Amber: the paste ghost is cyan, a hitbox is red and the chunk lattice is cold blue, so a fourth
// trace colour has to be one no mark above takes.
constexpr float kTrailColour[3] = {1.0f, 0.72f, 0.25f};

struct Cell {
    int32_t x = 0;
    int32_t y = 0;
    int32_t z = 0;

    [[nodiscard]] bool operator==(const Cell& other) const noexcept {
        return x == other.x && y == other.y && z == other.z;
    }
};

// One body's own state: the cell it stood in when last looked at, when it arrived there, and the
// cells it has left behind. `arrived` is a clock, not a counter: a run that stalls for a third of
// a second should read as stalled.
struct Body {
    bool seen = false;
    Cell at{};
    std::chrono::steady_clock::time_point arrived{};
    std::vector<Cell> trail;
};

// A body's state is its spawn order, which is the order `MobSim::body_feet` and the summary both
// walk. A body that dies moves the indices down, so the trail of the last body can be picked up
// by a new one for a frame; that is a debug line's cost, not the world's.
std::vector<Body>& bodies() {
    static std::vector<Body> state;
    return state;
}

[[nodiscard]] Cell cell_of(const farlands::Vec3& at) {
    return Cell{static_cast<int32_t>(std::floor(at.x)), static_cast<int32_t>(std::floor(at.y)),
                static_cast<int32_t>(std::floor(at.z))};
}

} // namespace

void frame(const MobSim& mobs) {
    std::vector<Body>& state = bodies();
    const int32_t alive = mobs.alive_count();
    const int32_t counted = alive < kBodyMax ? alive : kBodyMax;
    const auto now = std::chrono::steady_clock::now();
    state.resize(static_cast<size_t>(counted));
    for (int32_t i = 0; i < counted; ++i) {
        Body& body = state[static_cast<size_t>(i)];
        const Cell here = cell_of(mobs.body_feet(i));
        if (!body.seen) {
            body.seen = true;
            body.at = here;
            body.arrived = now;
            body.trail.clear();
            body.trail.push_back(here);
            continue;
        }
        if (body.at == here) continue;
        // A new cell: the body moved, so the rise it was pressed at is behind it and the clock
        // starts again from this cell.
        body.at = here;
        body.arrived = now;
        if (body.trail.size() >= static_cast<size_t>(kTrailMax)) {
            body.trail.erase(body.trail.begin());
        }
        body.trail.push_back(here);
    }
}

void overlay(Overlay& out) {
    // Newest cells first, so a trail longer than the cap loses its tail rather than its head: the
    // cells near the body are the ones a reader is asking about.
    int32_t drawn = 0;
    for (const Body& body : bodies()) {
        for (size_t i = body.trail.size(); i > 0 && drawn < kTrailMax; --i) {
            const Cell& cell = body.trail[i - 1];
            draw_cell_ghost(out, cell.x, cell.y, cell.z, cell.x, cell.y, cell.z, kTrailColour);
            ++drawn;
        }
        if (drawn >= kTrailMax) break;
    }
}

void report(int32_t index, const char* name, const char* mode, int32_t cells_left, bool has_head,
            const farlands::Vec3& head, int32_t replans, const char* reason) {
    const std::vector<Body>& state = bodies();
    double still = 0.0;
    Cell at{};
    bool seen = false;
    if (index >= 0 && static_cast<size_t>(index) < state.size()) {
        const Body& body = state[static_cast<size_t>(index)];
        seen = body.seen;
        at = body.at;
        if (seen) {
            const auto now = std::chrono::steady_clock::now();
            still = std::chrono::duration<double>(now - body.arrived).count();
        }
    }
    const Cell head_cell = has_head ? cell_of(head) : Cell{};
    // The re-plan tally: the count always, the reason word only when one was set, so a body whose
    // route never changed reads the same as before plus `replans 0`.
    char tally[128];
    if (reason != nullptr && reason[0] != '\0') {
        std::snprintf(tally, sizeof(tally), ", replans %d (%s)", replans, reason);
    } else {
        std::snprintf(tally, sizeof(tally), ", replans %d", replans);
    }
    std::printf("[v1] nav trace: %s mode '%s', %d cells left, head %d,%d,%d, still %.1f s in "
                "%d,%d,%d%s%s\n",
                name != nullptr ? name : "body", mode != nullptr ? mode : "idle", cells_left,
                head_cell.x, head_cell.y, head_cell.z, still, at.x, at.y, at.z, tally,
                seen ? "" : " (no breadcrumb: the frame walk never saw this body)");
    std::fflush(stdout);
}

// ---------------------------------------------------------------------------
// The session recorder: the game's `NavTrace` (`src/godot_bindings/nav_trace.*`) in V1's own
// types. Same file shape, same column formats where the numbers exist, same caps.
// ---------------------------------------------------------------------------
namespace {

// The recorder's own state and helpers live in `vk_nav_trace_internal.hpp` (the pile census
// shares them from `vk_nav_trace_piles.cpp`); what is here is this file's own constants.
constexpr int32_t kSampleMobs = 16;
constexpr int32_t kConsoleTail = 40;
constexpr int32_t kConsoleSamples = 6;
constexpr int32_t kMaxPlayerLines = 800;
constexpr int32_t kPlayerScanUp = 6;
constexpr int32_t kPlayerScanDown = 8;
constexpr double kPlayerStep = 0.2;
constexpr double kStillSampleSeconds = 0.25;
constexpr int32_t kPathCellsShown = 6;

std::string cell_text(const farlands::Vec3& at) {
    char buf[48];
    std::snprintf(buf, sizeof(buf), "(%d, %d, %d)", static_cast<int>(std::floor(at.x)),
                  static_cast<int>(std::floor(at.y)), static_cast<int>(std::floor(at.z)));
    return buf;
}

std::string fixed2(double value) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.2f", value);
    return buf;
}

// The 3x3 of column tops around a feet position, the game's `column_map`: rows z-1, z, z+1 and
// columns x-1, x, x+1; `0` the floor under the feet, negatives holes, `X` nothing in reach.
// Anything not air counts as a block -- a liquid is not a floor.
std::string column_map(const VoxelEngine::ChunkMap& map, const farlands::Vec3& at) {
    const int32_t x = static_cast<int32_t>(std::floor(at.x));
    const int32_t y = static_cast<int32_t>(std::floor(at.y));
    const int32_t z = static_cast<int32_t>(std::floor(at.z));
    std::string rows;
    for (int32_t dz = -1; dz <= 1; ++dz) {
        std::string row;
        for (int32_t dx = -1; dx <= 1; ++dx) {
            int32_t top = 255;
            // Strictly greater, the game's own band: +6 .. -7.
            for (int32_t dy = kPlayerScanUp; dy > -kPlayerScanDown; --dy) {
                if (map.get_block_world(x + dx, y + dy, z + dz) !=
                    static_cast<int>(VoxelEngine::BlockIDs::AIR)) {
                    top = dy;
                    break;
                }
            }
            if (dx > -1) row += ",";
            row += top == 255 ? std::string("X") : std::to_string(top + 1);
        }
        if (dz > -1) rows += " / ";
        rows += row;
    }
    return "[" + rows + "]";
}

// `nav_trace_player.cpp::track_player`: a line when the feet cell changes, when the body has
// moved a fifth of a block, or -- at a quarter-second pace for a still one -- when the blocks
// around it have changed under it.
void track_player(Recorder& r, const VoxelEngine::ChunkMap* map, const farlands::Vec3& at,
                  double delta) {
    if (map == nullptr) return;
    farlands::Vec3 step{0.0f, 0.0f, 0.0f};
    const bool has_step = r.has_last;
    if (has_step) {
        step.x = at.x - r.last_at.x;
        step.y = at.y - r.last_at.y;
        step.z = at.z - r.last_at.z;
    }
    const double moved_gap = has_step
                                 ? std::sqrt(static_cast<double>(step.x) * step.x +
                                             static_cast<double>(step.y) * step.y +
                                             static_cast<double>(step.z) * step.z)
                                 : 0.0;
    const bool moved = !has_step || moved_gap >= kPlayerStep;
    const bool cell_changed =
        !has_step || static_cast<int32_t>(std::floor(at.x)) !=
                         static_cast<int32_t>(std::floor(r.last_at.x)) ||
                     static_cast<int32_t>(std::floor(at.y)) !=
                         static_cast<int32_t>(std::floor(r.last_at.y)) ||
                     static_cast<int32_t>(std::floor(at.z)) !=
                         static_cast<int32_t>(std::floor(r.last_at.z));
    // The map is the expensive question and it is asked LAST, at the still player's own pace.
    std::string maptext;
    if (!moved && !cell_changed) {
        r.still_timer -= delta;
        if (r.still_timer > 0.0) return;
        r.still_timer = kStillSampleSeconds;
        maptext = column_map(*map, at);
        if (maptext == r.last_map) return;
    } else {
        r.still_timer = kStillSampleSeconds;
        maptext = column_map(*map, at);
    }
    r.last_at = at;
    r.has_last = true;
    r.last_map = maptext;
    std::string line = stamp(r) + "player feet=(" + fixed2(at.x) + ", " + fixed2(at.y) + ", " +
                       fixed2(at.z) + ") cell=" + cell_text(at) + " step=";
    if (has_step) {
        line += "(" + fixed2(step.x) + ", " + fixed2(step.y) + ", " + fixed2(step.z) + ")";
    } else {
        line += "first";
    }
    line += " 3x3=" + maptext;
    append_capped(r.player_lines, line, kMaxPlayerLines);
}

// `nav_trace_session.cpp::sample`: once a second, the player and the nearest bodies' own state
// words, the game's `trace_state` read off `body_label`.
void sample(Recorder& r, const MobSim& mobs, const farlands::Vec3* player_feet) {
    std::string at = "none";
    farlands::Vec3 origin{0.0f, 0.0f, 0.0f};
    if (player_feet != nullptr) {
        at = cell_text(*player_feet);
        origin = *player_feet;
    }
    const int32_t alive = mobs.alive_count();
    std::vector<std::pair<double, int32_t>> order;
    order.reserve(static_cast<size_t>(alive));
    for (int32_t i = 0; i < alive; ++i) {
        const farlands::Vec3 feet = mobs.body_feet(i);
        const double dx = static_cast<double>(feet.x) - origin.x;
        const double dy = static_cast<double>(feet.y) - origin.y;
        const double dz = static_cast<double>(feet.z) - origin.z;
        order.emplace_back(dx * dx + dy * dy + dz * dz, i);
    }
    std::sort(order.begin(), order.end());
    const int32_t shown = alive < kSampleMobs ? alive : kSampleMobs;
    std::string line = stamp(r) + "player=" + at;
    int32_t written = 0;
    for (int32_t i = 0; i < shown; ++i) {
        const char* name = nullptr;
        const char* state = nullptr;
        if (!mobs.body_label(order[static_cast<size_t>(i)].second, &name, &state)) continue;
        line += " | ";
        line += name != nullptr ? name : "?";
        char uid[12];
        std::snprintf(uid, sizeof(uid), "#%d", order[static_cast<size_t>(i)].second);
        line += uid;
        line += " ";
        line += state != nullptr ? state : "?";
        const farlands::Vec3 feet = mobs.body_feet(order[static_cast<size_t>(i)].second);
        line += " at=" + cell_text(feet);
        char dist[24];
        std::snprintf(dist, sizeof(dist), " d=%.1f",
                      std::sqrt(order[static_cast<size_t>(i)].first));
        line += dist;
        ++written;
    }
    if (alive > written) {
        line += " | (+" + std::to_string(alive - written) + " more mobs not sampled)";
    }
    append_capped(r.samples, line, kMaxLines);
}

} // namespace

void tick(const MobSim& mobs, const VoxelEngine::ChunkMap* map,
                     const farlands::Vec3* player_feet, double delta) {
    Recorder& r = rec();
    if (!r.enabled) {
        // The game's `install_trace`: the recorder exists from the first body on, and only then.
        if (mobs.alive_count() <= 0) return;
        r.enabled = true;
        r.start = std::chrono::steady_clock::now();
    }
    if (player_feet != nullptr) track_player(r, map, *player_feet, delta);
    r.next_sample -= delta;
    if (r.next_sample <= 0.0) {
        r.next_sample = kSampleSeconds;
        sample(r, mobs, player_feet);
    }
}

void say(const char* text) {
    Recorder& r = rec();
    if (!r.enabled || text == nullptr) return;
    append_capped(r.events, stamp(r) + text, kMaxLines);
}

int32_t plan_asked(const char* role, const farlands::Vec3& from,
                           const farlands::Vec3& to, int32_t node_cap) {
    Recorder& r = rec();
    if (!r.enabled) return 0;
    ++r.plans;
    ++r.job;
    char buf[256];
    // The game's ASK line; `budget` is the field's node cap where the game prints expansions
    // and milliseconds -- V1's planner bounds nodes, not clock.
    std::snprintf(buf, sizeof(buf), "ASK  %4d %-8s from=%s to=%s budget=%d", r.job,
                  role != nullptr ? role : "?", cell_text(from).c_str(), cell_text(to).c_str(),
                  node_cap);
    append_capped(r.events, stamp(r) + buf, kMaxLines);
    return r.job;
}

void plan_answered(const char* role, const std::vector<farlands::Vec3>& route,
                   bool truncated, int32_t job, double search_ms, int64_t expansions,
                   const char* error) {
    Recorder& r = rec();
    if (!r.enabled) return;
    const bool found = !route.empty();
    if (found) {
        ++r.found;
    } else {
        ++r.failed;
    }
    if (truncated) ++r.truncated;
    std::string end = "none";
    if (found) end = cell_text(route.back());
    // The ask's own number, not the counter's: worker answers land frames later, when the
    // counter already names a newer ask. 0 is an answer that never had an ask line.
    const int32_t plan_job = job > 0 ? job : r.job;
    std::string line = stamp(r) + "PLAN " + std::to_string(plan_job) + " " +
                       (role != nullptr ? role : "?") + " found=" + (found ? "1" : "0") +
                       " truncated=" + (truncated ? "1" : "0") +
                       " nodes=" + std::to_string(route.size()) + " end=" + end +
                       " path=";
    const size_t shown = route.size() < static_cast<size_t>(kPathCellsShown)
                             ? route.size()
                             : static_cast<size_t>(kPathCellsShown);
    for (size_t i = 0; i < shown; ++i) {
        if (i > 0) line += ">";
        line += cell_text(route[i]);
    }
    if (route.size() > shown) {
        line += " (+" + std::to_string(route.size() - shown) + ")";
    }
    // The game's own tail: ` ms=X.X exp=N error="..."`.
    char tail[160];
    std::snprintf(tail, sizeof(tail), " ms=%.1f exp=%lld error=\"%s\"", search_ms,
                  static_cast<long long>(expansions), error != nullptr ? error : "");
    line += tail;
    append_capped(r.events, line, kMaxLines);
}

void route_taken(const char* name, int32_t uid, const std::vector<farlands::Vec3>& route,
                 bool replaced) {
    Recorder& r = rec();
    if (!r.enabled || route.empty()) return;
    char who[64];
    std::snprintf(who, sizeof(who), "%s#%d", name != nullptr ? name : "?", uid);
    std::string line = stamp(r) + "TAKE " + who +
                       (replaced ? " replaced" : "        ") + " n=" +
                       std::to_string(route.size()) + " head=" + cell_text(route.front()) +
                       " tail=" + cell_text(route.back());
    append_capped(r.events, line, kMaxLines);
}

void route_dropped(const char* reason, const farlands::Vec3& at, int32_t route_left) {
    Recorder& r = rec();
    if (!r.enabled) return;
    r.drops[reason != nullptr ? reason : "?"] += 1;
    char buf[256];
    std::snprintf(buf, sizeof(buf), "route dropped: %s (at=%s,%s,%s route=%d)",
                  reason != nullptr ? reason : "?", fixed2(at.x).c_str(), fixed2(at.y).c_str(),
                  fixed2(at.z).c_str(), route_left);
    append_capped(r.events, stamp(r) + buf, kMaxLines);
}

void write_session(const char* path) {
    Recorder& r = rec();
    if (!r.enabled) return;
    std::vector<std::string> lines;
    lines.push_back("# Farlands nav trace");
    char summary[160];
    std::snprintf(summary, sizeof(summary), "plans %d: found %d, truncated %d, failed %d",
                  r.plans, r.found, r.truncated, r.failed);
    lines.push_back(summary);
    if (!r.drops.empty()) {
        std::string dropped = "route drops:";
        for (const auto& [reason, count] : r.drops) {
            dropped += " " + reason + " " + std::to_string(count) + ",";
        }
        if (!dropped.empty() && dropped.back() == ',') dropped.pop_back();
        lines.push_back(dropped);
    }
    lines.push_back("");
    lines.push_back("# events -- plans asked for and answered, and the chase's own decisions");
    for (const std::string& line : r.events) lines.push_back(line);
    lines.push_back("");
    lines.push_back("# player -- every step: exact feet, the cell, the step since the last "
                    "line, and the 3x3 of column tops around the feet");
    lines.push_back("#   rows are z-1, z, z+1 and columns x-1, x, x+1; 0 = the floor under "
                    "the feet, 1 = a block at the feet's level, -1 = a hole one deep, X = "
                    "nothing in reach");
    for (const std::string& line : r.player_lines) lines.push_back(line);
    lines.push_back("");
    lines.push_back("# samples -- once a second: the player, then every mob");
    for (const std::string& line : r.samples) lines.push_back(line);

    std::ofstream out(path, std::ios::trunc);
    if (!out) {
        std::printf("[v1] nav trace: could not write %s\n", path != nullptr ? path : "?");
        std::fflush(stdout);
        return;
    }
    for (const std::string& line : lines) out << line << '\n';
    out.close();

    std::printf("--- Farlands nav trace: %d plans, found %d, truncated %d, failed %d ---\n",
                r.plans, r.found, r.truncated, r.failed);
    std::printf("full trace: %s\n", path);
    const size_t event_tail = r.events.size() < static_cast<size_t>(kConsoleTail)
                                  ? 0
                                  : r.events.size() - static_cast<size_t>(kConsoleTail);
    for (size_t i = event_tail; i < r.events.size(); ++i) {
        std::printf("%s\n", r.events[i].c_str());
    }
    const size_t sample_tail = r.samples.size() < static_cast<size_t>(kConsoleSamples)
                                   ? 0
                                   : r.samples.size() - static_cast<size_t>(kConsoleSamples);
    for (size_t i = sample_tail; i < r.samples.size(); ++i) {
        std::printf("%s\n", r.samples[i].c_str());
    }
    std::fflush(stdout);
}

} // namespace nav_trace
} // namespace detail
} // namespace vk1
