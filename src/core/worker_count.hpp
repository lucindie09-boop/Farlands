#ifndef FARLANDS_WORKER_COUNT_HPP
#define FARLANDS_WORKER_COUNT_HPP

// How many worker threads a session's pool gets.
//
// The pool is sized exactly the way the game sizes its own
// (`VoxelEngineController::create_thread_pool`): one worker fewer than the hardware threads,
// with `FARLANDS_WORKER_COUNT` as the override, read through `core/platform.hpp` rather than
// `std::getenv` so every driver agrees on where a setting comes from.
//
// The number is not cosmetic. The shared update code derives its per-frame generation budgets
// from the worker count (it only holds early meshing back at twelve or more), so a smaller
// pool runs a different POLICY and not a lighter copy of the same one.

#include "core/platform.hpp"

#include <cstdlib>
#include <string>
#include <thread>

namespace VoxelEngine {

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

} // namespace VoxelEngine

#endif // FARLANDS_WORKER_COUNT_HPP
