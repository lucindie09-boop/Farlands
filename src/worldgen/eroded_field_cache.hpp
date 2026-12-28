#ifndef FARLANDS_ERODED_FIELD_CACHE_HPP
#define FARLANDS_ERODED_FIELD_CACHE_HPP

// Bakes ErodedField macro-regions on one dedicated thread and serves them to
// chunk generation. The world is infinite but the bake is not: each region is
// a core+halo window (see bake_eroded_field's origin arguments), world-anchored
// so overlapping windows agree, and only the core is ever sampled — the rim
// exists because the climate lookback and the drainage edges need it.
//
// Threading: `request` is cheap and safe from any thread; `field_at` blocks on
// a condition variable until the region's bake lands (generation workers), and
// `field_at_try` returns nullptr instead (estimators, which must then report
// conservative bounds rather than block the main thread). A single worker
// bakes serially — bakes are minutes of work, so the queue is the throttle and
// callers are expected to request regions ahead of need (the streaming sweep
// does, through request_terrain_field_bake).
//
// Lifetime: the cache owns a shared Impl so the bake thread can outlive the
// cache object safely — on destruction it stops queueing, drops its fields and
// finishes only the bake already in flight.

#include "worldgen/eroded_field.hpp"

#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <unordered_set>

namespace VoxelEngine {

class ErodedFieldCache {
public:
    struct Config {
        uint32_t seed = 0;
        int32_t core_cells = 512;  // served region edge, in field cells (2048 blocks)
        int32_t halo_cells = 768;  // baked margin around each core (> the 512-cell wind lookback)
        size_t max_fields = 4;     // LRU cap; each default field is ~120 MB
        int bake_threads = 2;      // parallel bakes; a disc can span several
                                   // regions and serial ~90 s bakes stack up
    };

    explicit ErodedFieldCache(Config config);
    ~ErodedFieldCache();
    ErodedFieldCache(const ErodedFieldCache&) = delete;
    ErodedFieldCache& operator=(const ErodedFieldCache&) = delete;

    // A new world seed invalidates every baked and queued region; waiters
    // re-request under the new seed.
    void set_seed(uint32_t seed);
    [[nodiscard]] uint32_t seed() const;
    [[nodiscard]] Config config() const;

    // Ensures the region covering (wx, wz) is baked or queued. Cheap: a map
    // lookup once the region is known.
    void request(int32_t wx, int32_t wz) const;
    // The field covering (wx, wz); blocks until its bake completes.
    [[nodiscard]] std::shared_ptr<const ErodedField> field_at(int32_t wx, int32_t wz) const;
    // The field covering (wx, wz), or nullptr when it is not baked yet.
    [[nodiscard]] std::shared_ptr<const ErodedField> field_at_try(int32_t wx, int32_t wz) const;
    // Bumped every time a field lands (and on set_seed). Consumers that cache
    // derived answers — the updater's column bounds — poll this to know when
    // to recompute; an unbaked region's bounds are provisional by design.
    [[nodiscard]] uint64_t bake_version() const;

private:
    struct RegionKey {
        int32_t rx = 0;
        int32_t rz = 0;
        [[nodiscard]] bool operator==(const RegionKey& o) const {
            return rx == o.rx && rz == o.rz;
        }
    };
    struct RegionKeyHash {
        [[nodiscard]] size_t operator()(RegionKey k) const;
    };
    struct Entry {
        std::shared_ptr<const ErodedField> field;
        uint64_t tick = 0;
    };
    struct Job {
        RegionKey key;
        uint32_t seed = 0;
    };
    struct Impl;

    [[nodiscard]] RegionKey region_for(int32_t wx, int32_t wz) const;
    // Queues `key` unless it is baked, queued or baking. Returns true when a
    // job was actually pushed — the caller must then kick work_cv_, because a
    // field_at waiter can be the first requester and an idle worker would
    // otherwise sleep through the job forever.
    bool request_locked(RegionKey key, uint32_t seed) const;
    void worker_loop(std::shared_ptr<Impl> impl);

    std::shared_ptr<Impl> impl_;
};

} // namespace VoxelEngine

#endif // FARLANDS_ERODED_FIELD_CACHE_HPP
