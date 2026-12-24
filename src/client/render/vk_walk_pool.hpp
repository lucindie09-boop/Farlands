#ifndef FARLANDS_VK_WALK_POOL_HPP
#define FARLANDS_VK_WALK_POOL_HPP

// -----------------------------------------------------------------------------
// The flush() cull walk's worker pool.
//
// The drawable walk is one pass over the live table whose per-drawable work is
// independent once the Hi-Z verdicts and the indirect cursors are atomic, so it
// splits into slices any thread can take. This is the smallest pool that does
// that job: a fixed set of workers woken per flush, slices handed out by an
// atomic ticket so a cheap slice never queues behind an expensive one, and a
// generation counter so a late worker cannot mistake the next frame's run for
// its own.
//
// `run()` uses the calling thread as a participant too, so a pool of W workers
// executes W+1 slices' worth of work at once. It returns only after every
// participant has finished its slice loop AND gone idle, which is what makes
// the per-run counters safe to reset: no worker can still be fetching slices
// from a run that has already returned.
// -----------------------------------------------------------------------------

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

namespace vk1 {
namespace detail {

class CullWalkPool {
public:
    // `workers` background threads; `run()` adds the caller, so the parallel
    // width is workers + 1. Zero workers is a legal serial pool.
    explicit CullWalkPool(uint32_t workers);
    ~CullWalkPool();

    CullWalkPool(const CullWalkPool&) = delete;
    CullWalkPool& operator=(const CullWalkPool&) = delete;

    // Calls `fn(slice)` for every slice in [0, slice_count), slices taken in
    // completion order across the workers and the caller, and returns when all
    // of them have run. `fn` must be safe to call concurrently on different
    // slices and must not share mutable state between them.
    void run(uint32_t slice_count, const std::function<void(uint32_t)>& fn);

private:
    void worker();
    void participate(const std::function<void(uint32_t)>& fn);

    std::mutex mutex_;
    std::condition_variable wake_cv_;
    std::condition_variable done_cv_;
    uint64_t generation_ = 0;
    bool stop_ = false;
    std::function<void(uint32_t)> job_;
    const uint32_t workers_;
    // Per-run state, reset under mutex_ before each generation bump. Workers
    // only read them after observing the new generation, so the mutex release
    // publishes the stores.
    std::atomic<uint32_t> next_slice_{0};
    std::atomic<uint32_t> slices_total_{0};
    std::atomic<uint32_t> idle_{0};
    std::vector<std::thread> threads_;
};

} // namespace detail
} // namespace vk1

#endif // FARLANDS_VK_WALK_POOL_HPP
