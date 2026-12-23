// The beyond-simulation parity phases, pinned.
//
// `run_beyond_parity` is the engine-free half of the Godot-against-V1 comparison: the
// streaming ring, the player walk, the item drops, the mob loop and the walk cycle, all
// running the game's own code. `bin/parity_sim`, `ChunkManager::sim_parity` inside the
// extension and `v1_probes --parity` print its text for `tools/check_parity.py` to diff.
// This test is the CI leg of the same check: it cannot diff against the extension (no
// Godot in the test binary), so it pins what a diff cannot -- that the run is
// deterministic and that the integer-safe lines still say what they said.
//
// The golden values below are exact where the line is built from integers, names and
// IEEE-exact floats (the stream hash, the mob summary, the retarget scales). Lines that
// fold transcendental or accumulated floats -- the per-tick hashes, `anim final`'s phase
// -- are checked for presence and order, not value: a one-ulp difference in `sin` or
// `pow` between libms is exactly the drift the Godot diff exists to catch, and it is not
// a defect this binary can see.

#include "world/parity_beyond.hpp"
#include "world/sim_parity.hpp"

#include <doctest.h>

#include <string>

namespace {

// The config `run_sim_parity` hands the beyond phases at its defaults: the walk runs the
// sim's tick count, and a line every 20 ticks.
VoxelEngine::BeyondParityConfig beyond_config() {
    VoxelEngine::BeyondParityConfig config;
    config.player_ticks = 200;
    config.report_every = 20;
    return config;
}

bool has(const std::string& text, const std::string& needle) {
    return text.find(needle) != std::string::npos;
}

} // namespace

TEST_CASE("parity beyond: the run is deterministic") {
    const VoxelEngine::BeyondParityReport first = VoxelEngine::run_beyond_parity(beyond_config());
    const VoxelEngine::BeyondParityReport second = VoxelEngine::run_beyond_parity(beyond_config());
    CHECK(first.text == second.text);
    CHECK(first.mob_ticks == second.mob_ticks);
    CHECK(first.anim_ticks == second.anim_ticks);
}

TEST_CASE("parity beyond: every phase prints its lines") {
    const VoxelEngine::BeyondParityReport report = VoxelEngine::run_beyond_parity(beyond_config());
    const std::string& text = report.text;
    CHECK(has(text, "[parity] stream step=0 "));
    CHECK(has(text, "[parity] stream final "));
    CHECK(has(text, "[parity] player tick=1 "));
    CHECK(has(text, "[parity] player final "));
    CHECK(has(text, "[parity] player-yaw tick=1 "));
    CHECK(has(text, "[parity] player-yaw final "));
    CHECK(has(text, "[parity] items t=0.00 "));
    CHECK(has(text, "[parity] items final "));
    CHECK(has(text, "[parity] mob setup "));
    CHECK(has(text, "[parity] mob tick=0 "));
    CHECK(has(text, "[parity] mob final "));
    CHECK(has(text, "[parity] mob hurt "));
    CHECK(has(text, "[parity] mob death "));
    CHECK(has(text, "[parity] mob spawn "));
    CHECK(has(text, "[parity] mob jump "));
    CHECK(has(text, "[parity] mob checks hash="));
    CHECK(has(text, "[parity] anim retarget "));
    CHECK(has(text, "[parity] anim tick=0 "));
    CHECK(has(text, "[parity] anim final "));
    CHECK(report.mob_ticks > 0);
    CHECK(report.anim_ticks == 160);
}

TEST_CASE("parity beyond: the integer-safe lines are the pinned ones") {
    const VoxelEngine::BeyondParityReport report = VoxelEngine::run_beyond_parity(beyond_config());
    const std::string& text = report.text;

    // The stream disc is integers end to end, so its hash is exact on every platform.
    CHECK(has(text, "[parity] stream final steps=5 radius=6 columns=113 entering=169 "
                    "hash=cfb34902ee4eeec9"));

    // The mob trace's summary: tick counts, blow counts, the health endpoints and the
    // sample count are integers and exact halves; the %.1f fields are data values. Two
    // spans are left to the Godot diff: the loot bracket, because `LootRegistry::roll`
    // draws on `std::uniform_real_distribution`, which is not portable across STLs, and
    // the closing hash, which folds floats.
    CHECK(has(text, "[parity] mob final ticks=206 notice=1 blows=5 player=10.0 swings=12 "
                    "from=150 health=12.0->0.0 dead=1 loot=["));
    CHECK(has(text, "] samples=12 hash="));
    CHECK(has(text, "[parity] mob hurt landed=4.00 window=20 again=0.00 excess=2.00 "
                    "armored=1.60"));
    CHECK(has(text, "[parity] mob death blows=4 of=6.0 from=20.0 died=75 respawn=20.0"));
    CHECK(has(text, "[parity] mob spawn count=4 first=200 last_ring=20 cap=4"));
    CHECK(has(text, "[parity] mob jump step=1 corner=1 runup=1 flat=0 of=4"));

    // The retarget's scales are IEEE float division -- exact everywhere -- and its track
    // count is the pinned set: six of the eight names match a part the body has a length
    // for; "cape" and "weapon" are the drops.
    CHECK(has(text, "[parity] anim retarget tracks=6 of=8 clip_rest=0.75 "
                    "hash=7b7acc752507bfdc"));
    CHECK(has(text, "[parity] anim final ticks=160 "));
}

TEST_CASE("parity sim: a short run assembles the whole report") {
    // The full entry the two legs and the probe call, at a size a unit test can afford:
    // the sim samples, the beyond phases and the `[parity]`-prefixed assembly all run.
    VoxelEngine::SimParityConfig config;
    config.ticks = 10;
    config.report_every = 5;
    const VoxelEngine::SimParityReport report = VoxelEngine::run_sim_parity(config);
    const std::string text = VoxelEngine::format_sim_parity(report);
    CHECK(has(text, "[parity] tick="));
    CHECK(has(text, "[parity] final hash="));
    CHECK(has(text, "[parity] stream final "));
    CHECK(has(text, "[parity] mob final "));
    CHECK(has(text, "[parity] anim final "));
    CHECK(text.find("[parity-time]") == std::string::npos);
}
