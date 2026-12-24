#ifndef FARLANDS_VK_STREAM_WORKERS_HPP
#define FARLANDS_VK_STREAM_WORKERS_HPP

// How many worker threads V1's pool gets.
//
// The pool is sized exactly the way the game sizes its own
// (`VoxelEngineController::create_thread_pool`): one worker fewer than the hardware threads,
// with `FARLANDS_WORKER_COUNT` as the override, read through `core/platform.hpp` rather than
// `std::getenv` so V1 and the game agree on where a setting comes from.
//
// The number is not cosmetic. The shared update code derives its per-frame generation budgets
// from the worker count (it only holds early meshing back at twelve or more), so a smaller
// pool runs a different POLICY and not a lighter copy of the same one -- which is what made
// the first comparison of V1 against the game unfair to V1 while it was being reported as a
// difference between drivers.
//
// Named for the default rather than `worker_count`: `StreamedWorld::Impl` can see the
// enclosing class's member functions, and a free function with that name would be shadowed by
// the accessor that reports the pool's live count.

#include "core/platform.hpp"

#include <cstdlib>
#include <ctime>
#include <string>
#include <thread>

namespace vk1::detail {

inline std::size_t default_worker_count() {
    const unsigned int hardware = std::thread::hardware_concurrency();
    std::size_t count = hardware > 1 ? static_cast<std::size_t>(hardware - 1) : 1;
    std::string requested;
    if (farlands::active_platform().environment("FARLANDS_WORKER_COUNT", requested)) {
        char* end = nullptr;
        const long value = std::strtol(requested.c_str(), &end, 10);
        if (end != requested.c_str() && *end == '\0' && value > 0) {
            count = static_cast<std::size_t>(value);
        }
    }
    return count;
}

} // namespace vk1::detail

#endif // FARLANDS_VK_STREAM_WORKERS_HPP
