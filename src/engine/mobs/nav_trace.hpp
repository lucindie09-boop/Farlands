#ifndef FARLANDS_NAV_TRACE_HPP
#define FARLANDS_NAV_TRACE_HPP

// -----------------------------------------------------------------------------
// The navigation trace: what a body's route is doing, and where it has been.
//
// The game's recorder (`src/godot_bindings/nav_trace.hpp`) watches every plan a goblin asks
// for and writes `user://nav_trace.txt`. This is the V1 half of the same idea, smaller: a route
// is invisible, so a body pressed at a rise and a body walking the long way round look alike in
// the picture, and the only way to tell them apart is to read the route's numbers.
//
// Two halves, both fed from the frame:
//
//   * `frame` walks every live body once a frame from `MobSim::body_feet` and keeps, a body, the
//     cell it is standing in and the cells it has left behind (a breadcrumb trail). A body that
//     has not changed cell since the last look is stuck, and the seconds it has been there are
//     read off the steady clock rather than a frame count: a slow frame must not read as a
//     calm one. `trail_cells` hands the trail to the client's debug overlay, which is the only
//     part of this file that needs a renderer.
//   * `overlay` (client-side, `src/client/render/vk_debug_marks.cpp`) draws that trail as thin
//     amber wire boxes -- one a cell, at most `kTrailMax` cells in the whole frame, oldest
//     dropped first. Amber because the paste ghost is cyan and a hitbox is red, and amber is a
//     colour no block in the world has.
//
// The printed line comes from `MobSim::print_summary`, which is the one place that can see a
// body's route as well as its feet. It says the mode the body is
// in, the cells still to walk, the cell the route's head is in, how long it has been in the
// cell it stands in, and -- since the route's own state carries them (`RouteGiveup::replans` and
// `RouteGiveup::last_reason`) -- how many times the route was
// planned again or dropped, with the last reason word for it. The game's vocabulary where one
// exists: `not getting closer (stuck)` for a give-up; `target moved`, `stroll picked` and
// `pile moved` are V1's own words for its own three re-plan sites.
//
// Nothing here changes what the game does: a breadcrumb, a printed line and a box a cell.
// -----------------------------------------------------------------------------

#include "core/base_types.hpp"

#include <cstdint>
#include <vector>

namespace VoxelEngine {

class ChunkMap;
class ItemDrops;
class MobSim;

namespace nav_trace {

// Cells the trail may draw in one frame. A route is a dozen cells and a chase a few dozen; past
// this the picture is lines rather than a trace, and the oldest cells are dropped.
inline constexpr int32_t kTrailMax = 64;
// Bodies the frame walk keeps state for, in spawn order. A crowd larger than this is capped by
// the spawn rule long before it reaches here.
inline constexpr int32_t kBodyMax = 32;

// Once a frame, from `draw_debug_marks`: records each live body's cell and appends it to its
// trail. Cheap -- one floor, one compare and at most one push a body.
void frame(const MobSim& mobs);

// The breadcrumb trail flattened for the debug overlay: every body's trail newest-first,
// at most `kTrailMax` cells in all -- the same order and cap the overlay always drew.
struct TrailCell {
    int32_t x = 0;
    int32_t y = 0;
    int32_t z = 0;
};
std::vector<TrailCell> trail_cells();

// One line a body a run, from `MobSim::print_summary`. `cells_left` is the route's remaining
// waypoints and `head` its next one; `mode` is the body's own state word; `replans` and `reason`
// are the route's own tally (`RouteGiveup`), the reason word printed only when one is set.
void report(int32_t index, const char* name, const char* mode, int32_t cells_left, bool has_head,
            const farlands::Vec3& head, int32_t replans, const char* reason);

// ---------------------------------------------------------------------------
// The session recorder, the game's `NavTrace` (`src/godot_bindings/nav_trace.*`): once a body
// exists the recorder is on, every plan a body asks for and the answer it gets are event lines,
// the player's own steps are tracked with the 3x3 of column tops around the feet, a once-a-second
// sample names the player and the nearest bodies, and a route that dies with a reason is counted.
// `write_session` puts it all in `<user_dir>/nav_trace.txt` as the game puts it in `user://`.
// ---------------------------------------------------------------------------

// Once a frame from `MobSim::drive`, after the crowd's pass: feeds the player tracking and the
// sample clock, and turns the recorder on the first frame a body stands. `player_feet` is the
// player's own position (feet, not eye), or nullptr when there is no live player.
void tick(const MobSim& mobs, const ChunkMap* map, const farlands::Vec3* player_feet,
          double delta);

// Once a second, from `MobSim::drive` beside `tick`: one event line a live pile -- id, block,
// count, where it is and how fast it still moves -- so a dropped item's whole life (the throw,
// the roll, the merge, the take) is in the file rather than only its birth.
void piles(const ItemDrops& drops, double delta);

// A plan asked for and the route it answered with: the game's ASK/PLAN pair, in its column
// format where V1 has the number (`node_cap` is the field's own bound; the answer's `found` is
// a non-empty route and `end` the last waypoint's feet cell). `plan_asked` answers the job
// number it printed, which the body keeps until the answer lands -- worker answers arrive
// frames later and out of ask order, so `plan_answered` takes it back rather than reading
// the counter, which by then names a newer ask.
int32_t plan_asked(const char* role, const farlands::Vec3& from, const farlands::Vec3& to,
                   int32_t node_cap);
// The answer is the route itself: `found` is a non-empty route, `nodes` its size, `end` the last
// waypoint's feet cell and `path` the first cells the way the game prints them. `truncated` is
// the worker answer's own flag -- a budget ran out and the route is a usable partial. `job` is
// the number `plan_asked` answered, 0 for an answer that never had an ask line. The last three
// are the worker result's own numbers, printed in the game's `ms=`/`exp=`/`error=` slots.
void plan_answered(const char* role, const std::vector<farlands::Vec3>& route, bool truncated,
                   int32_t job, double search_ms = 0.0, int64_t expansions = 0,
                   const char* error = "");

// A route dropped with its reason word: counted for the summary's `route drops:` line and said
// as an event, the game's `trace_route_dropped` pair.
void route_dropped(const char* reason, const farlands::Vec3& at, int32_t route_left);

// A chase route accepted onto a body -- from the shared field OR the worker, so the silent
// field answers show here too. `replaced` says a live route was thrown away for it: a body
// whose head cell flip-flops between answers is a mob that cannot decide which way to go.
void route_taken(const char* name, int32_t uid, const std::vector<farlands::Vec3>& route,
                 bool replaced);

// An event line of the trace's own, timestamped like the game's `add_line`.
void say(const char* text);

// The file, at the end of a run: header, plan tally, drops, events, player lines and samples,
// with the console banner and tails the game prints. A no-op when nothing was recorded.
void write_session(const char* path);

} // namespace nav_trace
} // namespace VoxelEngine

#endif // FARLANDS_NAV_TRACE_HPP
