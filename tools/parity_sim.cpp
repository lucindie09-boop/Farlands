// The headless leg of the simulation parity check.
//
// Steps a fixed region of the world -- generate, pour water, tick the fluid
// simulation -- with no renderer and no engine in the process, and prints a hash
// of the blocks at intervals. `ChunkManager::sim_parity(ticks)` runs the same
// function inside the extension and prints the same lines; a diff between the two
// outputs is the check.
//
// Run:
//   bin/parity_sim                      # 200 ticks, the default region
//   bin/parity_sim --ticks 1000         # longer
//   bin/parity_sim --every 50 --ticks 200 > /tmp/headless.txt
//
// The text also holds the three phases beyond the simulation -- the streaming ring, the
// player and the item drops (`world/parity_beyond.hpp`) -- which is why the probe's
// `--ticks` sets the walk's tick count too.
//
// See docs/archive/v1-plan.md for what the two legs together prove and what they leave out.

#include "world/sim_parity.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

int main(int argc, char** argv) {
    VoxelEngine::SimParityConfig config;

    for (int i = 1; i < argc; ++i) {
        const char* arg = argv[i];
        if (std::strcmp(arg, "--ticks") == 0 && i + 1 < argc) {
            config.ticks = std::atoi(argv[++i]);
        } else if (std::strcmp(arg, "--every") == 0 && i + 1 < argc) {
            config.report_every = std::atoi(argv[++i]);
        } else if (std::strcmp(arg, "--columns") == 0 && i + 1 < argc) {
            config.columns = std::atoi(argv[++i]);
        } else if (std::strcmp(arg, "--radius") == 0 && i + 1 < argc) {
            // The streaming ring's radius for the stream phase.
            config.stream_radius = std::atoi(argv[++i]);
        } else if (std::strcmp(arg, "--help") == 0) {
            std::printf("usage: parity_sim [--ticks N] [--every N] [--columns N] [--radius N]\n");
            return 0;
        } else {
            std::fprintf(stderr, "parity_sim: unknown argument '%s' (try --help)\n", arg);
            return 2;
        }
    }

    const VoxelEngine::SimParityReport report = VoxelEngine::run_sim_parity(config);
    const std::string text = VoxelEngine::format_sim_parity(report);
    std::fwrite(text.data(), 1, text.size(), stdout);

    // Timing goes to stderr and to a line of its own: the stdout text is what the
    // two processes diff, and a millisecond figure would differ every run.
    std::fprintf(stderr,
                 "[parity-time] headless generate=%.1fms ticks=%.1fms total=%.1fms\n",
                 report.generate_ms, report.tick_ms, report.generate_ms + report.tick_ms);
    return 0;
}
