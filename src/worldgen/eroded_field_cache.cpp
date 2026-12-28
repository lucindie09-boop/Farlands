#include "worldgen/eroded_field_cache.hpp"

#include <climits>

namespace VoxelEngine {

namespace {

int64_t floor_div_i64(int64_t a, int64_t b) {
    return a >= 0 ? a / b : -((-a + b - 1) / b);
}

} // namespace

struct ErodedFieldCache::Impl {
    mutable std::mutex mutex;
    mutable std::condition_variable work_cv;   // pending jobs or stop
    mutable std::condition_variable done_cv;   // a field landed (or state reset)
    mutable std::deque<Job> pending;
    mutable std::unordered_set<RegionKey, RegionKeyHash> queued;
    mutable std::unordered_map<RegionKey, Entry, RegionKeyHash> fields;
    mutable std::unordered_set<RegionKey, RegionKeyHash> baking;
    mutable bool stop = false;
    mutable uint64_t lru_clock = 0;
    mutable uint64_t bake_version = 0;
    uint32_t seed = 0;
    int32_t core_cells = 0;
    int32_t halo_cells = 0;
    size_t max_fields = 0;
};

size_t ErodedFieldCache::RegionKeyHash::operator()(RegionKey k) const {
    return (static_cast<uint64_t>(static_cast<uint32_t>(k.rx)) << 32) |
           static_cast<uint64_t>(static_cast<uint32_t>(k.rz));
}

ErodedFieldCache::ErodedFieldCache(Config config)
    : impl_(std::make_shared<Impl>()) {
    impl_->seed = config.seed;
    impl_->core_cells = config.core_cells;
    impl_->halo_cells = config.halo_cells;
    impl_->max_fields = config.max_fields;
    const int threads = std::max(1, config.bake_threads);
    for (int i = 0; i < threads; ++i) {
        std::thread(&ErodedFieldCache::worker_loop, this, impl_).detach();
    }
}

ErodedFieldCache::~ErodedFieldCache() {
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        impl_->stop = true;
        impl_->pending.clear();
        impl_->queued.clear();
        impl_->fields.clear();
        impl_->baking.clear();
    }
    impl_->work_cv.notify_all();
    impl_->done_cv.notify_all();
    // The worker holds its own shared_ptr to impl_, so it may still be inside
    // bake_eroded_field; it discards the result and exits. Nothing joins it.
}

void ErodedFieldCache::set_seed(uint32_t seed) {
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        if (impl_->seed == seed) return;
        impl_->seed = seed;
        impl_->pending.clear();
        impl_->queued.clear();
        impl_->fields.clear();
        impl_->baking.clear();
        ++impl_->bake_version;
    }
    impl_->work_cv.notify_all();
    impl_->done_cv.notify_all();
}

uint32_t ErodedFieldCache::seed() const {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->seed;
}

ErodedFieldCache::Config ErodedFieldCache::config() const {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return Config{impl_->seed, impl_->core_cells, impl_->halo_cells, impl_->max_fields};
}

ErodedFieldCache::RegionKey ErodedFieldCache::region_for(int32_t wx, int32_t wz) const {
    const int64_t core_blocks = static_cast<int64_t>(impl_->core_cells) * kErodedCellBlocks;
    return {static_cast<int32_t>(floor_div_i64(wx, core_blocks)),
            static_cast<int32_t>(floor_div_i64(wz, core_blocks))};
}

bool ErodedFieldCache::request_locked(RegionKey key, uint32_t seed) const {
    if (impl_->fields.count(key) != 0) return false;
    if (impl_->queued.count(key) != 0) return false;
    if (impl_->baking.count(key) != 0) return false;
    impl_->queued.insert(key);
    impl_->pending.push_back(Job{key, seed});
    return true;
}

void ErodedFieldCache::request(int32_t wx, int32_t wz) const {
    const RegionKey key = region_for(wx, wz);
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        if (impl_->stop) return;
        if (request_locked(key, impl_->seed)) impl_->work_cv.notify_all();
    }
}

std::shared_ptr<const ErodedField> ErodedFieldCache::field_at(int32_t wx, int32_t wz) const {
    const RegionKey key = region_for(wx, wz);
    std::unique_lock<std::mutex> lock(impl_->mutex);
    for (;;) {
        if (impl_->stop) return nullptr;
        if (request_locked(key, impl_->seed)) impl_->work_cv.notify_all();
        auto it = impl_->fields.find(key);
        if (it != impl_->fields.end()) {
            it->second.tick = ++impl_->lru_clock;
            return it->second.field;
        }
        impl_->done_cv.wait(lock);
    }
}

uint64_t ErodedFieldCache::bake_version() const {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->bake_version;
}

std::shared_ptr<const ErodedField> ErodedFieldCache::field_at_try(int32_t wx, int32_t wz) const {
    const RegionKey key = region_for(wx, wz);
    std::lock_guard<std::mutex> lock(impl_->mutex);
    auto it = impl_->fields.find(key);
    if (it == impl_->fields.end()) return nullptr;
    it->second.tick = ++impl_->lru_clock;
    return it->second.field;
}

void ErodedFieldCache::worker_loop(std::shared_ptr<Impl> impl) {
    for (;;) {
        Job job;
        int32_t core_cells = 0;
        int32_t halo_cells = 0;
        {
            std::unique_lock<std::mutex> lock(impl->mutex);
            impl->work_cv.wait(lock, [&] { return impl->stop || !impl->pending.empty(); });
            if (impl->stop) {
                impl->pending.clear();
                impl->queued.clear();
                return;
            }
            job = impl->pending.front();
            impl->pending.pop_front();
            impl->queued.erase(job.key);
            impl->baking.insert(job.key);
            core_cells = impl->core_cells;
            halo_cells = impl->halo_cells;
        }

        // core+2*halo cells, world-anchored so the core lines up with the
        // region's block range; the rim is baked for the climate lookback and
        // drainage edges but never served.
        const int32_t n = core_cells + 2 * halo_cells;
        const int64_t ox = static_cast<int64_t>(job.key.rx) * core_cells - halo_cells;
        const int64_t oz = static_cast<int64_t>(job.key.rz) * core_cells - halo_cells;
        auto baked = bake_eroded_field(job.seed, n, ox, oz);
        auto field = std::make_shared<const ErodedField>(std::move(baked));

        {
            std::lock_guard<std::mutex> lock(impl->mutex);
            impl->baking.erase(job.key);
            if (impl->stop || job.seed != impl->seed) {
                impl->done_cv.notify_all();
                continue;
            }
            Entry entry{std::move(field), ++impl->lru_clock};
            impl->fields[job.key] = std::move(entry);
            ++impl->bake_version;
            while (impl->fields.size() > impl->max_fields) {
                auto oldest = impl->fields.begin();
                for (auto it = impl->fields.begin(); it != impl->fields.end(); ++it) {
                    if (it->second.tick < oldest->second.tick) oldest = it;
                }
                impl->fields.erase(oldest);
            }
        }
        impl->done_cv.notify_all();
    }
}

} // namespace VoxelEngine
