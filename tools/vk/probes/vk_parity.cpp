// `v1_probes --parity`: V1's leg of the simulation parity check.
//
// It runs the same `run_sim_parity` `bin/parity_sim` runs headless and
// `ChunkManager::sim_parity` runs inside the extension, and prints the same
// `[parity]` text -- so the three-way diff is the game's sim against itself through
// two different processes and V1's own link of the same objects. The mob and anim
// phases read `data/` like every other probe, which is why the working-directory fix
// in `main` runs first.
//
// The flags are `parity_sim`'s own: `--ticks N --every N --columns N --radius N`.

#include "world/sim_parity.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace vk1 {
namespace detail {

int run_parity_probe(int argc, char** argv) {
    VoxelEngine::SimParityConfig config;

    for (int i = 0; i < argc; ++i) {
        const char* arg = argv[i];
        if (std::strcmp(arg, "--ticks") == 0 && i + 1 < argc) {
            config.ticks = std::atoi(argv[++i]);
        } else if (std::strcmp(arg, "--every") == 0 && i + 1 < argc) {
            config.report_every = std::atoi(argv[++i]);
        } else if (std::strcmp(arg, "--columns") == 0 && i + 1 < argc) {
            config.columns = std::atoi(argv[++i]);
        } else if (std::strcmp(arg, "--radius") == 0 && i + 1 < argc) {
            config.stream_radius = std::atoi(argv[++i]);
        } else if (std::strcmp(arg, "--help") == 0) {
            std::printf("usage: v1_probes --parity [--ticks N] [--every N] [--columns N] "
                        "[--radius N]\n");
            return 0;
        } else {
            std::fprintf(stderr, "v1_probes: --parity: unknown argument '%s' (try --help)\n",
                         arg);
            return 2;
        }
    }

    const VoxelEngine::SimParityReport report = VoxelEngine::run_sim_parity(config);
    const std::string text = VoxelEngine::format_sim_parity(report);
    std::fwrite(text.data(), 1, text.size(), stdout);

    // Timing goes to stderr, like the headless leg's: the stdout text is what the legs
    // diff, and a millisecond figure would differ every run.
    std::fprintf(stderr,
                 "[parity-time] v1 generate=%.1fms ticks=%.1fms total=%.1fms\n",
                 report.generate_ms, report.tick_ms, report.generate_ms + report.tick_ms);
    return 0;
}

} // namespace detail
} // namespace vk1
