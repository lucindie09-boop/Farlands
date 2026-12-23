// The streaming ring and the player, from world/parity_beyond.hpp.
//
// The one thing worth knowing before reading it: the region here is NOT the region
// `sim_parity.cpp` floods. That one is a fixed band of chunks that the default terrain's
// surface sits well above, so it is solid rock and the flood has a shaft dug for it. These
// phases need a surface, an air space above it and a body standing on it, so the region is
// the three columns around the terrain's own surface height at the origin. Both are built
// from the same generator with default `TerrainParams`, so both are the same world on every
// machine.

#include "world/parity_beyond_internal.hpp"

#include "core/block_hash.hpp"
#include "engine/collision_resolver.hpp"
#include "engine/player_controller.hpp"
#include "world/stream_ring.hpp"

#include <cmath>
#include <cstddef>
#include <string>
#include <vector>

namespace VoxelEngine {
namespace {

using namespace parity_detail;

// ---------------------------------------------------------------------------
// Phase 1: the streaming ring
// ---------------------------------------------------------------------------

// The course the player's chunk is moved through, in chunks from the ring's origin. It
// crosses one column at a time in both axes, which is the move the sweep list is built
// for; the last step moves two columns, because a move that size resets the cursor instead
// of resuming it.
struct CourseStep {
    int32_t dx = 0;
    int32_t dz = 0;
};

constexpr CourseStep kCourse[] = {{0, 0}, {1, 0}, {1, 1}, {2, 1}, {3, 2}};
constexpr int32_t kCourseOriginX = 2;
constexpr int32_t kCourseOriginZ = 2;

int32_t stream_phase(std::string& out, const BeyondParityConfig& config,
                     BeyondParityReport& report) {
    std::vector<stream_ring::Column> disc;
    std::vector<stream_ring::Column> previous;
    std::vector<stream_ring::Column> entering;
    uint64_t hash = block_hash_detail::kOffsetBasis;
    int32_t steps = 0;
    int32_t total_entering = 0;
    // Where the previous step's player chunk stood, so "the same column" can be asked in
    // absolute coordinates: a relative offset is not what entered or left a disc.
    int32_t previous_pcx = kCourseOriginX;
    int32_t previous_pcz = kCourseOriginZ;

    const int32_t course = static_cast<int32_t>(sizeof(kCourse) / sizeof(kCourse[0]));
    const int32_t steps_wanted = config.stream_steps < course ? config.stream_steps : course;
    for (int32_t step = 0; step < steps_wanted; ++step) {
        const int32_t pcx = kCourseOriginX + kCourse[step].dx;
        const int32_t pcz = kCourseOriginZ + kCourse[step].dz;
        stream_ring::build_disc(config.stream_radius, disc);
        // The rim that entered the disc since the last step: the columns the sweep list
        // has new work for. Step 0 has no previous disc, so the whole disc is new.
        entering.clear();
        for (const stream_ring::Column& column : disc) {
            const int32_t cx = pcx + column.dx;
            const int32_t cz = pcz + column.dz;
            bool held = false;
            if (step > 0) {
                for (const stream_ring::Column& old : previous) {
                    if (previous_pcx + old.dx == cx && previous_pcz + old.dz == cz) {
                        held = true;
                        break;
                    }
                }
            }
            if (!held) entering.push_back(column);
        }
        // Two hashes per step: the disc in the order the sweep offers it (a change here is
        // a change of policy), and the rim in absolute coordinates (a change here is a
        // different set of columns to generate).
        uint64_t step_hash = block_hash_detail::kOffsetBasis;
        for (const stream_ring::Column& column : disc) {
            step_hash = block_hash_detail::mix(
                step_hash,
                (static_cast<uint64_t>(static_cast<uint16_t>(column.dx)) << 32) ^
                    static_cast<uint64_t>(static_cast<uint16_t>(column.dz)));
        }
        uint64_t rim_hash = block_hash_detail::kOffsetBasis;
        for (const stream_ring::Column& column : entering) {
            rim_hash = block_hash_detail::mix(
                rim_hash,
                (static_cast<uint64_t>(static_cast<uint32_t>(pcx + column.dx)) << 32) ^
                    static_cast<uint64_t>(static_cast<uint32_t>(pcz + column.dz)));
        }
        hash = block_hash_detail::mix(hash, step_hash);
        hash = block_hash_detail::mix(hash, rim_hash);
        add(out,
            "[parity] stream step=%d at=%d,%d rd=%d columns=%d entering=%d disc=%016llx "
            "rim=%016llx",
            step, pcx, pcz, config.stream_radius, static_cast<int>(disc.size()),
            static_cast<int>(entering.size()), static_cast<unsigned long long>(step_hash),
            static_cast<unsigned long long>(rim_hash));
        total_entering += static_cast<int32_t>(entering.size());
        previous = disc;
        previous_pcx = pcx;
        previous_pcz = pcz;
        ++steps;
    }

    report.stream_columns = static_cast<int32_t>(disc.size());
    report.stream_entering = total_entering;
    add(out, "[parity] stream final steps=%d radius=%d columns=%d entering=%d hash=%016llx",
        steps, config.stream_radius, report.stream_columns, total_entering,
        static_cast<unsigned long long>(hash));
    return steps;
}

// ---------------------------------------------------------------------------
// Phase 2: the player
// ---------------------------------------------------------------------------

int32_t player_phase(std::string& out, const BeyondParityConfig& config, Region& region,
                     BeyondParityReport& report) {
    CollisionResolver resolver(&region.map);
    PlayerSim body;
    // Down the pad and across it in +x: the ground under the walk is flat, so the numbers
    // are the sim's acceleration, friction, jump and landing and not the shape of a hill.
    const farlands::Vec3 wish{1.0f, 0.0f, 0.0f};
    const farlands::Vec3 start{static_cast<float>(kCentreX) - 12.0f + 0.5f,
                               static_cast<float>(region.pad_y) + 2.0f,
                               static_cast<float>(kCentreZ) + 0.5f};
    body.reset(start);

    uint64_t hash = block_hash_detail::kOffsetBasis;
    const int32_t ticks = config.player_ticks > 0 ? config.player_ticks : 100;
    const int32_t every = config.report_every > 0 ? config.report_every : 20;
    for (int32_t tick = 0; tick < ticks; ++tick) {
        PlayerInput input;
        // A fixed script, not a trace: the chosen direction every tick, a jump every
        // thirtieth tick, the sprint from tick 40, so the walk covers ground, air and a run.
        input.wish_direction = wish;
        input.jump_pressed = (tick % 30) == 0;
        input.sprint_held = tick >= 40;
        input.move_forward_held = true;
        input.yaw = 0.0f;
        // One whole tick per call, in the sim's own tick length, so the step is a tick and
        // not a fraction of whatever frame rate the process is running at.
        body.accumulate_and_tick(static_cast<double>(PlayerSim::TICK_DT), input, resolver);
        hash = hash_vec(hash, body.get_position());
        hash = hash_vec(hash, body.get_velocity());
        hash = block_hash_detail::mix(hash, body.is_on_floor() ? 1u : 0u);
        hash = block_hash_detail::mix(hash, static_cast<uint64_t>(body.get_state()));
        if (tick % every == 0 || tick == ticks - 1) {
            const farlands::Vec3 at = body.get_position();
            add(out,
                "[parity] player tick=%d pos=%.3f,%.3f,%.3f floor=%d state=%d hash=%016llx",
                tick + 1, at.x, at.y, at.z, body.is_on_floor() ? 1 : 0,
                static_cast<int>(body.get_state()), static_cast<unsigned long long>(hash));
        }
    }

    const farlands::Vec3 end = body.get_position();
    const float dx = end.x - start.x;
    const float dz = end.z - start.z;
    report.player_ticks = ticks;
    report.player_walked = std::sqrt(dx * dx + dz * dz);
    add(out,
        "[parity] player final ticks=%d from=%.3f,%.3f,%.3f to=%.3f,%.3f,%.3f walked=%.3f "
        "pad=%d hash=%016llx",
        ticks, start.x, start.y, start.z, end.x, end.y, end.z, report.player_walked,
        region.pad_y, static_cast<unsigned long long>(hash));
    return ticks;
}

// The same walk on a heading that is not along either Z hemisphere's axis. The sprint-jump
// boost is `(-sin yaw, -cos yaw)` in the engine's convention; at yaw 0 its X term vanishes,
// so a caller that passes a mirrored yaw still lands in the right place and every other
// heading goes sideways. Walking at 0.9 rad and sprint-jumping pins that term.
int32_t player_yaw_phase(std::string& out, const BeyondParityConfig& config, Region& region,
                         BeyondParityReport& report) {
    CollisionResolver resolver(&region.map);
    PlayerSim body;
    const farlands::Vec3 wish{0.0f, 0.0f, -1.0f};
    const farlands::Vec3 start{static_cast<float>(kCentreX) + 0.5f,
                               static_cast<float>(region.pad_y) + 2.0f,
                               static_cast<float>(kCentreZ) + 8.5f};
    body.reset(start);

    uint64_t hash = block_hash_detail::kOffsetBasis;
    const int32_t ticks = config.player_ticks > 0 ? config.player_ticks : 100;
    const int32_t walk_ticks = config.player_ticks > 0 ? config.player_ticks / 2 : 60;
    const int32_t every = config.report_every > 0 ? config.report_every : 20;
    for (int32_t tick = 0; tick < walk_ticks; ++tick) {
        PlayerInput input;
        input.wish_direction = wish;
        input.jump_pressed = (tick % 25) == 0;
        input.sprint_held = tick >= 15;
        input.move_forward_held = true;
        input.yaw = 0.9f;
        body.accumulate_and_tick(static_cast<double>(PlayerSim::TICK_DT), input, resolver);
        hash = hash_vec(hash, body.get_position());
        hash = hash_vec(hash, body.get_velocity());
        hash = block_hash_detail::mix(hash, body.is_on_floor() ? 1u : 0u);
        if (tick % every == 0 || tick == walk_ticks - 1) {
            const farlands::Vec3 at = body.get_position();
            add(out,
                "[parity] player-yaw tick=%d yaw=%.3f pos=%.3f,%.3f,%.3f floor=%d "
                "hash=%016llx",
                tick + 1, static_cast<double>(input.yaw), at.x, at.y, at.z,
                body.is_on_floor() ? 1 : 0, static_cast<unsigned long long>(hash));
        }
    }

    const farlands::Vec3 end = body.get_position();
    const float dx = end.x - start.x;
    const float dz = end.z - start.z;
    report.player_yaw_ticks = walk_ticks;
    report.player_yaw_walked = std::sqrt(dx * dx + dz * dz);
    add(out, "[parity] player-yaw final ticks=%d from=%.3f,%.3f,%.3f to=%.3f,%.3f,%.3f "
             "walked=%.3f hash=%016llx",
        walk_ticks, start.x, start.y, start.z, end.x, end.y, end.z, report.player_yaw_walked,
        static_cast<unsigned long long>(hash));
    return walk_ticks;
}

} // namespace

BeyondParityReport run_beyond_parity(const BeyondParityConfig& config) {
    BeyondParityReport report;

    // The built-in table, for the reason `sim_parity.cpp` gives: the two legs must read one
    // block set, and the extension's controller loads data/block_definitions.json.
    BlockRegistry& registry = BlockRegistry::get_instance();
    if (registry.get_count() == 0) registry.initialize_default_blocks();

    stream_phase(report.text, config, report);

    Region region;
    region.build();
    // A level floor for the walk and the drops, a little wider than the walk covers.
    region.build_pad(20, 6);
    player_phase(report.text, config, region, report);
    player_yaw_phase(report.text, config, region, report);
    parity_detail::item_phase(report.text, region, report);
    parity_detail::mob_phase(report.text, report);
    parity_detail::anim_phase(report.text, report);
    return report;
}

} // namespace VoxelEngine
