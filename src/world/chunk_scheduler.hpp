#ifndef FARLANDS_CHUNK_SCHEDULER_HPP
#define FARLANDS_CHUNK_SCHEDULER_HPP
#include "core/chunk_types.hpp"
#include "core/thread_pool.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <deque>
#include <mutex>
#include <numeric>
#include <queue>
#include <unordered_set>
#include <utility>
#include <vector>

namespace VoxelEngine {

// -------------------------------------------------------------------------
// Chunk scheduler ??? manages async chunk generation and mesh completion queues.
// This is a pure queue manager; the actual processing logic stays in the world's update loop.
// -------------------------------------------------------------------------
class ChunkScheduler {
public:
    void clear() {
        std::scoped_lock lock(generating_mutex, completed_mutex, completed_mesh_mutex, completed_light_mutex);
        generating_chunks.clear();
        claimed_chunks.clear();
        for (auto& word : inflight_bits_) word.store(0, std::memory_order_relaxed);
        while (!completed_chunks.empty()) completed_chunks.pop();
        while (!completed_meshes.empty()) completed_meshes.pop_front();
        while (!completed_meshes_high_priority.empty()) completed_meshes_high_priority.pop_front();
        while (!completed_light_propagations.empty()) completed_light_propagations.pop();
        chunk_count_a.store(0, std::memory_order_relaxed);
        mesh_count_a.store(0, std::memory_order_relaxed);
        light_count_a.store(0, std::memory_order_relaxed);
    }

    // Returns true if the completed queue has room for more chunks.
    // Call this before enqueue_generation to prevent unbounded queue growth.
    // Lock-free fast-path: uses atomic counter so the generation loop never
    // acquires a mutex just to check queue depth.
    [[nodiscard]] bool can_enqueue(size_t max_completed) const noexcept {
        return chunk_count_a.load(std::memory_order_relaxed) < static_cast<int32_t>(max_completed);
    }

    // --- Lock-free "is this chunk already being generated?" -------------------
    //
    // Asking through enqueue_generation costs a GLOBAL mutex (contended with every
    // worker finishing a chunk) plus a shard lock on the chunk map inside the
    // is_already_loaded callback — three lock operations to learn that a chunk is
    // already on its way. The generation sweep offers plenty of such candidates
    // (46,576 in one observed session, 15% of its checks), and every one of those
    // checks is spent on terrain that does not need generating instead of on
    // terrain that does. This answers the same question with three relaxed atomic
    // loads and no lock at all.
    //
    // Approximate by construction, and safe in exactly the direction that matters.
    // A false POSITIVE defers a chunk to the walk's next cycle — the bits are
    // cleared when the chunk is INSTALLED (or the result dropped), not when its
    // worker finishes: between the two the chunk is not resident, and a caller that
    // saw it as free there would generate it a second time only for the install to
    // discard the copy. A false NEGATIVE only means the caller finds out the old
    // way (enqueue_generation refuses it). Neither can lose a chunk: the walk
    // re-offers every candidate on every cycle, so nothing is skipped permanently.
    static constexpr size_t kFilterBits = 1u << 16;   // 8 KB, several hundred in flight
    static constexpr size_t kFilterWords = kFilterBits / 64;
    static constexpr size_t kFilterProbes = 3;

    [[nodiscard]] bool may_be_generating(uint64_t chunk_key) const noexcept {
        for (size_t i = 0; i < kFilterProbes; ++i) {
            const size_t bit = filter_bit(chunk_key, i);
            const uint64_t word = inflight_bits_[bit >> 6].load(std::memory_order_relaxed);
            if ((word & (1ull << (bit & 63))) == 0) return false;
        }
        return true;
    }

    // Returns true if the chunk was enqueued for generation, false if already generating or loaded.
    template<typename IsLoaded, typename GenerateFn, typename EpochFn>
    bool enqueue_generation(ThreadPool* pool, int32_t chunk_x, int32_t chunk_y, int32_t chunk_z, uint64_t epoch,
                            uint64_t chunk_key, uint64_t path_id,
                            IsLoaded&& is_already_loaded,
                            GenerateFn&& generate_fn,
                            EpochFn&& epoch_provider,
                            std::vector<int32_t> band_ys = {},
                            std::vector<uint64_t> band_keys = {}) {
        if (!pool) return false;

        // A band task generates several slices of one column in a single worker, so
        // the column pass they share is computed once (see chunk_scheduler.hpp's
        // band note and docs/streaming-notes.md). Every key is claimed here, before the
        // task starts, or the walk would race the task and generate the other
        // slices a second time; the walk's own offers for those keys are then
        // refused by the claim, which is the intended answer.
        std::vector<int32_t> ys;
        std::vector<uint64_t> keys;
        {
            std::lock_guard<std::mutex> lock(generating_mutex);
            const auto claimable = [&](uint64_t key) {
                return !is_already_loaded(key) && claimed_chunks.find(key) == claimed_chunks.end();
            };
            if (band_ys.empty()) {
                if (!claimable(chunk_key)) return false;
                ys.push_back(chunk_y);
                keys.push_back(chunk_key);
            } else {
                for (size_t i = 0; i < band_ys.size(); ++i) {
                    if (!claimable(band_keys[i])) continue;
                    ys.push_back(band_ys[i]);
                    keys.push_back(band_keys[i]);
                }
                if (ys.empty()) return false;
            }
            for (uint64_t key : keys) {
                generating_chunks.insert(key);
                claimed_chunks.insert(key);
                filter_set(key);
            }
        }

        pool->fire_and_forget([this, chunk_x, chunk_z, epoch, path_id,
                               ys = std::move(ys), keys = std::move(keys),
                               generate_fn = std::forward<GenerateFn>(generate_fn),
                               epoch_provider = std::forward<EpochFn>(epoch_provider)]() mutable {
            const bool epoch_ok = epoch == epoch_provider();
            for (size_t i = 0; i < ys.size(); ++i) {
                bool loaded = false;
                auto chunk_data = generate_fn(chunk_x, ys[i], chunk_z, loaded);

                CompletedChunk completed;
                completed.chunk_x = chunk_x;
                completed.chunk_y = ys[i];
                completed.chunk_z = chunk_z;
                completed.epoch = epoch;
                completed.path_id = path_id;
                completed.chunk_data = std::move(chunk_data);
                completed.was_loaded_from_disk = loaded;

                if (!epoch_ok) continue;

                std::lock_guard<std::mutex> lock(completed_mutex);
                completed_chunks.push(std::move(completed));
                chunk_count_a.fetch_add(1, std::memory_order_relaxed);
            }

            std::lock_guard<std::mutex> lock(generating_mutex);
            for (size_t i = 0; i < keys.size(); ++i) {
                generating_chunks.erase(keys[i]);
                // The claim and its filter bits deliberately outlive the worker: the
                // chunk is not resident until the main thread installs it, and a
                // generation admitted in that window only produces a result the
                // install discards. A stale epoch has no install coming, so it has
                // to release here or the filter would defer that key forever.
                if (!epoch_ok) {
                    claimed_chunks.erase(keys[i]);
                    filter_clear(keys[i]);
                }
            }
        }, PoolTaskClass::Generation);
        return true;
    }

    // Poll the next completed chunk. Returns false if the queue is empty.
    bool poll_completed_chunk(CompletedChunk& out) {
        std::lock_guard<std::mutex> lock(completed_mutex);
        if (completed_chunks.empty()) return false;
        out = std::move(completed_chunks.front());
        completed_chunks.pop();
        chunk_count_a.fetch_sub(1, std::memory_order_relaxed);
        return true;
    }

    // Poll up to max_count completed meshes in ONE scan of both queues,
    // nearest-to-player first. The per-upload variant this replaces scanned
    // both deques for every single upload, so a saturated backlog cost
    // uploads x backlog per frame (ProcessCompletedMeshes averaged ~3 ms with
    // 157 ms spikes during the fill). Entries whose epoch no longer matches
    // are dropped while scanning, exactly as before; each returned pair's
    // second element reports which queue it came from so the caller can push
    // back whatever a frame budget cut off. With nearest=false the queues
    // drain front-first (the pre-positioning path, where there is no player
    // chunk to measure distance from).
    size_t poll_completed_meshes_batch(int32_t pcx, int32_t /*pcy*/, int32_t pcz,
                                       uint64_t epoch, size_t max_count, bool nearest,
                                       std::vector<std::pair<CompletedMesh, bool>>& out) {
        out.clear();
        if (max_count == 0) return 0;
        std::lock_guard<std::mutex> lock(completed_mesh_mutex);

        auto take = [&](std::deque<CompletedMesh>& queue, bool is_high, size_t count) {
            if (count == 0 || queue.empty()) return;
            if (!nearest) {
                while (count-- > 0 && !queue.empty()) {
                    out.emplace_back(std::move(queue.front()), is_high);
                    queue.pop_front();
                    mesh_count_a.fetch_sub(1, std::memory_order_relaxed);
                }
                return;
            }
            // Drop stale entries first so they cannot accumulate and so
            // mesh_count_a mirrors the queue depth. Swap-pop keeps each
            // removal O(1) instead of shifting the rest of the deque.
            for (size_t i = 0; i < queue.size();) {
                if (queue[i].epoch != epoch) {
                    queue[i] = std::move(queue.back());
                    queue.pop_back();
                    mesh_count_a.fetch_sub(1, std::memory_order_relaxed);
                    continue;  // re-check the swapped-in element
                }
                ++i;
            }
            const size_t n = queue.size();
            if (n == 0) return;
            const size_t take_n = std::min(count, n);
            // Indirect sort by distance: partial_sort leaves the `take_n`
            // smallest at the front already ordered, nearest first.
            std::vector<uint32_t> order(n);
            std::iota(order.begin(), order.end(), 0u);
            auto dist = [&](uint32_t i) {
                // Horizontal-only, matching the streaming/LOD convention:
                // height must not reorder which finished mesh installs first.
                const int64_t dx = static_cast<int64_t>(queue[i].chunk_x) - pcx;
                const int64_t dz = static_cast<int64_t>(queue[i].chunk_z) - pcz;
                return dx * dx + dz * dz;
            };
            std::partial_sort(order.begin(), order.begin() + static_cast<std::ptrdiff_t>(take_n),
                              order.end(),
                              [&](uint32_t a, uint32_t b) { return dist(a) < dist(b); });
            order.resize(take_n);

            std::vector<char> removed(n, 0);
            for (uint32_t i : order) removed[i] = 1;
            for (uint32_t i : order) {
                out.emplace_back(std::move(queue[i]), is_high);
            }
            // Compact the survivors forward; w <= i always, and a picked
            // slot is skipped before it can be overwritten.
            size_t w = 0;
            for (size_t i = 0; i < n; ++i) {
                if (removed[i]) continue;
                if (w != i) queue[w] = std::move(queue[i]);
                ++w;
            }
            queue.resize(w);
            mesh_count_a.fetch_sub(static_cast<int32_t>(take_n), std::memory_order_relaxed);
        };

        // The high-priority queue keeps its old precedence: it drains first,
        // and the normal queue only makes up whatever the frame budget has
        // left -- the same order the per-upload polls produced.
        take(completed_meshes_high_priority, true, max_count);
        take(completed_meshes, false, max_count - out.size());
        return out.size();
    }

    void push_completed_mesh(CompletedMesh&& mesh, bool high_priority) {
        std::lock_guard<std::mutex> lock(completed_mesh_mutex);
        std::deque<CompletedMesh>& target =
            high_priority ? completed_meshes_high_priority : completed_meshes;
        target.push_back(std::move(mesh));
        mesh_count_a.fetch_add(1, std::memory_order_relaxed);
    }

    [[nodiscard]] size_t generating_count() const {
        std::lock_guard<std::mutex> lock(generating_mutex);
        return generating_chunks.size();
    }

    // Claims outlive the worker that generated the chunk: they are released on
    // install (or a stale result), not on completion. A reset that leaves them
    // behind would refuse to regenerate those chunks in the next world.
    [[nodiscard]] size_t claimed_count() const {
        std::lock_guard<std::mutex> lock(generating_mutex);
        return claimed_chunks.size();
    }

    // Drops the claim taken by enqueue_generation. The main thread calls this once
    // the chunk is installed, or when it discards the result (stale epoch, already
    // resident, no data). Until then a second enqueue is refused, which is what
    // stops the chain from generating a chunk that is merely waiting in the
    // completed queue.
    void release_claim(uint64_t chunk_key) {
        std::lock_guard<std::mutex> lock(generating_mutex);
        claimed_chunks.erase(chunk_key);
        filter_clear(chunk_key);
    }

    // Lock-free count: uses atomic counter maintained by push/poll.
    // May be momentarily stale by ??1 ??? safe for the "is anything pending?" fast-path.
    [[nodiscard]] size_t completed_chunk_count() const noexcept {
        return static_cast<size_t>(std::max(0, chunk_count_a.load(std::memory_order_relaxed)));
    }

    [[nodiscard]] size_t completed_mesh_count() const noexcept {
        return static_cast<size_t>(std::max(0, mesh_count_a.load(std::memory_order_relaxed)));
    }

    [[nodiscard]] size_t completed_light_count() const noexcept {
        return static_cast<size_t>(std::max(0, light_count_a.load(std::memory_order_relaxed)));
    }

    void push_completed_light_propagation(CompletedLightPropagation&& prop) {
        std::lock_guard<std::mutex> lock(completed_light_mutex);
        completed_light_propagations.push(std::move(prop));
        light_count_a.fetch_add(1, std::memory_order_relaxed);
    }

    bool poll_completed_light_propagation(CompletedLightPropagation& out) {
        std::lock_guard<std::mutex> lock(completed_light_mutex);
        if (completed_light_propagations.empty()) return false;
        out = std::move(completed_light_propagations.front());
        completed_light_propagations.pop();
        light_count_a.fetch_sub(1, std::memory_order_relaxed);
        return true;
    }

private:
    // One bit position per probe. Splitmix-style mixing, because chunk keys are
    // built from packed coordinates and the low bits alone would cluster badly.
    [[nodiscard]] static size_t filter_bit(uint64_t chunk_key, size_t probe) noexcept {
        uint64_t h = chunk_key + 0x9E3779B97F4A7C15ull * (probe + 1);
        h ^= h >> 30; h *= 0xBF58476D1CE4E5B9ull;
        h ^= h >> 27; h *= 0x94D049BB133111EBull;
        h ^= h >> 31;
        return static_cast<size_t>(h) & (kFilterBits - 1);
    }

    void filter_set(uint64_t chunk_key) noexcept {
        for (size_t i = 0; i < kFilterProbes; ++i) {
            const size_t bit = filter_bit(chunk_key, i);
            inflight_bits_[bit >> 6].fetch_or(1ull << (bit & 63), std::memory_order_relaxed);
        }
    }

    // Note this clears bits, not entries: a bit shared with another chunk that is
    // still in flight is cleared early, which can only produce a false NEGATIVE
    // (the caller asks the slow way and is refused).
    void filter_clear(uint64_t chunk_key) noexcept {
        for (size_t i = 0; i < kFilterProbes; ++i) {
            const size_t bit = filter_bit(chunk_key, i);
            inflight_bits_[bit >> 6].fetch_and(~(1ull << (bit & 63)), std::memory_order_relaxed);
        }
    }

    std::array<std::atomic<uint64_t>, kFilterWords> inflight_bits_{};
    std::unordered_set<uint64_t> generating_chunks;   // a worker is on it
    std::unordered_set<uint64_t> claimed_chunks;      // admitted until installed
    std::queue<CompletedChunk> completed_chunks;
    std::deque<CompletedMesh> completed_meshes;
    std::deque<CompletedMesh> completed_meshes_high_priority;
    mutable std::mutex generating_mutex;
    mutable std::mutex completed_mutex;
    mutable std::mutex completed_mesh_mutex;
    mutable std::mutex completed_light_mutex;
    // Atomic counters mirror queue sizes for lock-free fast-path reads.
    std::atomic<int32_t> chunk_count_a{0};
    std::atomic<int32_t> mesh_count_a{0};
    std::atomic<int32_t> light_count_a{0};
    std::queue<CompletedLightPropagation> completed_light_propagations;
};

} // namespace VoxelEngine

#endif // FARLANDS_CHUNK_SCHEDULER_HPP